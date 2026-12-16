"""Global Windows hotkeys using pure ctypes (no admin rights or extra deps).

Default bindings:
  Ctrl + Alt + Right Arrow -> "next"   (next screen)
  Ctrl + Alt + Left Arrow  -> "prev"   (previous screen)
  Ctrl + Alt + M           -> "music"  (toggle 3D Vinyl Music Player)
  Ctrl + Alt + F           -> "face"   (Clawd Face Mode)
  Ctrl + Alt + W           -> "wifi_toggle" (toggle Safe USB <-> Wi-Fi mode)
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import threading
from typing import Callable

MOD_ALT = 0x0001
MOD_CONTROL = 0x0002
MOD_NOREPEAT = 0x4000
WM_HOTKEY = 0x0312

VK_LEFT = 0x25
VK_RIGHT = 0x27
VK_M = 0x4D
VK_F = 0x46
VK_W = 0x57
VK_L = 0x4C

HOTKEY_MAP = {
    1: (MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_RIGHT, "next"),
    2: (MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_LEFT, "prev"),
    3: (MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_M, "music"),
    4: (MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F, "face"),
    5: (MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_W, "wifi_toggle"),
    6: (MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_L, "led_mode"),
}


class HotkeyListener:
    def __init__(self, on_cmd: Callable[[str], None]):
        self.on_cmd = on_cmd
        self._thread: threading.Thread | None = None
        self._tid: int | None = None

    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, name="clawd-hotkeys", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        if self._tid:
            ctypes.windll.user32.PostThreadMessageW(self._tid, 0x0012, 0, 0)  # WM_QUIT

    def _run(self) -> None:
        user32 = ctypes.windll.user32
        kernel32 = ctypes.windll.kernel32
        self._tid = kernel32.GetCurrentThreadId()

        registered = []
        for hk_id, (mods, vk, _cmd) in HOTKEY_MAP.items():
            if user32.RegisterHotKey(None, hk_id, mods, vk):
                registered.append(hk_id)

        msg = wintypes.MSG()
        try:
            while user32.GetMessageW(ctypes.byref(msg), None, 0, 0) != 0:
                if msg.message == WM_HOTKEY:
                    entry = HOTKEY_MAP.get(msg.wParam)
                    if entry:
                        try:
                            self.on_cmd(entry[2])
                        except Exception:
                            pass
        finally:
            for hk_id in registered:
                user32.UnregisterHotKey(None, hk_id)
