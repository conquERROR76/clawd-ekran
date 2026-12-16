r"""Clawd Ekran PC Bridge — feeds the ESP32 CYD display over USB Serial or Wi-Fi.

Reads:
  1) Existing Clawd session states from C:\isler\clawd\durum\*.json (never conflicts with clawd.py)
  2) Claude Desktop sidebar titles from %LOCALAPPDATA%\Claude-Data\*\claude-code-sessions\**\local_*.json
  3) Multi-AI quotas (Claude Code live OAuth, Antigravity manual/config)
  4) Google Calendar Agenda (bridge/agenda_cache.json + optional iCal URLs)
  5) Active Windows media session (Spotify, Chrome, Edge, VLC, etc.) + 80x80 RGB565 cover
  6) Detailed PC Telemetry (CPU, RAM, Disk C:, RTX GPU Temp/Load/VRAM, Mic ON-AIR, Render Guard)
  7) Context-aware 6-key Editing Macro Pad + Global Windows Hotkeys (Ctrl+Shift+Alt+...)
"""
from __future__ import annotations

import argparse
import base64
import ctypes
from datetime import datetime
import glob
import json
import os
from pathlib import Path
import queue
import sys
import threading
import time
from typing import Any
import urllib.request
import webbrowser

from agenda import AgendaLoader
from ai_limits import QuotaCache
from audio_meter import AudioPeakMeter
from clipboard_mgr import ClipboardManager
from edit_timer import EditTimer
from exports_mgr import ExportsManager
from hotkeys import HotkeyListener
from lyrics import LyricsFetcher
from macros import (
    execute_macro_button,
    focus_ai_window,
    get_active_macro_payload,
    resolve_macro_page_index,
)
from pc_monitor import PCMonitor
from screenshot_tg import ScreenshotSender
from smtc_spotify import poll_media
from studio_app import STUDIO_HOST, STUDIO_PORT, StudioState, start_studio_server
from user_config import UserConfig
from voice_note import VoiceNoteRecorder

DEFAULT_DURUM_DIR = Path(r"C:\isler\clawd\durum")
DEFAULT_AKSESUAR_PATH = Path(r"C:\isler\clawd\aksesuar.json")
BRIDGE_DIR = Path(__file__).resolve().parent
DATA_DIR = Path(sys.executable).resolve().parent if getattr(sys, "frozen", False) else BRIDGE_DIR

TR_MONTHS_LONG = [
    "Ocak", "Şubat", "Mart", "Nisan", "Mayıs", "Haziran",
    "Temmuz", "Ağustos", "Eylül", "Ekim", "Kasım", "Aralık",
]
TR_DAYS_LONG = ["Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi", "Pazar"]

STATUS_TR = {
    "calisma": ("working", "Çalışıyor"),
    "kod": ("working", "Kod yazıyor"),
    "okuma": ("working", "Okuyor"),
    "arama": ("working", "Arıyor"),
    "hatirla": ("working", "Hatırlıyor"),
    "video": ("working", "Video işliyor"),
    "gorsel": ("working", "Görsel işliyor"),
    "ses": ("working", "Ses işliyor"),
    "3d": ("working", "3D işliyor"),
    "dusun": ("working", "Düşünüyor"),
    "plan": ("working", "Planlıyor"),
    "ajan": ("working", "Ajan çalışıyor"),
    "kurulum": ("working", "Kuruyor"),
    "sikistirma": ("working", "Sıkıştırıyor"),
    "telegram": ("working", "Telegram'a atıyor"),
    "hata": ("working", "Hata düzeltiyor"),
    "onay": ("waiting", "Onay bekliyor"),
    "bitti": ("done", "Bitti"),
    "kutlama": ("done", "Tamamlandı"),
    "bosta": ("idle", "Boşta"),
}

TAG_MAP = {
    "kod": "EDIT",
    "okuma": "READ",
    "hatirla": "READ",
    "arama": "WEB",
    "calisma": "BASH",
    "kurulum": "BASH",
    "video": "BASH",
}

_TR_FOLD = str.maketrans("çğıİöşüÇĞÖŞÜ", "cgiiösuCGOSU".replace("ö", "o"))


def _fold_tr(s: str) -> str:
    return s.translate(_TR_FOLD).lower()


def _clean_text(s: str, limit: int = 80) -> str:
    if not s:
        return ""
    cleaned = "".join(ch for ch in s if ord(ch) < 0x2000)
    return cleaned.strip()[:limit]


def format_tr_datetime() -> str:
    now = datetime.now()
    return f"{now.day} {TR_MONTHS_LONG[now.month - 1]}, {TR_DAYS_LONG[now.weekday()]} {now.year}"


def detect_cyd_port() -> str | None:
    """Auto-detect ESP32 CYD USB-Serial port (CH340 / CP210x) on any COM number."""
    try:
        import serial.tools.list_ports as lp  # type: ignore

        for p in lp.comports():
            hwid = (p.hwid or "").upper()
            desc = (p.description or "").upper()
            if "1A86:7523" in hwid or "10C4:EA60" in hwid or "CH340" in desc or "CP210" in desc:
                return p.device
    except Exception:
        pass
    return None


def resolve_gear(title: str, cwd: str, job: str, aksesuar_path: Path = DEFAULT_AKSESUAR_PATH) -> dict[str, str]:
    """Match Clawd accessories from C:\\isler\\clawd\\aksesuar.json (first match per slot)."""
    gear: dict[str, str] = {"job": job or ""}
    try:
        rules = json.loads(aksesuar_path.read_text(encoding="utf-8")).get("kurallar", [])
    except Exception:
        return gear
    t_fold = _fold_tr(title or "")
    p_fold = _fold_tr((title or "") + " " + (cwd or ""))
    for rule in rules:
        hay = p_fold if rule.get("proje") else t_fold
        keys = [_fold_tr(str(k)) for k in rule.get("anahtar", [])]
        if any(k and k in hay for k in keys):
            for slot in ("kafa", "boyun", "yuz", "el", "govde"):
                if slot in rule and slot not in gear:
                    gear[slot] = str(rule[slot])
    return gear


class DesktopTitleCache:
    """Maps Claude CLI session_id -> sidebar conversation title (refreshed every 15s)."""

    def __init__(self, interval_sec: float = 15.0):
        self.interval_sec = interval_sec
        self._last = 0.0
        self._map: dict[str, str] = {}

    def get_map(self) -> dict[str, str]:
        now = time.time()
        if self._map and (now - self._last) < self.interval_sec:
            return self._map
        self._last = now
        local_app = os.environ.get("LOCALAPPDATA")
        if not local_app:
            return self._map
        pattern = str(Path(local_app) / "Claude-Data" / "*" / "claude-code-sessions" / "**" / "local_*.json")
        mapping: dict[str, str] = {}
        for fp in glob.glob(pattern, recursive=True):
            try:
                d = json.loads(Path(fp).read_text(encoding="utf-8"))
                cli_id = d.get("cliSessionId")
                title = str(d.get("title") or "").strip()
                if cli_id and title:
                    mapping[str(cli_id)] = title
            except Exception:
                continue
        if mapping:
            self._map = mapping
        return self._map


class SessionTracker:
    """Tracks live Clawd sessions, step history, and 'done' transitions."""

    def __init__(self, durum_dir: Path):
        self.durum_dir = durum_dir
        self.titles = DesktopTitleCache()
        self._prev_status: dict[str, str] = {}
        self._steps: dict[str, list[dict[str, Any]]] = {}
        self._last_sig: dict[str, tuple[str, str]] = {}
        self._done_id = 0
        self._done_payload: dict[str, Any] | None = None
        self._done_until = 0.0
        self._seen_stop_ts: dict[str, float] = {}

    @staticmethod
    def _fmt_elapsed(sec: int) -> str:
        sec = max(0, sec)
        return f"{sec // 60}:{sec % 60:02d}"

    @staticmethod
    def _fmt_dur(sec: int) -> str:
        sec = max(0, sec)
        if sec < 60:
            return f"{sec} sn"
        return f"{sec // 60} dk"

    def read(self) -> dict[str, Any]:
        now = time.time()
        title_map = self.titles.get_map()
        sessions: list[dict[str, Any]] = []
        attention: dict[str, Any] | None = None
        live: dict[str, Any] | None = None

        if self.durum_dir.is_dir():
            files = sorted(self.durum_dir.glob("*.json"), key=lambda p: p.stat().st_mtime, reverse=True)
            for fp in files[:16]:
                try:
                    d = json.loads(fp.read_text(encoding="utf-8"))
                    sid = fp.stem
                    cat = str(d.get("kategori") or d.get("durum") or "bosta").lower()
                    if cat == "cikis":
                        continue

                    ts = float(d.get("zaman") or fp.stat().st_mtime)
                    age_sec = max(0, int(now - ts))
                    if age_sec > 3600 * 6:
                        continue

                    olay = str(d.get("olay") or "")
                    tool = _clean_text(str(d.get("arac") or ""), 40)
                    cwd_str = str(d.get("cwd") or "")

                    st, st_lbl = STATUS_TR.get(cat, ("working", cat.title()))
                    if age_sec > 300 and st == "working":
                        st, st_lbl = "idle", "Boşta"

                    raw_lbl = title_map.get(sid) or str(d.get("etiket") or "").strip()
                    if not raw_lbl or raw_lbl.startswith("<"):
                        raw_lbl = Path(cwd_str or sid).name
                    label = _clean_text(raw_lbl, 36) or sid[:12]

                    ago = "şimdi" if age_sec < 60 else (f"{age_sec // 60} dk" if age_sec < 3600 else f"{age_sec // 3600} sa")
                    start_ts = float(d.get("tur_baslangic") or d.get("baslangic") or ts)
                    elapsed_sec = max(0, int(now - start_ts))

                    tag = TAG_MAP.get(cat, "RUN")
                    sig = (cat, tool)
                    if st == "working" and self._last_sig.get(sid) != sig:
                        self._last_sig[sid] = sig
                        hist = self._steps.setdefault(sid, [])
                        hist.insert(0, {"tag": tag, "text": tool or st_lbl, "ts": now})
                        del hist[4:]

                    prev_st = self._prev_status.get(sid)
                    is_fresh_stop = olay == "Stop" and age_sec <= 15 and self._seen_stop_ts.get(sid, 0.0) < ts
                    if is_fresh_stop or (prev_st == "working" and st in ("idle", "done") and age_sec <= 20):
                        if is_fresh_stop:
                            self._seen_stop_ts[sid] = ts
                        self._done_id += 1
                        self._done_payload = {
                            "id": self._done_id,
                            "project": label,
                            "meta": self._fmt_dur(elapsed_sec),
                        }
                        self._done_until = now + 7.0
                    self._prev_status[sid] = st

                    gear = resolve_gear(label, cwd_str, cat)
                    step_count = len(self._steps.get(sid, []))
                    sessions.append({
                        "name": label,
                        "tool": "Claude Code",
                        "status": st,
                        "status_label": st_lbl,
                        "ago": ago,
                        "prompt": _clean_text(str(d.get("etiket") or label), 72) if not str(d.get("etiket") or "").startswith("<") else label,
                        "stats": [
                            [self._fmt_dur(elapsed_sec), "SÜRE"],
                            [str(max(1, step_count)), "ADIM"],
                        ],
                        "last": f"{st_lbl}" + (f" · {tool}" if tool else ""),
                        "_gear": gear,
                        "_sid": sid,
                        "_tag": tag,
                        "_tool": tool,
                        "_elapsed": self._fmt_elapsed(elapsed_sec),
                    })

                    if st == "waiting" and attention is None:
                        attention = {
                            "title": f"{label} onay bekliyor",
                            "cmd": tool,
                            "meta": f"Claude Code · {ago}",
                        }

                    if len(sessions) >= 6:
                        break
                except Exception:
                    continue

        working = [s for s in sessions if s["status"] == "working"]
        waiting = [s for s in sessions if s["status"] == "waiting"]
        primary_mode = "idle"
        home_title = "Boşta"
        home_project = "Clawd hazır"
        home_sub = "Aktif oturum yok"
        home_gear: dict[str, str] = {}

        if waiting:
            primary_mode = "waiting"
            home_title = "Onay bekliyor"
            home_project = waiting[0]["name"]
            home_sub = f"+{len(waiting) - 1} onay daha" if len(waiting) > 1 else "Bilgisayara bak"
            home_gear = waiting[0]["_gear"]
        elif working:
            w0 = working[0]
            primary_mode = "working"
            home_title = w0["status_label"]
            home_project = w0["name"]
            home_sub = f"+{len(working) - 1} iş daha" if len(working) > 1 else "Aktif oturum"
            home_gear = w0["_gear"]
            raw_steps = self._steps.get(w0["_sid"], [])
            steps_out = []
            for st_item in raw_steps[1:4]:
                dsec = max(0, int(now - st_item["ts"]))
                steps_out.append({
                    "tag": st_item["tag"],
                    "text": st_item["text"],
                    "ago": f"{dsec}s" if dsec < 60 else f"{dsec // 60}m",
                })
            live = {
                "project": w0["name"],
                "elapsed": w0["_elapsed"],
                "meta": f"Claude Code · {w0['status_label']}",
                "tag": w0["_tag"],
                "target": w0["_tool"] or w0["name"],
                "desc": w0["status_label"],
                "steps": steps_out,
                "todo_done": 0,
                "todo_total": 0,
            }
        elif sessions:
            primary_mode = "idle"
            home_title = "Boşta"
            home_project = sessions[0]["name"]
            home_sub = f"{len(sessions)} oturum açık"
            home_gear = sessions[0]["_gear"]

        done_out = self._done_payload if (self._done_payload and now < self._done_until) else None
        clean_sessions = [{k: v for k, v in s.items() if not k.startswith("_")} for s in sessions]

        return {
            "mode": primary_mode,
            "home": {"title": home_title, "project": home_project, "sub": home_sub, "gear": home_gear},
            "live": live,
            "attention": attention,
            "done": done_out,
            "sessions": clean_sessions,
        }


def trigger_media_play_pause() -> None:
    """Send Windows VK_MEDIA_PLAY_PAUSE key press to toggle Spotify/media playback."""
    VK_MEDIA_PLAY_PAUSE = 0xB3
    KEYEVENTF_KEYUP = 0x0002
    ctypes.windll.user32.keybd_event(VK_MEDIA_PLAY_PAUSE, 0, 0, 0)
    ctypes.windll.user32.keybd_event(VK_MEDIA_PLAY_PAUSE, 0, KEYEVENTF_KEYUP, 0)


class Transport:
    def __init__(self, host: str | None, port: str | None, auto_usb: bool = False, baud: int = 460800):
        self.host = host
        self.port = port
        self.auto_usb = auto_usb
        self.baud = baud
        self._ser = None
        self._lock = threading.RLock()

    def _close_serial(self):
        with self._lock:
            try:
                if self._ser:
                    self._ser.close()
            except Exception:
                pass
            self._ser = None

    def _ensure_serial(self):
        with self._lock:
            if not self.port and not self.auto_usb:
                return None
            if self._ser and self._ser.is_open:
                return self._ser
            target_port = self.port or detect_cyd_port()
            if not target_port:
                return None
            import serial  # type: ignore

            try:
                self._ser = serial.Serial(target_port, self.baud, timeout=0.05)
                time.sleep(0.15)
                print(f"[usb] CYD baglandi -> {target_port} ({self.baud} baud)")
                return self._ser
            except Exception:
                self._close_serial()
                return None

    def is_serial_connected(self) -> bool:
        with self._lock:
            return bool(self._ser and self._ser.is_open)

    def poll_events(self) -> list[dict[str, Any]]:
        """Read any JSON event lines sent back from the ESP32 over USB Serial."""
        events: list[dict[str, Any]] = []
        if not self.port and not self.auto_usb:
            return events
        with self._lock:
            try:
                ser = self._ensure_serial()
                while ser and ser.in_waiting:
                    raw = ser.readline().decode("utf-8", errors="ignore").strip()
                    if raw.startswith("{") and '"ev"' in raw:
                        obj = json.loads(raw)
                        if isinstance(obj, dict) and isinstance(obj.get("ev"), str):
                            events.append(obj)
            except Exception:
                self._close_serial()
        return events

    def send_beat(self, level: int) -> bool:
        if not (self.port or self.auto_usb):
            return False
        with self._lock:
            try:
                if not (self._ser and self._ser.is_open):
                    return False
                self._ser.write(f"BEAT:{max(0, min(100, int(level)))}\n".encode("ascii"))
                return True
            except Exception:
                self._close_serial()
                return False

    def send_state(self, payload: dict[str, Any]) -> bool:
        raw = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        if self.port or self.auto_usb:
            with self._lock:
                try:
                    ser = self._ensure_serial()
                    if not ser:
                        return False
                    ser.write(raw + b"\n")
                    return True
                except Exception:
                    self._close_serial()
                    return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/state",
                    data=raw,
                    headers={"Content-Type": "application/json"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=3) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] state err: {e}")
                return False
        return False

    def send_cmd(self, cmd: str) -> bool:
        raw = json.dumps({"cmd": cmd}, separators=(",", ":")).encode("utf-8")
        if self.port or self.auto_usb:
            with self._lock:
                try:
                    ser = self._ensure_serial()
                    if not ser:
                        return False
                    ser.write(raw + b"\n")
                    return True
                except Exception:
                    self._close_serial()
                    return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/cmd",
                    data=raw,
                    headers={"Content-Type": "application/json"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=2) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] cmd err: {e}")
                return False
        return False

    def send_art(self, rgb565_bytes: bytes) -> bool:
        if self.port or self.auto_usb:
            with self._lock:
                try:
                    ser = self._ensure_serial()
                    if not ser:
                        return False
                    b64 = base64.b64encode(rgb565_bytes)
                    ser.write(b"ART:" + b64 + b"\n")
                    return True
                except Exception:
                    self._close_serial()
                    return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/art",
                    data=rgb565_bytes,
                    headers={"Content-Type": "application/octet-stream"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=4) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] art err: {e}")
                return False
        return False


def main() -> int:
    ap = argparse.ArgumentParser(description="Clawd Ekran PC Bridge")
    ap.add_argument("--host", default=None, help="ESP32 Wi-Fi IP or hostname (e.g. clawd-desk.local)")
    ap.add_argument("--port", default=None, help="Specific USB COM port (e.g. COM9)")
    ap.add_argument("--auto", action="store_true", help="Auto-detect CYD USB port & auto-reconnect")
    ap.add_argument("--durum-dir", default=str(DEFAULT_DURUM_DIR))
    ap.add_argument("--test-once", action="store_true", help="Print one JSON snapshot and exit")
    ap.add_argument("--no-studio", action="store_true", help="Disable Clawd Ekran Studio web server")
    ap.add_argument("--open-studio", action="store_true", help="Open Clawd Ekran Studio in default browser")
    args = ap.parse_args()

    user_cfg = UserConfig(DATA_DIR / "config_user.json")
    manual_path = DATA_DIR / "limits_manual.json"
    quotas = QuotaCache(manual_path)
    agenda = AgendaLoader(
        DATA_DIR / "agenda_cache.json",
        DATA_DIR / "calendar_config.json",
    )
    tracker = SessionTracker(Path(args.durum_dir))
    pcmon = PCMonitor()
    exports_mgr = ExportsManager()
    clip_mgr = ClipboardManager()
    voice_rec = VoiceNoteRecorder(get_out_dir=lambda: Path(user_cfg.get_copy()["voice_dir"]))
    lyrics = LyricsFetcher()
    edit_timer = EditTimer(DATA_DIR / "edit_timer.json")
    ss_sender = ScreenshotSender(out_dir=BRIDGE_DIR.parent / "screenshots")

    if args.test_once:
        time.sleep(0.25)
        cs = tracker.read()
        media = poll_media()
        agenda_rows, agenda_alert = agenda.get_upcoming()
        snap = pcmon.snapshot()
        ag_live = quotas.get_antigravity(user_cfg.get_antigravity_payload, force=True)
        lyr = (
            lyrics.get_payload(
                media["title"],
                media["artist"],
                media.get("pos_f", media["pos"]),
                media.get("dur_f", media["dur"]),
            )
            if media
            else None
        )
        payload = {
            "v": 7,
            "lang": "tr",
            "clock": format_tr_datetime(),
            "time": datetime.now().strftime("%H:%M"),
            "mode": cs["mode"],
            "home": cs["home"],
            "limits": quotas.get_limits(force=True),
            "antigravity": ag_live,
            "agenda": agenda_rows,
            "agenda_alert": agenda_alert,
            "pc": snap["pc"],
            "timer": edit_timer.poll(snap["fg_app"]),
            "ss_busy": ss_sender.busy,
            "render": snap["render"],
            "render_done": snap["render_done"],
            "mic": snap["mic"],
            "grading": snap["grading"],
            "macros": get_active_macro_payload(user_cfg, snap["fg_app"]),
            "exports": exports_mgr.get_payload(),
            "clipboard": clip_mgr.get_payload(),
            "voice": voice_rec.status(),
            "live": cs["live"],
            "music": {
                "app": media["app"],
                "title": _clean_text(media["title"], 48),
                "artist": _clean_text(media["artist"], 48),
                "playing": media["playing"],
                "pos": media["pos"],
                "dur": media["dur"],
                "lyrics": lyr,
            } if media else None,
            "attention": cs["attention"],
            "done": cs["done"],
            "sessions": cs["sessions"],
        }
        print(json.dumps(payload, ensure_ascii=False, indent=2))
        if media and media.get("art_bytes"):
            print(f"[art] 80x80 RGB565 hazir ({len(media['art_bytes'])} byte, hash={media['art_hash']})")
        return 0

    use_auto = args.auto or (not args.host and not args.port)
    transport = Transport(host=args.host if not (args.port or use_auto) else None, port=args.port, auto_usb=use_auto)
    cmd_q: queue.Queue[str] = queue.Queue()
    wake_ev = threading.Event()
    manual_macro_until = 0.0
    studio_state = StudioState()
    voice_rec.on_change = wake_ev.set
    lyrics.on_change = wake_ev.set
    agenda.on_change = wake_ev.set
    ss_sender.on_done = wake_ev.set
    media_playing_flag = [False]

    def _toggle_voice() -> str:
        res = voice_rec.toggle()
        wake_ev.set()
        return res

    def _trigger_ss() -> bool:
        ok = ss_sender.trigger()
        wake_ev.set()
        return ok

    def _on_studio_cmd(cmd: str) -> None:
        if cmd == "voice_toggle":
            _toggle_voice()
        elif cmd == "ss_tg":
            _trigger_ss()
            cmd_q.put("ss_toast")
        else:
            cmd_q.put(cmd)
            wake_ev.set()

    def _on_studio_page(idx: int) -> None:
        nonlocal manual_macro_until
        user_cfg.set_active_page(idx)
        manual_macro_until = time.time() + 45.0
        wake_ev.set()

    hotkeys = HotkeyListener(on_cmd=_on_studio_cmd)
    hotkeys.start()

    # Background 15 Hz WASAPI audio peak streamer (ESP32 applies ONLY when on SCR_MUSIC)
    stop_beat = threading.Event()

    def _beat_worker() -> None:
        meter = AudioPeakMeter()
        while not stop_beat.is_set():
            if media_playing_flag[0] and transport.is_serial_connected():
                transport.send_beat(meter.get_level())
            time.sleep(0.065)

    threading.Thread(target=_beat_worker, name="clawd-beat", daemon=True).start()

    studio_srv = None
    if not args.no_studio:
        studio_srv = start_studio_server(
            user_cfg=user_cfg,
            live_state=studio_state,
            on_cmd=_on_studio_cmd,
            on_wake=wake_ev.set,
            on_macro_page=_on_studio_page,
            on_voice_toggle=_toggle_voice,
            on_agenda_sync=lambda: agenda.sync_daily_if_needed(force=True),
            on_ss_tg=_trigger_ss,
        )
        if studio_srv and args.open_studio:
            webbrowser.open(f"http://{STUDIO_HOST}:{STUDIO_PORT}")

    target = f"USB {args.port}" if args.port else ("USB OTO-ALGI" if use_auto else f"Wi-Fi http://{args.host}")
    print(f"ClawdPad Koprusu basladi -> {target}")
    print("Kisayollar: Ctrl+Shift+Alt + Sag/Sol/Yukari/Asagi | P G E B V A M K C S F L W")

    last_art_hash = ""
    was_connected = False
    last_push = 0.0
    last_payload: dict[str, Any] | None = None
    last_media: dict[str, Any] | None = None
    last_media_ts = 0.0
    last_lyr_sent: dict[str, Any] | None = None
    last_fast_lyr_check = 0.0
    current_fg_app = ""
    try:
        while True:
            connected = transport.is_serial_connected() if (args.port or use_auto) else True
            if connected and not was_connected:
                last_art_hash = ""
            was_connected = connected

            for ev in transport.poll_events():
                etype = ev.get("ev")
                if etype == "play_pause":
                    trigger_media_play_pause()
                    print("[screen] Play/Pause tetiklendi")
                elif etype == "macro":
                    idx = int(ev.get("id", -1))
                    lbl = execute_macro_button(user_cfg, current_fg_app, idx, manual_macro_until, on_ss_tg=_trigger_ss)
                    if lbl:
                        print(f"[macro] {current_fg_app or 'genel'} #{idx + 1} -> {lbl}")
                elif etype == "macro_page":
                    delta = int(ev.get("dir", 1))
                    cfg_copy = user_cfg.get_copy()
                    n_pages = max(1, len(cfg_copy["macro_pages"]))
                    cur_i = resolve_macro_page_index(cfg_copy, current_fg_app, manual_macro_until)
                    new_i = (cur_i + delta) % n_pages
                    user_cfg.set_active_page(new_i)
                    manual_macro_until = time.time() + 45.0
                    wake_ev.set()
                    print(f"[macro] sayfa -> {new_i + 1}/{n_pages}")
                elif etype == "ai_focus":
                    ok = focus_ai_window()
                    print(f"[screen] AI penceresi one getir -> {'OK' if ok else 'YOK'}")
                elif etype == "voice_toggle":
                    res = _toggle_voice()
                    print(f"[voice] tetiklendi -> {res}")
                elif etype == "voice_start":
                    res = voice_rec.start()
                    wake_ev.set()
                    print(f"[voice] baslat -> {res}")
                elif etype == "voice_stop":
                    res = voice_rec.stop()
                    wake_ev.set()
                    print(f"[voice] durdur -> {res}")
                elif etype == "voice_scroll":
                    voice_rec.scroll_by(int(ev.get("dir", 1)))
                    wake_ev.set()
                elif etype == "lyrics_scroll":
                    lyrics.scroll_by(int(ev.get("dir", 1)))
                    wake_ev.set()
                elif etype == "ss_tg":
                    _trigger_ss()
                    print("[ss] Tek tik ekran goruntusu -> Telegram tetiklendi")
                elif etype == "exp_scroll":
                    exports_mgr.scroll_by(int(ev.get("dir", 1)))
                    wake_ev.set()
                elif etype == "exp_send":
                    name = exports_mgr.resend_visible(int(ev.get("row", 0)), on_done=wake_ev.set)
                    if name:
                        print(f"[export] Telegram tekrar atiliyor -> {name}")
                elif etype == "clip_scroll":
                    clip_mgr.scroll_by(int(ev.get("dir", 1)))
                    wake_ev.set()
                elif etype == "clip_paste":
                    pasted = clip_mgr.paste_visible(int(ev.get("row", 0)))
                    if pasted:
                        print(f"[clipboard] yapistirildi -> {pasted}")

            while not cmd_q.empty():
                cmd = cmd_q.get_nowait()
                ok = transport.send_cmd(cmd)
                print(f"[hotkey] {cmd} -> {'OK' if ok else 'FAIL'}")

            now = time.time()
            if wake_ev.is_set() or (now - last_push >= 1.2):
                wake_ev.clear()
                last_push = now
                cs = tracker.read()
                media = poll_media()
                media_playing_flag[0] = bool(media and media.get("playing"))
                agenda_rows, agenda_alert = agenda.get_upcoming()
                snap = pcmon.snapshot()
                current_fg_app = snap["fg_app"]
                ag_live = quotas.get_antigravity(user_cfg.get_antigravity_payload)
                v_stat = voice_rec.status()

                if media and media.get("art_bytes") and media["art_hash"] != last_art_hash:
                    if transport.send_art(media["art_bytes"]):
                        last_art_hash = media["art_hash"]
                        print(f"[art] yeni kapak gonderildi: {media['title']} ({last_art_hash})")

                macro_payload = get_active_macro_payload(user_cfg, current_fg_app, manual_macro_until)
                studio_state.update(
                    connected=connected,
                    port=(transport._ser.port if transport._ser else (args.port or args.host or "")),
                    fg_app=current_fg_app,
                    pc=snap["pc"],
                    active_macro_page=macro_payload["page"],
                    voice=v_stat,
                    antigravity=ag_live,
                )

                lyr_payload = (
                    lyrics.get_payload(
                        media["title"],
                        media["artist"],
                        media.get("pos_f", media["pos"]),
                        media.get("dur_f", media["dur"]),
                    )
                    if media
                    else None
                )
                payload = {
                    "v": 7,
                    "lang": "tr",
                    "clock": format_tr_datetime(),
                    "time": datetime.now().strftime("%H:%M"),
                    "mode": cs["mode"],
                    "home": cs["home"],
                    "limits": quotas.get_limits(),
                    "antigravity": ag_live,
                    "agenda": agenda_rows,
                    "agenda_alert": agenda_alert,
                    "pc": snap["pc"],
                    "timer": edit_timer.poll(current_fg_app),
                    "ss_busy": ss_sender.busy,
                    "render": snap["render"],
                    "render_done": snap["render_done"],
                    "mic": snap["mic"],
                    "grading": snap["grading"],
                    "macros": macro_payload,
                    "exports": exports_mgr.get_payload(),
                    "clipboard": clip_mgr.get_payload(),
                    "voice": v_stat,
                    "live": cs["live"],
                    "music": {
                        "app": media["app"],
                        "title": _clean_text(media["title"], 48),
                        "artist": _clean_text(media["artist"], 48),
                        "playing": media["playing"],
                        "pos": media["pos"],
                        "dur": media["dur"],
                        "lyrics": lyr_payload,
                    } if media else None,
                    "attention": cs["attention"],
                    "done": cs["done"],
                    "sessions": cs["sessions"],
                }
                transport.send_state(payload)
                last_payload = payload
                last_media = media
                last_media_ts = now
                last_lyr_sent = lyr_payload
                last_fast_lyr_check = now
            elif (
                last_payload is not None
                and last_media is not None
                and last_media.get("playing")
                and (now - last_fast_lyr_check >= 0.25)
            ):
                last_fast_lyr_check = now
                dur_f = float(last_media.get("dur_f") or last_media.get("dur") or 0.0)
                interp_pos = float(last_media.get("pos_f", last_media.get("pos", 0.0))) + (now - last_media_ts)
                if dur_f > 0:
                    interp_pos = min(dur_f, interp_pos)
                lyr_now = lyrics.get_payload(last_media["title"], last_media["artist"], interp_pos, dur_f)
                if lyr_now != last_lyr_sent:
                    last_payload["music"]["pos"] = int(round(interp_pos))
                    last_payload["music"]["lyrics"] = lyr_now
                    last_lyr_sent = lyr_now
                    transport.send_state(last_payload)
            time.sleep(0.05)
    except KeyboardInterrupt:
        stop_beat.set()
        hotkeys.stop()
        if studio_srv:
            studio_srv.shutdown()
        print("\nDurduruldu.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
