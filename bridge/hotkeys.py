"""Global Windows hotkeys using pure ctypes (no admin rights or extra deps).

Uses Ctrl + Shift + Alt combinations to avoid conflicts with Windows,
Premiere Pro, After Effects, DaVinci Resolve, VS Code, Chrome, and Spotify.

Bindings:
  Ctrl + Shift + Alt + Right -> "next"        (next screen)
  Ctrl + Shift + Alt + Left  -> "prev"        (previous screen)
  Ctrl + Shift + Alt + A     -> "agenda"      (Agenda screen)
  Ctrl + Shift + Alt + B     -> "clipboard"   (Live Clipboard History + QR screen)
  Ctrl + Shift + Alt + D     -> "dash"        (Home Page 2: Clock, Calendar, Weather & Quotas)
  Ctrl + Shift + Alt + E     -> "exports"     (Telegram Export Resend screen)
  Ctrl + Shift + Alt + G     -> "antigravity" (Antigravity 4-Quota screen)
  Ctrl + Shift + Alt + H     -> "calc"        (Edit Bitrate / Frame Calculator)
  Ctrl + Shift + Alt + P     -> "pc"          (PC Monitor screen)
  Ctrl + Shift + Alt + R     -> "color"       (Live Screen Color Eyedropper)
  Ctrl + Shift + Alt + T     -> "timer"       (Auto Project Edit Timer screen)
  Ctrl + Shift + Alt + X     -> "ss_tg"       (Lossless Screenshot -> Telegram)
  Ctrl + Shift + Alt + M     -> "music"       (3D Vinyl Music Player)
  Ctrl + Shift + Alt + K     -> "macros"      (Dynamic Macro Pad)
  Ctrl + Shift + Alt + C     -> "checklist"   (Export Pre-Flight Checklist)
  Ctrl + Shift + Alt + S     -> "sign"        (Room ON AIR / Focus Sign)
  Ctrl + Shift + Alt + F     -> "face"        (toggle Full-Screen Face ON/OFF)
  Ctrl + Shift + Alt + L     -> "led_mode"    (cycle back RGB LED mode)
  Ctrl + Shift + Alt + V     -> "voice"       (open Voice Ideas screen / toggle rec)
  Ctrl + Shift + Alt + W     -> "wifi_toggle" (toggle Safe USB <-> Wi-Fi mode)
  Ctrl + Shift + Alt + Y     -> "capture"     (SS & Full-Screen Recording screen)
  Ctrl + Shift + Alt + Up    -> "sub_up"      (previous sub-page / scroll up)
  Ctrl + Shift + Alt + Down  -> "sub_down"    (next sub-page / scroll down)
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import threading
from typing import Callable

MOD_ALT = 0x0001
MOD_CONTROL = 0x0002
MOD_SHIFT = 0x0004
MOD_NOREPEAT = 0x4000
WM_HOTKEY = 0x0312

COMBO = MOD_CONTROL | MOD_SHIFT | MOD_ALT | MOD_NOREPEAT

VK_LEFT = 0x25
VK_UP = 0x26
VK_RIGHT = 0x27
VK_DOWN = 0x28
VK_A = 0x41
VK_B = 0x42
VK_C = 0x43
VK_D = 0x44
VK_E = 0x45
VK_F = 0x46
VK_G = 0x47
VK_H = 0x48
VK_I = 0x49
VK_J = 0x4A
VK_K = 0x4B
VK_L = 0x4C
VK_M = 0x4D
VK_N = 0x4E
VK_O = 0x4F
VK_P = 0x50
VK_Q = 0x51
VK_R = 0x52
VK_S = 0x53
VK_T = 0x54
VK_U = 0x55
VK_V = 0x56
VK_W = 0x57
VK_X = 0x58
VK_Y = 0x59
VK_Z = 0x5A
VK_1 = 0x31
VK_2 = 0x32
VK_3 = 0x33
VK_4 = 0x34
VK_5 = 0x35
VK_6 = 0x36
VK_7 = 0x37
VK_8 = 0x38
VK_9 = 0x39

HOTKEY_MAP = {
    1: (COMBO, VK_RIGHT, "next", "Ctrl+Shift+Alt+Sağ"),
    2: (COMBO, VK_LEFT, "prev", "Ctrl+Shift+Alt+Sol"),
    3: (COMBO, VK_A, "agenda", "Ctrl+Shift+Alt+A"),
    4: (COMBO, VK_P, "pc", "Ctrl+Shift+Alt+P"),
    5: (COMBO, VK_M, "music", "Ctrl+Shift+Alt+M"),
    6: (COMBO, VK_K, "macros", "Ctrl+Shift+Alt+K"),
    7: (COMBO, VK_C, "checklist", "Ctrl+Shift+Alt+C"),
    8: (COMBO, VK_S, "sign", "Ctrl+Shift+Alt+S"),
    9: (COMBO, VK_F, "face", "Ctrl+Shift+Alt+F"),
    10: (COMBO, VK_L, "led_mode", "Ctrl+Shift+Alt+L"),
    11: (COMBO, VK_W, "wifi_toggle", "Ctrl+Shift+Alt+W"),
    12: (COMBO, VK_G, "antigravity", "Ctrl+Shift+Alt+G"),
    13: (COMBO, VK_E, "exports", "Ctrl+Shift+Alt+E"),
    14: (COMBO, VK_B, "clipboard", "Ctrl+Shift+Alt+B"),
    15: (COMBO, VK_V, "voice", "Ctrl+Shift+Alt+V"),
    16: (COMBO, VK_UP, "sub_up", "Ctrl+Shift+Alt+Yukarı"),
    17: (COMBO, VK_DOWN, "sub_down", "Ctrl+Shift+Alt+Aşağı"),
    18: (COMBO, VK_T, "timer", "Ctrl+Shift+Alt+T"),
    19: (COMBO, VK_H, "calc", "Ctrl+Shift+Alt+H"),
    20: (COMBO, VK_X, "ss_tg", "Ctrl+Shift+Alt+X"),
    21: (COMBO, VK_R, "color", "Ctrl+Shift+Alt+R"),
    22: (COMBO, VK_D, "dash", "Ctrl+Shift+Alt+D"),
    23: (COMBO, VK_Y, "capture", "Ctrl+Shift+Alt+Y"),
    24: (COMBO, VK_J, "macros2", "Ctrl+Shift+Alt+J"),
    25: (COMBO, VK_O, "pomodoro", "Ctrl+Shift+Alt+O"),
    26: (COMBO, VK_U, "mixer", "Ctrl+Shift+Alt+U"),
    27: (COMBO, VK_Z, "scenes", "Ctrl+Shift+Alt+Z"),
    28: (COMBO, VK_N, "downloads", "Ctrl+Shift+Alt+N"),
    29: (COMBO, VK_I, "pet", "Ctrl+Shift+Alt+I"),
    30: (COMBO, VK_Q, "games", "Ctrl+Shift+Alt+Q"),
    31: (COMBO, VK_1, "market", "Ctrl+Shift+Alt+1"),
    32: (COMBO, VK_2, "sports", "Ctrl+Shift+Alt+2"),
    33: (COMBO, VK_3, "news", "Ctrl+Shift+Alt+3"),
    34: (COMBO, VK_4, "screen_lock", "Ctrl+Shift+Alt+4 (Ekran Kilidi)"),
    35: (COMBO, VK_5, "orient_cycle", "Ctrl+Shift+Alt+5 (Yön Çevir)"),
    36: (COMBO, VK_6, "radar", "Ctrl+Shift+Alt+6 (Uçak Radarı)"),
    37: (COMBO, VK_7, "tasks", "Ctrl+Shift+Alt+7 (Görev Yöneticisi)"),
    38: (COMBO, VK_8, "quake", "Ctrl+Shift+Alt+8 (Deprem Radarı)"),
    39: (COMBO, VK_9, "cargo", "Ctrl+Shift+Alt+9 (Kargo Takip)"),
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
        failed = []
        for hk_id, (mods, vk, _cmd, label) in HOTKEY_MAP.items():
            if user32.RegisterHotKey(None, hk_id, mods, vk):
                registered.append(hk_id)
            else:
                failed.append(label)

        if failed:
            print(f"[hotkey] UYARI - cakisan kisayollar: {', '.join(failed)}")
        else:
            print(f"[hotkey] Tum kisayollar ({len(registered)}/{len(HOTKEY_MAP)}) cakismasiz kaydedildi.")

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
