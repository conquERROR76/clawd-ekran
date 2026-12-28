"""Live Earthquake Radar backend module for Clawd Ekran (ClawdPad).

Pure Python standard-library implementation (zero external dependencies).
Supports automatic multi-source fallback across free, keyless official feeds:
  1. AFAD Official API (`afad`) - primary (T.C. Icisleri Bakanligi AFAD v2 JSON)
  2. Kandilli Observatory KOERI (`kandilli`) - fallback 1 (official lst0.asp feed)
  3. Kandilli Live JSON mirror (`kandilli_api`, canonical src=`kandilli`) - fallback 2
  4. USGS FDSN GeoJSON (`usgs`) - fallback 3 (Turkey & surrounding bounding box)

All timestamps are converted to Turkey local time (UTC+3).
Default magnitude threshold is `DEFAULT_MIN_MAG = 3.5` with strict `mag >= min_mag`
filtering across all sources.
"""
from __future__ import annotations

from datetime import datetime, timedelta, timezone
import json
import math
import re
import threading
import time
from typing import Any, Callable
import urllib.request


DEFAULT_MIN_MAG: float = 3.5
MIN_MAG_LOWER: float = 1.0
MIN_MAG_UPPER: float = 8.0

AFAD_LOOKBACK_DAYS: int = 14
AFAD_EXTENDED_LOOKBACK_DAYS: int = 30

# Turkey permanently observes UTC+3 (no daylight saving transitions).
TR_TZ = timezone(timedelta(hours=3))

SOURCE_ORDER: tuple[str, ...] = (
    "afad",
    "kandilli",
    "kandilli_api",
    "usgs",
)

KOERI_URL = "http://www.koeri.boun.edu.tr/scripts/lst0.asp"
ORHAN_KANDILLI_URL = "https://api.orhanaydogdu.com.tr/deprem/kandilli/live"

_DEFAULT_HEADERS: dict[str, str] = {
    "User-Agent": (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) "
        "Chrome/124.0.0.0 Safari/537.36 ClawdPad/1.0"
    ),
    "Accept": "application/json, text/plain, text/html, */*",
}

_KOERI_ROW_RE = re.compile(
    r"^(\d{4}\.\d{2}\.\d{2})\s+(\d{2}:\d{2}:\d{2})\s+"
    r"([-+]?\d+(?:\.\d+)?)\s+([-+]?\d+(?:\.\d+)?)\s+"
    r"([-+]?\d+(?:\.\d+)?)\s+"
    r"(\S+)\s+(\S+)\s+(\S+)\s+(.+?)\s*$"
)
_KOERI_TAIL_RE = re.compile(
    r"\s+(?:[İIıi]lksel|REVIZE\d+.*)$",
    re.IGNORECASE,
)
_AFAD_DIST_RE = re.compile(
    r"^(.*?)\s*-\s*\[\s*[\d.,]+\s*km\s*\]\s*(.+)$",
    re.IGNORECASE,
)


def clamp_min_mag(value: Any, default: float = DEFAULT_MIN_MAG) -> float:
    """Clamp minimum magnitude threshold to [1.0, 8.0] rounded to 1 decimal."""
    num = _safe_float(value, None)
    if num is None:
        num = default
    num = max(MIN_MAG_LOWER, min(MIN_MAG_UPPER, num))
    return round(num, 1)


def canonical_source_name(src: str) -> str:
    """Map internal source key to canonical payload source (`afad`|`kandilli`|`usgs`)."""
    low = (src or "").strip().lower()
    if low == "afad":
        return "afad"
    if low in ("kandilli", "koeri", "kandilli_api", "orhan"):
        return "kandilli"
    if low == "usgs":
        return "usgs"
    return low


def _safe_float(val: Any, default: float | None = None) -> float | None:
    if val is None or isinstance(val, bool):
        return default
    if isinstance(val, str):
        s = val.strip()
        if not s or s in ("-.-", "-", "null", "None", "N/A"):
            return default
        val = s.replace(",", ".")
    try:
        num = float(val)
        if not math.isfinite(num):
            return default
        return num
    except (TypeError, ValueError):
        return default


def _http_get(url: str, timeout: float = 10.0) -> bytes:
    req = urllib.request.Request(url, headers=_DEFAULT_HEADERS)
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return resp.read()


def _decode_json(raw: Any) -> Any:
    if isinstance(raw, (dict, list)):
        return raw
    if isinstance(raw, bytes):
        text = raw.decode("utf-8", errors="replace")
    elif isinstance(raw, str):
        text = raw
    else:
        raise ValueError(f"Unsupported JSON payload type: {type(raw).__name__}")
    return json.loads(text)


def _decode_koeri_text(raw: Any) -> str:
    if isinstance(raw, str):
        return raw
    if isinstance(raw, bytes):
        # Official KOERI lst0.asp uses windows-1254; fallback gracefully if UTF-8 bytes are passed.
        if b"charset=windows-1254" in raw[:1024].lower() or b"iso-8859-9" in raw[:1024].lower():
            return raw.decode("windows-1254", errors="replace")
        try:
            return raw.decode("utf-8")
        except UnicodeDecodeError:
            return raw.decode("windows-1254", errors="replace")
    raise ValueError(f"Unsupported KOERI payload type: {type(raw).__name__}")


def _title_case_if_all_caps(text: str) -> str:
    """Convert KOERI-style ALL-CAPS place names into readable Title Case."""
    letters = [ch for ch in text if ch.isalpha()]
    if not letters:
        return text
    upper_ratio = sum(1 for ch in letters if ch.isupper()) / len(letters)
    if upper_ratio < 0.85:
        return text

    # Normalize each alphanumeric word segment while preserving punctuation like '-', '(', ')'.
    def _cap(match: re.Match[str]) -> str:
        word = match.group(0).lower()
        return word[:1].upper() + word[1:]

    return re.sub(r"[A-Za-zÇĞİÖŞÜçğıöşü]+", _cap, text)


def clean_location(raw_loc: str, max_len: int = 28) -> tuple[str, str]:
    """Return `(compact_loc, full_loc)` with clean whitespace and <= `max_len` compact name."""
    full = " ".join(str(raw_loc or "").split()).strip()
    if not full:
        return "Bilinmeyen Bölge", "Bilinmeyen Bölge"

    full = re.sub(r"-\s*\(", " (", full)
    full = _title_case_if_all_caps(full)

    compact = full
    # AFAD format: "Ege Denizi - [144.13 km] Datça (Muğla)"
    m = _AFAD_DIST_RE.match(compact)
    if m:
        left = m.group(1).strip(" -,")
        right = m.group(2).strip(" -,")
        if left and right:
            cand = f"{left}, {right}"
            if len(cand) <= max_len:
                compact = cand
            else:
                left_short = left.split(",")[0].strip()
                cand2 = f"{left_short}, {right}"
                if left_short and len(cand2) <= max_len:
                    compact = cand2
                else:
                    compact = right
        elif right:
            compact = right
        elif left:
            compact = left

    if len(compact) > max_len:
        # Remove secondary parenthetical if present and helpful (e.g. "(Lesvos)")
        no_extra = re.sub(r"\s*\([^)]*\)\s*,", ",", compact)
        if len(no_extra) <= max_len:
            compact = no_extra
        else:
            compact = compact[: max(1, max_len - 2)].rstrip(" -.,(") + ".."

    return compact, full


def format_ago(delta_sec: float) -> str:
    """Format elapsed seconds into compact Turkish relative time ('<1dk', '5dk', '2s', '3g')."""
    if delta_sec < 60:
        return "<1dk"
    mins = int(delta_sec // 60)
    if mins < 60:
        return f"{mins}dk"
    hours = mins // 60
    if hours < 24:
        return f"{hours}s"
    days = hours // 24
    return f"{days}g"


def _parse_afad_dt_utc(raw_dt: Any) -> datetime | None:
    if not raw_dt:
        return None
    s = str(raw_dt).strip()
    if not s:
        return None
    # Handle trailing Z or timezone offset if present; AFAD default is naive UTC ISO string.
    if s.endswith("Z"):
        s = s[:-1] + "+00:00"
    try:
        dt = datetime.fromisoformat(s)
        if dt.tzinfo is None:
            return dt.replace(tzinfo=timezone.utc)
        return dt.astimezone(timezone.utc)
    except ValueError:
        pass
    for fmt in ("%Y-%m-%dT%H:%M:%S", "%Y-%m-%d %H:%M:%S"):
        try:
            return datetime.strptime(s[:19], fmt).replace(tzinfo=timezone.utc)
        except ValueError:
            continue
    return None


def _parse_tr_dt_to_utc(raw_dt: Any) -> datetime | None:
    if not raw_dt:
        return None
    s = str(raw_dt).strip()
    for fmt in ("%Y.%m.%d %H:%M:%S", "%Y-%m-%d %H:%M:%S", "%Y-%m-%dT%H:%M:%S"):
        try:
            dt_tr = datetime.strptime(s[:19], fmt).replace(tzinfo=TR_TZ)
            return dt_tr.astimezone(timezone.utc)
        except ValueError:
            continue
    return None


def _make_event(
    *,
    mag: float,
    depth: float,
    lat: float,
    lon: float,
    dt_utc: datetime,
    raw_loc: str,
    src: str,
    event_id: str = "",
) -> dict[str, Any]:
    dt_tr = dt_utc.astimezone(TR_TZ)
    loc_short, loc_full = clean_location(raw_loc, max_len=28)
    return {
        "id": str(event_id or ""),
        "m": round(mag, 1),
        "raw_m": mag,
        "loc": loc_short,
        "full_loc": loc_full,
        "dep": round(max(0.0, depth), 1),
        "t": dt_tr.strftime("%H:%M"),
        "dt": dt_tr.strftime("%d.%m %H:%M"),
        "ts": dt_utc.timestamp(),
        "lat": lat,
        "lon": lon,
        "src": canonical_source_name(src),
    }


def build_source_url(
    source: str,
    min_mag: float = DEFAULT_MIN_MAG,
    now_utc: datetime | None = None,
    lookback_days: int = AFAD_LOOKBACK_DAYS,
) -> str:
    """Build live feed URL for a given source."""
    mag = clamp_min_mag(min_mag)
    now = now_utc or datetime.now(timezone.utc)
    if now.tzinfo is None:
        now = now.replace(tzinfo=timezone.utc)
    else:
        now = now.astimezone(timezone.utc)

    src = (source or "").strip().lower()
    if src == "afad":
        start = (now - timedelta(days=max(1, int(lookback_days)))).strftime("%Y-%m-%dT%H:%M:%S")
        end = now.strftime("%Y-%m-%dT%H:%M:%S")
        return (
            "https://deprem.afad.gov.tr/apiv2/event/filter"
            f"?start={start}&end={end}&minmag={mag:.1f}&orderby=timedesc"
        )
    if src in ("kandilli", "koeri"):
        return KOERI_URL
    if src in ("kandilli_api", "orhan"):
        return ORHAN_KANDILLI_URL
    if src == "usgs":
        return (
            "https://earthquake.usgs.gov/fdsnws/event/1/query"
            f"?format=geojson&minmagnitude={mag:.1f}"
            "&minlatitude=34&maxlatitude=43&minlongitude=25&maxlongitude=46"
            "&orderby=time&limit=25"
        )
    raise ValueError(f"Unknown earthquake source: {source!r}")


def parse_afad(raw: Any, min_mag: float = DEFAULT_MIN_MAG) -> list[dict[str, Any]]:
    """Parse AFAD apiv2/event/filter JSON response and strictly filter mag >= min_mag."""
    data = _decode_json(raw)
    if not isinstance(data, list):
        raise ValueError("AFAD payload must be a JSON list")

    threshold = clamp_min_mag(min_mag)
    events: list[dict[str, Any]] = []
    for row in data:
        if not isinstance(row, dict):
            continue
        mag = _safe_float(row.get("magnitude"), None)
        if mag is None or (mag + 1e-9) < threshold:
            continue
        lat = _safe_float(row.get("latitude"), None)
        lon = _safe_float(row.get("longitude"), None)
        if lat is None or lon is None:
            continue
        depth = _safe_float(row.get("depth"), 0.0)
        assert depth is not None
        dt_utc = _parse_afad_dt_utc(row.get("date"))
        if dt_utc is None:
            continue

        loc = str(row.get("location") or "").strip()
        if not loc:
            parts = [
                str(row.get("district") or "").strip(),
                str(row.get("province") or "").strip(),
            ]
            parts = [p for p in parts if p]
            if len(parts) == 2:
                loc = f"{parts[0]} ({parts[1]})"
            elif parts:
                loc = parts[0]

        events.append(
            _make_event(
                mag=mag,
                depth=depth,
                lat=lat,
                lon=lon,
                dt_utc=dt_utc,
                raw_loc=loc,
                src="afad",
                event_id=str(row.get("eventID") or ""),
            )
        )

    events.sort(key=lambda ev: ev["ts"], reverse=True)
    return events


def parse_koeri(raw: Any, min_mag: float = DEFAULT_MIN_MAG) -> list[dict[str, Any]]:
    """Parse official KOERI lst0.asp text/HTML list and strictly filter mag >= min_mag."""
    text = _decode_koeri_text(raw)
    pre_match = re.search(r"<pre>(.*?)</pre>", text, re.S | re.I)
    body = pre_match.group(1) if pre_match else text

    threshold = clamp_min_mag(min_mag)
    parsed_rows = 0
    events: list[dict[str, Any]] = []

    for line in body.splitlines():
        stripped = line.strip()
        if not stripped:
            continue
        m = _KOERI_ROW_RE.match(stripped)
        if not m:
            continue
        parsed_rows += 1

        date_s, time_s, lat_s, lon_s, dep_s, md_s, ml_s, mw_s, loc_tail = m.groups()
        mw = _safe_float(mw_s, None)
        ml = _safe_float(ml_s, None)
        md = _safe_float(md_s, None)

        # Kandilli canonical magnitude precedence: Mw -> ML -> MD
        mag = next((v for v in (mw, ml, md) if v is not None and v > 0.0), None)
        if mag is None or (mag + 1e-9) < threshold:
            continue

        lat = _safe_float(lat_s, None)
        lon = _safe_float(lon_s, None)
        depth = _safe_float(dep_s, 0.0)
        if lat is None or lon is None or depth is None:
            continue

        dt_utc = _parse_tr_dt_to_utc(f"{date_s} {time_s}")
        if dt_utc is None:
            continue

        loc = _KOERI_TAIL_RE.sub("", loc_tail).strip()
        events.append(
            _make_event(
                mag=mag,
                depth=depth,
                lat=lat,
                lon=lon,
                dt_utc=dt_utc,
                raw_loc=loc,
                src="kandilli",
                event_id=f"koeri:{date_s}_{time_s}",
            )
        )

    if parsed_rows == 0:
        raise ValueError("No valid earthquake rows found in KOERI response")

    events.sort(key=lambda ev: ev["ts"], reverse=True)
    return events


def parse_kandilli_api(raw: Any, min_mag: float = DEFAULT_MIN_MAG) -> list[dict[str, Any]]:
    """Parse Orhan Aydogdu Kandilli live JSON mirror and strictly filter mag >= min_mag."""
    data = _decode_json(raw)
    if not isinstance(data, dict):
        raise ValueError("Kandilli API payload must be a JSON object")
    if data.get("status") is False:
        raise ValueError(f"Kandilli API error: {data.get('desc') or 'status=false'}")
    rows = data.get("result")
    if not isinstance(rows, list):
        raise ValueError("Kandilli API missing 'result' list")

    threshold = clamp_min_mag(min_mag)
    events: list[dict[str, Any]] = []
    for row in rows:
        if not isinstance(row, dict):
            continue
        mag = _safe_float(row.get("mag"), None)
        if mag is None or (mag + 1e-9) < threshold:
            continue

        coords = ((row.get("geojson") or {}).get("coordinates")) if isinstance(row.get("geojson"), dict) else None
        lon = _safe_float(coords[0], None) if isinstance(coords, list) and len(coords) >= 2 else None
        lat = _safe_float(coords[1], None) if isinstance(coords, list) and len(coords) >= 2 else None
        if lat is None or lon is None:
            continue
        depth = _safe_float(row.get("depth"), 0.0)
        assert depth is not None

        dt_utc: datetime | None = None
        created = _safe_float(row.get("created_at"), None)
        if created is not None and created > 0:
            dt_utc = datetime.fromtimestamp(created, tz=timezone.utc)
        if dt_utc is None:
            dt_utc = _parse_tr_dt_to_utc(row.get("date_time") or row.get("date"))
        if dt_utc is None:
            continue

        events.append(
            _make_event(
                mag=mag,
                depth=depth,
                lat=lat,
                lon=lon,
                dt_utc=dt_utc,
                raw_loc=str(row.get("title") or ""),
                src="kandilli",
                event_id=str(row.get("earthquake_id") or ""),
            )
        )

    events.sort(key=lambda ev: ev["ts"], reverse=True)
    return events


def parse_usgs(raw: Any, min_mag: float = DEFAULT_MIN_MAG) -> list[dict[str, Any]]:
    """Parse USGS FDSN GeoJSON FeatureCollection and strictly filter mag >= min_mag."""
    data = _decode_json(raw)
    if not isinstance(data, dict) or not isinstance(data.get("features"), list):
        raise ValueError("USGS payload must be a GeoJSON FeatureCollection")

    threshold = clamp_min_mag(min_mag)
    events: list[dict[str, Any]] = []
    for feat in data["features"]:
        if not isinstance(feat, dict):
            continue
        props = feat.get("properties") or {}
        geom = feat.get("geometry") or {}
        if not isinstance(props, dict) or not isinstance(geom, dict):
            continue

        mag = _safe_float(props.get("mag"), None)
        if mag is None or (mag + 1e-9) < threshold:
            continue

        coords = geom.get("coordinates")
        if not isinstance(coords, list) or len(coords) < 2:
            continue
        lon = _safe_float(coords[0], None)
        lat = _safe_float(coords[1], None)
        depth = _safe_float(coords[2], 0.0) if len(coords) >= 3 else 0.0
        if lat is None or lon is None or depth is None:
            continue

        time_ms = _safe_float(props.get("time"), None)
        if time_ms is None:
            continue
        dt_utc = datetime.fromtimestamp(time_ms / 1000.0, tz=timezone.utc)

        events.append(
            _make_event(
                mag=mag,
                depth=depth,
                lat=lat,
                lon=lon,
                dt_utc=dt_utc,
                raw_loc=str(props.get("place") or ""),
                src="usgs",
                event_id=str(feat.get("id") or ""),
            )
        )

    events.sort(key=lambda ev: ev["ts"], reverse=True)
    return events


def _parse_source(source: str, raw: Any, min_mag: float) -> list[dict[str, Any]]:
    src = (source or "").strip().lower()
    if src == "afad":
        return parse_afad(raw, min_mag=min_mag)
    if src in ("kandilli", "koeri"):
        return parse_koeri(raw, min_mag=min_mag)
    if src in ("kandilli_api", "orhan"):
        return parse_kandilli_api(raw, min_mag=min_mag)
    if src == "usgs":
        return parse_usgs(raw, min_mag=min_mag)
    raise ValueError(f"Unsupported earthquake source: {source!r}")


class QuakeManager:
    """Thread-safe, non-blocking live earthquake radar manager with fallback chain."""

    def __init__(
        self,
        min_mag: float = DEFAULT_MIN_MAG,
        poll_sec: float = 60.0,
        sources: tuple[str, ...] = SOURCE_ORDER,
        http_get: Callable[[str, float], Any] | None = None,
        timeout_sec: float = 10.0,
    ) -> None:
        self._lock = threading.RLock()
        self._min_mag: float = clamp_min_mag(min_mag)
        self._poll_sec: float = max(10.0, float(poll_sec))
        self._sources: tuple[str, ...] = tuple(sources) or SOURCE_ORDER
        self._http_get: Callable[[str, float], Any] = http_get or _http_get
        self._timeout_sec: float = max(2.0, float(timeout_sec))

        self._events: list[dict[str, Any]] = []
        self._ok: bool = False
        self._source: str = ""
        self._updated: str = ""
        self._err: str = ""
        self._last_fetch: float = 0.0

        self._gen: int = 1
        self._fetching: bool = False
        self._pending_refresh: bool = False
        self._worker: threading.Thread | None = None
        self._on_update: Callable[[], None] | None = None

    def set_on_update(self, cb: Callable[[], None] | None) -> None:
        with self._lock:
            self._on_update = cb

    def get_min_mag(self) -> float:
        with self._lock:
            return self._min_mag

    def configure(self, min_mag: float) -> float:
        """Update minimum magnitude threshold (clamped 1.0..8.0); refreshes cache if changed."""
        new_mag = clamp_min_mag(min_mag)
        with self._lock:
            changed = new_mag != self._min_mag
            self._min_mag = new_mag
            if changed:
                self._gen += 1
                self._events = []
                self._ok = False
                self._source = ""
                self._updated = ""
                self._err = ""
                self._last_fetch = 0.0
                self._launch_worker_locked()
            return self._min_mag

    def force_refresh(self) -> None:
        """Trigger an immediate non-blocking background fetch."""
        with self._lock:
            self._last_fetch = 0.0
            self._launch_worker_locked()

    def poll_if_needed(self) -> bool:
        """Non-blocking poll check. Starts background worker if cache is stale."""
        now = time.monotonic()
        with self._lock:
            if self._fetching:
                return False
            if self._last_fetch > 0.0 and (now - self._last_fetch) < self._poll_sec:
                return False
            self._launch_worker_locked()
            return True

    def _launch_worker_locked(self) -> None:
        if self._fetching:
            self._pending_refresh = True
            return
        self._fetching = True
        self._pending_refresh = False
        gen = self._gen
        min_mag = self._min_mag
        t = threading.Thread(
            target=self._worker_run,
            args=(gen, min_mag),
            name="clawd-quake-radar",
            daemon=True,
        )
        self._worker = t
        t.start()

    def _fetch_single_source(
        self, src: str, min_mag: float
    ) -> tuple[str, list[dict[str, Any]]]:
        now_utc = datetime.now(timezone.utc)
        url = build_source_url(src, min_mag=min_mag, now_utc=now_utc, lookback_days=AFAD_LOOKBACK_DAYS)
        raw = self._http_get(url, self._timeout_sec)
        events = _parse_source(src, raw, min_mag=min_mag)

        # If AFAD returned 0 quakes in the 14-day window (e.g. high min_mag), widen once to 30 days.
        if src.lower() == "afad" and not events:
            url_ext = build_source_url(
                src,
                min_mag=min_mag,
                now_utc=now_utc,
                lookback_days=AFAD_EXTENDED_LOOKBACK_DAYS,
            )
            raw_ext = self._http_get(url_ext, self._timeout_sec)
            events = _parse_source(src, raw_ext, min_mag=min_mag)

        return canonical_source_name(src), events

    def _fetch_chain(
        self, min_mag: float
    ) -> tuple[bool, str, list[dict[str, Any]], str]:
        errors: list[str] = []
        for src in self._sources:
            try:
                canon_src, events = self._fetch_single_source(src, min_mag)
                return True, canon_src, events, ""
            except Exception as exc:
                errors.append(f"{src}: {type(exc).__name__}: {exc}")
        err_msg = "; ".join(errors)[:160] if errors else "No quake sources configured"
        return False, "", [], err_msg

    def _apply_result_locked(
        self,
        gen: int,
        ok: bool,
        src: str,
        events: list[dict[str, Any]],
        err: str,
    ) -> bool:
        if gen != self._gen:
            return False
        self._last_fetch = time.monotonic()
        if ok:
            self._events = events
            self._ok = True
            self._source = src
            self._updated = datetime.now(TR_TZ).strftime("%H:%M")
            self._err = ""
        else:
            self._err = err
            if not self._events:
                self._ok = False
        return True

    def _worker_run(self, gen: int, min_mag: float) -> None:
        cb: Callable[[], None] | None = None
        try:
            while True:
                ok, src, events, err = self._fetch_chain(min_mag)
                cb = None
                with self._lock:
                    applied = self._apply_result_locked(gen, ok, src, events, err)
                    if applied:
                        cb = self._on_update

                    if self._pending_refresh or gen != self._gen:
                        self._pending_refresh = False
                        gen = self._gen
                        min_mag = self._min_mag
                        continue

                    self._fetching = False
                    break
        except Exception:
            with self._lock:
                self._fetching = False
            raise

        if cb is not None:
            try:
                cb()
            except Exception:
                pass

    def refresh_sync(self) -> bool:
        """Synchronous one-shot fetch (ideal for startup warmup, tests, or CLI)."""
        with self._lock:
            gen = self._gen
            min_mag = self._min_mag
        ok, src, events, err = self._fetch_chain(min_mag)
        with self._lock:
            self._apply_result_locked(gen, ok, src, events, err)
        return ok

    def get_device_payload(
        self,
        limit: int = 8,
        *,
        now_ts: float | None = None,
    ) -> dict[str, Any]:
        """Return compact JSON payload optimized for ESP32 CYD display."""
        max_items = max(0, int(limit))
        ref_ts = now_ts if now_ts is not None else time.time()
        with self._lock:
            items: list[dict[str, Any]] = []
            for ev in self._events[:max_items]:
                items.append(
                    {
                        "m": round(float(ev["m"]), 1),
                        "loc": str(ev["loc"])[:28],
                        "dep": round(float(ev["dep"]), 1),
                        "t": str(ev["t"]),
                        "dt": str(ev["dt"]),
                        "ago": format_ago(max(0.0, ref_ts - float(ev["ts"]))),
                        "lat": round(float(ev["lat"]), 2),
                        "lon": round(float(ev["lon"]), 2),
                    }
                )
            return {
                "ok": bool(self._ok),
                "src": self._source,
                "min": round(self._min_mag, 1),
                "cnt": len(self._events),
                "upd": self._updated,
                "err": self._err[:80] if self._err else "",
                "items": items,
            }

    def get_studio_payload(
        self,
        limit: int = 25,
        *,
        now_ts: float | None = None,
    ) -> dict[str, Any]:
        """Return full earthquake radar list payload for Studio UI."""
        max_items = max(0, int(limit))
        ref_ts = now_ts if now_ts is not None else time.time()
        with self._lock:
            items: list[dict[str, Any]] = []
            for ev in self._events[:max_items]:
                items.append(
                    {
                        "m": round(float(ev["m"]), 1),
                        "loc": str(ev["loc"])[:28],
                        "full_loc": str(ev["full_loc"]),
                        "dep": round(float(ev["dep"]), 1),
                        "t": str(ev["t"]),
                        "dt": str(ev["dt"]),
                        "ago": format_ago(max(0.0, ref_ts - float(ev["ts"]))),
                        "lat": round(float(ev["lat"]), 4),
                        "lon": round(float(ev["lon"]), 4),
                        "src": str(ev["src"]),
                    }
                )
            return {
                "ok": bool(self._ok),
                "src": self._source,
                "min": round(self._min_mag, 1),
                "cnt": len(self._events),
                "upd": self._updated,
                "err": self._err,
                "items": items,
            }
