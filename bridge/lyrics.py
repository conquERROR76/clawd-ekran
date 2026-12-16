"""Synced song lyrics fetcher via public LRCLIB API (no Spotify Web API key required).

Fetches synced `[mm:ss.xx]` or plain lyrics in a background thread whenever the
playing track changes, and slices a 4-line scrolling window centered on pos_sec.
"""
from __future__ import annotations

import json
import re
import threading
from typing import Any
import urllib.parse
import urllib.request

LRC_LINE_RE = re.compile(r"^\[(\d+):(\d+(?:\.\d+)?)\]\s*(.*)$")


def _clean_line(s: str, limit: int = 38) -> str:
    cleaned = "".join(ch for ch in (s or "") if ord(ch) < 0x2000).strip()
    return cleaned[:limit]


def _parse_lrc(raw_synced: str | None, raw_plain: str | None) -> tuple[bool, list[tuple[float, str]]]:
    if raw_synced:
        rows: list[tuple[float, str]] = []
        for line in raw_synced.splitlines():
            m = LRC_LINE_RE.match(line.strip())
            if not m:
                continue
            mins = int(m.group(1))
            secs = float(m.group(2))
            txt = _clean_line(m.group(3))
            if txt:
                rows.append((mins * 60.0 + secs, txt))
        if rows:
            rows.sort(key=lambda x: x[0])
            return True, rows
    if raw_plain:
        rows = [(0.0, _clean_line(ln)) for ln in raw_plain.splitlines() if _clean_line(ln)]
        if rows:
            return False, rows[:80]
    return False, []


def _fetch_lrclib(title: str, artist: str) -> tuple[bool, list[tuple[float, str]]]:
    clean_title = re.sub(r"\s*[\(\[].*?[\)\]]", "", title).strip() or title
    headers = {"User-Agent": "ClawdPad/1.0"}

    def _query(url: str) -> dict[str, Any] | list[Any] | None:
        try:
            req = urllib.request.Request(url, headers=headers)
            with urllib.request.urlopen(req, timeout=6) as r:
                return json.loads(r.read().decode("utf-8", errors="ignore"))
        except Exception:
            return None

    if artist:
        qs = urllib.parse.urlencode({"track_name": clean_title, "artist_name": artist})
        d = _query(f"https://lrclib.net/api/get?{qs}")
        if isinstance(d, dict) and (d.get("syncedLyrics") or d.get("plainLyrics")):
            return _parse_lrc(d.get("syncedLyrics"), d.get("plainLyrics"))

    q = urllib.parse.urlencode({"q": f"{clean_title} {artist}".strip()})
    arr = _query(f"https://lrclib.net/api/search?{q}")
    if isinstance(arr, list) and arr:
        for item in arr[:3]:
            if isinstance(item, dict) and (item.get("syncedLyrics") or item.get("plainLyrics")):
                return _parse_lrc(item.get("syncedLyrics"), item.get("plainLyrics"))
    return False, []


class LyricsFetcher:
    def __init__(self, on_change=None):
        self.on_change = on_change
        self._lock = threading.Lock()
        self._key = ""
        self._loading = False
        self._synced = False
        self._lines: list[tuple[float, str]] = []
        self._manual_scroll = 0
        self._manual_key = ""

    def scroll_by(self, delta: int) -> None:
        with self._lock:
            self._manual_key = self._key
            max_i = max(0, len(self._lines) - 4)
            self._manual_scroll = max(0, min(max_i, self._manual_scroll + delta))

    def get_payload(self, title: str, artist: str, pos_sec: int) -> dict[str, Any]:
        key = f"{title.strip()}|{artist.strip()}"
        if not title.strip():
            return {"ok": False, "synced": False, "lines": [], "active": -1}

        with self._lock:
            if key != self._key and not self._loading:
                self._key = key
                self._synced = False
                self._lines = []
                self._manual_scroll = 0
                self._manual_key = ""
                self._loading = True
                threading.Thread(
                    target=self._worker,
                    args=(key, title, artist),
                    name="clawd-lyrics",
                    daemon=True,
                ).start()
            loading = self._loading and key == self._key
            synced = self._synced
            lines = list(self._lines)
            manual = self._manual_scroll if self._manual_key == key else -1

        if loading:
            return {"ok": False, "loading": True, "synced": False, "lines": ["Sözler aranıyor..."], "active": 0}
        if not lines:
            return {"ok": False, "loading": False, "synced": False, "lines": [], "active": -1}

        cur = 0
        if synced:
            for idx, (ts, _txt) in enumerate(lines):
                if ts <= pos_sec + 0.5:
                    cur = idx
                else:
                    break

        if manual >= 0:
            start = max(0, min(max(0, len(lines) - 4), manual))
            active_rel = cur - start if (synced and start <= cur < start + 4) else -1
        else:
            start = max(0, min(max(0, len(lines) - 4), cur - 1)) if synced else 0
            active_rel = cur - start if synced else -1

        win = [ln[1] for ln in lines[start : start + 4]]
        return {
            "ok": True,
            "loading": False,
            "synced": synced,
            "active": active_rel,
            "lines": win,
        }

    def _worker(self, key: str, title: str, artist: str) -> None:
        synced, rows = _fetch_lrclib(title, artist)
        with self._lock:
            if self._key == key:
                self._synced = synced
                self._lines = rows
                self._loading = False
        if self.on_change:
            try:
                self.on_change()
            except Exception:
                pass
