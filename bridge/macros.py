"""Context-aware 6-key Editing Macro Pad & AI Window Focus for Clawd Ekran.

Pure Win32 ctypes (no third-party keyboard libraries).
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import time
from typing import Any

KEYEVENTF_KEYUP = 0x0002

VK_CONTROL = 0x11
VK_SHIFT = 0x10
VK_MENU = 0x12   # Alt
VK_LWIN = 0x5B
VK_SPACE = 0x20
VK_HOME = 0x24
VK_OEM_3 = 0xC0  # ` / ~
VK_MEDIA_PLAY_PAUSE = 0xB3
VK_MEDIA_NEXT_TRACK = 0xB0
VK_VOLUME_MUTE = 0xAD


def _vk(ch: str) -> int:
    return ord(ch.upper())


def _press_combo(*vks: int) -> None:
    u32 = ctypes.windll.user32
    for vk in vks:
        u32.keybd_event(vk, 0, 0, 0)
        time.sleep(0.015)
    for vk in reversed(vks):
        u32.keybd_event(vk, 0, KEYEVENTF_KEYUP, 0)
        time.sleep(0.01)


PROFILES: dict[str, tuple[str, list[tuple[str, tuple[int, ...]]]]] = {
    "adobe premiere pro.exe": (
        "PREMIERE",
        [
            ("Kaydet", (VK_CONTROL, _vk("S"))),
            ("Kes (C)", (_vk("C"),)),
            ("Seç (V)", (_vk("V"),)),
            ("Marker", (_vk("M"),)),
            ("Oynat", (VK_SPACE,)),
            ("Tam Ekran", (VK_OEM_3,)),
        ],
    ),
    "afterfx.exe": (
        "AFTER FX",
        [
            ("Kaydet", (VK_CONTROL, _vk("S"))),
            ("Pre-Comp", (VK_CONTROL, VK_SHIFT, _vk("C"))),
            ("Önizleme", (VK_SPACE,)),
            ("Anchor", (VK_CONTROL, VK_MENU, VK_HOME)),
            ("Katman Böl", (VK_CONTROL, VK_SHIFT, _vk("D"))),
            ("Render Kuy", (VK_CONTROL, _vk("M"))),
        ],
    ),
    "resolve.exe": (
        "DAVINCI",
        [
            ("Kaydet", (VK_CONTROL, _vk("S"))),
            ("Kes", (VK_CONTROL, _vk("B"))),
            ("Marker", (_vk("M"),)),
            ("Oynat", (VK_SPACE,)),
            ("Geri Al", (VK_CONTROL, _vk("Z"))),
            ("Tam Ekran", (VK_CONTROL, _vk("F"))),
        ],
    ),
}

DEFAULT_PROFILE: tuple[str, list[tuple[str, tuple[int, ...]]]] = (
    "GENEL",
    [
        ("Oynat/Dur", (VK_MEDIA_PLAY_PAUSE,)),
        ("Sonraki", (VK_MEDIA_NEXT_TRACK,)),
        ("Sessiz", (VK_VOLUME_MUTE,)),
        ("Ekran Al", (VK_LWIN, VK_SHIFT, _vk("S"))),
        ("Kaydet", (VK_CONTROL, _vk("S"))),
        ("Geri Al", (VK_CONTROL, _vk("Z"))),
    ],
)


def get_macro_profile(fg_app: str) -> dict[str, Any]:
    name, buttons = PROFILES.get(fg_app, DEFAULT_PROFILE)
    return {"app": name, "keys": [b[0] for b in buttons]}


def execute_macro(fg_app: str, idx: int) -> str:
    _name, buttons = PROFILES.get(fg_app, DEFAULT_PROFILE)
    if idx < 0 or idx >= len(buttons):
        return ""
    label, combo = buttons[idx]
    _press_combo(*combo)
    return label


def focus_ai_window() -> bool:
    """Find visible Claude or Antigravity window and bring it to foreground."""
    u32 = ctypes.windll.user32
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)
    found: list[int] = []

    def _cb(hwnd: int, _lparam: int) -> bool:
        if not u32.IsWindowVisible(hwnd):
            return True
        length = u32.GetWindowTextLengthW(hwnd)
        if length <= 0:
            return True
        buf = ctypes.create_unicode_buffer(length + 1)
        u32.GetWindowTextW(hwnd, buf, len(buf))
        title = buf.value.lower()
        if "claude" in title or "antigravity" in title:
            found.append(hwnd)
            return False
        return True

    u32.EnumWindows(WNDENUMPROC(_cb), 0)
    if not found:
        return False
    hwnd = found[0]
    SW_RESTORE = 9
    u32.ShowWindow(hwnd, SW_RESTORE)
    u32.SetForegroundWindow(hwnd)
    return True
