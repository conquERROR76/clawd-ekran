"""Pure stdlib Win32 WASAPI Master Audio Peak Meter (no PyAudio/pycaw required).

Reads normalized master output peak (0..100) via IAudioMeterInformation::GetPeakValue
for music-reactive RGB LED beating strictly when the CYD is on the 3D Vinyl screen.
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import uuid


class _GUID(ctypes.Structure):
    _fields_ = [
        ("Data1", ctypes.c_ulong),
        ("Data2", ctypes.c_ushort),
        ("Data3", ctypes.c_ushort),
        ("Data4", ctypes.c_ubyte * 8),
    ]

    @classmethod
    def from_str(cls, s: str) -> "_GUID":
        u = uuid.UUID(s)
        g = cls()
        g.Data1, g.Data2, g.Data3 = u.time_low, u.time_mid, u.time_hi_version
        for i, b in enumerate(u.bytes[8:]):
            g.Data4[i] = b
        return g


_CLSID_MMDEV = _GUID.from_str("{BCDE0395-E52F-467C-8E3D-C4579291692E}")
_IID_IMMDEV  = _GUID.from_str("{A95664D2-9614-4F35-A746-DE8DB63617E6}")
_IID_METER   = _GUID.from_str("{C02216F6-8C67-4B5B-9D00-D008E73E0064}")


class AudioPeakMeter:
    def __init__(self):
        self._meter = None
        self._get_peak = None
        self._ok = False
        try:
            ole32 = ctypes.windll.ole32
            ole32.CoInitializeEx(None, 0)
            enum_ptr = ctypes.c_void_p()
            if ole32.CoCreateInstance(ctypes.byref(_CLSID_MMDEV), None, 23, ctypes.byref(_IID_IMMDEV), ctypes.byref(enum_ptr)) != 0:
                return
            vt_enum = ctypes.cast(ctypes.cast(enum_ptr, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
            GetDefaultAudioEndpoint = ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_void_p))(vt_enum[4])
            dev_ptr = ctypes.c_void_p()
            if GetDefaultAudioEndpoint(enum_ptr, 0, 1, ctypes.byref(dev_ptr)) != 0:
                return
            vt_dev = ctypes.cast(ctypes.cast(dev_ptr, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
            Activate = ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p, ctypes.POINTER(_GUID), wintypes.DWORD, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p))(vt_dev[3])
            meter_ptr = ctypes.c_void_p()
            if Activate(dev_ptr, ctypes.byref(_IID_METER), 23, None, ctypes.byref(meter_ptr)) != 0:
                return
            vt_m = ctypes.cast(ctypes.cast(meter_ptr, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
            self._get_peak = ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p, ctypes.POINTER(ctypes.c_float))(vt_m[3])
            self._meter = meter_ptr
            self._ok = True
        except Exception:
            self._ok = False

    def get_level(self) -> int:
        if not self._ok or not self._meter or not self._get_peak:
            return 0
        try:
            val = ctypes.c_float(0.0)
            if self._get_peak(self._meter, ctypes.byref(val)) == 0:
                return max(0, min(100, int(round(val.value * 100.0))))
        except Exception:
            pass
        return 0
