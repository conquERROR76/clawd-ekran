r"""ClawdPad PC Bridge — feeds the ESP32 CYD display over USB Serial or Wi-Fi.

Reads:
  1) Optional Clawd session state JSON files from durum/ folder (CLAWDPAD_DURUM_DIR or %LOCALAPPDATA%\ClawdPad\durum)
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
import calendar
import ctypes
from datetime import datetime
from pad_clock import display_time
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
from agy_hook import resolve_durum_dirs
from ai_limits import QuotaCache
from audio_meter import AudioPeakMeter
from autostart import TrayIcon
from cargo_mgr import CargoManager
from clipboard_mgr import ClipboardManager, write_clipboard_text
from color_picker import ColorPickerManager
from downloads_mgr import DownloadsManager
from edit_timer import EditTimer
from exports_mgr import ExportsManager
from flight_radar import FlightRadarManager
from hotkeys import HotkeyListener
from lyrics import LyricsFetcher
from macro_media import MacroMediaStore
from market_mgr import MarketManager
from news_mgr import NewsManager
from quake_mgr import QuakeManager
from sports_mgr import SportsManager
from task_mgr import TaskManagerMonitor
from macros import (
    detect_open_ai_windows,
    execute_macro_2_button,
    execute_macro_button,
    focus_ai_window,
    get_active_macro_2_payload,
    get_active_macro_media_specs,
    get_active_macro_payload,
    resolve_macro_page_index,
)
from monitors import cycle_monitor_selection, resolve_capture_rect
from pc_monitor import PCMonitor
from screen_recorder import ScreenRecorder
from screenshot_tg import ScreenshotSender
from smtc_spotify import poll_media
from studio_app import STUDIO_HOST, STUDIO_PORT, StudioState, start_studio_server
from t3code_tracker import T3CodeTracker
from telegram_mgr import TelegramManager
from sys_controls import (
    cycle_audio_output,
    get_brightness,
    get_default_audio_short_name,
    get_master_volume,
    is_dnd_active,
    is_mic_muted,
    is_night_light_on,
    lock_workstation,
    set_brightness,
    set_master_volume,
    step_brightness,
    step_master_volume,
    toggle_dnd,
    toggle_mic_mute,
    toggle_night_light,
)
from user_config import UserConfig
from voice_note import VoiceNoteRecorder
from weather import WeatherFetcher

_WS_ROOT = Path(__file__).resolve().parent.parent.parent
DEFAULT_DURUM_DIR = (_WS_ROOT / "durum") if (_WS_ROOT / "durum").is_dir() else (Path.home() / ".clawd" / "durum")
DEFAULT_AKSESUAR_PATH = _WS_ROOT / "aksesuar.json"
BRIDGE_DIR = Path(__file__).resolve().parent
DATA_DIR = Path(sys.executable).resolve().parent if getattr(sys, "frozen", False) else BRIDGE_DIR

TR_MONTHS_LONG = [
    "Ocak", "Şubat", "Mart", "Nisan", "Mayıs", "Haziran",
    "Temmuz", "Ağustos", "Eylül", "Ekim", "Kasım", "Aralık",
]
TR_DAYS_LONG = ["Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi", "Pazar"]
TR_DAYS_SHORT = ["Pzt", "Sal", "Çar", "Per", "Cum", "Cmt", "Paz"]
EN_MONTHS_SHORT = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
EN_DAYS_SHORT = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]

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


def format_dt_payload(now: datetime) -> dict[str, Any]:
    first_wd, dim = calendar.monthrange(now.year, now.month)
    return {
        "y": now.year,
        "m": now.month,
        "d": now.day,
        "wd": now.weekday(),
        "dim": dim,
        "first_wd": first_wd,
        "h": now.hour,
        "min": now.minute,
        "s": now.second,
        "mn": TR_MONTHS_LONG[now.month - 1],
        "dn": TR_DAYS_LONG[now.weekday()],
    }


_VIDEO_KEYWORDS = (
    "premiere", "afterfx", "after effects", "resolve", "davinci", "capcut",
    "media encoder", "vegas", "filmora", "kdenlive", "shotcut", "blender",
    "nuke", "camtasia", "obs64", "obs32", "video effects", "videoeffects",
    "clipchamp", "topaz video", "handbrake", "avid",
)
_DESIGN_KEYWORDS = (
    "photoshop", "illustrator", "indesign", "lightroom", "figma",
    "affinity", "gimp", "krita", "coreldraw", "inkscape", "canva", "aseprite",
)
_BROWSER_EXES = (
    "chrome.exe", "msedge.exe", "firefox.exe", "brave.exe",
    "opera.exe", "vivaldi.exe", "arc.exe", "zen.exe", "waterfox.exe",
)


def _detect_fg_ai(fg_app: str, fg_title: str = "") -> str:
    exe = (fg_app or "").lower()
    title = (fg_title or "").lower()
    hay = f"{exe} {title}".strip()
    if "antigravity" in hay:
        return "antigravity"
    if "codex" in hay:
        return "codex"
    if "t3code" in exe or "t3-code" in exe or "t3 code" in title or "t3code" in title:
        return "t3code"
    if "gemini" in exe or ("gemini" in title and ("google" in title or any(b.replace(".exe", "") in exe for b in _BROWSER_EXES))):
        return "gemini"
    if "claude" in hay:
        return "claude"
    if "cursor" in hay:
        return "cursor"
    if "chatgpt" in hay:
        return "chatgpt"
    if any(k in hay for k in _VIDEO_KEYWORDS):
        return "video"
    if any(k in hay for k in _DESIGN_KEYWORDS):
        return "design"
    if exe in _BROWSER_EXES:
        return "browser"
    return ""


def _tool_display(app: str) -> str:
    return {
        "antigravity": "Antigravity",
        "claude": "Claude Code",
        "codex": "Codex",
        "cursor": "Cursor",
        "chatgpt": "ChatGPT",
        "gemini": "Gemini",
        "t3code": "T3 Code",
        "video": "Video Kurgu",
        "design": "Grafik & Tasarım",
        "browser": "Tarayıcı",
    }.get((app or "").lower(), "Claude Code")


def format_tr_datetime(lang: str, now: datetime) -> str:
    if str(lang or "tr").lower() == "en":
        return f"{EN_MONTHS_SHORT[now.month - 1]} {now.day} {EN_DAYS_SHORT[now.weekday()]} / {now:%H:%M}"
    return f"{now.day} {TR_MONTHS_LONG[now.month - 1]} {TR_DAYS_SHORT[now.weekday()]} / {now:%H:%M}"


def detect_cyd_port() -> str | None:
    """Auto-detect ESP32 CYD USB-Serial port (CH340 / CH9102 / CP210x / FTDI / ESP32) on any COM number."""
    try:
        import serial.tools.list_ports as lp  # type: ignore

        for p in lp.comports():
            hwid = (p.hwid or "").upper()
            desc = (p.description or "").upper()
            if (
                "1A86:7523" in hwid
                or "1A86:55D4" in hwid
                or "10C4:EA60" in hwid
                or "0403:6001" in hwid
                or "303A:1001" in hwid
                or "CH340" in desc
                or "CH9102" in desc
                or "CP210" in desc
                or "USB-SERIAL" in desc
            ):
                return p.device
    except Exception:
        pass
    return None


def resolve_gear(title: str, cwd: str, job: str, aksesuar_path: Path = DEFAULT_AKSESUAR_PATH) -> dict[str, str]:
    """Match Clawd accessories from optional local aksesuar.json (first match per slot)."""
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
    """Tracks live Claude Code & Antigravity sessions, step history, and 'done' transitions."""

    def __init__(self, durum_dir: Path):
        self.durum_dir = durum_dir
        self.durum_dirs: list[Path] = []
        for d in [durum_dir, *resolve_durum_dirs()]:
            if d not in self.durum_dirs:
                self.durum_dirs.append(d)
        self.titles = DesktopTitleCache()
        self._prev_status: dict[str, str] = {}
        self._steps: dict[str, list[dict[str, Any]]] = {}
        self._last_sig: dict[str, tuple[str, str]] = {}
        self._done_id = 0
        self._done_payload: dict[str, Any] | None = None
        self._done_until = 0.0
        self._seen_stop_ts: dict[str, float] = {}
        self._agy_live_seen: dict[str, tuple[float, float]] = {}  # conv_id -> (start_ts, last_mtime)
        self._last_ai_scan = 0.0
        self._open_ai_wins: list[tuple[str, str]] = []
        self.t3_tracker = T3CodeTracker()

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

    def _get_open_ai_windows(self, now: float) -> list[tuple[str, str]]:
        if now - self._last_ai_scan >= 2.0:
            self._last_ai_scan = now
            try:
                self._open_ai_wins = detect_open_ai_windows()
            except Exception:
                self._open_ai_wins = []
        return self._open_ai_wins

    def read(self, fg_app: str = "", fg_title: str = "") -> dict[str, Any]:
        now = time.time()
        title_map = self.titles.get_map()
        sessions: list[dict[str, Any]] = []
        attention: dict[str, Any] | None = None
        live: dict[str, Any] | None = None

        all_files: list[Path] = []
        for ddir in self.durum_dirs:
            if ddir.is_dir():
                all_files.extend(ddir.glob("*.json"))
        files = sorted(all_files, key=lambda p: p.stat().st_mtime, reverse=True)

        seen_sids: set[str] = set()
        seen_agy_convs: set[str] = set()
        for fp in files[:24]:
            try:
                d = json.loads(fp.read_text(encoding="utf-8"))
                sid = fp.stem
                if sid in seen_sids:
                    continue
                seen_sids.add(sid)
                cat = str(d.get("kategori") or d.get("durum") or "bosta").lower()
                if cat == "cikis":
                    continue

                ts = float(d.get("zaman") or fp.stat().st_mtime)
                age_sec = max(0, int(now - ts))
                if age_sec > 3600 * 6:
                    continue

                app_id = str(d.get("app") or ("antigravity" if sid.startswith("agy_") else "claude")).lower()
                if sid.startswith("agy_") and age_sec <= 600:
                    seen_agy_convs.add(sid[4:])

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
                        "app": app_id,
                        "project": label,
                        "meta": f"{_tool_display(app_id)} · {self._fmt_dur(elapsed_sec)}",
                    }
                    self._done_until = now + 7.0
                self._prev_status[sid] = st

                gear = resolve_gear(label, cwd_str, cat) if app_id == "claude" else {"job": cat}
                step_count = len(self._steps.get(sid, []))
                tool_disp = _tool_display(app_id)
                sessions.append({
                    "name": label,
                    "tool": tool_disp,
                    "app": app_id,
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
                    "_app": app_id,
                    "_elapsed": self._fmt_elapsed(elapsed_sec),
                })

                if st == "waiting" and attention is None:
                    attention = {
                        "app": app_id,
                        "title": f"{label} onay bekliyor",
                        "cmd": tool,
                        "meta": f"{tool_disp} · {ago}",
                    }

                if len(sessions) >= 6:
                    break
            except Exception:
                continue

        # Zero-config Antigravity live fallback via brain transcript activity
        open_wins = self._get_open_ai_windows(now)
        agy_win_title = next((t for a, t in open_wins if a == "antigravity"), "")
        if agy_win_title:
            agy_win_title = agy_win_title.replace(" - Antigravity", "").replace("Antigravity - ", "").strip()
        brain_dir = Path.home() / ".gemini" / "antigravity" / "brain"
        if brain_dir.is_dir() and len(sessions) < 6:
            t_files = sorted(
                brain_dir.glob("*/.system_generated/logs/transcript.jsonl"),
                key=lambda p: p.stat().st_mtime,
                reverse=True,
            )
            for tf in t_files[:3]:
                try:
                    conv_id = tf.parent.parent.parent.name
                    if conv_id in seen_agy_convs:
                        continue
                    mtime = tf.stat().st_mtime
                    age_sec = max(0, int(now - mtime))
                    if age_sec > 900:
                        continue
                    sid = f"agy_live_{conv_id}"
                    is_active = age_sec <= 15
                    prev_entry = self._agy_live_seen.get(conv_id)
                    if is_active:
                        start_ts = prev_entry[0] if prev_entry else now
                        self._agy_live_seen[conv_id] = (start_ts, mtime)
                        st, st_lbl = "working", "Çalışıyor"
                    else:
                        start_ts = prev_entry[0] if prev_entry else mtime
                        if self._prev_status.get(sid) == "working" and age_sec <= 25:
                            self._done_id += 1
                            self._done_payload = {
                                "id": self._done_id,
                                "app": "antigravity",
                                "project": _clean_text(agy_win_title or "Antigravity", 36),
                                "meta": f"Antigravity · {self._fmt_dur(int(now - start_ts))}",
                            }
                            self._done_until = now + 7.0
                        st, st_lbl = "idle", "Hazır"
                    self._prev_status[sid] = st
                    lbl = _clean_text(agy_win_title or f"AGY {conv_id[:6]}", 36)
                    ago = "şimdi" if age_sec < 60 else f"{age_sec // 60} dk"
                    el_sec = max(0, int(now - start_ts))
                    sessions.append({
                        "name": lbl,
                        "tool": "Antigravity",
                        "app": "antigravity",
                        "status": st,
                        "status_label": st_lbl,
                        "ago": ago,
                        "prompt": lbl,
                        "stats": [[self._fmt_dur(el_sec), "SÜRE"], ["1", "OTURUM"]],
                        "last": f"Antigravity · {st_lbl}",
                        "_gear": {"job": "kod"},
                        "_sid": sid,
                        "_tag": "RUN",
                        "_tool": "Antigravity",
                        "_app": "antigravity",
                        "_elapsed": self._fmt_elapsed(el_sec),
                    })
                except Exception:
                    continue

        # T3 Code live conversations & turn-completion alerts (read-only SQLite)
        t3_sessions, t3_done_events = self.t3_tracker.poll(now)
        for tev in t3_done_events:
            self._done_id += 1
            self._done_payload = {
                "id": self._done_id,
                "app": "t3code",
                "project": _clean_text(str(tev.get("project") or "T3 Code"), 36),
                "meta": f"T3 Code · {self._fmt_dur(int(tev.get('dur_sec') or 1))}",
            }
            self._done_until = now + 8.0
            print(f"[t3code] yazisma bitti -> {self._done_payload['project']} ({self._done_payload['meta']})")

        for ts_item in t3_sessions:
            if len(sessions) >= 6:
                break
            t_age = int(ts_item.get("age_sec") or 0)
            t_el = int(ts_item.get("elapsed_sec") or 0)
            t_ago = "şimdi" if t_age < 60 else (f"{t_age // 60} dk" if t_age < 3600 else f"{t_age // 3600} sa")
            t_lbl = _clean_text(str(ts_item.get("title") or "T3 Code"), 36)
            t_st = str(ts_item.get("status") or "idle")
            t_st_lbl = str(ts_item.get("status_label") or "Hazır")
            t_prov = str(ts_item.get("provider") or "t3code")
            sessions.append({
                "name": t_lbl,
                "tool": "T3 Code",
                "app": "t3code",
                "status": t_st,
                "status_label": t_st_lbl,
                "ago": t_ago,
                "prompt": t_lbl,
                "stats": [
                    [self._fmt_dur(t_el), "SÜRE"],
                    [t_prov[:10].upper(), "MODEL"],
                ],
                "last": f"T3 Code · {t_st_lbl}",
                "_gear": {"job": "kod"},
                "_sid": f"t3_{ts_item.get('thread_id', '')[:12]}",
                "_tag": "RUN",
                "_tool": f"T3 ({t_prov[:12]})",
                "_app": "t3code",
                "_elapsed": self._fmt_elapsed(t_el),
            })
            if t_st == "waiting" and attention is None:
                attention = {
                    "app": "t3code",
                    "title": f"{t_lbl} onay bekliyor",
                    "cmd": str(ts_item.get("pending_kind") or "T3 Code"),
                    "meta": f"T3 Code · {t_ago}",
                }

        fg_ai = _detect_fg_ai(fg_app, fg_title)
        win_ai = open_wins[0][0] if open_wins else ""

        working = [s for s in sessions if s["status"] == "working"]
        waiting = [s for s in sessions if s["status"] == "waiting"]
        primary_mode = "idle"
        home_app = fg_ai or win_ai or "claude"
        home_title = "Boşta"
        home_project = "Clawd hazır"
        home_sub = "Aktif oturum yok"
        home_gear: dict[str, str] = {}

        if waiting:
            w0 = waiting[0]
            primary_mode = "waiting"
            home_app = w0["_app"]
            home_title = "Onay bekliyor"
            home_project = w0["name"]
            home_sub = f"+{len(waiting) - 1} onay daha" if len(waiting) > 1 else "Bilgisayara bak"
            home_gear = w0["_gear"]
        elif working:
            w0 = working[0]
            primary_mode = "working"
            home_app = fg_ai or w0["_app"]
            home_title = w0["status_label"]
            home_project = _clean_text(fg_title, 36) if (fg_ai in ("video", "design", "browser", "t3code", "codex", "gemini") and fg_title) else w0["name"]
            home_sub = f"{_tool_display(home_app)} · {w0['tool']}" if (fg_ai and fg_ai != w0["_app"]) else (f"+{len(working) - 1} iş daha" if len(working) > 1 else f"{w0['tool']} aktif")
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
                "meta": f"{w0['tool']} · {w0['status_label']}",
                "tag": w0["_tag"],
                "target": w0["_tool"] or w0["name"],
                "desc": w0["status_label"],
                "steps": steps_out,
                "todo_done": 0,
                "todo_total": 0,
            }
        elif fg_ai in ("video", "design", "browser", "t3code", "codex", "gemini", "antigravity", "claude", "cursor", "chatgpt"):
            primary_mode = "idle"
            home_app = fg_ai
            home_title = "Aktif"
            clean_fg = (
                (fg_title or "")
                .replace(" - Antigravity", "").replace("Antigravity - ", "")
                .replace(" - Google Chrome", "").replace(" - Microsoft Edge", "")
                .strip()
            )
            home_project = _clean_text(clean_fg or _tool_display(fg_ai), 36)
            home_sub = f"{_tool_display(fg_ai)} aktif"
        elif sessions:
            s0 = sessions[0]
            primary_mode = "idle"
            home_app = s0["_app"]
            home_title = "Boşta"
            home_project = _clean_text(agy_win_title, 36) if (s0["_app"] == "antigravity" and agy_win_title) else s0["name"]
            home_sub = f"{_tool_display(home_app)} · {len(sessions)} oturum"
            home_gear = s0["_gear"]
        elif open_wins:
            app_w, title_w = open_wins[0]
            primary_mode = "idle"
            home_app = app_w
            home_title = "Açık"
            clean_w = title_w.replace(" - Antigravity", "").replace("Antigravity - ", "").strip()
            home_project = _clean_text(clean_w or _tool_display(home_app), 36)
            home_sub = f"{_tool_display(home_app)} hazır"

        done_out = self._done_payload if (self._done_payload and now < self._done_until) else None
        clean_sessions = [{k: v for k, v in s.items() if not k.startswith("_")} for s in sessions]

        return {
            "mode": primary_mode,
            "home": {
                "app": home_app,
                "title": home_title,
                "project": home_project,
                "sub": home_sub,
                "gear": home_gear,
            },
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
        self._port_name = ""
        self._connected_at = 0.0
        self._last_rx_ts = 0.0
        self._last_port_check = 0.0
        self._last_open_try = 0.0
        self._lock = threading.RLock()

    def _close_serial(self):
        with self._lock:
            was = bool(self._ser)
            try:
                if self._ser:
                    self._ser.close()
            except Exception:
                pass
            self._ser = None
            if was and self._port_name:
                print(f"[usb] Baglanti kesildi ({self._port_name}), yeniden bekleniyor...")
            self._port_name = ""

    def _ensure_serial(self):
        with self._lock:
            if not self.port and not self.auto_usb:
                return None
            if self._ser and self._ser.is_open:
                return self._ser
            now = time.time()
            if now - self._last_open_try < 0.4:
                return None
            self._last_open_try = now
            target_port = self.port or detect_cyd_port()
            if not target_port:
                return None
            import serial  # type: ignore

            try:
                ser = serial.Serial()
                ser.port = target_port
                ser.baudrate = self.baud
                ser.timeout = 0.05
                ser.write_timeout = 0.35
                ser.rtscts = False
                ser.dsrdtr = False
                ser.dtr = False
                ser.rts = False
                ser.open()
                time.sleep(0.18)
                try:
                    ser.reset_input_buffer()
                    ser.reset_output_buffer()
                except Exception:
                    pass
                self._ser = ser
                self._port_name = target_port
                self._connected_at = time.time()
                self._last_rx_ts = self._connected_at
                self._last_port_check = self._connected_at
                print(f"[usb] CYD baglandi -> {target_port} ({self.baud} baud)")
                return self._ser
            except Exception:
                self._close_serial()
                return None

    def check_health(self) -> bool:
        """Verify USB port still exists & isn't a stale CH340 handle; auto-connect if unplugged & replugged."""
        if not self.port and not self.auto_usb:
            return bool(self.host)
        with self._lock:
            now = time.time()
            if self._ser and self._ser.is_open:
                if now - self._last_port_check >= 1.2:
                    self._last_port_check = now
                    try:
                        import serial.tools.list_ports as lp  # type: ignore

                        present = {p.device for p in lp.comports()}
                        if self._port_name and self._port_name not in present:
                            self._close_serial()
                            return False
                    except Exception:
                        pass
                if (now - self._connected_at > 6.5) and (now - self._last_rx_ts > 6.5):
                    self._close_serial()
                    return False
                return True
            return bool(self._ensure_serial())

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
                    if raw:
                        self._last_rx_ts = time.time()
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
                    ser.flush()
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

    def send_color(self, r: int, g: int, b: int) -> bool:
        if not (self.port or self.auto_usb):
            return False
        with self._lock:
            try:
                if not (self._ser and self._ser.is_open):
                    return False
                line = f"COL:{r & 0xFF:02X}{g & 0xFF:02X}{b & 0xFF:02X}\n".encode("ascii")
                self._ser.write(line)
                self._ser.flush()
                return True
            except Exception:
                self._close_serial()
                return False

    def send_qr(self, text: str) -> bool:
        clean = " ".join(str(text or "").split())
        raw_bytes = clean.encode("utf-8", errors="ignore")[:220]
        if not raw_bytes:
            return False
        if self.port or self.auto_usb:
            with self._lock:
                try:
                    ser = self._ensure_serial()
                    if not ser:
                        return False
                    ser.write(b"QRT:" + raw_bytes + b"\n")
                    ser.flush()
                    return True
                except Exception:
                    self._close_serial()
                    return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/qr",
                    data=raw_bytes,
                    headers={"Content-Type": "text/plain; charset=utf-8"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=2) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] qr err: {e}")
                return False
        return False

    def send_picture(self, stream: str, jpg: bytes):
        packet = b"JPG" + stream[0].encode() + b":" + base64.b64encode(jpg) + b"\n"
        if len(packet) >= 24576:
            return
        with self._lock:
            if self._ser and self._ser.is_open:
                self._ser.write(packet)
                self._ser.flush()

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

    def send_logo(self, slot: int, rgb565_bytes: bytes) -> bool:
        if slot not in (0, 1) or not rgb565_bytes:
            return False
        prefix = b"LOGO1:" if slot == 0 else b"LOGO2:"
        if self.port or self.auto_usb:
            with self._lock:
                try:
                    ser = self._ensure_serial()
                    if not ser:
                        return False
                    b64 = base64.b64encode(rgb565_bytes)
                    ser.write(prefix + b64 + b"\n")
                    return True
                except Exception:
                    self._close_serial()
                    return False
        if self.host:
            try:
                b64 = base64.b64encode(rgb565_bytes)
                req = urllib.request.Request(
                    f"http://{self.host}/logo{slot + 1}",
                    data=b64,
                    headers={"Content-Type": "text/plain"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=4) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] logo{slot + 1} err: {e}")
                return False
        return False

    def send_macro_img(self, bank: int, btn: int, blob: bytes | None) -> bool:
        if bank not in (0, 1) or not (0 <= btn < 12):
            return False
        payload_b64 = b"CLR" if blob is None else base64.b64encode(blob)
        if self.port or self.auto_usb:
            with self._lock:
                try:
                    ser = self._ensure_serial()
                    if not ser:
                        return False
                    ser.write(f"MIMG:{bank}:{btn}:".encode("ascii") + payload_b64 + b"\n")
                    return True
                except Exception:
                    self._close_serial()
                    return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/mimg?b={bank}&i={btn}",
                    data=payload_b64,
                    headers={"Content-Type": "text/plain"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=4) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] mimg err: {e}")
                return False
        return False


def main() -> int:
    ap = argparse.ArgumentParser(description="Clawd Ekran PC Bridge")
    ap.add_argument("--host", default=None, help="ESP32 Wi-Fi IP or hostname (e.g. clawdpad.local)")
    ap.add_argument("--port", default=None, help="Specific USB COM port (e.g. COM9)")
    ap.add_argument("--auto", action="store_true", help="Auto-detect CYD USB port & auto-reconnect")
    ap.add_argument("--durum-dir", default=str(DEFAULT_DURUM_DIR))
    ap.add_argument("--test-once", action="store_true", help="Print one JSON snapshot and exit")
    ap.add_argument("--no-studio", action="store_true", help="Disable Clawd Ekran Studio web server")
    ap.add_argument("--open-studio", action="store_true", help="Open Clawd Ekran Studio in default browser")
    ap.add_argument("--no-tray", action="store_true", help="Disable Windows system tray icon")
    args = ap.parse_args()

    user_cfg = UserConfig(DATA_DIR / "config_user.json")
    tg_mgr = TelegramManager(DATA_DIR)
    manual_path = DATA_DIR / "limits_manual.json"
    quotas = QuotaCache(manual_path)
    agenda = AgendaLoader(
        DATA_DIR / "agenda_cache.json",
        DATA_DIR / "calendar_config.json",
    )
    tracker = SessionTracker(Path(args.durum_dir))
    pcmon = PCMonitor()
    exports_mgr = ExportsManager(tg_mgr=tg_mgr)
    clip_mgr = ClipboardManager(get_pinned=lambda: user_cfg.get_copy().get("pinned_snippets", []))
    downloads_mgr = DownloadsManager(tg_mgr=tg_mgr)
    color_mgr = ColorPickerManager()
    cfg_init = user_cfg.get_copy()
    w_cfg = cfg_init["weather"]
    weather_fetcher = WeatherFetcher(city=w_cfg["city"], lat=w_cfg["lat"], lon=w_cfg["lon"])
    market_mgr = MarketManager(cfg_init.get("market"))
    news_mgr = NewsManager()
    sports_mgr = SportsManager(cfg_init.get("sports"))
    radar_mgr = FlightRadarManager(cfg_init.get("radar"), poll_sec=15.0)
    quake_mgr = QuakeManager(min_mag=float((cfg_init.get("quake") or {}).get("min_mag", 3.5)), poll_sec=60.0)
    cargo_mgr = CargoManager(initial_items=cfg_init.get("cargo"), poll_sec=180.0)
    macro_media = MacroMediaStore(DATA_DIR / "macro_media")
    task_mgr = TaskManagerMonitor()
    task_mgr.snapshot(limit=8)  # prime CPU baseline deltas
    voice_rec = VoiceNoteRecorder(get_out_dir=lambda: Path(user_cfg.get_copy()["voice_dir"]))
    lyrics = LyricsFetcher()
    edit_timer = EditTimer(DATA_DIR / "edit_timer.json")
    ss_sender = ScreenshotSender(out_dir=BRIDGE_DIR.parent / "screenshots", tg_mgr=tg_mgr)
    screen_rec = ScreenRecorder(tg_mgr=tg_mgr)

    if args.test_once:
        market_mgr.refresh_once()
        news_mgr.refresh_once()
        sports_mgr.refresh_once()
        radar_mgr.refresh_sync()
        quake_mgr.refresh_sync()
        cargo_mgr.refresh_sync()
        time.sleep(0.25)
        snap = pcmon.snapshot()
        cs = tracker.read(fg_app=snap["fg_app"], fg_title=snap.get("fg_title", ""))
        media = poll_media()
        cfg_snap = user_cfg.get_copy()
        wall = display_time(cfg_snap)
        agenda_rows, agenda_alert = agenda.get_upcoming(now=wall)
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
        cfg_snap = user_cfg.get_copy()
        cur_lang = cfg_snap.get("lang", "tr")
        macro_p1 = get_active_macro_payload(user_cfg, snap["fg_app"])
        cap_stat = screen_rec.status()
        cap_rect = resolve_capture_rect(cfg_snap.get("capture_monitor", "1"))
        cap_stat["mon"] = cap_rect["id"]
        cap_stat["mon_lbl"] = cap_rect["short"]
        cap_stat["mon_cnt"] = cap_rect["count"]
        payload = {
            "v": 15,
            "lang": cur_lang,
            "orientation": cfg_snap.get("orientation", "landscape"),
            "cyd_bright": cfg_snap.get("cyd_bright", 100),
            "ui_theme": cfg_snap.get("ui_theme", 0),
            "ai_alert_level": cfg_snap.get("ai_alert_level", 1),
            "clock": format_tr_datetime(cur_lang, wall),
            "time": wall.strftime("%H:%M"),
            "dt": format_dt_payload(wall),
            "weather": weather_fetcher.get_payload(force=True),
            "color": color_mgr.get_payload(),
            "mode": cs["mode"],
            "home": cs["home"],
            "limits": quotas.get_limits(force=True),
            "antigravity": ag_live,
            "agenda": agenda_rows,
            "agenda_alert": agenda_alert,
            "pc": snap["pc"],
            "timer": edit_timer.poll(snap["fg_app"]),
            "ss_busy": ss_sender.busy,
            "capture": cap_stat,
            "render": snap["render"],
            "render_done": snap["render_done"],
            "mic": snap["mic"],
            "mic_muted": bool(is_mic_muted()),
            "sys_stat": {
                "vol": get_master_volume(),
                "bright": get_brightness(),
                "audio": get_default_audio_short_name(),
                "mic_muted": bool(is_mic_muted()),
                "dnd": bool(is_dnd_active()),
                "night": bool(is_night_light_on()),
            },
            "led": cfg_snap.get("led", {}),
            "grading": snap["grading"],
            "macros": macro_p1,
            "macros2": get_active_macro_2_payload(user_cfg, macro_p1["page"]),
            "screen_order": [s["id"] for s in cfg_snap.get("screens", []) if s.get("enabled")],
            "checklist": cfg_snap.get("checklist", {}),
            "exports": exports_mgr.get_payload(),
            "downloads": downloads_mgr.get_payload(),
            "market": market_mgr.get_payload(),
            "news": news_mgr.get_payload(),
            "sports": sports_mgr.get_payload(),
            "radar": radar_mgr.get_device_payload(max_planes=16),
            "quake": quake_mgr.get_device_payload(limit=6),
            "cargo": cargo_mgr.get_device_payload(max_items=8),
            "tasks": task_mgr.snapshot(limit=8),
            "sign_mascot": cfg_snap.get("sign_mascot", "claude"),
            "wheel": cfg_snap.get("wheel", []),
            "active_scene": "",
            "clipboard": clip_mgr.get_payload(),
            "voice": voice_rec.status(),
            "live": cs["live"],
            "music": {
                "app": media["app"],
                "title": _clean_text(media["title"], 256),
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
    from pad_media import PadMedia, Assistant
    gallery = PadMedia(transport.send_picture, user_cfg.get_copy)
    assistant = Assistant(transport.send_cmd, wake_ev.set, get_config=user_cfg.get_copy, voice_rec=voice_rec)
    screen_locked_flag = [False]
    second_weather = None
    second_location = None
    profiles = user_cfg.profiles
    applied_profile = 0
    manual_macro_until = 0.0
    studio_state = StudioState()
    voice_rec.on_change = wake_ev.set
    lyrics.on_change = wake_ev.set
    agenda.on_change = wake_ev.set
    weather_fetcher.on_change = wake_ev.set
    market_mgr.set_on_update(wake_ev.set)
    news_mgr.set_on_update(wake_ev.set)
    sports_mgr.set_on_update(wake_ev.set)
    radar_mgr.set_on_update(wake_ev.set)
    quake_mgr.set_on_update(wake_ev.set)
    cargo_mgr.set_on_update(wake_ev.set)
    market_mgr.start()
    news_mgr.start()
    sports_mgr.start()
    radar_mgr.poll_if_needed()
    quake_mgr.poll_if_needed()
    cargo_mgr.poll_if_needed()
    ss_sender.on_done = wake_ev.set
    screen_rec.on_change = wake_ev.set
    media_playing_flag = [False]
    active_ai_app = ["claude"]
    active_scene = [""]
    preview_mascot: list[Any] = ["", 0.0]
    sys_slow: dict[str, Any] = {
        "bright": get_brightness(),
        "dnd": is_dnd_active(),
        "night": is_night_light_on(),
        "ts": time.time(),
    }
    stop_all_ev = threading.Event()

    def _read_sys_stat() -> dict[str, Any]:
        now_s = time.time()
        if now_s - sys_slow["ts"] >= 6.0:
            sys_slow["bright"] = get_brightness()
            sys_slow["dnd"] = is_dnd_active()
            sys_slow["night"] = is_night_light_on()
            sys_slow["ts"] = now_s
        return {
            "vol": get_master_volume(),
            "bright": int(sys_slow["bright"]),
            "audio": get_default_audio_short_name(),
            "mic_muted": bool(is_mic_muted()),
            "dnd": bool(sys_slow["dnd"]),
            "night": bool(sys_slow["night"]),
        }

    def _set_mascot_preview(app: str) -> str:
        a = str(app or "").strip().lower()
        preview_mascot[0] = a
        preview_mascot[1] = (time.time() + 15.0) if a else 0.0
        cmd_q.put("home")
        wake_ev.set()
        return a or "live"

    def _toggle_voice() -> str:
        res = voice_rec.toggle()
        wake_ev.set()
        return res

    def _trigger_ss() -> bool:
        mon = user_cfg.get_copy().get("capture_monitor", "1")
        ok = ss_sender.trigger(monitor_sel=mon)
        wake_ev.set()
        return ok

    def _run_sys_action(action: str) -> str:
        msg = ""
        if action == "audio_next":
            _ok, msg = cycle_audio_output()
        elif action == "mic_mute":
            _ok, _muted, msg = toggle_mic_mute()
        elif action == "vol_up_5":
            _ok, _v, msg = step_master_volume(+5)
        elif action == "vol_down_5":
            _ok, _v, msg = step_master_volume(-5)
        elif action == "bright_up_5":
            ok_b, new_b, msg = step_brightness(+5)
            if ok_b and new_b >= 0:
                sys_slow["bright"] = new_b
        elif action == "bright_down_5":
            ok_b, new_b, msg = step_brightness(-5)
            if ok_b and new_b >= 0:
                sys_slow["bright"] = new_b
        elif action == "bright_set_60":
            ok_b, new_b, msg = set_brightness(60)
            if ok_b and new_b >= 0:
                sys_slow["bright"] = new_b
        elif action == "bright_set_100":
            ok_b, new_b, msg = set_brightness(100)
            if ok_b and new_b >= 0:
                sys_slow["bright"] = new_b
        elif action == "lock_pc":
            _ok, msg = lock_workstation()
        elif action == "dnd_toggle":
            _ok, dnd_on, msg = toggle_dnd()
            sys_slow["dnd"] = dnd_on
        elif action == "night_light":
            _ok, nl_on, msg = toggle_night_light()
            sys_slow["night"] = nl_on
        elif action == "pomo_toggle":
            cmd_q.put("pomo_toggle")
            msg = "Pomodoro"
        elif action == "capture_mon":
            cur = user_cfg.get_copy().get("capture_monitor", "1")
            rect = cycle_monitor_selection(cur)
            user_cfg.set_capture_monitor(rect["id"])
            msg = f"Monitör: {rect['short']}" if rect["count"] > 1 else "Tek monitör"
        if msg:
            cmd_q.put("toast:" + _fold_tr(msg)[:28])
        wake_ev.set()
        return msg or action

    def _trigger_sys_action_async(action: str) -> str:
        if action in ("bright_up_5", "bright_down_5", "bright_set_60", "bright_set_100", "audio_next"):
            threading.Thread(target=_run_sys_action, args=(action,), daemon=True).start()
            return action
        return _run_sys_action(action)

    def _run_scene(scene_id: str) -> str:
        sid = str(scene_id or "").strip().lower()
        if sid not in ("edit", "design", "focus", "night"):
            return ""
        cfg = user_cfg.get_copy()
        toast_msg = sid

        def _find_page(kws: tuple[str, ...]) -> int | None:
            for i, p in enumerate(cfg.get("macro_pages", [])):
                nm = (p.get("name") or "").lower()
                if any(k in nm for k in kws):
                    return i
            return None

        if sid == "edit":
            if not sys_slow["dnd"]:
                _ok, sys_slow["dnd"], _ = toggle_dnd()
            if cfg["led"]["mode"] != "off":
                cfg["led"] = {"mode": "d65", "color": "#FFF3D6", "brightness": 85}
            idx = _find_page(("premiere", "resolve", "after"))
            if idx is not None:
                cfg["active_macro_page"] = idx
            toast_msg = "Sahne: Kurgu Modu"
        elif sid == "design":
            if not sys_slow["dnd"]:
                _ok, sys_slow["dnd"], _ = toggle_dnd()
            if cfg["led"]["mode"] != "off":
                cfg["led"] = {"mode": "d65", "color": "#38BDF8", "brightness": 85}
            idx = _find_page(("photoshop", "illustrator", "figma"))
            if idx is not None:
                cfg["active_macro_page"] = idx
            toast_msg = "Sahne: Tasarim Modu"
        elif sid == "focus":
            if not sys_slow["dnd"]:
                _ok, sys_slow["dnd"], _ = toggle_dnd()
            if cfg["led"]["mode"] != "off":
                cfg["led"] = {"mode": "cyber", "color": "#A78BFA", "brightness": 75}
            cmd_q.put("pomo_start")
            toast_msg = "Sahne: Odak + Pomodoro"
        elif sid == "night":
            if not sys_slow["night"]:
                _ok, sys_slow["night"], _ = toggle_night_light()
            if sys_slow["dnd"]:
                _ok, sys_slow["dnd"], _ = toggle_dnd()
            set_master_volume(35)
            if cfg["led"]["mode"] != "off":
                cfg["led"] = {"mode": "warm", "color": "#FFB060", "brightness": 45}
            toast_msg = "Sahne: Gece & Mola"

        user_cfg.update(cfg)
        active_scene[0] = sid
        cmd_q.put("toast:" + _fold_tr(toast_msg)[:28])
        wake_ev.set()
        return sid

    def _handle_capture_action(action: str) -> str:
        mon = user_cfg.get_copy().get("capture_monitor", "1")
        if action == "ss":
            _trigger_ss()
            return "ss"
        if action == "start":
            return screen_rec.start_recording(monitor_sel=mon)
        if action == "stop_tg":
            return screen_rec.stop_and_send_telegram()
        if action == "trash":
            return screen_rec.stop_and_trash()
        if action == "cycle_mon":
            rect = cycle_monitor_selection(mon)
            user_cfg.set_capture_monitor(rect["id"])
            cmd_q.put(f"toast:Ekran: {rect['short']}")
            wake_ev.set()
            return rect["id"]
        return "unknown"

    def _quit_app() -> None:
        stop_all_ev.set()
        wake_ev.set()

    def _on_studio_cmd(cmd: str) -> None:
        if cmd == "voice_toggle":
            _toggle_voice()
        elif cmd == "ss_tg":
            _trigger_ss()
            cmd_q.put("ss_toast")
        else:
            cmd_q.put(cmd)

    def _on_studio_page(idx: int) -> None:
        nonlocal manual_macro_until
        user_cfg.set_active_page(idx)
        manual_macro_until = time.time() + 45.0
        wake_ev.set()

    def _on_studio_page2(idx: int, from_m1: int | None = None) -> None:
        user_cfg.set_active_page_2(idx, from_m1=from_m1)
        wake_ev.set()

    def _on_weather_update(city: str, lat: float, lon: float) -> None:
        weather_fetcher.set_location(city, lat, lon)
        wake_ev.set()

    hotkeys = HotkeyListener(on_cmd=_on_studio_cmd)
    hotkeys.start()

    tray = None
    if not args.no_tray:
        tray = TrayIcon(on_quit=_quit_app)
        tray.start()

    # Dedicated zero-latency command sender thread (bypasses main loop sleeps/snapshots)
    stop_bg = threading.Event()

    def _cmd_tx_worker() -> None:
        while not stop_bg.is_set():
            try:
                cmd = cmd_q.get(timeout=0.25)
            except queue.Empty:
                continue
            ok = transport.send_cmd(cmd)
            print(f"[hotkey] {cmd} -> {'OK' if ok else 'FAIL'}")

    threading.Thread(target=_cmd_tx_worker, name="clawd-cmd-tx", daemon=True).start()

    # Background 15 Hz WASAPI audio peak streamer (ESP32 applies ONLY when on SCR_MUSIC)
    def _beat_worker() -> None:
        meter = AudioPeakMeter()
        while not stop_bg.is_set():
            if media_playing_flag[0] and transport.is_serial_connected():
                transport.send_beat(meter.get_level())
            time.sleep(0.065)

    threading.Thread(target=_beat_worker, name="clawd-beat", daemon=True).start()

    # Lightweight 10 Hz live cursor pixel streamer (COL:RRGGBB) when unlocked & changed
    def _color_worker() -> None:
        last_sent: tuple[int, int, int] | None = None
        while not stop_bg.is_set():
            if transport.is_serial_connected() and not color_mgr._locked:
                rgb = color_mgr.poll()
                if rgb != last_sent:
                    if transport.send_color(*rgb):
                        last_sent = rgb
            time.sleep(0.095)

    threading.Thread(target=_color_worker, name="clawd-color", daemon=True).start()

    studio_srv = None
    if not args.no_studio:
        studio_srv = start_studio_server(
            user_cfg=user_cfg,
            live_state=studio_state,
            on_cmd=_on_studio_cmd,
            on_wake=wake_ev.set,
            on_macro_page=_on_studio_page,
            on_macro_page2=_on_studio_page2,
            on_voice_toggle=_toggle_voice,
            on_agenda_sync=lambda: agenda.sync_daily_if_needed(force=True),
            on_ss_tg=_trigger_ss,
            on_weather_change=_on_weather_update,
            on_capture=_handle_capture_action,
            on_sys_action=_trigger_sys_action_async,
            on_mascot_preview=_set_mascot_preview,
            on_scene=lambda s: (threading.Thread(target=_run_scene, args=(s,), daemon=True).start(), s)[1],
            agenda_loader=agenda,
            market_mgr=market_mgr,
            sports_mgr=sports_mgr,
            radar_mgr=radar_mgr,
            quake_mgr=quake_mgr,
            cargo_mgr=cargo_mgr,
            macro_media=macro_media,
            task_mgr=task_mgr,
            tg_mgr=tg_mgr,
            on_quit=_quit_app,
        )
        if studio_srv and args.open_studio:
            webbrowser.open(f"http://{STUDIO_HOST}:{STUDIO_PORT}")

    target = f"USB {args.port}" if args.port else ("USB OTO-ALGI" if use_auto else f"Wi-Fi http://{args.host}")
    print(f"ClawdPad Koprusu basladi -> {target}")
    print("Kisayollar: Ctrl+Shift+Alt + Sag/Sol/Yukari/Asagi | D P G E B R Y V A M K J O U Z N I Q 1 2 3 C S F L W T H X")

    last_art_hash = ""
    last_logo_hashes = ["", ""]
    last_mimg_hashes: dict[tuple[int, int], str] = {}
    was_connected = False
    last_push = 0.0
    last_payload: dict[str, Any] | None = None
    last_media: dict[str, Any] | None = None
    last_media_ts = 0.0
    last_lyr_sent: dict[str, Any] | None = None
    last_fast_lyr_check = 0.0
    current_fg_app = ""
    try:
        while not stop_all_ev.is_set():
            connected = transport.check_health() if (args.port or use_auto) else True
            if connected != was_connected:
                if connected:
                    if args.port or use_auto:
                        cmd_q.put("usb_only")
                    last_art_hash = ""
                    last_logo_hashes = ["", ""]
                    last_mimg_hashes.clear()
                    wake_ev.set()
                    if tray:
                        tray.set_tooltip(f"ClawdPad · {transport._port_name or 'Bağlı'}")
                else:
                    profiles.current = ""
                    profiles.sign = None
                    profiles.modern = False
                    gallery.select("")
                    media_playing_flag[0] = False
                    studio_state.update(
                        connected=False,
                        port="",
                        fg_app=current_fg_app,
                        pc=studio_state.snapshot().get("pc") or {},
                        active_macro_page=0,
                    )
                    if tray:
                        tray.set_tooltip("ClawdPad · USB Bekleniyor")
            was_connected = connected

            # Low-CPU idle watch mode while waiting for USB screen to be plugged in
            if (args.port or use_auto) and not connected:
                time.sleep(0.30)
                continue

            for ev in transport.poll_events():
                etype = ev.get("ev")
                if etype == "profile_state":
                    profiles.modern = True
                    profiles.current = str(ev.get("page") or "")
                    profiles.sign = int(ev.get("sign") or 0)
                    if "locked" in ev:
                        screen_locked_flag[0] = bool(ev.get("locked"))
                elif etype == "set_orient":
                    orient_v = user_cfg.set_orientation(str(ev.get("orient") or "landscape"))
                    wake_ev.set()
                    print(f"[orient] yon -> {orient_v}")
                elif etype == "set_cyd_bright":
                    bl_v = user_cfg.set_cyd_bright(int(ev.get("v", 100)))
                    wake_ev.set()
                    print(f"[cyd] parlaklik -> %{bl_v}")
                elif etype == "set_ui_theme":
                    th_v = user_cfg.set_ui_theme(int(ev.get("v", 0)))
                    wake_ev.set()
                    print(f"[cyd] tema -> {th_v}")
                elif etype == "set_ai_alert":
                    al_v = user_cfg.set_ai_alert_level(int(ev.get("v", 1)))
                    wake_ev.set()
                    print(f"[cyd] ai uyari seviyesi -> {al_v}")
                elif etype == "stream":
                    gallery.select(ev.get("id",""))
                elif etype == "frame_next":
                    gallery.advance.set()
                elif etype == "radio_open":
                    webbrowser.open("https://youtu.be/tRsQsTMvPNg", new=2)
                elif etype == "assistant":
                    threading.Thread(target=assistant.toggle, daemon=True).start()
                elif etype == "voice_folder":
                    try:
                        directory = Path(user_cfg.get_copy()["voice_dir"]).expanduser().resolve()
                        directory.mkdir(parents=True, exist_ok=True)
                        if directory.is_dir():
                            os.startfile(str(directory))
                    except OSError:
                        transport.send_cmd("toast:Klasör açılamadı")
                elif etype in ("media_next", "media_prev"):
                    key = 0xB0 if etype == "media_next" else 0xB1
                    ctypes.windll.user32.keybd_event(key, 0, 0, 0)
                    ctypes.windll.user32.keybd_event(key, 0, 2, 0)
                elif etype == "play_pause":
                    trigger_media_play_pause()
                    print("[screen] Play/Pause tetiklendi")
                elif etype == "macro":
                    idx = int(ev.get("id", -1))
                    lbl = execute_macro_button(
                        user_cfg, current_fg_app, idx, manual_macro_until,
                        on_ss_tg=_trigger_ss, on_sys_action=_trigger_sys_action_async,
                    )
                    if lbl:
                        print(f"[macro1] {current_fg_app or 'genel'} #{idx + 1} -> {lbl}")
                elif etype == "macro_page":
                    delta = int(ev.get("dir", 1))
                    cfg_copy = user_cfg.get_copy()
                    n_pages = max(1, len(cfg_copy["macro_pages"]))
                    cur_i = resolve_macro_page_index(cfg_copy, current_fg_app, manual_macro_until)
                    from_m1 = int(cfg_copy.get("macro2_from_m1", -1))
                    new_i = (cur_i + delta) % n_pages
                    if n_pages > 1 and from_m1 >= 0 and new_i == (from_m1 % n_pages):
                        new_i = (new_i + (1 if delta >= 0 else -1)) % n_pages
                    user_cfg.set_active_page(new_i)
                    manual_macro_until = time.time() + 45.0
                    wake_ev.set()
                    print(f"[macro1] sayfa -> {new_i + 1}/{n_pages}")
                elif etype == "macro2":
                    idx = int(ev.get("id", -1))
                    cfg_copy = user_cfg.get_copy()
                    p1_i = resolve_macro_page_index(cfg_copy, current_fg_app, manual_macro_until)
                    lbl = execute_macro_2_button(
                        user_cfg, p1_i, idx,
                        on_ss_tg=_trigger_ss, on_sys_action=_trigger_sys_action_async,
                    )
                    if lbl:
                        print(f"[macro2] #{idx + 1} -> {lbl}")
                elif etype == "macro2_page":
                    delta = int(ev.get("dir", 1))
                    cfg_copy = user_cfg.get_copy()
                    pages2 = cfg_copy.get("macro2_pages") or []
                    n2 = max(1, len(pages2))
                    cur2 = int(cfg_copy.get("active_macro_page_2", 0)) % n2
                    new2 = (cur2 + delta) % n2
                    user_cfg.set_active_page_2(new2, from_m1=-1)
                    wake_ev.set()
                    print(f"[macro2] sayfa -> {new2 + 1}/{n2}")
                elif etype == "ai_focus":
                    ok = focus_ai_window(active_ai_app[0])
                    print(f"[screen] AI penceresi ({active_ai_app[0]}) one getir -> {'OK' if ok else 'YOK'}")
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
                elif etype == "rec_start":
                    mon = user_cfg.get_copy().get("capture_monitor", "1")
                    screen_rec.start_recording(monitor_sel=mon)
                elif etype == "rec_stop_tg":
                    screen_rec.stop_and_send_telegram()
                elif etype == "rec_trash":
                    screen_rec.stop_and_trash()
                elif etype == "capture_mon":
                    _handle_capture_action("cycle_mon")
                elif etype == "vol_step":
                    _ok, _v, msg = step_master_volume(int(ev.get("d", 5)))
                    cmd_q.put("toast:" + _fold_tr(msg)[:28])
                    wake_ev.set()
                elif etype == "vol_set":
                    _ok, _v, msg = set_master_volume(int(ev.get("v", 50)))
                    wake_ev.set()
                elif etype == "bright_step":
                    d_val = int(ev.get("d", 5))
                    _trigger_sys_action_async("bright_up_5" if d_val >= 0 else "bright_down_5")
                elif etype == "mic_mute":
                    _trigger_sys_action_async("mic_mute")
                elif etype == "audio_next":
                    _trigger_sys_action_async("audio_next")
                elif etype == "dnd_toggle":
                    _trigger_sys_action_async("dnd_toggle")
                elif etype == "scene":
                    sid = str(ev.get("id") or "")
                    threading.Thread(target=_run_scene, args=(sid,), daemon=True).start()
                elif etype == "dl_scroll":
                    downloads_mgr.scroll_by(int(ev.get("dir", 1)))
                    wake_ev.set()
                elif etype == "dl_open":
                    nm = downloads_mgr.open_visible(int(ev.get("row", 0)))
                    if nm:
                        cmd_q.put("toast:Acildi: " + _fold_tr(nm)[:20])
                elif etype == "dl_tg":
                    nm = downloads_mgr.send_telegram_visible(int(ev.get("row", 0)), on_done=wake_ev.set)
                    if nm:
                        cmd_q.put("toast:TG: " + _fold_tr(nm)[:22])
                elif etype == "render_send_tg":
                    nm = downloads_mgr.send_latest_render_telegram(on_done=wake_ev.set)
                    if not nm:
                        nm = exports_mgr.resend_visible(0, on_done=wake_ev.set)
                    if nm:
                        cmd_q.put("toast:Export TG: " + _fold_tr(nm)[:17])
                    else:
                        cmd_q.put("toast:Son export bulunamadi")
                elif etype == "set_lang":
                    lg = user_cfg.set_lang(str(ev.get("lang") or "tr"))
                    wake_ev.set()
                    print(f"[lang] dil -> {lg}")
                elif etype == "market_tf":
                    tf = market_mgr.set_tf(str(ev.get("tf") or "1d"))
                    cfg_cur = user_cfg.get_copy()
                    if isinstance(cfg_cur.get("market"), dict):
                        cfg_cur["market"]["tf"] = tf
                        user_cfg.update(cfg_cur)
                    wake_ev.set()
                    print(f"[market] zaman araligi -> {tf}")
                elif etype == "market_refresh":
                    market_mgr.request_refresh()
                    wake_ev.set()
                elif etype == "news_refresh":
                    news_mgr.request_refresh()
                    wake_ev.set()
                elif etype == "sports_refresh":
                    sports_mgr.request_refresh()
                    wake_ev.set()
                elif etype == "radar_refresh":
                    radar_mgr.force_refresh()
                    wake_ev.set()
                elif etype == "quake_refresh":
                    quake_mgr.force_refresh()
                    wake_ev.set()
                elif etype == "cargo_refresh":
                    cargo_mgr.force_refresh()
                    wake_ev.set()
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
                elif etype == "clip_qr":
                    full_txt, prev = clip_mgr.get_full_visible(int(ev.get("row", 0)))
                    if full_txt:
                        ok = transport.send_qr(full_txt)
                        print(f"[clipboard] QR gonderildi -> {prev} ({'OK' if ok else 'FAIL'})")
                elif etype == "color_lock":
                    locked, hx = color_mgr.toggle_lock_and_copy()
                    wake_ev.set()
                    print(f"[color] {'kilitlendi & kopyalandi' if locked else 'canli moda dondu'} -> {hx}")
                elif etype == "color_hist":
                    hx = color_mgr.copy_history(int(ev.get("idx", 0)))
                    wake_ev.set()
                    if hx:
                        print(f"[color] gecmis kopyalandi -> {hx}")
                elif etype == "color_copy_hex":
                    hx = str(ev.get("hex") or "").strip().upper()
                    if hx:
                        write_clipboard_text(hx)
                        print(f"[color] palet kopyalandi -> {hx}")

            now = time.time()
            if wake_ev.is_set() or (now - last_push >= 1.2):
                wake_ev.clear()
                last_push = now
                snap = pcmon.snapshot()
                radar_mgr.poll_if_needed()
                quake_mgr.poll_if_needed()
                cargo_mgr.poll_if_needed()
                task_snap_studio = task_mgr.snapshot(limit=12)
                task_snap_dev = {**task_snap_studio, "apps": task_snap_studio["apps"][:8]}
                current_fg_app = snap["fg_app"]
                cs = tracker.read(fg_app=current_fg_app, fg_title=snap.get("fg_title", ""))
                if preview_mascot[0] and now < preview_mascot[1]:
                    cs["home"] = {
                        "app": preview_mascot[0],
                        "title": "Önizleme",
                        "project": _tool_display(preview_mascot[0]),
                        "sub": "Studio Maskot Testi",
                        "gear": cs["home"].get("gear") or {},
                    }
                elif preview_mascot[0] and now >= preview_mascot[1]:
                    preview_mascot[0] = ""
                active_ai_app[0] = cs["home"].get("app") or "claude"
                media = poll_media()
                media_playing_flag[0] = bool(media and media.get("playing"))
                ag_live = quotas.get_antigravity(user_cfg.get_antigravity_payload)
                v_stat = voice_rec.status()
                w_pay = weather_fetcher.get_payload()
                c_pay = color_mgr.get_payload()

                if media and media.get("art_bytes") and media["art_hash"] != last_art_hash:
                    if transport.send_art(media["art_bytes"]):
                        last_art_hash = media["art_hash"]
                        print(f"[art] yeni kapak gonderildi: {media['title']} ({last_art_hash})")

                for slot in (0, 1):
                    lb, lh = sports_mgr.get_logo(slot)
                    if lb and lh and lh != last_logo_hashes[slot]:
                        if transport.send_logo(slot, lb):
                            last_logo_hashes[slot] = lh
                            print(f"[sports] logo{slot + 1} gonderildi ({lh})")

                for bank_i, btn_i, m_file, m_disp in get_active_macro_media_specs(user_cfg, current_fg_app, manual_macro_until):
                    mkey = (bank_i, btn_i)
                    if m_file:
                        enc = macro_media.encode_for_device(m_file, m_disp)
                        if enc:
                            chash, blob = enc
                            if last_mimg_hashes.get(mkey) != chash:
                                if transport.send_macro_img(bank_i, btn_i, blob):
                                    last_mimg_hashes[mkey] = chash
                    elif last_mimg_hashes.get(mkey):
                        if transport.send_macro_img(bank_i, btn_i, None):
                            last_mimg_hashes[mkey] = ""

                with profiles.lock:
                    cfg_snap = user_cfg.get_copy()
                    revision = profiles.revision
                wall = display_time(cfg_snap)
                agenda_rows, agenda_alert = agenda.get_upcoming(now=wall)
                if second_location != cfg_snap.get("weather2"):
                    second_location = cfg_snap.get("weather2")
                    second_weather = WeatherFetcher(**second_location, on_change=wake_ev.set) if second_location else None
                cur_lang = cfg_snap.get("lang", "tr")
                macro_payload = get_active_macro_payload(user_cfg, current_fg_app, manual_macro_until)
                macro2_payload = get_active_macro_2_payload(user_cfg, macro_payload["page"])
                cap_stat = screen_rec.status()
                cap_rect = resolve_capture_rect(cfg_snap.get("capture_monitor", "1"))
                cap_stat["mon"] = cap_rect["id"]
                cap_stat["mon_lbl"] = cap_rect["short"]
                cap_stat["mon_cnt"] = cap_rect["count"]
                studio_state.update(
                    connected=connected,
                    port=(transport._ser.port if transport._ser else (args.port or args.host or "")),
                    fg_app=current_fg_app,
                    pc=snap["pc"],
                    active_macro_page=macro_payload["page"],
                    active_macro_page_2=macro2_payload["page"],
                    voice=v_stat,
                    antigravity=ag_live,
                    weather=w_pay,
                    active_ai=active_ai_app[0],
                    color=c_pay,
                    screen_locked=screen_locked_flag[0],
                    orientation=cfg_snap.get("orientation", "landscape"),
                    tasks=task_snap_studio,
                    radar=radar_mgr.get_studio_payload(max_planes=60),
                    quake=quake_mgr.get_studio_payload(limit=25),
                    cargo=cargo_mgr.get_studio_payload(),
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
                sys_stat = _read_sys_stat()
                payload = {
                    "v": 15,
                    "lang": cur_lang,
                    "orientation": cfg_snap.get("orientation", "landscape"),
                    "cyd_bright": cfg_snap.get("cyd_bright", 100),
                    "ui_theme": cfg_snap.get("ui_theme", 0),
                    "clock": format_tr_datetime(cur_lang, wall),
                    "time": wall.strftime("%H:%M"),
                    "dt": format_dt_payload(wall),
                    "weather": w_pay,
                    "weather2": second_weather.get_payload() if second_weather else None,
                    "listening": assistant.listening,
                    "assistant": assistant.get_display_payload(),
                    "color": c_pay,
                    "mode": cs["mode"],
                    "home": cs["home"],
                    "limits": quotas.get_limits(),
                    "antigravity": ag_live,
                    "agenda": agenda_rows,
                    "agenda_alert": agenda_alert,
                    "pc": snap["pc"],
                    "timer": edit_timer.poll(current_fg_app),
                    "ss_busy": ss_sender.busy,
                    "capture": cap_stat,
                    "render": snap["render"],
                    "render_done": snap["render_done"],
                    "mic": snap["mic"],
                    "mic_muted": sys_stat["mic_muted"],
                    "sys_stat": sys_stat,
                    "led": cfg_snap.get("led", {}),
                    "grading": snap["grading"],
                    "macros": macro_payload,
                    "macros2": macro2_payload,
                    "screen_order": [s["id"] for s in cfg_snap.get("screens", []) if s.get("enabled")],
                    "checklist": cfg_snap.get("checklist", {}),
                    "exports": exports_mgr.get_payload(),
                    "downloads": downloads_mgr.get_payload(),
                    "market": market_mgr.get_payload(),
                    "news": news_mgr.get_payload(),
                    "sports": sports_mgr.get_payload(),
                    "radar": radar_mgr.get_device_payload(max_planes=16),
                    "quake": quake_mgr.get_device_payload(limit=6),
                    "cargo": cargo_mgr.get_device_payload(max_items=8),
                    "tasks": task_snap_dev,
                    "sign_mascot": cfg_snap.get("sign_mascot", "claude"),
                    "sign_mode": cfg_snap["sign_mode"],
                    "sign_hidden": sum(1 << n for n in cfg_snap["hidden_signs"]),
                    "sign_extra": cfg_snap["custom_signs"],
                    "profile_rev": revision,
                    "profile_page": cfg_snap["start_screen"],
                    "profile_face": cfg_snap["face_theme"],
                    "wheel": cfg_snap.get("wheel", []),
                    "active_scene": active_scene[0],
                    "clipboard": clip_mgr.get_payload(),
                    "voice": v_stat,
                    "live": cs["live"],
                    "music": {
                        "app": media["app"],
                        "title": _clean_text(media["title"], 256),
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
                if transport.send_state(payload) and revision != applied_profile:
                    if not profiles.modern:
                        target = cfg_snap["start_screen"]
                        if target == "sign" and cfg_snap["sign_mode"] < 15:
                            target = f"sign:{cfg_snap['sign_mode']}"
                        if target == "music":
                            transport.send_cmd("home")
                        transport.send_cmd(target)
                    applied_profile = revision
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
            time.sleep(0.04)
    except KeyboardInterrupt:
        pass
    finally:
        stop_bg.set()
        market_mgr.stop()
        news_mgr.stop()
        sports_mgr.stop()
        hotkeys.stop()
        if tray:
            tray.stop()
        if studio_srv:
            studio_srv.shutdown()
        transport._close_serial()
        print("\nDurduruldu.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
