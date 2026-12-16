"""Synced song lyrics fetcher via public LRCLIB API (no Spotify Web API key required).

Features:
- Duration-matched `/api/get` + scored `/api/search` across all results so songs with
  multiple edits/durations (e.g. 139s vs 162s) lock onto the exact synced recording.
- Multi-timestamp `[mm:ss.xx][mm:ss.yy]` LRC lines and inline `<mm:ss.xx>` word tags.
- YouTube `"Artist - Title"` split fallback + artist/title normalization.
- Request-ID cancellation + 32-entry in-memory LRU cache to eliminate track-switch races.
- Float timestamp matching (+0.30s anticipation lead), intro handling, proportional plain
  scroll, and 6-second auto-resuming manual scroll.
"""
from __future__ import annotations

from collections import OrderedDict
import json
import re
import threading
import time
from typing import Any
import urllib.parse
import urllib.request

TS_RE = re.compile(r"\[(\d+):(\d+(?:\.\d+)?)\]")
WORD_TAG_RE = re.compile(r"<\d+:\d+(?:\.\d+)?>")
TR_FOLD = str.maketrans("çğıİöşüÇĞÖŞÜ", "cgiiösuCGOSU".replace("ö", "o"))


def _clean_line(s: str, limit: int = 44) -> str:
    txt = WORD_TAG_RE.sub("", s or "")
    cleaned = " ".join("".join(ch for ch in txt if ord(ch) < 0x2000).split()).strip()
    if len(cleaned) <= limit:
        return cleaned
    cut = cleaned[:limit].rsplit(" ", 1)[0].strip()
    return cut if len(cut) >= 12 else cleaned[:limit]


def _clean_title(title: str) -> str:
    t = re.sub(r"\s*[\(\[].*?[\)\]]", "", title or "").strip()
    t = re.sub(
        r"\s*-\s*(remaster(ed)?(\s+\d{4})?|radio\s+edit|official(\s+audio|\s+video|\s+music\s+video)?|live(\s+at.*)?|bonus\s+track|explicit|clean).*$",
        "",
        t,
        flags=re.I,
    ).strip()
    t = re.sub(r"\s+(feat\.?|ft\.?)\s+.*$", "", t, flags=re.I).strip()
    return t or (title or "").strip()


def _clean_artist(artist: str) -> tuple[str, str]:
    a = re.sub(r"\s*-\s*Topic\b", "", artist or "", flags=re.I)
    a = re.sub(r"\b(VEVO|Official)\b", "", a, flags=re.I).strip()
    primary = re.split(r"\s*(?:,|&|feat\.?|ft\.?|;|\bx\b)\s*", a, maxsplit=1, flags=re.I)[0].strip()
    return a, (primary or a)


def _norm_tokens(s: str) -> set[str]:
    folded = (s or "").translate(TR_FOLD).lower()
    return set(re.findall(r"[a-z0-9]+", folded))


def _parse_lrc(raw_synced: str | None, raw_plain: str | None) -> tuple[bool, list[tuple[float, str]]]:
    if raw_synced:
        rows: list[tuple[float, str]] = []
        for raw_line in raw_synced.splitlines():
            line = raw_line.strip()
            stamps = TS_RE.findall(line)
            if not stamps:
                continue
            body = TS_RE.sub("", line)
            txt = _clean_line(body)
            if not txt:
                continue
            for m_str, s_str in stamps:
                rows.append((int(m_str) * 60.0 + float(s_str), txt))
        if rows:
            rows.sort(key=lambda x: x[0])
            return True, rows
    if raw_plain:
        rows = [(0.0, _clean_line(ln)) for ln in raw_plain.splitlines() if _clean_line(ln)]
        if rows:
            return False, rows[:120]
    return False, []


def _fetch_lrclib(title: str, artist: str, dur_sec: float = 0.0) -> tuple[bool, list[tuple[float, str]]]:
    clean_title = _clean_title(title)
    clean_artist, primary_artist = _clean_artist(artist)
    headers = {"User-Agent": "ClawdPad/1.1"}
    plain_fallback: list[tuple[float, str]] = []

    def _query(url: str) -> dict[str, Any] | list[Any] | None:
        try:
            req = urllib.request.Request(url, headers=headers)
            with urllib.request.urlopen(req, timeout=6) as r:
                return json.loads(r.read().decode("utf-8", errors="ignore"))
        except Exception:
            return None

    def _try_get(trk: str, art: str) -> tuple[bool, list[tuple[float, str]]] | None:
        nonlocal plain_fallback
        if not trk or not art:
            return None
        params: dict[str, Any] = {"track_name": trk, "artist_name": art}
        if dur_sec > 0:
            params["duration"] = int(round(dur_sec))
        d = _query(f"https://lrclib.net/api/get?{urllib.parse.urlencode(params)}")
        if isinstance(d, dict):
            if d.get("syncedLyrics"):
                ok, rows = _parse_lrc(d.get("syncedLyrics"), d.get("plainLyrics"))
                if ok and rows:
                    return True, rows
            if d.get("plainLyrics") and not plain_fallback:
                _, p_rows = _parse_lrc(None, d.get("plainLyrics"))
                if p_rows:
                    plain_fallback = p_rows
        return None

    # 1) Exact track + artist (+ duration when available)
    hit = _try_get(clean_title, clean_artist)
    if hit:
        return hit

    # 2) Retry with primary artist only (e.g. stripped featured artists)
    if primary_artist and primary_artist != clean_artist:
        hit = _try_get(clean_title, primary_artist)
        if hit:
            return hit

    # 3) Scored search across all candidates
    candidates: list[tuple[str, str]] = []
    if clean_title or primary_artist:
        candidates.append((clean_title, primary_artist or clean_artist))
    if " - " in clean_title:
        sp_art, sp_trk = [p.strip() for p in clean_title.split(" - ", 1)]
        if sp_art and sp_trk:
            candidates.append((sp_trk, sp_art))
    if clean_title:
        candidates.append((clean_title, ""))

    best_score = -1e9
    best_parsed: tuple[bool, list[tuple[float, str]]] | None = None
    seen_queries: set[str] = set()

    for q_trk, q_art in candidates:
        q_str = f"{q_trk} {q_art}".strip()
        if not q_str or q_str in seen_queries:
            continue
        seen_queries.add(q_str)
        arr = _query(f"https://lrclib.net/api/search?{urllib.parse.urlencode({'q': q_str})}")
        if not isinstance(arr, list):
            continue
        t_toks = _norm_tokens(q_trk)
        a_toks = _norm_tokens(q_art or clean_artist)

        for item in arr:
            if not isinstance(item, dict):
                continue
            has_sync = bool(item.get("syncedLyrics"))
            has_plain = bool(item.get("plainLyrics"))
            if not has_sync and not has_plain:
                continue

            score = 1000.0 if has_sync else 100.0
            item_dur = item.get("duration")
            if dur_sec > 0 and item_dur is not None:
                try:
                    diff = abs(float(item_dur) - float(dur_sec))
                    score += max(-400.0, -diff * 8.0)
                    if diff <= 3.0:
                        score += 150.0
                except Exception:
                    pass

            it_t_toks = _norm_tokens(str(item.get("trackName") or ""))
            it_a_toks = _norm_tokens(str(item.get("artistName") or ""))
            if t_toks:
                ov_t = len(t_toks & it_t_toks)
                score += ov_t * 40.0 if ov_t > 0 else -120.0
            if a_toks:
                score += len(a_toks & it_a_toks) * 35.0

            if score > best_score:
                parsed = _parse_lrc(item.get("syncedLyrics"), item.get("plainLyrics"))
                if parsed[1]:
                    best_score = score
                    best_parsed = parsed
        if best_parsed and best_parsed[0] and best_score >= 1100.0:
            break

    if best_parsed:
        if not best_parsed[0] and plain_fallback:
            return False, plain_fallback
        return best_parsed
    if plain_fallback:
        return False, plain_fallback
    return False, []


class LyricsFetcher:
    def __init__(self, on_change=None):
        self.on_change = on_change
        self._lock = threading.Lock()
        self._key = ""
        self._req_id = 0
        self._loading = False
        self._synced = False
        self._lines: list[tuple[float, str]] = []
        self._manual_scroll = 0
        self._manual_until = 0.0
        self._last_auto_start = 0
        self._cache: OrderedDict[str, tuple[bool, list[tuple[float, str]]]] = OrderedDict()

    def scroll_by(self, delta: int) -> None:
        now = time.time()
        with self._lock:
            max_i = max(0, len(self._lines) - 4)
            if now > self._manual_until:
                self._manual_scroll = self._last_auto_start
            self._manual_scroll = max(0, min(max_i, self._manual_scroll + delta))
            self._manual_until = now + 6.0

    def get_payload(
        self,
        title: str,
        artist: str,
        pos_sec: float,
        dur_sec: float = 0.0,
    ) -> dict[str, Any]:
        clean_t = title.strip()
        clean_a = artist.strip()
        dur_bucket = int(round(dur_sec)) if dur_sec > 0 else 0
        key = f"{clean_t.lower()}|{clean_a.lower()}|{dur_bucket}"
        if not clean_t:
            return {"ok": False, "synced": False, "lines": [], "active": -1}

        now = time.time()
        with self._lock:
            if key != self._key:
                self._key = key
                self._manual_scroll = 0
                self._manual_until = 0.0
                self._last_auto_start = 0
                self._req_id += 1
                req_id = self._req_id

                cached = self._cache.get(key)
                if cached is not None:
                    self._cache.move_to_end(key)
                    self._synced, self._lines = cached[0], list(cached[1])
                    self._loading = False
                else:
                    self._synced = False
                    self._lines = []
                    self._loading = True
                    threading.Thread(
                        target=self._worker,
                        args=(req_id, key, clean_t, clean_a, float(dur_sec)),
                        name="clawd-lyrics",
                        daemon=True,
                    ).start()

            loading = self._loading and key == self._key
            synced = self._synced
            lines = list(self._lines)
            manual_active = now <= self._manual_until
            manual_pos = self._manual_scroll

        if loading:
            return {
                "ok": False,
                "loading": True,
                "synced": False,
                "lines": ["Sözler aranıyor..."],
                "active": 0,
            }
        if not lines:
            return {"ok": False, "loading": False, "synced": False, "lines": [], "active": -1}

        max_start = max(0, len(lines) - 4)
        cur = -1
        if synced:
            eff = float(pos_sec) + 0.30
            if eff >= lines[0][0]:
                for idx, (ts, _txt) in enumerate(lines):
                    if ts <= eff:
                        cur = idx
                    else:
                        break
            auto_start = max(0, min(max_start, cur - 1)) if cur >= 0 else 0
        else:
            if dur_sec > 0 and len(lines) > 1:
                cur = min(len(lines) - 1, max(0, int((float(pos_sec) / float(dur_sec)) * len(lines))))
                auto_start = max(0, min(max_start, cur - 1))
            else:
                auto_start = 0

        with self._lock:
            if self._key == key:
                self._last_auto_start = auto_start

        if manual_active:
            start = max(0, min(max_start, manual_pos))
            active_rel = cur - start if (cur >= 0 and start <= cur < start + 4) else -1
        else:
            start = auto_start
            active_rel = (cur - start) if (cur >= 0 and start <= cur < start + 4) else -1

        win = [ln[1] for ln in lines[start : start + 4]]
        return {
            "ok": True,
            "loading": False,
            "synced": synced,
            "active": active_rel,
            "lines": win,
        }

    def _worker(self, req_id: int, key: str, title: str, artist: str, dur_sec: float) -> None:
        synced, rows = _fetch_lrclib(title, artist, dur_sec)
        with self._lock:
            self._cache[key] = (synced, list(rows))
            self._cache.move_to_end(key)
            while len(self._cache) > 32:
                self._cache.popitem(last=False)
            if self._req_id == req_id and self._key == key:
                self._synced = synced
                self._lines = rows
                self._loading = False
        if self.on_change:
            try:
                self.on_change()
            except Exception:
                pass
