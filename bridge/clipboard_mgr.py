"""Live Windows Clipboard History & One-Tap Paste Manager (pure stdlib ctypes)."""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import re
import threading
import time
from typing import Any

CF_UNICODETEXT = 13
GMEM_MOVEABLE = 0x0002
VK_CONTROL = 0x11
VK_V = 0x56
KEYEVENTF_KEYUP = 0x0002
HEX_RE = re.compile(r"^#([0-9A-Fa-f]{6})$")

_u32 = ctypes.windll.user32
_k32 = ctypes.windll.kernel32
_k32.GlobalAlloc.restype = wintypes.HGLOBAL
_k32.GlobalAlloc.argtypes = [wintypes.UINT, ctypes.c_size_t]
_k32.GlobalLock.restype = ctypes.c_void_p
_k32.GlobalLock.argtypes = [wintypes.HANDLE]
_k32.GlobalUnlock.argtypes = [wintypes.HANDLE]
_u32.GetClipboardData.restype = wintypes.HANDLE
_u32.SetClipboardData.restype = wintypes.HANDLE
_u32.SetClipboardData.argtypes = [wintypes.UINT, wintypes.HANDLE]


def read_clipboard_text() -> str:
    if not _u32.OpenClipboard(None):
        return ""
    try:
        h = _u32.GetClipboardData(CF_UNICODETEXT)
        if not h:
            return ""
        p = _k32.GlobalLock(h)
        if not p:
            return ""
        try:
            return ctypes.wstring_at(p)
        finally:
            _k32.GlobalUnlock(h)
    except Exception:
        return ""
    finally:
        _u32.CloseClipboard()


def write_clipboard_text(text: str) -> bool:
    data = (text + "\0").encode("utf-16-le")
    if not _u32.OpenClipboard(None):
        return False
    try:
        _u32.EmptyClipboard()
        h = _k32.GlobalAlloc(GMEM_MOVEABLE, len(data))
        if not h:
            return False
        p = _k32.GlobalLock(h)
        if not p:
            return False
        ctypes.memmove(p, data, len(data))
        _k32.GlobalUnlock(h)
        return bool(_u32.SetClipboardData(CF_UNICODETEXT, h))
    except Exception:
        return False
    finally:
        _u32.CloseClipboard()


def _paste_ctrl_v() -> None:
    _u32.keybd_event(VK_CONTROL, 0, 0, 0)
    time.sleep(0.015)
    _u32.keybd_event(VK_V, 0, 0, 0)
    time.sleep(0.015)
    _u32.keybd_event(VK_V, 0, KEYEVENTF_KEYUP, 0)
    _u32.keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0)


class ClipboardManager:
    def __init__(self, max_items: int = 8, get_pinned=None):
        self.max_items = max_items
        self.get_pinned = get_pinned
        self._lock = threading.RLock()
        self._last_seq = -1
        self._scroll = 0
        self._items: list[dict[str, Any]] = []
        self.poll()

    def _pinned_items(self) -> list[dict[str, Any]]:
        if not self.get_pinned:
            return []
        raw_list = self.get_pinned() or []
        out: list[dict[str, Any]] = []
        for s in raw_list[:4]:
            txt = str(s or "").strip()
            if not txt:
                continue
            clean = " ".join(txt.split())
            m = HEX_RE.match(clean)
            hex_col = f"#{m.group(1).upper()}" if m else ""
            is_url = clean.lower().startswith(("http://", "https://"))
            out.append({
                "full": txt,
                "text": clean[:25],
                "hex": hex_col,
                "url": is_url,
                "pin": True,
            })
        return out

    def _combined_items(self) -> list[dict[str, Any]]:
        pins = self._pinned_items()
        pin_set = {it["full"] for it in pins}
        return pins + [it for it in self._items if it["full"] not in pin_set]

    def poll(self) -> None:
        seq = int(_u32.GetClipboardSequenceNumber())
        if seq == self._last_seq:
            return
        self._last_seq = seq
        txt = read_clipboard_text().strip()
        if not txt:
            return
        clean = " ".join(txt.split())
        m = HEX_RE.match(clean)
        hex_col = f"#{m.group(1).upper()}" if m else ""
        is_url = clean.lower().startswith(("http://", "https://"))
        with self._lock:
            self._items = [it for it in self._items if it["full"] != txt]
            self._items.insert(0, {
                "full": txt,
                "text": clean[:28],
                "hex": hex_col,
                "url": is_url,
            })
            self._items = self._items[: self.max_items]
            self._scroll = 0

    def scroll_by(self, delta: int) -> int:
        self.poll()
        with self._lock:
            comb = self._combined_items()
            max_sc = max(0, len(comb) - 4)
            self._scroll = max(0, min(max_sc, self._scroll + delta))
            return self._scroll

    def get_payload(self) -> dict[str, Any]:
        self.poll()
        with self._lock:
            comb = self._combined_items()
            max_sc = max(0, len(comb) - 4)
            if self._scroll > max_sc:
                self._scroll = max_sc
            win = comb[self._scroll : self._scroll + 4]
            return {
                "scroll": self._scroll,
                "total": len(comb),
                "items": [{
                    "text": it["text"],
                    "hex": it["hex"],
                    "url": bool(it.get("url")),
                    "pin": bool(it.get("pin")),
                } for it in win],
            }

    def get_full_visible(self, row_idx: int) -> tuple[str, str]:
        self.poll()
        with self._lock:
            comb = self._combined_items()
            abs_i = self._scroll + row_idx
            if abs_i < 0 or abs_i >= len(comb):
                return "", ""
            full_txt = " ".join(comb[abs_i]["full"].split())
            raw_bytes = full_txt.encode("utf-8", errors="ignore")
            if len(raw_bytes) > 220:
                full_txt = raw_bytes[:220].decode("utf-8", errors="ignore")
            return full_txt, comb[abs_i]["text"]

    def paste_visible(self, row_idx: int) -> str:
        self.poll()
        with self._lock:
            comb = self._combined_items()
            abs_i = self._scroll + row_idx
            if abs_i < 0 or abs_i >= len(comb):
                return ""
            full_txt = comb[abs_i]["full"]
            preview = comb[abs_i]["text"]
        if write_clipboard_text(full_txt):
            self._last_seq = int(_u32.GetClipboardSequenceNumber())
            time.sleep(0.02)
            _paste_ctrl_v()
            return preview
        return ""
