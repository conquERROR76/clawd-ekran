"""Dynamic multi-page, variable-grid (2x2..4x3) Macro Engine & AI Window Focus.

Pure stdlib Win32 ctypes + webbrowser/os.startfile (zero external dependencies).
Supports action types:
  - "hotkey": e.g. "ctrl+shift+c", "tilde", "space", "f5"
  - "media":  "play_pause", "next", "prev", "mute", "vol_up", "vol_down"
  - "open":   URL (https://...) or local folder/executable path
  - "text":   pastes or injects short text string into the focused window
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import os
import time
from typing import Any
import webbrowser

from user_config import UserConfig

KEYEVENTF_KEYUP = 0x0002
KEYEVENTF_UNICODE = 0x0004
INPUT_KEYBOARD = 1

VK_MAP: dict[str, int] = {
    "ctrl": 0x11,
    "control": 0x11,
    "shift": 0x10,
    "alt": 0x12,
    "win": 0x5B,
    "lwin": 0x5B,
    "space": 0x20,
    "enter": 0x0D,
    "return": 0x0D,
    "esc": 0x1B,
    "escape": 0x1B,
    "tab": 0x09,
    "backspace": 0x08,
    "del": 0x2E,
    "delete": 0x2E,
    "ins": 0x2D,
    "insert": 0x2D,
    "home": 0x24,
    "end": 0x23,
    "pgup": 0x21,
    "pageup": 0x21,
    "pgdn": 0x22,
    "pagedown": 0x22,
    "left": 0x25,
    "up": 0x26,
    "right": 0x27,
    "down": 0x28,
    "tilde": 0xC0,
    "`": 0xC0,
    "~": 0xC0,
    "[": 0xDB,
    "]": 0xDD,
    "-": 0xBD,
    "=": 0xBB,
    ",": 0xBC,
    ".": 0xBE,
    "/": 0xBF,
    ";": 0xBA,
    "'": 0xDE,
    "\\": 0xDC,
}
for _fn in range(1, 13):
    VK_MAP[f"f{_fn}"] = 0x6F + _fn
for _ch in "abcdefghijklmnopqrstuvwxyz0123456789":
    VK_MAP[_ch] = ord(_ch.upper())

MEDIA_VK: dict[str, int] = {
    "play_pause": 0xB3,
    "next": 0xB0,
    "prev": 0xB1,
    "mute": 0xAD,
    "vol_down": 0xAE,
    "vol_up": 0xAF,
}


class _KEYBDINPUT(ctypes.Structure):
    _fields_ = [
        ("wVk", wintypes.WORD),
        ("wScan", wintypes.WORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


class _MOUSEINPUT(ctypes.Structure):
    _fields_ = [
        ("dx", wintypes.LONG),
        ("dy", wintypes.LONG),
        ("mouseData", wintypes.DWORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


class _INPUT_UNION(ctypes.Union):
    _fields_ = [("mi", _MOUSEINPUT), ("ki", _KEYBDINPUT)]


class _INPUT(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("union", _INPUT_UNION)]


def _press_combo(*vks: int) -> None:
    u32 = ctypes.windll.user32
    for vk in vks:
        u32.keybd_event(vk, 0, 0, 0)
        time.sleep(0.015)
    for vk in reversed(vks):
        u32.keybd_event(vk, 0, KEYEVENTF_KEYUP, 0)
        time.sleep(0.01)


def _send_unicode_text(text: str) -> None:
    u32 = ctypes.windll.user32
    for ch in text:
        code = ord(ch)
        if code > 0xFFFF:
            continue
        down = _INPUT(type=INPUT_KEYBOARD, union=_INPUT_UNION(ki=_KEYBDINPUT(wVk=0, wScan=code, dwFlags=KEYEVENTF_UNICODE, time=0, dwExtraInfo=0)))
        up = _INPUT(type=INPUT_KEYBOARD, union=_INPUT_UNION(ki=_KEYBDINPUT(wVk=0, wScan=code, dwFlags=KEYEVENTF_UNICODE | KEYEVENTF_KEYUP, time=0, dwExtraInfo=0)))
        arr = (_INPUT * 2)(down, up)
        u32.SendInput(2, arr, ctypes.sizeof(_INPUT))
        time.sleep(0.005)


def parse_hotkey(spec: str) -> list[int]:
    vks: list[int] = []
    for raw in spec.replace("+", " ").split():
        tok = raw.strip().lower()
        if not tok:
            continue
        vk = VK_MAP.get(tok)
        if vk:
            vks.append(vk)
    return vks


def execute_button_spec(btn: dict[str, Any], on_ss_tg=None, on_sys_action=None) -> str:
    label = str(btn.get("label") or "")
    btype = str(btn.get("type") or "hotkey").lower()
    value = str(btn.get("value") or "").strip()
    if btype == "ss_tg":
        if on_ss_tg:
            on_ss_tg()
            return label or "SS -> Telegram"
        return ""
    if btype == "sys":
        if on_sys_action and value:
            res = on_sys_action(value)
            return str(res or label or value)
        return ""
    if not value:
        return ""
    if btype == "hotkey":
        if value.startswith("media:"):
            vk = MEDIA_VK.get(value.split(":", 1)[1].strip().lower())
            if vk:
                _press_combo(vk)
                return label
        vks = parse_hotkey(value)
        if vks:
            _press_combo(*vks)
            return label
    elif btype == "media":
        vk = MEDIA_VK.get(value.lower())
        if vk:
            _press_combo(vk)
            return label
    elif btype == "open":
        if value.startswith(("http://", "https://")):
            webbrowser.open(value)
            return label
        os.startfile(os.path.expandvars(value))
        return label
    elif btype == "text":
        _send_unicode_text(value)
        return label
    return ""


def resolve_macro_page_index(
    cfg: dict[str, Any],
    fg_app: str,
    manual_until: float = 0.0,
) -> int:
    pages = cfg.get("macro_pages") or []
    if not pages:
        return 0
    active_idx = max(0, min(len(pages) - 1, int(cfg.get("active_macro_page", 0))))
    if cfg.get("auto_switch_macros", True) and time.time() > manual_until and fg_app:
        fg_low = fg_app.lower()
        for i, p in enumerate(pages):
            m = str(p.get("match_exe") or "").strip().lower()
            if m and m in fg_low:
                return i
    return active_idx


def _btn_display_code(b: dict[str, Any]) -> int:
    media = str(b.get("media") or "").strip()
    if not media:
        return 0
    disp = str(b.get("display") or "text").strip().lower()
    if disp == "image":
        return 1
    if disp == "image_text":
        return 2
    return 0


def get_active_macro_payload(
    user_cfg: UserConfig,
    fg_app: str,
    manual_until: float = 0.0,
) -> dict[str, Any]:
    cfg = user_cfg.get_copy()
    pages = cfg["macro_pages"]
    idx = resolve_macro_page_index(cfg, fg_app, manual_until)
    page = pages[idx]
    return {
        "page": idx,
        "pages": len(pages),
        "app": page["name"][:16],
        "cols": page["cols"],
        "rows": page["rows"],
        "keys": [
            {"l": b["label"][:12], "c": b["color"], "m": _btn_display_code(b)}
            for b in page["buttons"]
        ],
    }


def get_active_macro_media_specs(
    user_cfg: UserConfig,
    fg_app: str,
    manual_until: float = 0.0,
) -> list[tuple[int, int, str, str]]:
    """Return list of (bank, btn_idx, media_filename, display_mode) for active Makro 1 & 2 pages."""
    cfg = user_cfg.get_copy()
    out: list[tuple[int, int, str, str]] = []
    pages = cfg.get("macro_pages") or []
    if pages:
        idx1 = resolve_macro_page_index(cfg, fg_app, manual_until)
        for bi, b in enumerate(pages[idx1].get("buttons") or []):
            m = str(b.get("media") or "").strip()
            d = str(b.get("display") or "text").strip().lower()
            out.append((0, bi, m if d in ("image", "image_text") else "", d))
    _idx2, _tot2, page2 = _resolve_macro_2_page(cfg)
    for bi, b in enumerate(page2.get("buttons") or []):
        m = str(b.get("media") or "").strip()
        d = str(b.get("display") or "text").strip().lower()
        out.append((1, bi, m if d in ("image", "image_text") else "", d))
    return out


def execute_macro_button(
    user_cfg: UserConfig,
    fg_app: str,
    btn_idx: int,
    manual_until: float = 0.0,
    on_ss_tg=None,
    on_sys_action=None,
) -> str:
    cfg = user_cfg.get_copy()
    pages = cfg["macro_pages"]
    idx = resolve_macro_page_index(cfg, fg_app, manual_until)
    buttons = pages[idx]["buttons"]
    if btn_idx < 0 or btn_idx >= len(buttons):
        return ""
    return execute_button_spec(buttons[btn_idx], on_ss_tg=on_ss_tg, on_sys_action=on_sys_action)


def _resolve_macro_2_page(cfg: dict[str, Any]) -> tuple[int, int, dict[str, Any]]:
    """Resolve Makro 2's active page (its own macro2_pages by default, or borrowed Makro 1 page if set)."""
    m1_pages = cfg.get("macro_pages") or []
    borrow = int(cfg.get("macro2_from_m1", -1) if cfg.get("macro2_from_m1") is not None else -1)
    if 0 <= borrow < len(m1_pages):
        m2_own = cfg.get("macro2_pages") or []
        return borrow, max(2, len(m2_own)), m1_pages[borrow]
    pages2 = cfg.get("macro2_pages") or []
    if not pages2:
        pages2 = m1_pages
    if not pages2:
        return 0, 1, {"name": "Sistem", "cols": 3, "rows": 2, "buttons": []}
    n = len(pages2)
    idx = max(0, min(n - 1, int(cfg.get("active_macro_page_2", 0))))
    return idx, n, pages2[idx]


def get_active_macro_2_payload(user_cfg: UserConfig, page1_idx: int) -> dict[str, Any]:
    (void_p1 := page1_idx)
    cfg = user_cfg.get_copy()
    idx, total, page = _resolve_macro_2_page(cfg)
    return {
        "page": idx,
        "pages": total,
        "app": page["name"][:16],
        "cols": page["cols"],
        "rows": page["rows"],
        "keys": [
            {"l": b["label"][:12], "c": b["color"], "m": _btn_display_code(b)}
            for b in page["buttons"]
        ],
    }


def execute_macro_2_button(
    user_cfg: UserConfig,
    page1_idx: int,
    btn_idx: int,
    on_ss_tg=None,
    on_sys_action=None,
) -> str:
    (void_p1 := page1_idx)
    cfg = user_cfg.get_copy()
    _idx, _tot, page = _resolve_macro_2_page(cfg)
    buttons = page["buttons"]
    if btn_idx < 0 or btn_idx >= len(buttons):
        return ""
    return execute_button_spec(buttons[btn_idx], on_ss_tg=on_ss_tg, on_sys_action=on_sys_action)


def focus_ai_window(prefer_app: str = "") -> bool:
    """Find visible AI window (Antigravity / Codex / Claude / Cursor / ChatGPT) and bring it to foreground."""
    u32 = ctypes.windll.user32
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)
    matches: list[tuple[int, str]] = []

    def _cb(hwnd: int, _lparam: int) -> bool:
        if not u32.IsWindowVisible(hwnd):
            return True
        length = u32.GetWindowTextLengthW(hwnd)
        if length <= 0:
            return True
        buf = ctypes.create_unicode_buffer(length + 1)
        u32.GetWindowTextW(hwnd, buf, len(buf))
        title = buf.value.lower()
        if any(k in title for k in ("antigravity", "codex", "claude", "cursor", "chatgpt", "t3 code", "t3code")):
            matches.append((hwnd, title))
        return True

    u32.EnumWindows(WNDENUMPROC(_cb), 0)
    if not matches:
        return False
    hwnd = matches[0][0]
    pref = (prefer_app or "").lower()
    if pref:
        for h, t in matches:
            if pref in t:
                hwnd = h
                break
    SW_RESTORE = 9
    u32.ShowWindow(hwnd, SW_RESTORE)
    u32.SetForegroundWindow(hwnd)
    return True


def detect_open_ai_windows() -> list[tuple[str, str]]:
    """Return list of (app_id, window_title) for open Antigravity/Claude/Cursor/ChatGPT/Gemini windows."""
    u32 = ctypes.windll.user32
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)
    out: list[tuple[str, str]] = []

    def _cb(hwnd: int, _lparam: int) -> bool:
        if not u32.IsWindowVisible(hwnd):
            return True
        length = u32.GetWindowTextLengthW(hwnd)
        if length <= 0:
            return True
        buf = ctypes.create_unicode_buffer(length + 1)
        u32.GetWindowTextW(hwnd, buf, len(buf))
        raw = buf.value.strip()
        low = raw.lower()
        pid = wintypes.DWORD(0)
        u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        proc = ""
        if pid.value:
            hproc = ctypes.windll.kernel32.OpenProcess(0x1000, False, pid.value)
            if hproc:
                try:
                    pbuf = ctypes.create_unicode_buffer(260)
                    psz = wintypes.DWORD(len(pbuf))
                    if ctypes.windll.kernel32.QueryFullProcessImageNameW(hproc, 0, pbuf, ctypes.byref(psz)):
                        proc = os.path.basename(pbuf.value).lower()
                finally:
                    ctypes.windll.kernel32.CloseHandle(hproc)
        if "antigravity" in proc or "antigravity" in low:
            out.append(("antigravity", raw))
        elif "codex" in proc or "codex" in low:
            out.append(("codex", raw))
        elif "t3" in proc and "code" in low or "t3 code" in low or "t3code" in proc:
            out.append(("t3code", raw))
        elif "claude" in proc or "claude" in low:
            out.append(("claude", raw))
        elif "cursor" in proc or "cursor" in low:
            out.append(("cursor", raw))
        elif "chatgpt" in low:
            out.append(("chatgpt", raw))
        elif "gemini" in proc or ("gemini" in low and ("google" in low or "chrome" in proc or "msedge" in proc or "gemini" in low)):
            out.append(("gemini", raw))
        return True

    u32.EnumWindows(WNDENUMPROC(_cb), 0)
    return out
