"""ClawdPad Studio — Pure stdlib local web app (http://127.0.0.1:8765).

Allows configuring multi-page variable-grid macros (2x2..4x3),
Antigravity 4-quota gauges, 15 room sign modes, RGB LED and screen navigation
with instant live sync to the ESP32 CYD screen.
"""
from __future__ import annotations

from functools import partial
import base64
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import sys
import threading
import time
from typing import Any, Callable
import urllib.parse
import urllib.request
import webbrowser

from agy_hook import install_agy_hooks
from autostart import is_autostart_enabled, set_autostart
from flight_radar import FlightRadarManager
from macro_media import MacroMediaStore
from macros import execute_button_spec
from market_mgr import MARKET_CATALOG
from monitors import list_monitors
from pad_media import AI_TARGETS, VOICE_ENGINES
from sports_mgr import SPORTS_LEAGUES
from user_config import UserConfig
from weather import search_cities

STUDIO_HOST = "127.0.0.1"
STUDIO_PORT = 8765
LOCAL_VERSION = "v1.3.1"
_REL_URL = "https://github.com/conquERROR76/clawd-ekran/releases"
_VER_CACHE: dict[str, Any] = {"ts": 0.0, "data": None}


def _parse_ver_tuple(tag: str) -> tuple[int, ...]:
    nums = []
    for part in str(tag or "").lstrip("vV").split("."):
        digits = "".join(ch for ch in part if ch.isdigit())
        if digits:
            nums.append(int(digits))
    while len(nums) < 3:
        nums.append(0)
    return tuple(nums[:3])


def check_latest_github_version() -> dict[str, Any]:
    now = time.time()
    if _VER_CACHE["data"] and (now - _VER_CACHE["ts"]) < 1800:
        return dict(_VER_CACHE["data"])
    out: dict[str, Any] = {
        "ok": True,
        "current": LOCAL_VERSION,
        "latest": LOCAL_VERSION,
        "has_update": False,
        "url": _REL_URL,
    }
    try:
        req = urllib.request.Request(
            "https://api.github.com/repos/conquERROR76/clawd-ekran/releases/latest",
            headers={"User-Agent": "ClawdPad-Studio"},
        )
        with urllib.request.urlopen(req, timeout=3) as resp:
            rel = json.loads(resp.read().decode("utf-8", errors="ignore"))
            tag = str(rel.get("tag_name") or "").strip()
            if tag:
                out["latest"] = tag
                out["url"] = str(rel.get("html_url") or _REL_URL)
                out["has_update"] = _parse_ver_tuple(tag) > _parse_ver_tuple(LOCAL_VERSION)
    except Exception:
        pass
    _VER_CACHE["ts"] = now
    _VER_CACHE["data"] = dict(out)
    return out


class StudioState:
    """Shared live bridge snapshot for Studio UI."""

    def __init__(self):
        self._lock = threading.Lock()
        self.connected = False
        self.port = ""
        self.fg_app = ""
        self.pc: dict[str, Any] = {}
        self.active_macro_page = 0
        self.voice: dict[str, Any] = {"state": "idle"}
        self.antigravity: dict[str, Any] = {}
        self.weather: dict[str, Any] = {}
        self.active_ai = "claude"
        self.color: dict[str, Any] = {}
        self.active_macro_page_2 = 0
        self.screen_locked = False
        self.orientation = "landscape"
        self.tasks: dict[str, Any] = {}
        self.radar: dict[str, Any] = {}
        self.quake: dict[str, Any] = {}
        self.cargo: dict[str, Any] = {}

    def update(
        self,
        connected: bool,
        port: str,
        fg_app: str,
        pc: dict[str, Any],
        active_macro_page: int,
        voice: dict[str, Any] | None = None,
        antigravity: dict[str, Any] | None = None,
        weather: dict[str, Any] | None = None,
        active_ai: str | None = None,
        color: dict[str, Any] | None = None,
        active_macro_page_2: int | None = None,
        screen_locked: bool | None = None,
        orientation: str | None = None,
        tasks: dict[str, Any] | None = None,
        radar: dict[str, Any] | None = None,
        quake: dict[str, Any] | None = None,
        cargo: dict[str, Any] | None = None,
    ) -> None:
        with self._lock:
            self.connected = connected
            self.port = port
            self.fg_app = fg_app
            self.pc = dict(pc)
            self.active_macro_page = active_macro_page
            if active_macro_page_2 is not None:
                self.active_macro_page_2 = active_macro_page_2
            if voice is not None:
                self.voice = dict(voice)
            if antigravity is not None:
                self.antigravity = dict(antigravity)
            if weather is not None:
                self.weather = dict(weather)
            if active_ai is not None:
                self.active_ai = active_ai
            if color is not None:
                self.color = dict(color)
            if screen_locked is not None:
                self.screen_locked = bool(screen_locked)
            if orientation is not None:
                self.orientation = str(orientation)
            if tasks is not None:
                self.tasks = dict(tasks)
            if radar is not None:
                self.radar = dict(radar)
            if quake is not None:
                self.quake = dict(quake)
            if cargo is not None:
                self.cargo = dict(cargo)

    def snapshot(self) -> dict[str, Any]:
        with self._lock:
            return {
                "connected": self.connected,
                "port": self.port,
                "fg_app": self.fg_app,
                "pc": dict(self.pc),
                "active_macro_page": self.active_macro_page,
                "active_macro_page_2": self.active_macro_page_2,
                "voice": dict(self.voice),
                "antigravity": dict(self.antigravity),
                "weather": dict(self.weather),
                "active_ai": self.active_ai,
                "color": dict(self.color),
                "screen_locked": self.screen_locked,
                "orientation": self.orientation,
                "tasks": dict(self.tasks),
                "radar": dict(self.radar),
                "quake": dict(self.quake),
                "cargo": dict(self.cargo),
            }


class _StudioHandler(BaseHTTPRequestHandler):
    def __init__(
        self,
        *args: Any,
        user_cfg: UserConfig,
        live_state: StudioState,
        on_cmd: Callable[[str], None] | None,
        on_wake: Callable[[], None] | None,
        on_macro_page: Callable[[int], None] | None,
        on_macro_page2: Callable[[int, int | None], None] | None,
        on_voice_toggle: Callable[[], str] | None,
        on_agenda_sync: Callable[[], None] | None,
        on_ss_tg: Callable[[], bool] | None,
        on_weather_change: Callable[[str, float, float], None] | None,
        on_capture: Callable[[str], str] | None,
        on_sys_action: Callable[[str], str] | None,
        on_mascot_preview: Callable[[str], str] | None,
        on_scene: Callable[[str], str] | None,
        agenda_loader: Any,
        market_mgr: Any,
        sports_mgr: Any,
        radar_mgr: Any,
        quake_mgr: Any,
        cargo_mgr: Any,
        macro_media: Any,
        task_mgr: Any,
        tg_mgr: Any,
        on_quit: Callable[[], None] | None,
        ui_path: Path,
        **kwargs: Any,
    ):
        self.user_cfg = user_cfg
        self.live_state = live_state
        self.on_cmd = on_cmd
        self.on_wake = on_wake
        self.on_macro_page = on_macro_page
        self.on_macro_page2 = on_macro_page2
        self.on_voice_toggle = on_voice_toggle
        self.on_agenda_sync = on_agenda_sync
        self.on_ss_tg = on_ss_tg
        self.on_weather_change = on_weather_change
        self.on_capture = on_capture
        self.on_sys_action = on_sys_action
        self.on_mascot_preview = on_mascot_preview
        self.on_scene = on_scene
        self.agenda_loader = agenda_loader
        self.market_mgr = market_mgr
        self.sports_mgr = sports_mgr
        self.radar_mgr = radar_mgr
        self.quake_mgr = quake_mgr
        self.cargo_mgr = cargo_mgr
        self.macro_media = macro_media or MacroMediaStore()
        self.task_mgr = task_mgr
        self.tg_mgr = tg_mgr
        self.on_quit = on_quit
        self.ui_path = ui_path
        super().__init__(*args, **kwargs)

    def log_message(self, format: str, *args: Any) -> None:
        return

    def _cors_headers(self) -> None:
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")

    def do_OPTIONS(self) -> None:
        self.send_response(HTTPStatus.NO_CONTENT)
        self._cors_headers()
        self.end_headers()

    def _send_json(self, code: int, obj: Any) -> None:
        raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self._cors_headers()
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(raw)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(raw)

    def _read_json(self) -> dict[str, Any]:
        n = int(self.headers.get("Content-Length") or 0)
        if n <= 0 or n > 15_000_000:
            return {}
        raw = self.rfile.read(n).decode("utf-8", errors="ignore")
        obj = json.loads(raw)
        return obj if isinstance(obj, dict) else {}

    def do_GET(self) -> None:
        path = self.path.split("?", 1)[0]
        if path in ("/", "/index.html"):
            if not self.ui_path.exists():
                self.send_error(HTTPStatus.NOT_FOUND, "studio_ui.html not found")
                return
            html = self.ui_path.read_bytes()
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(html)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(html)
            return

        if path == "/api/state":
            snap = self.live_state.snapshot()
            cfg_copy = self.user_cfg.get_copy()
            ag_live = snap.get("antigravity") or self.user_cfg.get_antigravity_payload()
            ics_urls = self.agenda_loader.get_ics_urls() if self.agenda_loader else []
            if self.tg_mgr:
                st_hint = "configured" if self.tg_mgr.is_configured() else str(cfg_copy.get("telegram_setup_status") or "pending")
                tg_status = self.tg_mgr.get_public_status(st_hint)
            else:
                tg_status = {
                    "configured": False,
                    "setup_status": str(cfg_copy.get("telegram_setup_status") or "pending"),
                    "bot_username": "",
                    "user_name": "",
                    "tg_screens": ["capture", "exports"],
                }
            self._send_json(HTTPStatus.OK, {
                "ok": True,
                "config": cfg_copy,
                "antigravity_live": ag_live,
                "live": snap,
                "monitors": list_monitors(),
                "calendar_ics_urls": ics_urls,
                "autostart": is_autostart_enabled(),
                "telegram": tg_status,
                "voice_engines": VOICE_ENGINES,
                "ai_targets": AI_TARGETS,
                "now": int(time.time()),
            })
            return

        if path == "/api/weather/search":
            qs = urllib.parse.parse_qs(self.path.split("?", 1)[1] if "?" in self.path else "")
            q = (qs.get("q") or [""])[0]
            self._send_json(HTTPStatus.OK, {"ok": True, "results": search_cities(q)})
            return

        if path == "/api/market/assets":
            self._send_json(HTTPStatus.OK, {
                "ok": True,
                "assets": [{"id": a["id"], "label": a["label"], "short": a["short"], "unit": a["unit"]} for a in MARKET_CATALOG],
            })
            return

        if path == "/api/sports/teams":
            qs = urllib.parse.parse_qs(self.path.split("?", 1)[1] if "?" in self.path else "")
            lg = (qs.get("league") or ["tur.1"])[0]
            teams = self.sports_mgr.list_teams(lg) if self.sports_mgr else []
            self._send_json(HTTPStatus.OK, {"ok": True, "leagues": SPORTS_LEAGUES, "teams": teams})
            return

        if path == "/api/radar/live":
            if self.radar_mgr:
                self.radar_mgr.poll_if_needed()
                data = self.radar_mgr.get_studio_payload(max_planes=80)
            else:
                data = self.live_state.snapshot().get("radar") or {"ok": False, "planes": []}
            self._send_json(HTTPStatus.OK, {"ok": True, "radar": data})
            return

        if path == "/api/radar/preview":
            qs = urllib.parse.parse_qs(self.path.split("?", 1)[1] if "?" in self.path else "")
            try:
                lat_min = float((qs.get("lat_min") or [40.35])[0])
                lat_max = float((qs.get("lat_max") or [41.65])[0])
                lon_min = float((qs.get("lon_min") or [27.95])[0])
                lon_max = float((qs.get("lon_max") or [30.05])[0])
                zoom = int(float((qs.get("zoom") or [9])[0]))
                label = (qs.get("label") or ["Önizleme"])[0]
            except Exception:
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": "invalid bounds"})
                return
            tmp = FlightRadarManager({
                "lat_min": lat_min, "lat_max": lat_max,
                "lon_min": lon_min, "lon_max": lon_max,
                "zoom": zoom, "label": label,
            }, timeout_sec=6.0)
            tmp.refresh_sync()
            self._send_json(HTTPStatus.OK, {"ok": True, "radar": tmp.get_studio_payload(max_planes=80)})
            return

        if path == "/api/tasks/live":
            data = self.task_mgr.snapshot(limit=15) if self.task_mgr else (self.live_state.snapshot().get("tasks") or {"apps": []})
            self._send_json(HTTPStatus.OK, {"ok": True, "tasks": data})
            return

        if path == "/api/quake/live":
            if self.quake_mgr:
                self.quake_mgr.poll_if_needed()
                data = self.quake_mgr.get_studio_payload(limit=25)
            else:
                data = self.live_state.snapshot().get("quake") or {"ok": False, "items": []}
            self._send_json(HTTPStatus.OK, {"ok": True, "quake": data})
            return

        if path == "/api/cargo/live":
            if self.cargo_mgr:
                self.cargo_mgr.poll_if_needed()
                data = self.cargo_mgr.get_studio_payload()
            else:
                data = self.live_state.snapshot().get("cargo") or {"ok": True, "items": []}
            self._send_json(HTTPStatus.OK, {"ok": True, "cargo": data})
            return

        if path.startswith("/api/macro/media/"):
            fname = urllib.parse.unquote(path[len("/api/macro/media/"):])
            fpath = self.macro_media.resolve_path(fname) if self.macro_media else None
            if not fpath:
                self.send_error(HTTPStatus.NOT_FOUND)
                return
            mime = {
                ".gif": "image/gif",
                ".png": "image/png",
                ".jpg": "image/jpeg",
                ".jpeg": "image/jpeg",
                ".webp": "image/webp",
                ".bmp": "image/bmp",
            }.get(fpath.suffix.lower(), "application/octet-stream")
            raw_img = fpath.read_bytes()
            self.send_response(HTTPStatus.OK)
            self._cors_headers()
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(raw_img)))
            self.send_header("Cache-Control", "max-age=3600")
            self.end_headers()
            self.wfile.write(raw_img)
            return

        if path == "/api/version/check":
            self._send_json(HTTPStatus.OK, check_latest_github_version())
            return

        self.send_error(HTTPStatus.NOT_FOUND)

    def do_POST(self) -> None:
        path = self.path.split("?", 1)[0]
        try:
            body = self._read_json()
        except Exception as e:
            self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": str(e)})
            return

        if path == "/api/clock":
            from pad_clock import preview, zones
            self._send_json(HTTPStatus.OK, dict(ok=True, preview=preview(body),
                                                zones=zones() if body.get("list") else []))
            return

        if path == "/api/pick-folder":
            import subprocess
            script = """
[Console]::OutputEncoding = [Text.Encoding]::UTF8
Add-Type -AssemblyName System.Windows.Forms
$d = New-Object Windows.Forms.FolderBrowserDialog
$d.ShowNewFolderButton = $true
if ($d.ShowDialog() -eq 'OK') { [Console]::Write($d.SelectedPath) }
"""
            result = subprocess.run(["powershell","-NoProfile","-STA","-Command",script],
                                    capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            self._send_json(HTTPStatus.OK, {"folder": result.stdout.decode("utf-8-sig")})
            return

        loading = path == "/api/profiles/load"
        if path.startswith("/api/profiles/"):
            origins = {f"http://{host}:{self.server.server_port}" for host in ("localhost","127.0.0.1")}
            if self.headers.get("Origin") not in origins:
                self._send_json(HTTPStatus.FORBIDDEN, {"ok":False, "error":"Studio üzerinden tekrar dene."})
                return
            profiles = self.user_cfg.profiles
            try:
                key = str(body.get("id") or "")
                if loading:
                    saved = profiles.apply(key, self.user_cfg)
                elif path == "/api/profiles/export":
                    self._send_json(HTTPStatus.OK, dict(ok=True, profile=profiles.export(key)))
                    return
                else:
                    if path == "/api/profiles/save":
                        key = profiles.save(body.get("name"), body.get("config"), key)
                    elif path != "/api/profiles/list":
                        raise ValueError("Bilinmeyen işlem.")
                    self._send_json(HTTPStatus.OK, dict(ok=True, profiles=profiles.list(), id=key,
                        current=profiles.current, sign=profiles.sign, modern=profiles.modern))
                    return
            except (ValueError, OSError) as e:
                self._send_json(HTTPStatus.BAD_REQUEST, dict(ok=False,error=str(e)))
                return

        if path == "/api/config" or loading:
            new_cfg = body.get("config") if isinstance(body.get("config"), dict) else body
            prev = self.user_cfg.get_copy()
            if not loading and "weather" in new_cfg and len(new_cfg) == 1:
                merged = dict(prev)
                merged["weather"] = new_cfg["weather"]
                new_cfg = merged
            if not loading:
                saved = self.user_cfg.update(new_cfg)
            if self.on_weather_change:
                w = saved.get("weather") or {}
                self.on_weather_change(str(w.get("city") or "Istanbul"), float(w.get("lat", 41.0082)), float(w.get("lon", 28.9784)))
            if self.market_mgr and "market" in saved:
                self.market_mgr.update_config(saved["market"])
            if self.sports_mgr and "sports" in saved:
                self.sports_mgr.update_config(saved["sports"])
            if self.radar_mgr and "radar" in saved:
                self.radar_mgr.configure(saved["radar"])
            if self.quake_mgr and "quake" in saved:
                self.quake_mgr.configure(float(saved["quake"].get("min_mag", 3.5)))
            if self.cargo_mgr and "cargo" in saved:
                self.cargo_mgr.configure(saved["cargo"])
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {
                "ok": True,
                "config": saved,
                "antigravity_live": self.user_cfg.get_antigravity_payload(),
            })
            return

        if path == "/api/quake/refresh":
            if self.quake_mgr:
                self.quake_mgr.refresh_sync()
                data = self.quake_mgr.get_studio_payload(limit=25)
            else:
                data = {"ok": False, "items": []}
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {"ok": True, "quake": data})
            return

        if path == "/api/cargo/refresh":
            if self.cargo_mgr:
                self.cargo_mgr.refresh_sync()
                data = self.cargo_mgr.get_studio_payload()
            else:
                data = {"ok": True, "items": []}
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {"ok": True, "cargo": data})
            return

        if path == "/api/macro/upload-media":
            try:
                b64 = str(body.get("data_b64") or "").strip()
                fname = str(body.get("filename") or "image.png").strip()
                raw = base64.b64decode(b64, validate=False)
                meta = self.macro_media.save_upload(raw, fname)
                self._send_json(HTTPStatus.OK, {"ok": True, **meta})
            except Exception as e:
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": str(e)})
            return

        if path == "/api/radar/apply":
            cur = self.user_cfg.get_copy()
            rad_in = body.get("radar") if isinstance(body.get("radar"), dict) else body
            prev_rd = cur.get("radar") or {}
            cur["radar"] = {
                "label": rad_in.get("label", prev_rd.get("label", "İstanbul")),
                "lat_min": rad_in.get("lat_min", prev_rd.get("lat_min")),
                "lat_max": rad_in.get("lat_max", prev_rd.get("lat_max")),
                "lon_min": rad_in.get("lon_min", prev_rd.get("lon_min")),
                "lon_max": rad_in.get("lon_max", prev_rd.get("lon_max")),
                "center_lat": rad_in.get("center_lat", prev_rd.get("center_lat")),
                "center_lon": rad_in.get("center_lon", prev_rd.get("center_lon")),
                "zoom": rad_in.get("zoom", prev_rd.get("zoom", 9)),
                "theme": rad_in.get("theme", prev_rd.get("theme", "bykyo")),
                "bg_color": rad_in.get("bg_color", prev_rd.get("bg_color", "#0D0D0F")),
                "plane_color": rad_in.get("plane_color", prev_rd.get("plane_color", "#FFDD00")),
                "sweep_color": rad_in.get("sweep_color", prev_rd.get("sweep_color", "#22C55E")),
                "sweep_mode": rad_in.get("sweep_mode", prev_rd.get("sweep_mode", "circle")),
                "show_rings": rad_in.get("show_rings", prev_rd.get("show_rings", True)),
                "ring_color": rad_in.get("ring_color", prev_rd.get("ring_color", "#1E5B45")),
                "show_grid": rad_in.get("show_grid", prev_rd.get("show_grid", True)),
                "show_labels": rad_in.get("show_labels", prev_rd.get("show_labels", True)),
                "ui_mode": rad_in.get("ui_mode", prev_rd.get("ui_mode", "full_ui")),
            }
            saved = self.user_cfg.update(cur)
            rad_out: dict[str, Any] = {}
            if self.radar_mgr:
                self.radar_mgr.configure(saved["radar"])
                self.radar_mgr.force_refresh()
                rad_out = self.radar_mgr.get_studio_payload(max_planes=80)
            if body.get("open_screen") and self.on_cmd:
                self.on_cmd("radar")
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {"ok": True, "config": saved, "radar": rad_out})
            return

        if path == "/api/setup/calendar":
            if not self.agenda_loader:
                self._send_json(HTTPStatus.OK, {"ok": False, "error": "agenda_loader unavailable"})
                return
            urls = body.get("ics_urls")
            if not isinstance(urls, list):
                raw_txt = str(body.get("ics_text") or "")
                urls = [ln.strip() for ln in raw_txt.replace(",", "\n").splitlines() if ln.strip()]
            saved_urls = self.agenda_loader.set_ics_urls(urls)
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {"ok": True, "ics_urls": saved_urls})
            return

        if path == "/api/setup/install-agy-hook":
            try:
                out_path = install_agy_hooks()
                self._send_json(HTTPStatus.OK, {"ok": True, "path": str(out_path)})
            except Exception as e:
                self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"ok": False, "error": str(e)})
            return

        if path == "/api/setup/autostart":
            en = bool(body.get("enabled"))
            cur, detail = set_autostart(en)
            self._send_json(HTTPStatus.OK, {"ok": True, "enabled": cur, "cmd": detail})
            return

        if path == "/api/setup/quit":
            self._send_json(HTTPStatus.OK, {"ok": True})
            if self.on_quit:
                threading.Timer(0.15, self.on_quit).start()
            return

        if path == "/api/capture":
            act = str(body.get("action") or "").strip()
            res = self.on_capture(act) if self.on_capture else "unavailable"
            self._send_json(HTTPStatus.OK, {"ok": res != "unavailable", "status": res})
            return

        if path == "/api/cmd":
            cmd = str(body.get("cmd") or "").strip()[:31]
            if not cmd:
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": "empty cmd"})
                return
            if self.on_cmd:
                self.on_cmd(cmd)
            self._send_json(HTTPStatus.OK, {"ok": True, "cmd": cmd})
            return

        if path == "/api/macro/page":
            idx = int(body.get("page", 0))
            if self.on_macro_page:
                self.on_macro_page(idx)
            else:
                self.user_cfg.set_active_page(idx)
            if self.on_cmd:
                self.on_cmd("macros")
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {"ok": True, "page": idx})
            return

        if path == "/api/macro/page2":
            idx = int(body.get("page", 0))
            raw_fm1 = body.get("from_m1", None)
            from_m1 = int(raw_fm1) if raw_fm1 is not None else None
            if self.on_macro_page2:
                self.on_macro_page2(idx, from_m1)
            else:
                self.user_cfg.set_active_page_2(idx, from_m1=from_m1)
            if self.on_cmd:
                self.on_cmd("macros2")
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {"ok": True, "page": idx, "from_m1": from_m1})
            return

        if path == "/api/macro/test":
            lbl = execute_button_spec(body, on_ss_tg=self.on_ss_tg, on_sys_action=self.on_sys_action)
            self._send_json(HTTPStatus.OK, {"ok": bool(lbl), "label": lbl})
            return

        if path == "/api/mascot/test":
            app = str(body.get("app") or "").strip().lower()
            res = self.on_mascot_preview(app) if self.on_mascot_preview else app
            self._send_json(HTTPStatus.OK, {"ok": True, "app": res})
            return

        if path == "/api/scene":
            sid = str(body.get("id") or "").strip().lower()
            res = self.on_scene(sid) if self.on_scene else sid
            self._send_json(HTTPStatus.OK, {"ok": bool(res), "scene": res})
            return

        if path == "/api/telegram/check-existing":
            allowed = {f"http://{host}:{self.server.server_port}" for host in ("127.0.0.1", "localhost")}
            if self.headers.get("Origin") not in allowed:
                self._send_json(HTTPStatus.FORBIDDEN, {"ok": False, "error": "Studio üzerinden tekrar dene."})
                return
            try:
                if not self.tg_mgr:
                    raise ValueError("Telegram yöneticisi kullanılamıyor.")
                status = self.tg_mgr.check_existing()
                saved = self.user_cfg.set_telegram_setup("configured", enable_tg_screens=True)
                if self.on_wake:
                    self.on_wake()
                self._send_json(HTTPStatus.OK, {"ok": True, "telegram": status, "config": saved})
            except ValueError as e:
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": str(e)})
            except Exception:
                self._send_json(HTTPStatus.INTERNAL_SERVER_ERROR, {"ok": False, "error": "Bot ayarları kaydedilemedi."})
            return

        if path == "/api/telegram/verify-token":
            if not self.tg_mgr:
                self._send_json(HTTPStatus.OK, {"ok": False, "error": "Telegram yöneticisi kullanılamıyor"})
                return
            try:
                res = self.tg_mgr.verify_token(str(body.get("token") or ""))
                self._send_json(HTTPStatus.OK, res)
            except Exception as e:
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": str(e)})
            return

        if path == "/api/telegram/poll-chat":
            if not self.tg_mgr:
                self._send_json(HTTPStatus.OK, {"ok": False, "error": "Telegram yöneticisi kullanılamıyor"})
                return
            try:
                res = self.tg_mgr.poll_start_message()
                self._send_json(HTTPStatus.OK, res)
            except Exception as e:
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": str(e)})
            return

        if path == "/api/telegram/confirm":
            if not self.tg_mgr:
                self._send_json(HTTPStatus.OK, {"ok": False, "error": "Telegram yöneticisi kullanılamıyor"})
                return
            try:
                tg_pub = self.tg_mgr.confirm_setup(body.get("manual_chat_id"))
                saved = self.user_cfg.set_telegram_setup("configured", enable_tg_screens=True)
                if self.on_wake:
                    self.on_wake()
                self._send_json(HTTPStatus.OK, {"ok": True, "telegram": tg_pub, "config": saved})
            except Exception as e:
                self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": str(e)})
            return

        if path == "/api/telegram/decline":
            saved = self.user_cfg.set_telegram_setup("declined", enable_tg_screens=False)
            if self.on_wake:
                self.on_wake()
            tg_pub = self.tg_mgr.get_public_status("declined") if self.tg_mgr else {
                "configured": False,
                "setup_status": "declined",
                "bot_username": "",
                "user_name": "",
                "tg_screens": ["capture", "exports"],
            }
            self._send_json(HTTPStatus.OK, {"ok": True, "telegram": tg_pub, "config": saved})
            return

        if path == "/api/telegram/reset":
            if self.tg_mgr:
                self.tg_mgr.reset_config()
            saved = self.user_cfg.set_telegram_setup("pending", enable_tg_screens=None)
            if self.on_wake:
                self.on_wake()
            tg_pub = self.tg_mgr.get_public_status("pending") if self.tg_mgr else {
                "configured": False,
                "setup_status": "pending",
                "bot_username": "",
                "user_name": "",
                "tg_screens": ["capture", "exports"],
            }
            self._send_json(HTTPStatus.OK, {"ok": True, "telegram": tg_pub, "config": saved})
            return

        if path == "/api/ss-tg":
            if self.tg_mgr and not self.tg_mgr.is_configured():
                self._send_json(HTTPStatus.OK, {
                    "ok": False,
                    "needs_telegram": True,
                    "error": "Telegram botu kurulu değil",
                })
                return
            ok = bool(self.on_ss_tg and self.on_ss_tg())
            self._send_json(HTTPStatus.OK, {"ok": ok})
            return

        if path == "/api/voice/toggle":
            res = self.on_voice_toggle() if self.on_voice_toggle else "unavailable"
            self._send_json(HTTPStatus.OK, {"ok": res != "unavailable", "status": res})
            return

        if path == "/api/agenda/sync":
            if self.on_agenda_sync:
                self.on_agenda_sync()
            self._send_json(HTTPStatus.OK, {"ok": True})
            return

        self.send_error(HTTPStatus.NOT_FOUND)


def _find_ui_html() -> Path:
    meipass = getattr(sys, "_MEIPASS", None)
    if meipass:
        cand = Path(meipass) / "studio_ui.html"
        if cand.exists():
            return cand
    return Path(__file__).with_name("studio_ui.html")


def start_studio_server(
    user_cfg: UserConfig,
    live_state: StudioState,
    on_cmd: Callable[[str], None] | None = None,
    on_wake: Callable[[], None] | None = None,
    on_macro_page: Callable[[int], None] | None = None,
    on_macro_page2: Callable[[int, int | None], None] | None = None,
    on_voice_toggle: Callable[[], str] | None = None,
    on_agenda_sync: Callable[[], None] | None = None,
    on_ss_tg: Callable[[], bool] | None = None,
    on_weather_change: Callable[[str, float, float], None] | None = None,
    on_capture: Callable[[str], str] | None = None,
    on_sys_action: Callable[[str], str] | None = None,
    on_mascot_preview: Callable[[str], str] | None = None,
    on_scene: Callable[[str], str] | None = None,
    agenda_loader: Any = None,
    market_mgr: Any = None,
    sports_mgr: Any = None,
    radar_mgr: Any = None,
    quake_mgr: Any = None,
    cargo_mgr: Any = None,
    macro_media: Any = None,
    task_mgr: Any = None,
    tg_mgr: Any = None,
    on_quit: Callable[[], None] | None = None,
    port: int = STUDIO_PORT,
) -> ThreadingHTTPServer | None:
    ui_path = _find_ui_html()
    handler = partial(
        _StudioHandler,
        user_cfg=user_cfg,
        live_state=live_state,
        on_cmd=on_cmd,
        on_wake=on_wake,
        on_macro_page=on_macro_page,
        on_macro_page2=on_macro_page2,
        on_voice_toggle=on_voice_toggle,
        on_agenda_sync=on_agenda_sync,
        on_ss_tg=on_ss_tg,
        on_weather_change=on_weather_change,
        on_capture=on_capture,
        on_sys_action=on_sys_action,
        on_mascot_preview=on_mascot_preview,
        on_scene=on_scene,
        agenda_loader=agenda_loader,
        market_mgr=market_mgr,
        sports_mgr=sports_mgr,
        radar_mgr=radar_mgr,
        quake_mgr=quake_mgr,
        cargo_mgr=cargo_mgr,
        macro_media=macro_media,
        task_mgr=task_mgr,
        tg_mgr=tg_mgr,
        on_quit=on_quit,
        ui_path=ui_path,
    )
    try:
        srv = ThreadingHTTPServer((STUDIO_HOST, port), handler)
    except OSError as e:
        print(f"[studio] 127.0.0.1:{port} acilamadi ({e})")
        return None
    t = threading.Thread(target=srv.serve_forever, name="clawd-studio", daemon=True)
    t.start()
    print(f"[studio] ClawdPad Studio hazir -> http://{STUDIO_HOST}:{port}")
    return srv


if __name__ == "__main__":
    cfg = UserConfig()
    st = StudioState()
    srv = start_studio_server(cfg, st)
    if srv:
        webbrowser.open(f"http://{STUDIO_HOST}:{STUDIO_PORT}")
        try:
            while True:
                time.sleep(1)
        except KeyboardInterrupt:
            srv.shutdown()
