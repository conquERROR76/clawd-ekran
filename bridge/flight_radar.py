"""Live Flight Radar backend module for Clawd Ekran (ClawdPad).

Pure Python standard-library implementation (no third-party HTTP dependencies).
Supports automatic multi-source fallback chain across free, keyless live ADS-B /
radar feeds:
  1. Flightradar24 public feed (`fr24`) - primary (richest: route, type, reg)
  2. adsb.lol v2 point feed (`adsb.lol`) - fallback 1 (fast, reliable, type/reg)
  3. OpenSky Network states (`opensky`) - fallback 2 (official bounding-box feed)
  4. airplanes.live v2 point feed (`airplanes.live`) - fallback 3

Provides non-blocking background polling (`poll_if_needed`) so the main bridge
loop is never stalled, plus compact ESP32 CYD payloads (`get_device_payload`)
and full Studio map preview payloads (`get_studio_payload`).
"""
from __future__ import annotations

import copy
from datetime import datetime
import json
import math
import threading
import time
from typing import Any, Callable
import urllib.request


DEFAULT_RADAR_CONFIG: dict[str, Any] = {
    "lat_min": 40.35,
    "lat_max": 41.65,
    "lon_min": 27.95,
    "lon_max": 30.05,
    "center_lat": 41.0082,
    "center_lon": 28.9784,
    "zoom": 9,
    "label": "Istanbul",
    "theme": "bykyo",
    "bg_color": "#0D0D0F",
    "plane_color": "#FFDD00",
    "sweep_color": "#22C55E",
    "sweep_mode": "circle",
    "show_rings": True,
    "ring_color": "#1E5B45",
    "show_grid": True,
    "show_labels": True,
    "ui_mode": "full_ui",
}

SOURCE_ORDER: tuple[str, ...] = (
    "fr24",
    "adsb.lol",
    "opensky",
    "airplanes.live",
)

_DEFAULT_HEADERS: dict[str, str] = {
    "User-Agent": (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) "
        "Chrome/124.0.0.0 Safari/537.36"
    ),
    "Accept": "application/json, text/plain, */*",
}

_METERS_TO_FEET = 3.280839895
_MPS_TO_KNOTS = 1.943844492
_MPS_TO_FPM = 196.8503937
_EARTH_RADIUS_NM = 3440.065


def _safe_float(val: Any, default: float | None = None) -> float | None:
    if val is None or isinstance(val, bool):
        return default
    try:
        num = float(val)
        if not math.isfinite(num):
            return default
        return num
    except (TypeError, ValueError):
        return default


def _safe_int(val: Any, default: int = 0) -> int:
    num = _safe_float(val, None)
    if num is None:
        return default
    return int(round(num))


def _clean_code(val: Any, limit: int) -> str:
    if val is None:
        return ""
    s = str(val).strip().upper()
    s = "".join(ch for ch in s if 32 <= ord(ch) < 127)
    return s[:limit]


def _clean_label(val: Any, default: str = "Istanbul") -> str:
    s = " ".join(str(val or "").split()).strip()
    if not s:
        s = default
    return s[:20]


def _haversine_nm(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    phi1 = math.radians(lat1)
    phi2 = math.radians(lat2)
    dphi = math.radians(lat2 - lat1)
    dlam = math.radians(lon2 - lon1)
    a = (
        math.sin(dphi / 2.0) ** 2
        + math.cos(phi1) * math.cos(phi2) * math.sin(dlam / 2.0) ** 2
    )
    c = 2.0 * math.atan2(math.sqrt(a), math.sqrt(max(0.0, 1.0 - a)))
    return _EARTH_RADIUS_NM * c


def _bounds_radius_nm(cfg: dict[str, Any]) -> int:
    c_lat = (cfg["lat_min"] + cfg["lat_max"]) / 2.0
    c_lon = (cfg["lon_min"] + cfg["lon_max"]) / 2.0
    corner_nm = _haversine_nm(c_lat, c_lon, cfg["lat_max"], cfg["lon_max"])
    return max(10, min(250, int(math.ceil(corner_nm * 1.08))))


def normalize_radar_config(
    raw: dict[str, Any] | None,
    fallback: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Validate and normalize radar bounding-box configuration.

    Guarantees `lat_min < lat_max` and `lon_min < lon_max`. Swapped bounds are
    ordered automatically; degenerate or non-numeric bounds fall back safely.
    """
    base = dict(fallback or DEFAULT_RADAR_CONFIG)
    src = raw if isinstance(raw, dict) else {}

    lat_min = _safe_float(src.get("lat_min"), base["lat_min"])
    lat_max = _safe_float(src.get("lat_max"), base["lat_max"])
    lon_min = _safe_float(src.get("lon_min"), base["lon_min"])
    lon_max = _safe_float(src.get("lon_max"), base["lon_max"])

    assert lat_min is not None and lat_max is not None
    assert lon_min is not None and lon_max is not None

    lat_min = max(-85.0, min(85.0, lat_min))
    lat_max = max(-85.0, min(85.0, lat_max))
    lon_min = max(-180.0, min(180.0, lon_min))
    lon_max = max(-180.0, min(180.0, lon_max))

    if lat_min > lat_max:
        lat_min, lat_max = lat_max, lat_min
    if lon_min > lon_max:
        lon_min, lon_max = lon_max, lon_min

    if (lat_max - lat_min) < 0.01:
        lat_min = base["lat_min"]
        lat_max = base["lat_max"]
    if (lon_max - lon_min) < 0.01:
        lon_min = base["lon_min"]
        lon_max = base["lon_max"]

    c_lat = _safe_float(src.get("center_lat"), None)
    c_lon = _safe_float(src.get("center_lon"), None)
    if c_lat is None or not (lat_min <= c_lat <= lat_max):
        c_lat = (lat_min + lat_max) / 2.0
    if c_lon is None or not (lon_min <= c_lon <= lon_max):
        c_lon = (lon_min + lon_max) / 2.0

    zoom = max(3, min(15, _safe_int(src.get("zoom"), int(base.get("zoom", 9)))))
    label = _clean_label(src.get("label"), str(base.get("label", "Istanbul")))
    theme = str(src.get("theme") or base.get("theme", "bykyo")).strip().lower()
    if theme not in ("bykyo", "fr24", "classic", "white", "custom"):
        theme = "bykyo"
    sweep_mode = str(src.get("sweep_mode") or base.get("sweep_mode", "circle")).strip().lower()
    if sweep_mode not in ("off", "circle", "full"):
        sweep_mode = "circle"
    ui_mode = str(src.get("ui_mode") or base.get("ui_mode", "full_ui")).strip().lower()
    if ui_mode not in ("full_ui", "fullscreen", "header_only", "no_footer", "info_only", "no_info"):
        ui_mode = "full_ui"

    def _clean_hex(v: Any, fb: str) -> str:
        s = str(v or "").strip()
        if len(s) == 7 and s.startswith("#"):
            try:
                int(s[1:], 16)
                return s.upper()
            except ValueError:
                pass
        return fb

    return {
        "lat_min": round(lat_min, 4),
        "lat_max": round(lat_max, 4),
        "lon_min": round(lon_min, 4),
        "lon_max": round(lon_max, 4),
        "center_lat": round(c_lat, 4),
        "center_lon": round(c_lon, 4),
        "zoom": zoom,
        "label": label,
        "theme": theme,
        "bg_color": _clean_hex(src.get("bg_color"), str(base.get("bg_color", "#0D0D0F"))),
        "plane_color": _clean_hex(src.get("plane_color"), str(base.get("plane_color", "#FFDD00"))),
        "sweep_color": _clean_hex(src.get("sweep_color"), str(base.get("sweep_color", "#22C55E"))),
        "sweep_mode": sweep_mode,
        "show_rings": bool(src.get("show_rings", base.get("show_rings", True))),
        "ring_color": _clean_hex(src.get("ring_color"), str(base.get("ring_color", "#1E5B45"))),
        "show_grid": bool(src.get("show_grid", base.get("show_grid", True))),
        "show_labels": bool(src.get("show_labels", base.get("show_labels", True))),
        "ui_mode": ui_mode,
    }


def _in_bounds(lat: float, lon: float, cfg: dict[str, Any]) -> bool:
    return (
        cfg["lat_min"] <= lat <= cfg["lat_max"]
        and cfg["lon_min"] <= lon <= cfg["lon_max"]
    )


def _http_get_json(url: str, timeout: float = 8.0) -> Any:
    req = urllib.request.Request(url, headers=_DEFAULT_HEADERS)
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        raw = resp.read().decode("utf-8", errors="replace")
    return json.loads(raw)


def parse_fr24(data: Any, cfg: dict[str, Any]) -> list[dict[str, Any]]:
    """Parse Flightradar24 public feed.js JSON response."""
    if not isinstance(data, dict):
        raise ValueError("fr24 response is not a JSON object")
    planes: list[dict[str, Any]] = []
    for key, val in data.items():
        if not isinstance(val, list) or len(val) < 6:
            continue
        lat = _safe_float(val[1])
        lon = _safe_float(val[2])
        if lat is None or lon is None or not _in_bounds(lat, lon, cfg):
            continue
        on_ground = bool(val[14]) if len(val) > 14 else False
        alt = max(0, _safe_int(val[4], 0))
        if on_ground and alt <= 0:
            continue
        hdg = _safe_int(val[3], 0) % 360
        spd = max(0, min(1200, _safe_int(val[5], 0)))
        icao = _clean_code(val[0], 10)
        ac_type = _clean_code(val[8], 6) if len(val) > 8 else ""
        reg = _clean_code(val[9], 12) if len(val) > 9 else ""
        orig = _clean_code(val[11], 4) if len(val) > 11 else ""
        dest = _clean_code(val[12], 4) if len(val) > 12 else ""
        flight = _clean_code(val[13], 10) if len(val) > 13 else ""
        vspd = _safe_int(val[15], 0) if len(val) > 15 else 0
        cs_raw = _clean_code(val[16], 10) if len(val) > 16 else ""
        callsign = cs_raw or flight or reg or icao or _clean_code(key, 8)
        planes.append({
            "id": icao or str(key),
            "callsign": callsign,
            "flight": flight,
            "reg": reg,
            "type": ac_type,
            "orig": orig,
            "dest": dest,
            "lat": round(lat, 5),
            "lon": round(lon, 5),
            "hdg": hdg,
            "alt": alt,
            "spd": spd,
            "vspd": vspd,
        })
    return planes


def parse_readsb_v2(data: Any, cfg: dict[str, Any]) -> list[dict[str, Any]]:
    """Parse adsb.lol / airplanes.live readsb v2 JSON response."""
    if not isinstance(data, dict) or not isinstance(data.get("ac"), list):
        raise ValueError("readsb v2 response missing 'ac' list")
    planes: list[dict[str, Any]] = []
    for item in data["ac"]:
        if not isinstance(item, dict):
            continue
        lat = _safe_float(item.get("lat"))
        lon = _safe_float(item.get("lon"))
        if lat is None or lon is None or not _in_bounds(lat, lon, cfg):
            continue
        alt_raw = item.get("alt_baro")
        if isinstance(alt_raw, str) and alt_raw.strip().lower() == "ground":
            continue
        alt = _safe_float(alt_raw)
        if alt is None:
            alt = _safe_float(item.get("alt_geom"), 0.0)
        alt_ft = max(0, int(round(alt or 0.0)))

        hdg_val = _safe_float(item.get("track"))
        if hdg_val is None:
            hdg_val = _safe_float(item.get("true_heading"))
        if hdg_val is None:
            hdg_val = _safe_float(item.get("mag_heading"), 0.0)
        hdg = int(round(hdg_val or 0.0)) % 360

        spd_val = _safe_float(item.get("gs"))
        if spd_val is None:
            spd_val = _safe_float(item.get("tas"))
        if spd_val is None:
            spd_val = _safe_float(item.get("ias"), 0.0)
        spd = max(0, min(1200, int(round(spd_val or 0.0))))

        vspd_val = _safe_float(item.get("baro_rate"))
        if vspd_val is None:
            vspd_val = _safe_float(item.get("geom_rate"), 0.0)
        vspd = int(round(vspd_val or 0.0))

        icao = _clean_code(item.get("hex"), 10)
        reg = _clean_code(item.get("r"), 12)
        ac_type = _clean_code(item.get("t"), 6)
        flight = _clean_code(item.get("flight"), 10)
        callsign = flight or reg or icao
        planes.append({
            "id": icao or callsign,
            "callsign": callsign,
            "flight": flight,
            "reg": reg,
            "type": ac_type,
            "orig": "",
            "dest": "",
            "lat": round(lat, 5),
            "lon": round(lon, 5),
            "hdg": hdg,
            "alt": alt_ft,
            "spd": spd,
            "vspd": vspd,
        })
    return planes


def parse_opensky(data: Any, cfg: dict[str, Any]) -> list[dict[str, Any]]:
    """Parse OpenSky Network /api/states/all JSON response."""
    if not isinstance(data, dict) or ("states" not in data):
        raise ValueError("opensky response missing 'states'")
    states = data.get("states")
    if states is None:
        return []
    if not isinstance(states, list):
        raise ValueError("opensky 'states' is not a list")
    planes: list[dict[str, Any]] = []
    for st in states:
        if not isinstance(st, list) or len(st) < 11:
            continue
        lon = _safe_float(st[5])
        lat = _safe_float(st[6])
        if lat is None or lon is None or not _in_bounds(lat, lon, cfg):
            continue
        if bool(st[8]):  # on_ground
            continue
        alt_m = _safe_float(st[7])
        if alt_m is None and len(st) > 13:
            alt_m = _safe_float(st[13])
        alt_ft = max(0, int(round((alt_m or 0.0) * _METERS_TO_FEET)))

        vel_ms = _safe_float(st[9], 0.0)
        spd = max(0, min(1200, int(round((vel_ms or 0.0) * _MPS_TO_KNOTS))))
        hdg = int(round(_safe_float(st[10], 0.0) or 0.0)) % 360

        vspd_ms = _safe_float(st[11], 0.0) if len(st) > 11 else 0.0
        vspd = int(round((vspd_ms or 0.0) * _MPS_TO_FPM))

        icao = _clean_code(st[0], 10)
        cs = _clean_code(st[1], 10)
        callsign = cs or icao
        planes.append({
            "id": icao or callsign,
            "callsign": callsign,
            "flight": cs,
            "reg": "",
            "type": "",
            "orig": "",
            "dest": "",
            "lat": round(lat, 5),
            "lon": round(lon, 5),
            "hdg": hdg,
            "alt": alt_ft,
            "spd": spd,
            "vspd": vspd,
        })
    return planes


def build_source_url(source: str, cfg: dict[str, Any]) -> str:
    if source == "fr24":
        return (
            "https://data-cloud.flightradar24.com/zones/fcgi/feed.js?"
            f"bounds={cfg['lat_max']:.4f},{cfg['lat_min']:.4f},"
            f"{cfg['lon_min']:.4f},{cfg['lon_max']:.4f}"
            "&faa=1&satellite=1&mlat=1&flarm=1&adsb=1&gnd=0&air=1"
            "&vehicles=0&estimated=0&maxage=14400&gliders=0&stats=0"
        )
    if source == "adsb.lol":
        c_lat = (cfg["lat_min"] + cfg["lat_max"]) / 2.0
        c_lon = (cfg["lon_min"] + cfg["lon_max"]) / 2.0
        rad = _bounds_radius_nm(cfg)
        return f"https://api.adsb.lol/v2/point/{c_lat:.4f}/{c_lon:.4f}/{rad}"
    if source == "airplanes.live":
        c_lat = (cfg["lat_min"] + cfg["lat_max"]) / 2.0
        c_lon = (cfg["lon_min"] + cfg["lon_max"]) / 2.0
        rad = _bounds_radius_nm(cfg)
        return f"https://api.airplanes.live/v2/point/{c_lat:.4f}/{c_lon:.4f}/{rad}"
    if source == "opensky":
        return (
            "https://opensky-network.org/api/states/all?"
            f"lamin={cfg['lat_min']:.4f}&lomin={cfg['lon_min']:.4f}"
            f"&lamax={cfg['lat_max']:.4f}&lomax={cfg['lon_max']:.4f}"
        )
    raise ValueError(f"Unknown radar source: {source}")


def _parse_source(source: str, data: Any, cfg: dict[str, Any]) -> list[dict[str, Any]]:
    if source == "fr24":
        return parse_fr24(data, cfg)
    if source in ("adsb.lol", "airplanes.live"):
        return parse_readsb_v2(data, cfg)
    if source == "opensky":
        return parse_opensky(data, cfg)
    raise ValueError(f"Unknown radar source: {source}")


def _rank_planes(planes: list[dict[str, Any]], cfg: dict[str, Any]) -> list[dict[str, Any]]:
    """Prioritize planes near map center and planes with richer route/callsign info."""
    c_lat = cfg["center_lat"]
    c_lon = cfg["center_lon"]
    half_lat = max(0.01, (cfg["lat_max"] - cfg["lat_min"]) / 2.0)
    half_lon = max(0.01, (cfg["lon_max"] - cfg["lon_min"]) / 2.0)

    def _score(p: dict[str, Any]) -> tuple[float, int, str]:
        dx = (p["lon"] - c_lon) / half_lon
        dy = (p["lat"] - c_lat) / half_lat
        dist = math.hypot(dx, dy)

        bonus = 0.0
        if p.get("orig") and p.get("dest"):
            bonus += 2.0
        elif p.get("orig") or p.get("dest"):
            bonus += 0.9

        cs = p.get("callsign") or ""
        if cs and cs != p.get("id") and cs != p.get("type"):
            bonus += 1.2
        elif cs:
            bonus += 0.3

        if p.get("type"):
            bonus += 0.4

        return (bonus - dist * 1.15, p.get("alt", 0), cs)

    return sorted(planes, key=_score, reverse=True)


def _project_xy(lat: float, lon: float, cfg: dict[str, Any]) -> tuple[int, int]:
    lon_span = max(1e-6, cfg["lon_max"] - cfg["lon_min"])
    lat_span = max(1e-6, cfg["lat_max"] - cfg["lat_min"])
    x = int(round(((lon - cfg["lon_min"]) / lon_span) * 1000.0))
    y = int(round(((cfg["lat_max"] - lat) / lat_span) * 1000.0))
    return max(0, min(1000, x)), max(0, min(1000, y))


class FlightRadarManager:
    """Thread-safe, non-blocking live aircraft radar manager with fallback chain."""

    def __init__(
        self,
        initial_cfg: dict[str, Any] | None = None,
        poll_sec: float = 15.0,
        sources: tuple[str, ...] = SOURCE_ORDER,
        http_get_json: Callable[[str, float], Any] | None = None,
        timeout_sec: float = 8.0,
    ) -> None:
        self._lock = threading.RLock()
        self._cfg: dict[str, Any] = normalize_radar_config(initial_cfg)
        self._poll_sec: float = max(5.0, float(poll_sec))
        self._sources: tuple[str, ...] = tuple(sources) or SOURCE_ORDER
        self._http_get_json = http_get_json or _http_get_json
        self._timeout_sec: float = max(2.0, float(timeout_sec))

        self._planes: list[dict[str, Any]] = []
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

    def get_config(self) -> dict[str, Any]:
        with self._lock:
            return copy.deepcopy(self._cfg)

    def configure(self, cfg: dict[str, Any]) -> dict[str, Any]:
        """Update radar region; resets cache and triggers background refresh if bounds changed."""
        with self._lock:
            new_cfg = normalize_radar_config(cfg, fallback=self._cfg)
            bounds_changed = (
                new_cfg["lat_min"] != self._cfg["lat_min"]
                or new_cfg["lat_max"] != self._cfg["lat_max"]
                or new_cfg["lon_min"] != self._cfg["lon_min"]
                or new_cfg["lon_max"] != self._cfg["lon_max"]
            )
            self._cfg = new_cfg
            if bounds_changed:
                self._gen += 1
                self._planes = []
                self._ok = False
                self._source = ""
                self._updated = ""
                self._err = ""
                self._last_fetch = 0.0
                self._launch_worker_locked()
            elif self._planes:
                self._planes = _rank_planes(self._planes, self._cfg)
            return copy.deepcopy(self._cfg)

    def force_refresh(self) -> None:
        """Trigger an immediate non-blocking background fetch."""
        with self._lock:
            self._last_fetch = 0.0
            self._launch_worker_locked()

    def poll_if_needed(self) -> bool:
        """Non-blocking poll check. Starts background thread if cache is stale."""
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
        cfg_snap = copy.deepcopy(self._cfg)
        t = threading.Thread(
            target=self._worker_run,
            args=(gen, cfg_snap),
            name="clawd-flight-radar",
            daemon=True,
        )
        self._worker = t
        t.start()

    def _fetch_chain(
        self, cfg: dict[str, Any]
    ) -> tuple[bool, str, list[dict[str, Any]], str]:
        errors: list[str] = []
        for src in self._sources:
            try:
                url = build_source_url(src, cfg)
                raw = self._http_get_json(url, self._timeout_sec)
                planes = _parse_source(src, raw, cfg)
                ranked = _rank_planes(planes, cfg)
                return True, src, ranked, ""
            except Exception as exc:
                errors.append(f"{src}: {type(exc).__name__}: {exc}")
        err_msg = "; ".join(errors)[:160] if errors else "No radar sources configured"
        return False, "", [], err_msg

    def _worker_run(self, gen: int, cfg_snap: dict[str, Any]) -> None:
        cb: Callable[[], None] | None = None
        try:
            while True:
                ok, src, planes, err = self._fetch_chain(cfg_snap)
                cb = None
                with self._lock:
                    if gen == self._gen:
                        self._last_fetch = time.monotonic()
                        if ok:
                            self._planes = planes
                            self._ok = True
                            self._source = src
                            self._updated = datetime.now().strftime("%H:%M")
                            self._err = ""
                        else:
                            self._err = err
                            if not self._planes:
                                self._ok = False
                        cb = self._on_update

                    if self._pending_refresh or gen != self._gen:
                        self._pending_refresh = False
                        gen = self._gen
                        cfg_snap = copy.deepcopy(self._cfg)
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
        """Synchronous one-shot refresh (intended for tests or CLI diagnostics)."""
        with self._lock:
            gen = self._gen
            cfg_snap = copy.deepcopy(self._cfg)
        ok, src, planes, err = self._fetch_chain(cfg_snap)
        with self._lock:
            if gen == self._gen:
                self._last_fetch = time.monotonic()
                if ok:
                    self._planes = planes
                    self._ok = True
                    self._source = src
                    self._updated = datetime.now().strftime("%H:%M")
                    self._err = ""
                else:
                    self._err = err
                    if not self._planes:
                        self._ok = False
        return ok

    def get_device_payload(self, max_planes: int = 16) -> dict[str, Any]:
        """Return compact JSON-serializable payload optimized for ESP32 CYD."""
        limit = max(0, int(max_planes))
        with self._lock:
            cfg = self._cfg
            planes_src = self._planes
            total = len(planes_src)
            compact: list[dict[str, Any]] = []
            for p in planes_src[:limit]:
                x, y = _project_xy(p["lat"], p["lon"], cfg)
                compact.append({
                    "cs": str(p.get("callsign") or "")[:8],
                    "x": x,
                    "y": y,
                    "h": int(p.get("hdg", 0)) % 360,
                    "a": int(p.get("alt", 0)),
                    "s": int(p.get("spd", 0)),
                    "t": str(p.get("type") or "")[:6],
                    "o": str(p.get("orig") or "")[:4],
                    "d": str(p.get("dest") or "")[:4],
                })
            return {
                "ok": bool(self._ok),
                "src": self._source,
                "lbl": str(cfg["label"])[:20],
                "cnt": total,
                "b": [cfg["lat_min"], cfg["lat_max"], cfg["lon_min"], cfg["lon_max"]],
                "z": int(cfg["zoom"]),
                "upd": self._updated,
                "bg": cfg.get("bg_color", "#0D0D0F"),
                "pc": cfg.get("plane_color", "#FFDD00"),
                "sc": cfg.get("sweep_color", "#22C55E"),
                "sw": cfg.get("sweep_mode", "circle"),
                "th": cfg.get("theme", "bykyo"),
                "sr": bool(cfg.get("show_rings", True)),
                "rc": cfg.get("ring_color", "#1E5B45"),
                "sg": bool(cfg.get("show_grid", True)),
                "sl": bool(cfg.get("show_labels", True)),
                "ui": cfg.get("ui_mode", "full_ui"),
                "p": compact,
                "err": self._err[:80] if self._err else "",
            }

    def get_studio_payload(self, max_planes: int = 80) -> dict[str, Any]:
        """Return full payload for Studio web map preview."""
        limit = max(0, int(max_planes))
        with self._lock:
            cfg = self._cfg
            planes_src = self._planes
            out_planes: list[dict[str, Any]] = []
            for p in planes_src[:limit]:
                out_planes.append({
                    "id": p.get("id", ""),
                    "callsign": p.get("callsign", ""),
                    "flight": p.get("flight", ""),
                    "reg": p.get("reg", ""),
                    "type": p.get("type", ""),
                    "orig": p.get("orig", ""),
                    "dest": p.get("dest", ""),
                    "lat": p["lat"],
                    "lon": p["lon"],
                    "alt": int(p.get("alt", 0)),
                    "spd": int(p.get("spd", 0)),
                    "hdg": int(p.get("hdg", 0)) % 360,
                    "vspd": int(p.get("vspd", 0)),
                })
            return {
                "ok": bool(self._ok),
                "source": self._source,
                "label": cfg["label"],
                "count": len(planes_src),
                "bounds": {
                    "lat_min": cfg["lat_min"],
                    "lat_max": cfg["lat_max"],
                    "lon_min": cfg["lon_min"],
                    "lon_max": cfg["lon_max"],
                },
                "center": {
                    "lat": cfg["center_lat"],
                    "lon": cfg["center_lon"],
                },
                "zoom": int(cfg["zoom"]),
                "theme": cfg.get("theme", "bykyo"),
                "bg_color": cfg.get("bg_color", "#0D0D0F"),
                "plane_color": cfg.get("plane_color", "#FFDD00"),
                "sweep_color": cfg.get("sweep_color", "#22C55E"),
                "sweep_mode": cfg.get("sweep_mode", "circle"),
                "show_rings": bool(cfg.get("show_rings", True)),
                "ring_color": cfg.get("ring_color", "#1E5B45"),
                "show_grid": bool(cfg.get("show_grid", True)),
                "show_labels": bool(cfg.get("show_labels", True)),
                "ui_mode": cfg.get("ui_mode", "full_ui"),
                "updated": self._updated,
                "err": self._err,
                "planes": out_planes,
            }
