"""Automatic Creative Project Time Tracker (Premiere, AE, DaVinci, PS, AI, CapCut, VS Code).

Uses pure Win32 ctypes GetForegroundWindow + GetWindowTextW + GetLastInputInfo
to log active editing time per project for the current day into edit_timer.json.
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
from datetime import datetime
import json
from pathlib import Path
import re
import time
from typing import Any

TRACKED_APPS: dict[str, tuple[str, str]] = {
    "adobe premiere pro.exe": ("PR", "Premiere Pro"),
    "afterfx.exe":            ("AE", "After Effects"),
    "resolve.exe":            ("DR", "DaVinci Resolve"),
    "photoshop.exe":          ("PS", "Photoshop"),
    "illustrator.exe":        ("AI", "Illustrator"),
    "capcut.exe":             ("CC", "CapCut"),
    "code.exe":               ("VS", "VS Code"),
}

_u32 = ctypes.windll.user32
_k32 = ctypes.windll.kernel32


class _LASTINPUTINFO(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.UINT), ("dwTime", wintypes.DWORD)]


def _idle_seconds() -> float:
    lii = _LASTINPUTINFO(cbSize=ctypes.sizeof(_LASTINPUTINFO), dwTime=0)
    if not _u32.GetLastInputInfo(ctypes.byref(lii)):
        return 0.0
    now_ms = int(_k32.GetTickCount())
    diff_ms = (now_ms - int(lii.dwTime)) & 0xFFFFFFFF
    return diff_ms / 1000.0


def _fg_window_title() -> str:
    hwnd = _u32.GetForegroundWindow()
    if not hwnd:
        return ""
    n = _u32.GetWindowTextLengthW(hwnd)
    if n <= 0:
        return ""
    buf = ctypes.create_unicode_buffer(n + 1)
    _u32.GetWindowTextW(hwnd, buf, len(buf))
    return buf.value.strip()


def _extract_project(fg_exe: str, win_title: str) -> str:
    if not win_title:
        return TRACKED_APPS[fg_exe][1]
    t = win_title.strip()
    if fg_exe == "adobe premiere pro.exe":
        # "Adobe Premiere Pro 2025 - C:\...\Fikret_Beton.prproj *"
        t = re.sub(r"^Adobe Premiere Pro[^-]*-\s*", "", t, flags=re.I)
        t = t.rstrip(" *")
        if "\\" in t or "/" in t:
            t = Path(t).stem
    elif fg_exe == "afterfx.exe":
        t = re.sub(r"^Adobe After Effects[^-]*-\s*", "", t, flags=re.I)
        t = t.rstrip(" *")
        if "\\" in t or "/" in t:
            t = Path(t).stem
    elif fg_exe == "resolve.exe":
        t = re.sub(r"^DaVinci Resolve[^-]*-\s*", "", t, flags=re.I)
    elif fg_exe == "code.exe":
        # "main.cpp - clawd - Visual Studio Code"
        parts = [p.strip() for p in t.split(" - ") if p.strip()]
        if len(parts) >= 2 and "visual studio code" in parts[-1].lower():
            t = parts[-2]
    elif fg_exe in ("photoshop.exe", "illustrator.exe"):
        t = re.sub(r"\s*@\s*\d+%.*$", "", t)
    t = re.sub(r"\.(prproj|aep|psd|ai|drp)$", "", t, flags=re.I).strip(" -*")
    clean = "".join(ch for ch in t if ord(ch) < 0x2000).strip()
    return clean[:24] or TRACKED_APPS[fg_exe][1]


def _fmt_dur(sec: int) -> str:
    sec = max(0, int(sec))
    h = sec // 3600
    m = (sec % 3600) // 60
    if h > 0:
        return f"{h}s {m}d"
    if m > 0:
        return f"{m} dk"
    return f"{sec} sn"


class EditTimer:
    def __init__(self, state_path: Path):
        self.state_path = state_path
        self._date = datetime.now().strftime("%Y-%m-%d")
        self._totals: dict[str, dict[str, Any]] = {}  # key -> {"p": proj, "a": code, "sec": int}
        self._last_tick = time.time()
        self._last_save = 0.0
        self._cur_key = ""
        self._cur_active = False
        self._cur_app = ""
        self._cur_proj = ""
        self._load()

    def _load(self) -> None:
        try:
            d = json.loads(self.state_path.read_text(encoding="utf-8"))
            if isinstance(d, dict) and d.get("date") == self._date and isinstance(d.get("totals"), dict):
                self._totals = d["totals"]
        except Exception:
            self._totals = {}

    def _save(self, force: bool = False) -> None:
        now = time.time()
        if not force and (now - self._last_save) < 15.0:
            return
        self._last_save = now
        try:
            self.state_path.write_text(
                json.dumps({"date": self._date, "totals": self._totals}, ensure_ascii=False, indent=2),
                encoding="utf-8",
            )
        except Exception:
            pass

    def poll(self, fg_exe: str) -> dict[str, Any]:
        now = time.time()
        today_s = datetime.now().strftime("%Y-%m-%d")
        if today_s != self._date:
            self._date = today_s
            self._totals = {}

        dt = min(10.0, max(0.0, now - self._last_tick))
        self._last_tick = now

        exe = (fg_exe or "").lower()
        if exe in TRACKED_APPS and _idle_seconds() < 120.0:
            code, app_lbl = TRACKED_APPS[exe]
            proj = _extract_project(exe, _fg_window_title())
            key = f"{code}|{proj}"
            entry = self._totals.setdefault(key, {"p": proj, "a": code, "sec": 0.0})
            entry["sec"] = float(entry["sec"]) + dt
            self._cur_key = key
            self._cur_active = True
            self._cur_app = app_lbl
            self._cur_proj = proj
            self._save()
        else:
            self._cur_active = False
            self._save()

        ordered = sorted(self._totals.values(), key=lambda x: float(x.get("sec", 0)), reverse=True)
        total_today = sum(int(x.get("sec", 0)) for x in ordered)
        cur_sec = int(self._totals.get(self._cur_key, {}).get("sec", 0)) if self._cur_active else 0

        rows = [
            {"p": str(x["p"])[:20], "a": str(x["a"]), "t": _fmt_dur(int(x["sec"]))}
            for x in ordered[:3]
        ]
        return {
            "active": self._cur_active,
            "app": self._cur_app,
            "proj": self._cur_proj,
            "cur": _fmt_dur(cur_sec) if self._cur_active else (rows[0]["t"] if rows else "0 dk"),
            "today": _fmt_dur(total_today),
            "rows": rows,
        }
