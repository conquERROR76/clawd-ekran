"""Multi-monitor detection and virtual desktop geometry helpers for Windows."""

from __future__ import annotations

import ctypes
from ctypes import wintypes
from typing import Any

_user32 = ctypes.windll.user32

MONITORINFOF_PRIMARY = 0x00000001
SM_XVIRTUALSCREEN = 76
SM_YVIRTUALSCREEN = 77
SM_CXVIRTUALSCREEN = 78
SM_CYVIRTUALSCREEN = 79


class _RECT(ctypes.Structure):
    _fields_ = [
        ("left", wintypes.LONG),
        ("top", wintypes.LONG),
        ("right", wintypes.LONG),
        ("bottom", wintypes.LONG),
    ]


class _MONITORINFOEXW(ctypes.Structure):
    _fields_ = [
        ("cbSize", wintypes.DWORD),
        ("rcMonitor", _RECT),
        ("rcWork", _RECT),
        ("dwFlags", wintypes.DWORD),
        ("szDevice", wintypes.WCHAR * 32),
    ]


_MONITORENUMPROC = ctypes.WINFUNCTYPE(
    wintypes.BOOL,
    wintypes.HMONITOR,
    wintypes.HDC,
    ctypes.POINTER(_RECT),
    wintypes.LPARAM,
)


def enable_dpi_aware() -> None:
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(2)
    except Exception:
        try:
            _user32.SetProcessDPIAware()
        except Exception:
            pass


def list_monitors() -> list[dict[str, Any]]:
    """Return connected displays sorted primary-first, then left-to-right."""
    enable_dpi_aware()
    raw: list[dict[str, Any]] = []

    def _cb(hmon, _hdc, _lprc, _lparam):
        mi = _MONITORINFOEXW()
        mi.cbSize = ctypes.sizeof(_MONITORINFOEXW)
        if _user32.GetMonitorInfoW(hmon, ctypes.byref(mi)):
            r = mi.rcMonitor
            raw.append(
                {
                    "device": mi.szDevice,
                    "left": int(r.left),
                    "top": int(r.top),
                    "right": int(r.right),
                    "bottom": int(r.bottom),
                    "width": int(r.right - r.left),
                    "height": int(r.bottom - r.top),
                    "primary": bool(mi.dwFlags & MONITORINFOF_PRIMARY),
                }
            )
        return True

    cb = _MONITORENUMPROC(_cb)
    _user32.EnumDisplayMonitors(0, None, cb, 0)

    if not raw:
        w = int(_user32.GetSystemMetrics(0) or 1920)
        h = int(_user32.GetSystemMetrics(1) or 1080)
        raw = [
            {
                "device": "DISPLAY1",
                "left": 0,
                "top": 0,
                "right": w,
                "bottom": h,
                "width": w,
                "height": h,
                "primary": True,
            }
        ]

    # Put primary display first so index 1 is always Ana Ekran
    raw.sort(key=lambda m: (0 if m["primary"] else 1, m["left"], m["top"]))
    out: list[dict[str, Any]] = []
    for idx, m in enumerate(raw, start=1):
        tag = f"Ekran {idx} ({m['width']}x{m['height']})"
        if m["primary"]:
            tag = f"Ekran {idx} - Ana ({m['width']}x{m['height']})"
        out.append(
            {
                "id": str(idx),
                "index": idx,
                "label": tag,
                "short": f"E{idx}" if len(raw) > 1 else "E1",
                **m,
            }
        )
    return out


def get_virtual_bounds() -> dict[str, int]:
    """Return full virtual desktop bounding box across all monitors."""
    enable_dpi_aware()
    vx = int(_user32.GetSystemMetrics(SM_XVIRTUALSCREEN))
    vy = int(_user32.GetSystemMetrics(SM_YVIRTUALSCREEN))
    vw = int(_user32.GetSystemMetrics(SM_CXVIRTUALSCREEN) or _user32.GetSystemMetrics(0) or 1920)
    vh = int(_user32.GetSystemMetrics(SM_CYVIRTUALSCREEN) or _user32.GetSystemMetrics(1) or 1080)
    return {
        "left": vx,
        "top": vy,
        "right": vx + vw,
        "bottom": vy + vh,
        "width": vw,
        "height": vh,
    }


def resolve_capture_rect(monitor_sel: str | int = "1") -> dict[str, Any]:
    """Resolve '1', '2', ..., 'primary', or 'all' into screen coordinates."""
    mons = list_monitors()
    sel = str(monitor_sel or "1").strip().lower()
    if sel in ("all", "0", "tumu", "hepsi"):
        vb = get_virtual_bounds()
        return {
            **vb,
            "id": "all",
            "short": "TUM",
            "label": f"Tüm Ekranlar ({len(mons)})",
            "count": len(mons),
            "all_screens": True,
        }
    if sel == "primary":
        sel = "1"
    try:
        idx = int(sel)
    except ValueError:
        idx = 1
    if idx < 1 or idx > len(mons):
        idx = 1
    m = mons[idx - 1]
    return {
        "left": m["left"],
        "top": m["top"],
        "right": m["right"],
        "bottom": m["bottom"],
        "width": m["width"],
        "height": m["height"],
        "id": str(idx),
        "short": f"E{idx}",
        "label": m["label"],
        "count": len(mons),
        "all_screens": False,
    }


def cycle_monitor_selection(current: str | int = "1") -> dict[str, Any]:
    """Advance monitor selection: E1 -> E2 -> ... -> ALL -> E1 (or stay E1 if single monitor)."""
    mons = list_monitors()
    if len(mons) <= 1:
        return resolve_capture_rect("1")
    cur = str(current or "1").strip().lower()
    order = [str(i) for i in range(1, len(mons) + 1)] + ["all"]
    try:
        pos = order.index(cur)
        nxt = order[(pos + 1) % len(order)]
    except ValueError:
        nxt = "1"
    return resolve_capture_rect(nxt)
