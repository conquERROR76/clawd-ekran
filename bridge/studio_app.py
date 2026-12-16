"""Clawd Ekran Studio — Pure stdlib local web app (http://127.0.0.1:8765).

Allows configuring multi-page variable-grid macros (2x2..4x3),
Antigravity 4-quota gauges, 10 dorm sign modes, RGB LED and screen navigation
with instant live sync to the ESP32 CYD screen.
"""
from __future__ import annotations

from functools import partial
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import sys
import threading
import time
from typing import Any, Callable
import webbrowser

from macros import execute_button_spec
from user_config import UserConfig

STUDIO_HOST = "127.0.0.1"
STUDIO_PORT = 8765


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

    def update(
        self,
        connected: bool,
        port: str,
        fg_app: str,
        pc: dict[str, Any],
        active_macro_page: int,
        voice: dict[str, Any] | None = None,
        antigravity: dict[str, Any] | None = None,
    ) -> None:
        with self._lock:
            self.connected = connected
            self.port = port
            self.fg_app = fg_app
            self.pc = dict(pc)
            self.active_macro_page = active_macro_page
            if voice is not None:
                self.voice = dict(voice)
            if antigravity is not None:
                self.antigravity = dict(antigravity)

    def snapshot(self) -> dict[str, Any]:
        with self._lock:
            return {
                "connected": self.connected,
                "port": self.port,
                "fg_app": self.fg_app,
                "pc": dict(self.pc),
                "active_macro_page": self.active_macro_page,
                "voice": dict(self.voice),
                "antigravity": dict(self.antigravity),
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
        on_voice_toggle: Callable[[], str] | None,
        on_agenda_sync: Callable[[], None] | None,
        on_ss_tg: Callable[[], bool] | None,
        ui_path: Path,
        **kwargs: Any,
    ):
        self.user_cfg = user_cfg
        self.live_state = live_state
        self.on_cmd = on_cmd
        self.on_wake = on_wake
        self.on_macro_page = on_macro_page
        self.on_voice_toggle = on_voice_toggle
        self.on_agenda_sync = on_agenda_sync
        self.on_ss_tg = on_ss_tg
        self.ui_path = ui_path
        super().__init__(*args, **kwargs)

    def log_message(self, format: str, *args: Any) -> None:
        return

    def _send_json(self, code: int, obj: Any) -> None:
        raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(raw)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(raw)

    def _read_json(self) -> dict[str, Any]:
        n = int(self.headers.get("Content-Length") or 0)
        if n <= 0 or n > 1_000_000:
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
            ag_live = snap.get("antigravity") or self.user_cfg.get_antigravity_payload()
            self._send_json(HTTPStatus.OK, {
                "ok": True,
                "config": self.user_cfg.get_copy(),
                "antigravity_live": ag_live,
                "live": snap,
                "now": int(time.time()),
            })
            return

        self.send_error(HTTPStatus.NOT_FOUND)

    def do_POST(self) -> None:
        path = self.path.split("?", 1)[0]
        try:
            body = self._read_json()
        except Exception as e:
            self._send_json(HTTPStatus.BAD_REQUEST, {"ok": False, "error": str(e)})
            return

        if path == "/api/config":
            new_cfg = body.get("config") if isinstance(body.get("config"), dict) else body
            saved = self.user_cfg.update(new_cfg)
            if self.on_wake:
                self.on_wake()
            self._send_json(HTTPStatus.OK, {
                "ok": True,
                "config": saved,
                "antigravity_live": self.user_cfg.get_antigravity_payload(),
            })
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

        if path == "/api/macro/test":
            lbl = execute_button_spec(body, on_ss_tg=self.on_ss_tg)
            self._send_json(HTTPStatus.OK, {"ok": bool(lbl), "label": lbl})
            return

        if path == "/api/ss-tg":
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
    on_voice_toggle: Callable[[], str] | None = None,
    on_agenda_sync: Callable[[], None] | None = None,
    on_ss_tg: Callable[[], bool] | None = None,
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
        on_voice_toggle=on_voice_toggle,
        on_agenda_sync=on_agenda_sync,
        on_ss_tg=on_ss_tg,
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
