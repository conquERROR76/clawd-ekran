"""Live Screen Color Eyedropper (cursor pixel sampler -> HEX / RGB / CMYK / HSL)."""
from __future__ import annotations

import colorsys
import ctypes
from ctypes import wintypes
import threading
from typing import Any

from clipboard_mgr import write_clipboard_text

_u32 = ctypes.windll.user32
_gdi32 = ctypes.windll.gdi32


class _POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


def sample_cursor_rgb() -> tuple[int, int, int] | None:
    pt = _POINT()
    if not _u32.GetCursorPos(ctypes.byref(pt)):
        return None
    hdc = _u32.GetDC(None)
    if not hdc:
        return None
    try:
        col = int(_gdi32.GetPixel(hdc, pt.x, pt.y))
        if col < 0 or col == 0xFFFFFFFF:
            return None
        r = col & 0xFF
        g = (col >> 8) & 0xFF
        b = (col >> 16) & 0xFF
        return r, g, b
    except Exception:
        return None
    finally:
        _u32.ReleaseDC(None, hdc)


def rgb_to_hsl(r: int, g: int, b: int) -> tuple[int, int, int]:
    h, l, s = colorsys.rgb_to_hls(r / 255.0, g / 255.0, b / 255.0)
    return int(round(h * 360)) % 360, int(round(s * 100)), int(round(l * 100))


def rgb_to_cmyk(r: int, g: int, b: int) -> tuple[int, int, int, int]:
    rf, gf, bf = r / 255.0, g / 255.0, b / 255.0
    k = 1.0 - max(rf, gf, bf)
    if k >= 0.999:
        return 0, 0, 0, 100
    d = 1.0 - k
    c = int(round(((1.0 - rf - k) / d) * 100))
    m = int(round(((1.0 - gf - k) / d) * 100))
    y = int(round(((1.0 - bf - k) / d) * 100))
    return max(0, min(100, c)), max(0, min(100, m)), max(0, min(100, y)), max(0, min(100, int(round(k * 100))))


def _hex_to_rgb(hx: str) -> tuple[int, int, int] | None:
    s = (hx or "").strip().lstrip("#")
    if len(s) != 6:
        return None
    try:
        return int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16)
    except ValueError:
        return None


class ColorPickerManager:
    def __init__(self, max_hist: int = 6):
        self.max_hist = max_hist
        self._lock = threading.RLock()
        self._locked = False
        self._rgb: tuple[int, int, int] = (217, 119, 87)
        self._history: list[str] = ["#D97757", "#60A5FA", "#8FC27A", "#F2C14E", "#A78BFA", "#E63946"]

    def poll(self) -> tuple[int, int, int]:
        with self._lock:
            if not self._locked:
                px = sample_cursor_rgb()
                if px is not None:
                    self._rgb = px
            return self._rgb

    def _push_history(self, hx: str) -> None:
        self._history = [h for h in self._history if h != hx]
        self._history.insert(0, hx)
        self._history = self._history[: self.max_hist]

    def toggle_lock_and_copy(self) -> tuple[bool, str]:
        with self._lock:
            if not self._locked:
                px = sample_cursor_rgb()
                if px is not None:
                    self._rgb = px
                self._locked = True
                r, g, b = self._rgb
                hx = f"#{r:02X}{g:02X}{b:02X}"
                self._push_history(hx)
                write_clipboard_text(hx)
                return True, hx
            self._locked = False
            r, g, b = self._rgb
            return False, f"#{r:02X}{g:02X}{b:02X}"

    def copy_history(self, idx: int) -> str:
        with self._lock:
            if idx < 0 or idx >= len(self._history):
                return ""
            hx = self._history[idx]
            rgb = _hex_to_rgb(hx)
            if rgb:
                self._rgb = rgb
            self._locked = True
        write_clipboard_text(hx)
        return hx

    def get_payload(self) -> dict[str, Any]:
        r, g, b = self.poll()
        h, s, l = rgb_to_hsl(r, g, b)
        c, m, y, k = rgb_to_cmyk(r, g, b)
        with self._lock:
            return {
                "hex": f"#{r:02X}{g:02X}{b:02X}",
                "r": r,
                "g": g,
                "b": b,
                "c": c,
                "m": m,
                "y": y,
                "k": k,
                "h": h,
                "s": s,
                "l": l,
                "locked": self._locked,
                "hist": list(self._history),
            }
