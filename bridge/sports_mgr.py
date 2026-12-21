"""Football / Soccer Team Standings, Fixtures, Live Match & Crest Manager for ClawdPad.

Uses keyless ESPN Soccer endpoints across 9 major leagues:
  tur.1 (Süper Lig), eng.1 (Premier League), esp.1 (La Liga), ita.1 (Serie A),
  ger.1 (Bundesliga), fra.1 (Ligue 1), ned.1 (Eredivisie), por.1 (Primeira Liga),
  uefa.champions (Şampiyonlar Ligi).
Converts team PNG crests into 40x40 RGB565 LE sprites with 0xF81F transparency key.
"""
from __future__ import annotations

from datetime import datetime, timezone
import hashlib
import io
import json
import threading
import time
from typing import Any
import urllib.request

from PIL import Image

SPORTS_LEAGUES: list[dict[str, str]] = [
    {"id": "tur.1", "name": "Süper Lig"},
    {"id": "eng.1", "name": "Premier League"},
    {"id": "esp.1", "name": "La Liga"},
    {"id": "ita.1", "name": "Serie A"},
    {"id": "ger.1", "name": "Bundesliga"},
    {"id": "fra.1", "name": "Ligue 1"},
    {"id": "ned.1", "name": "Eredivisie"},
    {"id": "por.1", "name": "Primeira Liga"},
    {"id": "uefa.champions", "name": "Şampiyonlar Ligi"},
]

LEAGUE_NAME_MAP: dict[str, str] = {x["id"]: x["name"] for x in SPORTS_LEAGUES}
TR_MONTHS = ["", "Oca", "Şub", "Mar", "Nis", "May", "Haz", "Tem", "Ağu", "Eyl", "Eki", "Kas", "Ara"]

LOGO_SIZE = 40
TRANSPARENT_565 = 0xF81F  # Magenta chroma key in firmware drawClubLogo


def _fetch_json(url: str, timeout: float = 7.0) -> Any:
    req = urllib.request.Request(
        url,
        headers={"User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64)", "Accept": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8", errors="ignore"))


def _short_name(name: str, limit: int = 12) -> str:
    s = (name or "").strip()
    if len(s) <= limit:
        return s
    replacements = {
        "Galatasaray": "G.Saray",
        "Fenerbahce": "F.Bahçe",
        "Besiktas": "Beşiktaş",
        "Trabzonspor": "Trabzon",
        "Basaksehir": "Başakşehir",
        "Caykur Rizespor": "Rizespor",
        "Gaziantep": "Gaziantep",
        "Kasimpasa": "Kasımpaşa",
        "Manchester United": "Man Utd",
        "Manchester City": "Man City",
        "Tottenham Hotspur": "Tottenham",
        "Real Madrid": "R. Madrid",
        "Atletico Madrid": "Atletico",
        "Bayern Munich": "Bayern",
        "Borussia Dortmund": "Dortmund",
        "Paris Saint-Germain": "PSG",
    }
    if s in replacements:
        return replacements[s][:limit]
    return s[:limit]


def _fmt_local_dt(iso_str: str) -> str:
    try:
        dt = datetime.fromisoformat(iso_str.replace("Z", "+00:00")).astimezone()
        mon = TR_MONTHS[dt.month] if 1 <= dt.month <= 12 else str(dt.month)
        return f"{dt.day} {mon} {dt:%H:%M}"
    except Exception:
        return "--"


def _png_url_to_rgb565_40(url: str) -> tuple[bytes, str] | tuple[None, str]:
    if not url:
        return None, ""
    try:
        req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
        with urllib.request.urlopen(req, timeout=7.0) as resp:
            raw = resp.read()
        img = Image.open(io.BytesIO(raw)).convert("RGBA")
        # Composite onto a transparent canvas scaled to 40x40
        img.thumbnail((LOGO_SIZE, LOGO_SIZE), Image.Resampling.LANCZOS)
        canvas = Image.new("RGBA", (LOGO_SIZE, LOGO_SIZE), (0, 0, 0, 0))
        ox = (LOGO_SIZE - img.width) // 2
        oy = (LOGO_SIZE - img.height) // 2
        canvas.paste(img, (ox, oy), img)

        out = bytearray(LOGO_SIZE * LOGO_SIZE * 2)
        pxs = canvas.load()
        idx = 0
        for y in range(LOGO_SIZE):
            for x in range(LOGO_SIZE):
                r, g, b, a = pxs[x, y]
                if a < 90:
                    c565 = TRANSPARENT_565
                else:
                    c565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
                    if c565 == TRANSPARENT_565:
                        c565 = 0xF81E  # avoid collision with chroma key
                out[idx] = c565 & 0xFF
                out[idx + 1] = (c565 >> 8) & 0xFF
                idx += 2
        data = bytes(out)
        h = hashlib.md5(data).hexdigest()[:12]
        return data, h
    except Exception:
        return None, ""


class SportsManager:
    def __init__(self, initial_cfg: dict[str, Any] | None = None):
        self._lock = threading.Lock()
        self._wake = threading.Event()
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None

        cfg = dict(initial_cfg or {})
        lg = str(cfg.get("league") or "esp.1").strip()
        self._league = lg if lg in LEAGUE_NAME_MAP else "esp.1"
        self._team_id = str(cfg.get("team_id") or "86").strip() or "86"
        self._team_name = str(cfg.get("team_name") or "Real Madrid").strip() or "Real Madrid"
        self._demo_live = bool(cfg.get("demo_live", False))

        self._teams_cache: dict[str, tuple[float, list[dict[str, str]]]] = {}
        self._logo_bytes: list[bytes | None] = [None, None]
        self._logo_hashes: list[str] = ["", ""]
        self._logo_urls: list[str] = ["", ""]
        self._payload: dict[str, Any] = {
            "league": LEAGUE_NAME_MAP.get(self._league, "Süper Lig"),
            "team": self._team_name,
            "short": _short_name(self._team_name, 10),
            "rank": 0,
            "pts": 0,
            "rec": "",
            "last3": [],
            "next3": [],
            "live": {"active": False, "demo": self._demo_live},
        }
        self._on_update = None

    def set_on_update(self, cb) -> None:
        self._on_update = cb

    def list_teams(self, league: str) -> list[dict[str, str]]:
        lg = str(league or self._league).strip()
        if lg not in LEAGUE_NAME_MAP:
            lg = "tur.1"
        now = time.time()
        with self._lock:
            cached = self._teams_cache.get(lg)
        if cached and (now - cached[0]) < 1800.0:
            return cached[1]
        try:
            raw = _fetch_json(f"https://site.api.espn.com/apis/site/v2/sports/soccer/{lg}/teams", timeout=8.0)
            teams_raw = raw["sports"][0]["leagues"][0]["teams"]
            out: list[dict[str, str]] = []
            for entry in teams_raw:
                t = entry.get("team") or {}
                logos = t.get("logos") or []
                logo_url = logos[0].get("href", "") if logos else ""
                out.append({
                    "id": str(t.get("id") or ""),
                    "name": str(t.get("displayName") or ""),
                    "short": str(t.get("shortDisplayName") or t.get("abbreviation") or ""),
                    "logo": logo_url,
                })
            out.sort(key=lambda x: x["name"])
            if out:
                with self._lock:
                    self._teams_cache[lg] = (now, out)
                return out
        except Exception:
            pass
        return cached[1] if cached else []

    def update_config(self, cfg: dict[str, Any]) -> None:
        if not isinstance(cfg, dict):
            return
        with self._lock:
            lg = str(cfg.get("league") or self._league).strip()
            if lg in LEAGUE_NAME_MAP:
                self._league = lg
            tid = str(cfg.get("team_id") or self._team_id).strip()
            if tid:
                self._team_id = tid
            tname = str(cfg.get("team_name") or self._team_name).strip()
            if tname:
                self._team_name = tname
            self._demo_live = bool(cfg.get("demo_live", False))
            self._logo_urls = ["", ""]
        self._wake.set()

    def request_refresh(self) -> None:
        self._wake.set()

    def get_logo(self, slot: int) -> tuple[bytes | None, str]:
        if slot not in (0, 1):
            return None, ""
        with self._lock:
            return self._logo_bytes[slot], self._logo_hashes[slot]

    def start(self) -> None:
        if self._thread and self._thread.is_alive():
            return
        self._thread = threading.Thread(target=self._run, name="clawd-sports", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._wake.set()

    def refresh_once(self) -> bool:
        with self._lock:
            lg = self._league
            tid = self._team_id
            tname = self._team_name
            demo_live = self._demo_live

        fav_logo_url = f"https://a.espncdn.com/i/teamlogos/soccer/500/{tid}.png"
        opp_logo_url = ""
        rank = 0
        pts = 0
        rec = ""
        short = _short_name(tname, 10)
        last3: list[dict[str, str]] = []
        next3: list[dict[str, str]] = []
        live_info: dict[str, Any] = {"active": False, "demo": False}
        is_live_match = False

        # 1. Standings -> rank, pts, W-D-L
        try:
            st = _fetch_json(f"https://site.api.espn.com/apis/v2/sports/soccer/{lg}/standings", timeout=7.0)
            entries = st["children"][0]["standings"]["entries"]
            for idx, e in enumerate(entries, 1):
                tm = e.get("team") or {}
                if str(tm.get("id") or "") == tid:
                    rank = idx
                    tname = str(tm.get("displayName") or tname)
                    short = _short_name(str(tm.get("shortDisplayName") or tname), 10)
                    logos = tm.get("logos") or []
                    if logos and logos[0].get("href"):
                        fav_logo_url = logos[0]["href"]
                    stats = {s.get("name"): s.get("value") for s in (e.get("stats") or [])}
                    pts = int(round(float(stats.get("points") or 0)))
                    w = int(round(float(stats.get("wins") or 0)))
                    d = int(round(float(stats.get("ties") or 0)))
                    l = int(round(float(stats.get("losses") or 0)))
                    rec = f"{w}G {d}B {l}M"
                    break
        except Exception:
            pass

        # 2. Past 3 completed matches
        try:
            sch = _fetch_json(f"https://site.api.espn.com/apis/site/v2/sports/soccer/{lg}/teams/{tid}/schedule", timeout=7.0)
            events = sch.get("events") or []
            # Ensure sorted newest first by date
            events_sorted = sorted(events, key=lambda x: str(x.get("date") or ""), reverse=True)
            for ev in events_sorted:
                comp = (ev.get("competitions") or [{}])[0]
                state = ((comp.get("status") or {}).get("type") or {}).get("state", "")
                if state != "post":
                    continue
                comps = comp.get("competitors") or []
                if len(comps) < 2:
                    continue
                fav_c = next((c for c in comps if str((c.get("team") or {}).get("id") or "") == tid), None)
                opp_c = next((c for c in comps if str((c.get("team") or {}).get("id") or "") != tid), None)
                if not fav_c or not opp_c:
                    continue
                f_sc = int(round(float((fav_c.get("score") or {}).get("value") or 0)))
                o_sc = int(round(float((opp_c.get("score") or {}).get("value") or 0)))
                opp_name = _short_name((opp_c.get("team") or {}).get("shortDisplayName") or "Rakip", 10)
                res = "W" if f_sc > o_sc else ("D" if f_sc == o_sc else "L")
                last3.append({"opp": opp_name, "sc": f"{f_sc}-{o_sc}", "res": res})
                if len(last3) >= 3:
                    break
        except Exception:
            pass

        # 3. Upcoming 3 matches
        first_opp_id = ""
        first_opp_short = ""
        try:
            fix = _fetch_json(f"https://site.api.espn.com/apis/site/v2/sports/soccer/{lg}/teams/{tid}/schedule?fixture=true", timeout=7.0)
            events = fix.get("events") or []
            events_sorted = sorted(events, key=lambda x: str(x.get("date") or ""))
            for ev in events_sorted:
                comp = (ev.get("competitions") or [{}])[0]
                state = ((comp.get("status") or {}).get("type") or {}).get("state", "")
                if state == "post":
                    continue
                comps = comp.get("competitors") or []
                fav_c = next((c for c in comps if str((c.get("team") or {}).get("id") or "") == tid), None)
                opp_c = next((c for c in comps if str((c.get("team") or {}).get("id") or "") != tid), None)
                if not fav_c or not opp_c:
                    continue
                opp_tm = opp_c.get("team") or {}
                opp_name = _short_name(opp_tm.get("shortDisplayName") or "Rakip", 10)
                if not first_opp_id:
                    first_opp_id = str(opp_tm.get("id") or "")
                    first_opp_short = opp_name
                ha = "E" if fav_c.get("homeAway") == "home" else "D"
                next3.append({
                    "opp": opp_name,
                    "dt": _fmt_local_dt(str(ev.get("date") or "")),
                    "ha": ha,
                })
                if len(next3) >= 3:
                    break
        except Exception:
            pass

        # 4. Scoreboard -> Live match detection
        try:
            sb = _fetch_json(f"https://site.api.espn.com/apis/site/v2/sports/soccer/{lg}/scoreboard", timeout=7.0)
            for ev in sb.get("events") or []:
                comp = (ev.get("competitions") or [{}])[0]
                st_obj = comp.get("status") or {}
                state = (st_obj.get("type") or {}).get("state", "")
                if state != "in":
                    continue
                comps = comp.get("competitors") or []
                fav_c = next((c for c in comps if str((c.get("team") or {}).get("id") or "") == tid), None)
                opp_c = next((c for c in comps if str((c.get("team") or {}).get("id") or "") != tid), None)
                if not fav_c or not opp_c:
                    continue
                is_live_match = True
                opp_tm = opp_c.get("team") or {}
                opp_id = str(opp_tm.get("id") or "")
                opp_logo_url = str(opp_tm.get("logo") or f"https://a.espncdn.com/i/teamlogos/soccer/500/{opp_id}.png")
                f_sc = int(round(float(fav_c.get("score") or 0)))
                o_sc = int(round(float(opp_c.get("score") or 0)))
                clock = str(st_obj.get("displayClock") or "CANLI")
                live_info = {
                    "active": True,
                    "demo": False,
                    "home_is_fav": fav_c.get("homeAway") == "home",
                    "fav": short,
                    "opp": _short_name(opp_tm.get("shortDisplayName") or "Rakip", 10),
                    "fav_sc": f_sc,
                    "opp_sc": o_sc,
                    "clock": clock,
                    "st": "CANLI",
                }
                break
        except Exception:
            pass

        if not is_live_match and demo_live:
            is_live_match = True
            if first_opp_id:
                opp_logo_url = f"https://a.espncdn.com/i/teamlogos/soccer/500/{first_opp_id}.png"
            else:
                opp_logo_url = f"https://a.espncdn.com/i/teamlogos/soccer/500/{'436' if tid != '436' else '432'}.png"
                first_opp_short = "F.Bahçe" if tid != "436" else "G.Saray"
            live_info = {
                "active": True,
                "demo": True,
                "home_is_fav": True,
                "fav": short,
                "opp": first_opp_short or "Rakip",
                "fav_sc": 2,
                "opp_sc": 1,
                "clock": "67'",
                "st": "CANLI DEMO",
            }

        # Download updated 40x40 logos if URLs changed
        if fav_logo_url != self._logo_urls[0]:
            b1, h1 = _png_url_to_rgb565_40(fav_logo_url)
            with self._lock:
                self._logo_urls[0] = fav_logo_url
                self._logo_bytes[0] = b1
                self._logo_hashes[0] = h1
        if opp_logo_url and opp_logo_url != self._logo_urls[1]:
            b2, h2 = _png_url_to_rgb565_40(opp_logo_url)
            with self._lock:
                self._logo_urls[1] = opp_logo_url
                self._logo_bytes[1] = b2
                self._logo_hashes[1] = h2

        payload = {
            "league": LEAGUE_NAME_MAP.get(lg, lg),
            "team": _short_name(tname, 16),
            "short": short,
            "rank": rank,
            "pts": pts,
            "rec": rec,
            "last3": last3,
            "next3": next3,
            "live": live_info,
        }
        with self._lock:
            self._payload = payload
        return is_live_match

    def _run(self) -> None:
        while not self._stop.is_set():
            live_now = False
            try:
                live_now = self.refresh_once()
                if self._on_update:
                    self._on_update()
            except Exception:
                pass
            self._wake.wait(timeout=25.0 if live_now else 90.0)
            self._wake.clear()

    def get_payload(self) -> dict[str, Any]:
        with self._lock:
            return dict(self._payload)
