"""Windows system controls: Core Audio volume/mic/output switching, display brightness, lock."""

from __future__ import annotations

import ctypes
from ctypes import wintypes
import re
import subprocess
from typing import Any
import winreg

_ole32 = ctypes.windll.ole32
_user32 = ctypes.windll.user32

CLSCTX_ALL = 23
CLSCTX_INPROC_SERVER = 1
COINIT_MULTITHREADED = 0x0
E_RENDER = 0
E_CAPTURE = 1
E_CONSOLE = 0
E_MULTIMEDIA = 1
E_COMMUNICATIONS = 2
DEVICE_STATE_ACTIVE = 1
STGM_READ = 0
VT_LPWSTR = 31


class _GUID(ctypes.Structure):
    _fields_ = [
        ("Data1", wintypes.ULONG),
        ("Data2", wintypes.USHORT),
        ("Data3", wintypes.USHORT),
        ("Data4", ctypes.c_ubyte * 8),
    ]

    @classmethod
    def from_str(cls, s: str) -> "_GUID":
        import uuid
        u = uuid.UUID(s)
        b = u.bytes_le
        g = cls()
        ctypes.memmove(ctypes.byref(g), b, 16)
        return g


class _PROPERTYKEY(ctypes.Structure):
    _fields_ = [
        ("fmtid", _GUID),
        ("pid", wintypes.DWORD),
    ]


class _PROPVARIANT(ctypes.Structure):
    _fields_ = [
        ("vt", wintypes.USHORT),
        ("wReserved1", wintypes.USHORT),
        ("wReserved2", wintypes.USHORT),
        ("wReserved3", wintypes.USHORT),
        ("pwszVal", ctypes.c_wchar_p),
        ("extra", ctypes.c_void_p),
    ]


CLSID_MMDeviceEnumerator = _GUID.from_str("{BCDE0395-E52F-467C-8E3D-C4579291692E}")
IID_IMMDeviceEnumerator = _GUID.from_str("{A95664D2-9614-4F35-A746-DE8DB63617E6}")
IID_IAudioEndpointVolume = _GUID.from_str("{5CDF2C82-841E-4546-9722-0CF74078229A}")
CLSID_PolicyConfigClient = _GUID.from_str("{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}")
IID_IPolicyConfig = _GUID.from_str("{F8679F50-850A-41CF-9C72-430F290290C8}")
PKEY_Device_FriendlyName = _PROPERTYKEY(
    _GUID.from_str("{A45C254E-DF1C-4EFD-8020-67D146A850E0}"), 14
)


def _vt_call(ptr: ctypes.c_void_p, idx: int, restype, argtypes, *args):
    vtbl = ctypes.cast(ptr, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
    fn_addr = vtbl[idx]
    proto = ctypes.WINFUNCTYPE(restype, ctypes.c_void_p, *argtypes)
    return proto(fn_addr)(ptr, *args)


def _release(ptr: ctypes.c_void_p | None) -> None:
    if ptr and ptr.value:
        try:
            _vt_call(ptr, 2, wintypes.ULONG, ())
        except Exception:
            pass


class _ComScope:
    def __init__(self) -> None:
        self._need_uninit = False

    def __enter__(self):
        hr = _ole32.CoInitializeEx(None, COINIT_MULTITHREADED)
        # S_OK (0) or S_FALSE (1) means we balance with CoUninitialize
        if hr in (0, 1):
            self._need_uninit = True
        return self

    def __exit__(self, *_args):
        if self._need_uninit:
            try:
                _ole32.CoUninitialize()
            except Exception:
                pass


def _create_enumerator() -> ctypes.c_void_p:
    enum_ptr = ctypes.c_void_p()
    hr = _ole32.CoCreateInstance(
        ctypes.byref(CLSID_MMDeviceEnumerator),
        None,
        CLSCTX_ALL,
        ctypes.byref(IID_IMMDeviceEnumerator),
        ctypes.byref(enum_ptr),
    )
    if hr != 0 or not enum_ptr.value:
        raise OSError(f"CoCreateInstance MMDeviceEnumerator failed: {hr:#x}")
    return enum_ptr


def _get_default_endpoint_volume(data_flow: int) -> tuple[ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]:
    enum_ptr = _create_enumerator()
    dev_ptr = ctypes.c_void_p()
    ep_ptr = ctypes.c_void_p()
    try:
        # IMMDeviceEnumerator::GetDefaultAudioEndpoint (vtable 4)
        hr = _vt_call(
            enum_ptr, 4, ctypes.HRESULT,
            (ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_void_p)),
            data_flow, E_CONSOLE, ctypes.byref(dev_ptr),
        )
        if hr != 0 or not dev_ptr.value:
            raise OSError(f"GetDefaultAudioEndpoint failed: {hr:#x}")
        # IMMDevice::Activate (vtable 3)
        hr = _vt_call(
            dev_ptr, 3, ctypes.HRESULT,
            (ctypes.POINTER(_GUID), wintypes.DWORD, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)),
            ctypes.byref(IID_IAudioEndpointVolume), CLSCTX_ALL, None, ctypes.byref(ep_ptr),
        )
        if hr != 0 or not ep_ptr.value:
            raise OSError(f"IMMDevice.Activate failed: {hr:#x}")
        return enum_ptr, dev_ptr, ep_ptr
    except Exception:
        _release(ep_ptr)
        _release(dev_ptr)
        _release(enum_ptr)
        raise


def get_master_volume() -> int:
    """Return current Windows master render volume (0..100)."""
    try:
        with _ComScope():
            enum_ptr, dev_ptr, ep_ptr = _get_default_endpoint_volume(E_RENDER)
            try:
                level = ctypes.c_float(0.0)
                _vt_call(
                    ep_ptr, 9, ctypes.HRESULT,
                    (ctypes.POINTER(ctypes.c_float),),
                    ctypes.byref(level),
                )
                return max(0, min(100, int(round(level.value * 100.0))))
            finally:
                _release(ep_ptr)
                _release(dev_ptr)
                _release(enum_ptr)
    except Exception:
        return -1


def set_master_volume(pct: int) -> tuple[bool, int, str]:
    """Set Windows master output volume directly to pct (0..100)."""
    try:
        target = max(0, min(100, int(pct)))
        with _ComScope():
            enum_ptr, dev_ptr, ep_ptr = _get_default_endpoint_volume(E_RENDER)
            try:
                hr = _vt_call(
                    ep_ptr, 7, ctypes.HRESULT,
                    (ctypes.c_float, ctypes.c_void_p),
                    ctypes.c_float(target / 100.0), None,
                )
                if hr != 0:
                    return False, -1, "Ses ayarlanamadı"
                if target > 0:
                    muted = wintypes.BOOL(0)
                    _vt_call(ep_ptr, 15, ctypes.HRESULT, (ctypes.POINTER(wintypes.BOOL),), ctypes.byref(muted))
                    if muted.value:
                        _vt_call(ep_ptr, 14, ctypes.HRESULT, (wintypes.BOOL, ctypes.c_void_p), 0, None)
                return True, target, f"Ses %{target}"
            finally:
                _release(ep_ptr)
                _release(dev_ptr)
                _release(enum_ptr)
    except Exception as exc:
        return False, -1, f"Ses hatası: {exc}"


def step_master_volume(delta_pct: int) -> tuple[bool, int, str]:
    """Adjust Windows master output volume by delta_pct (-100..+100)."""
    try:
        with _ComScope():
            enum_ptr, dev_ptr, ep_ptr = _get_default_endpoint_volume(E_RENDER)
            try:
                cur = ctypes.c_float(0.0)
                hr = _vt_call(
                    ep_ptr, 9, ctypes.HRESULT,
                    (ctypes.POINTER(ctypes.c_float),),
                    ctypes.byref(cur),
                )
                if hr != 0:
                    return False, -1, "Ses okunamadı"
                cur_pct = int(round(cur.value * 100.0))
                new_pct = max(0, min(100, cur_pct + int(delta_pct)))
                _vt_call(
                    ep_ptr, 7, ctypes.HRESULT,
                    (ctypes.c_float, ctypes.c_void_p),
                    ctypes.c_float(new_pct / 100.0), None,
                )
                if new_pct > 0:
                    # Unmute if raising volume above 0
                    muted = wintypes.BOOL(0)
                    _vt_call(ep_ptr, 15, ctypes.HRESULT, (ctypes.POINTER(wintypes.BOOL),), ctypes.byref(muted))
                    if muted.value and delta_pct > 0:
                        _vt_call(ep_ptr, 14, ctypes.HRESULT, (wintypes.BOOL, ctypes.c_void_p), 0, None)
                return True, new_pct, f"Ses %{new_pct}"
            finally:
                _release(ep_ptr)
                _release(dev_ptr)
                _release(enum_ptr)
    except Exception as exc:
        return False, -1, f"Ses hatası: {exc}"


def is_mic_muted() -> bool | None:
    """Return True if default capture device (microphone) is muted, False if live, None on error."""
    try:
        with _ComScope():
            enum_ptr, dev_ptr, ep_ptr = _get_default_endpoint_volume(E_CAPTURE)
            try:
                muted = wintypes.BOOL(0)
                hr = _vt_call(
                    ep_ptr, 15, ctypes.HRESULT,
                    (ctypes.POINTER(wintypes.BOOL),),
                    ctypes.byref(muted),
                )
                return bool(muted.value) if hr == 0 else None
            finally:
                _release(ep_ptr)
                _release(dev_ptr)
                _release(enum_ptr)
    except Exception:
        return None


def toggle_mic_mute() -> tuple[bool, bool, str]:
    """Toggle Windows default microphone mute state. Returns (ok, new_muted, message)."""
    try:
        with _ComScope():
            enum_ptr, dev_ptr, ep_ptr = _get_default_endpoint_volume(E_CAPTURE)
            try:
                muted = wintypes.BOOL(0)
                hr = _vt_call(
                    ep_ptr, 15, ctypes.HRESULT,
                    (ctypes.POINTER(wintypes.BOOL),),
                    ctypes.byref(muted),
                )
                if hr != 0:
                    return False, False, "Mikrofon yok"
                nxt = 0 if muted.value else 1
                hr = _vt_call(
                    ep_ptr, 14, ctypes.HRESULT,
                    (wintypes.BOOL, ctypes.c_void_p),
                    nxt, None,
                )
                if hr != 0:
                    return False, bool(muted.value), "Mikrofon değişmedi"
                is_m = bool(nxt)
                return True, is_m, "Mikrofon KAPALI" if is_m else "Mikrofon AÇIK"
            finally:
                _release(ep_ptr)
                _release(dev_ptr)
                _release(enum_ptr)
    except Exception:
        return False, False, "Mikrofon bulunamadı"


def _device_id_and_name(dev_ptr: ctypes.c_void_p) -> tuple[str, str]:
    dev_id_ptr = wintypes.LPWSTR()
    dev_id = ""
    if _vt_call(dev_ptr, 5, ctypes.HRESULT, (ctypes.POINTER(wintypes.LPWSTR),), ctypes.byref(dev_id_ptr)) == 0:
        if dev_id_ptr.value:
            dev_id = str(dev_id_ptr.value)
        _ole32.CoTaskMemFree(dev_id_ptr)

    name = dev_id
    prop_ptr = ctypes.c_void_p()
    if _vt_call(dev_ptr, 4, ctypes.HRESULT, (wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p)), STGM_READ, ctypes.byref(prop_ptr)) == 0 and prop_ptr.value:
        try:
            pv = _PROPVARIANT()
            if _vt_call(prop_ptr, 5, ctypes.HRESULT, (ctypes.POINTER(_PROPERTYKEY), ctypes.POINTER(_PROPVARIANT)), ctypes.byref(PKEY_Device_FriendlyName), ctypes.byref(pv)) == 0:
                if pv.vt == VT_LPWSTR and pv.pwszVal:
                    name = str(pv.pwszVal)
                _ole32.PropVariantClear(ctypes.byref(pv))
        finally:
            _release(prop_ptr)
    return dev_id, name


def list_audio_outputs() -> list[dict[str, Any]]:
    """List active Windows audio playback endpoints and mark current default."""
    out: list[dict[str, Any]] = []
    try:
        with _ComScope():
            enum_ptr = _create_enumerator()
            try:
                cur_id = ""
                def_dev = ctypes.c_void_p()
                if _vt_call(enum_ptr, 4, ctypes.HRESULT, (ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_void_p)), E_RENDER, E_CONSOLE, ctypes.byref(def_dev)) == 0 and def_dev.value:
                    cur_id, _ = _device_id_and_name(def_dev)
                    _release(def_dev)

                coll = ctypes.c_void_p()
                if _vt_call(enum_ptr, 3, ctypes.HRESULT, (ctypes.c_int, wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p)), E_RENDER, DEVICE_STATE_ACTIVE, ctypes.byref(coll)) == 0 and coll.value:
                    try:
                        count = wintypes.UINT(0)
                        _vt_call(coll, 3, ctypes.HRESULT, (ctypes.POINTER(wintypes.UINT),), ctypes.byref(count))
                        for i in range(int(count.value)):
                            d = ctypes.c_void_p()
                            if _vt_call(coll, 4, ctypes.HRESULT, (wintypes.UINT, ctypes.POINTER(ctypes.c_void_p)), i, ctypes.byref(d)) == 0 and d.value:
                                try:
                                    did, dname = _device_id_and_name(d)
                                    if did:
                                        out.append({"id": did, "name": dname, "default": did == cur_id})
                                finally:
                                    _release(d)
                    finally:
                        _release(coll)
            finally:
                _release(enum_ptr)
    except Exception:
        pass
    return out


def cycle_audio_output() -> tuple[bool, str]:
    """Cycle Windows default playback device to the next active render endpoint."""
    devices = list_audio_outputs()
    if len(devices) < 2:
        if devices:
            short = devices[0]["name"].split("(")[0].strip()[:22]
            return False, f"Tek ses cihazı: {short}"
        return False, "Ses çıkışı bulunamadı"

    cur_idx = next((i for i, d in enumerate(devices) if d["default"]), 0)
    nxt = devices[(cur_idx + 1) % len(devices)]

    try:
        with _ComScope():
            pc_ptr = ctypes.c_void_p()
            hr = _ole32.CoCreateInstance(
                ctypes.byref(CLSID_PolicyConfigClient),
                None,
                CLSCTX_INPROC_SERVER,
                ctypes.byref(IID_IPolicyConfig),
                ctypes.byref(pc_ptr),
            )
            if hr != 0 or not pc_ptr.value:
                return False, f"PolicyConfig açılamadı ({hr:#x})"
            try:
                for role in (E_CONSOLE, E_MULTIMEDIA, E_COMMUNICATIONS):
                    hr_set = _vt_call(
                        pc_ptr, 13, ctypes.HRESULT,
                        (wintypes.LPCWSTR, ctypes.c_int),
                        nxt["id"], role,
                    )
                    if hr_set != 0 and role == E_CONSOLE:
                        return False, f"Ses aygıtı geçemedi ({hr_set:#x})"
            finally:
                _release(pc_ptr)
        short = nxt["name"].split("(")[0].strip()[:22] or nxt["name"][:22]
        return True, f"Çıkış: {short}"
    except Exception as exc:
        return False, f"Çıkış hatası: {exc}"


def get_default_audio_short_name() -> str:
    """Return short <=11-char display name of current Windows default playback endpoint."""
    devices = list_audio_outputs()
    cur = next((d for d in devices if d.get("default")), devices[0] if devices else None)
    if not cur:
        return "Ses"
    raw = str(cur.get("name") or "")
    # Prefer informative model inside parens like '(soundcore Q21i NC)' -> 'Q21i NC'
    m = re.search(r"\(([^)]+)\)", raw)
    if m:
        inner = m.group(1).strip()
        if "realtek" in inner.lower():
            base = raw.split("(")[0].strip()
            return (base or "Speaker")[:11]
        parts = inner.split()
        if len(parts) >= 2 and len(" ".join(parts[-2:])) <= 11:
            return " ".join(parts[-2:])[:11]
        return inner[:11]
    return raw.split("(")[0].strip()[:11] or "Ses"


def get_brightness() -> int:
    """Read current internal display brightness (0..100) via WMI, or -1 if unsupported."""
    ps = "(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightness | Select-Object -First 1).CurrentBrightness"
    try:
        res = subprocess.run(
            ["powershell.exe", "-NoProfile", "-WindowStyle", "Hidden", "-Command", ps],
            capture_output=True,
            text=True,
            timeout=3,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        if res.returncode == 0 and res.stdout.strip().isdigit():
            return max(0, min(100, int(res.stdout.strip())))
    except Exception:
        pass
    return -1


def step_brightness(delta_pct: int) -> tuple[bool, int, str]:
    """Adjust internal display brightness via WMI by delta_pct (-100..+100)."""
    ps = (
        "$ErrorActionPreference='Stop';"
        "$cur=(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightness | Select-Object -First 1).CurrentBrightness;"
        f"$nxt=[Math]::Max(0,[Math]::Min(100,[int]$cur + ({int(delta_pct)})));"
        "(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightnessMethods | Select-Object -First 1)"
        "| Invoke-CimMethod -MethodName WmiSetBrightness -Arguments @{Timeout=1;Brightness=[byte]$nxt} | Out-Null;"
        "Write-Output $nxt"
    )
    try:
        res = subprocess.run(
            ["powershell.exe", "-NoProfile", "-WindowStyle", "Hidden", "-Command", ps],
            capture_output=True,
            text=True,
            timeout=4,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        if res.returncode == 0 and res.stdout.strip().isdigit():
            val = int(res.stdout.strip())
            return True, val, f"Parlaklık %{val}"
        return False, -1, "Parlaklık desteklenmiyor"
    except Exception:
        return False, -1, "Parlaklık ayarlanamadı"


def set_brightness(target_pct: int) -> tuple[bool, int, str]:
    """Set internal display brightness directly (0..100) via WMI."""
    t = max(0, min(100, int(target_pct)))
    ps = (
        "$ErrorActionPreference='Stop';"
        "(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightnessMethods | Select-Object -First 1)"
        f"| Invoke-CimMethod -MethodName WmiSetBrightness -Arguments @{{Timeout=1;Brightness=[byte]{t}}} | Out-Null;"
        f"Write-Output {t}"
    )
    try:
        res = subprocess.run(
            ["powershell.exe", "-NoProfile", "-WindowStyle", "Hidden", "-Command", ps],
            capture_output=True,
            text=True,
            timeout=4,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        if res.returncode == 0:
            return True, t, f"Parlaklık %{t}"
        return False, -1, "Parlaklık desteklenmiyor"
    except Exception:
        return False, -1, "Parlaklık ayarlanamadı"


def lock_workstation() -> tuple[bool, str]:
    """Lock the Windows session immediately."""
    try:
        ok = bool(_user32.LockWorkStation())
        return ok, "Ekran kilitlendi" if ok else "Kilitlenemedi"
    except Exception:
        return False, "Kilitlenemedi"


# WNF_SHEL_QUIETHOURS_ACTIVE_PROFILE_CHANGED (Windows 10/11 Focus Assist / DND)
_WNF_DND_NAME = (ctypes.c_uint32 * 2)(0xA3BF1C75, 0x0D83063E)
_NOTIF_REG_PATH = r"Software\Microsoft\Windows\CurrentVersion\Notifications\Settings"
_NL_REG_PATH = (
    r"Software\Microsoft\Windows\CurrentVersion\CloudStore\Store\DefaultAccount\Current"
    r"\default$windows.data.bluelightreduction.bluelightreductionstate"
    r"\windows.data.bluelightreduction.bluelightreductionstate"
)


def is_dnd_active() -> bool:
    """Return True when Windows Focus Assist / Do Not Disturb is active."""
    try:
        nt = ctypes.windll.ntdll
        stamp = ctypes.c_uint32(0)
        buf = (ctypes.c_uint32 * 4)()
        sz = ctypes.c_uint32(16)
        rc = nt.NtQueryWnfStateData(
            ctypes.byref(_WNF_DND_NAME), None, None,
            ctypes.byref(stamp), ctypes.byref(buf), ctypes.byref(sz),
        )
        if rc == 0 and sz.value >= 4:
            return int(buf[0]) != 0
    except Exception:
        pass
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, _NOTIF_REG_PATH) as k:
            val, _ = winreg.QueryValueEx(k, "NOC_GLOBAL_SETTING_TOASTS_ENABLED")
            return int(val) == 0
    except Exception:
        return False


def toggle_dnd() -> tuple[bool, bool, str]:
    """Toggle Windows Focus Assist / Do Not Disturb (Alarms Only <-> Off)."""
    cur = is_dnd_active()
    nxt_val = 0 if cur else 2
    try:
        nt = ctypes.windll.ntdll
        buf = ctypes.c_uint32(nxt_val)
        rc = nt.NtUpdateWnfStateData(
            ctypes.byref(_WNF_DND_NAME),
            ctypes.byref(buf),
            4,
            None,
            None,
            0,
            0,
        )
        if rc == 0:
            active = not cur
            return True, active, "Odak (DND) AÇIK" if active else "Odak (DND) KAPALI"
    except Exception:
        pass
    try:
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, _NOTIF_REG_PATH, 0, winreg.KEY_ALL_ACCESS) as k:
            toast_on = 1 if cur else 0
            winreg.SetValueEx(k, "NOC_GLOBAL_SETTING_TOASTS_ENABLED", 0, winreg.REG_DWORD, toast_on)
            active = not cur
            return True, active, "Odak (DND) AÇIK" if active else "Odak (DND) KAPALI"
    except Exception as exc:
        return False, cur, f"DND hatası: {exc}"


def is_night_light_on() -> bool:
    """Return True if Windows Night Light CloudStore state indicates enabled."""
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, _NL_REG_PATH) as k:
            data, _ = winreg.QueryValueEx(k, "Data")
            b = bytes(data)
            if len(b) >= 24:
                return b[18] == 0x15 or (len(b) > 24 and b[23] == 0x10 and b[24] == 0x00)
            return False
    except Exception:
        return False


def toggle_night_light() -> tuple[bool, bool, str]:
    """Toggle Windows 11 Night Light via CloudStore registry blob."""
    try:
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, _NL_REG_PATH, 0, winreg.KEY_ALL_ACCESS) as k:
            try:
                raw, _ = winreg.QueryValueEx(k, "Data")
                data = bytearray(raw)
            except FileNotFoundError:
                data = bytearray()

            if len(data) < 25:
                # Initialize valid 43-byte ON state blob from Windows default schema
                import time
                ts = int((time.time() + 11644473600) * 10_000_000) & ((1 << 40) - 1)
                ts_bytes = ts.to_bytes(5, "little")
                new_data = bytearray([
                    0x43, 0x42, 0x01, 0x00, 0x0A, 0x02, 0x01, 0x00, 0x2A, 0x06,
                    *ts_bytes, 0x2A, 0x2B, 0x0E, 0x15, 0x43, 0x42, 0x01, 0x00,
                    0x10, 0x00, 0xD0, 0x0A, 0x02, 0xC6, 0x14, 0xB8, 0x8E, 0x94,
                    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                ])
                winreg.SetValueEx(k, "Data", 0, winreg.REG_BINARY, bytes(new_data))
                return True, True, "Gece Işığı AÇIK"

            currently_on = data[18] == 0x15
            new_data = bytearray(data)
            if currently_on:
                new_data[18] = 0x13
                # Drop 0x10 0x00 marker at bytes 23..24
                if len(new_data) > 24 and new_data[23] == 0x10 and new_data[24] == 0x00:
                    del new_data[23:25]
            else:
                new_data[18] = 0x15
                if len(new_data) > 24 and not (new_data[23] == 0x10 and new_data[24] == 0x00):
                    new_data[23:23] = bytes([0x10, 0x00])
            # Bump timestamp bits so Windows Shell picks up registry change
            for idx in range(10, min(15, len(new_data))):
                if new_data[idx] < 0xFF:
                    new_data[idx] += 1
                    break
            winreg.SetValueEx(k, "Data", 0, winreg.REG_BINARY, bytes(new_data))
            nxt = not currently_on
            return True, nxt, "Gece Işığı AÇIK" if nxt else "Gece Işığı KAPALI"
    except Exception as exc:
        return False, is_night_light_on(), f"Gece Işığı hatası: {exc}"
