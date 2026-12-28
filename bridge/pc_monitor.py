"""Pure stdlib Windows PC Telemetry, Mic ON-AIR & Render Guard for Clawd Ekran.

Zero external packages (uses ctypes Win32 APIs, winreg, and nvidia-smi).
Monitors:
  - CPU %, RAM GB/%, Disk C: free GB/%
  - NVIDIA GPU name, temp (C), load %, VRAM used/total GB/%
  - Active foreground application (for context-aware macros + 6500K bias light)
  - Windows microphone active status (auto ON AIR sign)
  - Heavy Render/Export watcher (#1 Render Guard + #10 Break Coach)
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
from pathlib import Path
import subprocess
import time
from typing import Any
import winreg

CREATE_NO_WINDOW = 0x08000000

_CACHED_CPU_NAME: str | None = None


def get_cpu_short_name() -> str:
    global _CACHED_CPU_NAME
    if _CACHED_CPU_NAME is not None:
        return _CACHED_CPU_NAME
    name = "CPU"
    try:
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as k:
            raw, _ = winreg.QueryValueEx(k, "ProcessorNameString")
        s = str(raw or "").strip()
        for cut in (" w/", " with ", " W/"):
            if cut in s:
                s = s.split(cut)[0]
        for junk in (
            "(R)", "(TM)", "AMD ", "Intel ", "Core ", "Processor",
            "with Radeon Graphics", "12-Core", "8-Core", "16-Core", "6-Core",
        ):
            s = s.replace(junk, " ")
        if "CPU @" in s:
            s = s.split("CPU @")[0]
        if "@" in s:
            s = s.split("@")[0]
        s = " ".join(s.split()).strip()
        if s:
            name = s[:16]
    except Exception:
        name = "CPU"
    _CACHED_CPU_NAME = name
    return name

# ------------------------------------------------------------------ CPU / RAM / DISK
class _FILETIME(ctypes.Structure):
    _fields_ = [("dwLowDateTime", wintypes.DWORD), ("dwHighDateTime", wintypes.DWORD)]


class _MEMORYSTATUSEX(ctypes.Structure):
    _fields_ = [
        ("dwLength", wintypes.DWORD),
        ("dwMemoryLoad", wintypes.DWORD),
        ("ullTotalPhys", ctypes.c_uint64),
        ("ullAvailPhys", ctypes.c_uint64),
        ("ullTotalPageFile", ctypes.c_uint64),
        ("ullAvailPageFile", ctypes.c_uint64),
        ("ullTotalVirtual", ctypes.c_uint64),
        ("ullAvailVirtual", ctypes.c_uint64),
        ("ullAvailExtendedVirtual", ctypes.c_uint64),
    ]


def _ft_to_int(ft: _FILETIME) -> int:
    return (ft.dwHighDateTime << 32) | ft.dwLowDateTime


_prev_cpu: tuple[int, int, int] | None = None
_last_cpu_pct: int = 0


class _PDH_FMT_COUNTERVALUE(ctypes.Structure):
    _fields_ = [
        ("CStatus", wintypes.DWORD),
        ("pad", wintypes.DWORD),
        ("doubleValue", ctypes.c_double),
    ]


class _PDH_FMT_COUNTERVALUE_ITEM_W(ctypes.Structure):
    _fields_ = [
        ("szName", wintypes.LPWSTR),
        ("FmtValue", _PDH_FMT_COUNTERVALUE),
    ]


class CpuTempReader:
    """Reads highest valid ACPI/Thermal Zone temperature in Celsius via persistent PDH handle."""

    def __init__(self):
        self._pdh = None
        self._query = wintypes.HANDLE()
        self._counter = wintypes.HANDLE()
        self._ok = False
        self._last_temp = -1
        self._last_poll = 0.0
        try:
            pdh = ctypes.windll.pdh
            if pdh.PdhOpenQueryW(None, 0, ctypes.byref(self._query)) == 0:
                if pdh.PdhAddEnglishCounterW(
                    self._query,
                    r"\Thermal Zone Information(*)\Temperature",
                    0,
                    ctypes.byref(self._counter),
                ) == 0:
                    self._pdh = pdh
                    self._ok = True
        except Exception:
            self._ok = False

    def read_celsius(self) -> int:
        if not self._ok or not self._pdh:
            return -1
        now = time.time()
        if self._last_poll > 0 and (now - self._last_poll) < 1.5:
            return self._last_temp
        self._last_poll = now
        try:
            if self._pdh.PdhCollectQueryData(self._query) != 0:
                return self._last_temp
            buf_sz = wintypes.DWORD(0)
            cnt = wintypes.DWORD(0)
            self._pdh.PdhGetFormattedCounterArrayW(
                self._counter, 0x00000200, ctypes.byref(buf_sz), ctypes.byref(cnt), None
            )
            if buf_sz.value == 0 or cnt.value == 0:
                return self._last_temp
            raw = (ctypes.c_byte * buf_sz.value)()
            if (
                self._pdh.PdhGetFormattedCounterArrayW(
                    self._counter, 0x00000200, ctypes.byref(buf_sz), ctypes.byref(cnt), raw
                )
                != 0
            ):
                return self._last_temp
            items = ctypes.cast(raw, ctypes.POINTER(_PDH_FMT_COUNTERVALUE_ITEM_W))
            best_c = -1
            for i in range(cnt.value):
                item = items[i]
                if item.FmtValue.CStatus != 0:
                    continue
                k = item.FmtValue.doubleValue
                if 274.0 <= k <= 395.0:
                    c = int(round(k - 273.15))
                    if c > best_c:
                        best_c = c
            if best_c > 0:
                self._last_temp = best_c
        except Exception:
            pass
        return self._last_temp


class CpuFreqReader:
    """Reads live dynamic CPU clock speed in GHz via PDH % Processor Performance * nominal MHz."""

    def __init__(self):
        self._pdh = None
        self._query = wintypes.HANDLE()
        self._counter = wintypes.HANDLE()
        self._ok = False
        self._base_mhz = self._read_base_mhz()
        self._last_ghz = round(self._base_mhz / 1000.0, 2) if self._base_mhz > 0 else 0.0
        self._last_poll = 0.0
        try:
            pdh = ctypes.windll.pdh
            if pdh.PdhOpenQueryW(None, 0, ctypes.byref(self._query)) == 0:
                if pdh.PdhAddEnglishCounterW(
                    self._query,
                    r"\Processor Information(_Total)\% Processor Performance",
                    0,
                    ctypes.byref(self._counter),
                ) == 0:
                    pdh.PdhCollectQueryData(self._query)  # prime baseline
                    self._pdh = pdh
                    self._ok = True
        except Exception:
            self._ok = False

    @staticmethod
    def _read_base_mhz() -> float:
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as k:
                mhz, _ = winreg.QueryValueEx(k, "~MHz")
            return float(mhz or 0)
        except Exception:
            return 0.0

    def read_ghz(self) -> float:
        now = time.time()
        if self._last_poll > 0 and (now - self._last_poll) < 1.0:
            return self._last_ghz
        self._last_poll = now
        if self._ok and self._pdh and self._base_mhz > 0:
            try:
                if self._pdh.PdhCollectQueryData(self._query) == 0:
                    val = _PDH_FMT_COUNTERVALUE()
                    # 0x8200 = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100 (preserves turbo boost GHz)
                    if self._pdh.PdhGetFormattedCounterValue(
                        self._counter, 0x00008200, None, ctypes.byref(val)
                    ) == 0 and val.CStatus in (0, 1):
                        pct = float(val.doubleValue)
                        if 5.0 <= pct <= 350.0:
                            ghz = (self._base_mhz * (pct / 100.0)) / 1000.0
                            if 0.3 <= ghz <= 9.0:
                                self._last_ghz = round(ghz, 2)
                                return self._last_ghz
            except Exception:
                pass
        if self._base_mhz > 0 and self._last_ghz <= 0.0:
            self._last_ghz = round(self._base_mhz / 1000.0, 2)
        return self._last_ghz


class _MIB_IFROW(ctypes.Structure):
    _fields_ = [
        ("wszName", ctypes.c_wchar * 256),
        ("dwIndex", wintypes.DWORD),
        ("dwType", wintypes.DWORD),
        ("dwMtu", wintypes.DWORD),
        ("dwSpeed", wintypes.DWORD),
        ("dwPhysAddrLen", wintypes.DWORD),
        ("bPhysAddr", ctypes.c_ubyte * 8),
        ("dwAdminStatus", wintypes.DWORD),
        ("dwOperStatus", wintypes.DWORD),
        ("dwLastChange", wintypes.DWORD),
        ("dwInOctets", wintypes.DWORD),
        ("dwInUcastPkts", wintypes.DWORD),
        ("dwInNUcastPkts", wintypes.DWORD),
        ("dwInDiscards", wintypes.DWORD),
        ("dwInErrors", wintypes.DWORD),
        ("dwInUnknownProtos", wintypes.DWORD),
        ("dwOutOctets", wintypes.DWORD),
        ("dwOutUcastPkts", wintypes.DWORD),
        ("dwOutNUcastPkts", wintypes.DWORD),
        ("dwOutDiscards", wintypes.DWORD),
        ("dwOutErrors", wintypes.DWORD),
        ("dwOutQLen", wintypes.DWORD),
        ("dwDescrLen", wintypes.DWORD),
        ("bDescr", ctypes.c_char * 256),
    ]


def _fmt_net(kbps: float) -> str:
    if kbps >= 1024.0:
        return f"{kbps / 1024.0:.1f} MB/s"
    if kbps >= 1.0:
        return f"{int(round(kbps))} KB/s"
    return "0 KB/s"


class NetSpeedMonitor:
    """Measures live Ethernet + Wi-Fi download/upload rates via iphlpapi GetIfTable."""

    def __init__(self):
        self._iphlp = ctypes.windll.iphlpapi
        self._prev: tuple[float, int, int] | None = None
        self.poll()

    def _read_totals(self) -> tuple[int, int]:
        sz = wintypes.DWORD(0)
        self._iphlp.GetIfTable(None, ctypes.byref(sz), False)
        if sz.value == 0:
            return 0, 0
        buf = (ctypes.c_ubyte * sz.value)()
        if self._iphlp.GetIfTable(buf, ctypes.byref(sz), False) != 0:
            return 0, 0
        num = ctypes.cast(buf, ctypes.POINTER(wintypes.DWORD))[0]
        rows = ctypes.cast(ctypes.byref(buf, 4), ctypes.POINTER(_MIB_IFROW))
        rx, tx = 0, 0
        for i in range(num):
            r = rows[i]
            if r.dwType not in (6, 71):  # Ethernet (6) or Wi-Fi (71)
                continue
            desc = bytes(r.bDescr[: r.dwDescrLen]).decode("ascii", errors="ignore")
            if any(tag in desc for tag in ("Filter", "QoS", "WFP", "Miniport")):
                continue
            rx += int(r.dwInOctets)
            tx += int(r.dwOutOctets)
        return rx, tx

    def poll(self) -> tuple[float, float]:
        now = time.time()
        rx, tx = self._read_totals()
        dl_kbps, ul_kbps = 0.0, 0.0
        if self._prev is not None:
            p_ts, p_rx, p_tx = self._prev
            dt = max(0.05, now - p_ts)
            d_rx = (rx - p_rx) & 0xFFFFFFFF
            d_tx = (tx - p_tx) & 0xFFFFFFFF
            # Guard against multi-interface reset noise
            if d_rx < 2_000_000_000:
                dl_kbps = (d_rx / 1024.0) / dt
            if d_tx < 2_000_000_000:
                ul_kbps = (d_tx / 1024.0) / dt
        self._prev = (now, rx, tx)
        return dl_kbps, ul_kbps


def get_cpu_percent() -> int:
    global _prev_cpu, _last_cpu_pct
    idle, kernel, user = _FILETIME(), _FILETIME(), _FILETIME()
    if not ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user)):
        return _last_cpu_pct
    i, k, u = _ft_to_int(idle), _ft_to_int(kernel), _ft_to_int(user)
    if _prev_cpu is not None:
        pi, pk, pu = _prev_cpu
        di, dk, du = i - pi, k - pk, u - pu
        total = dk + du
        if total > 0:
            _last_cpu_pct = max(0, min(100, int(round((total - di) * 100.0 / total))))
    _prev_cpu = (i, k, u)
    return _last_cpu_pct


def get_ram_info() -> tuple[float, float, int]:
    used_gb, total_gb, _avail_gb, pct = get_ram_details()
    return used_gb, total_gb, pct


def get_ram_details() -> tuple[float, float, float, int]:
    ms = _MEMORYSTATUSEX()
    ms.dwLength = ctypes.sizeof(ms)
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(ms)):
        return 0.0, 0.0, 0.0, 0
    total_gb = ms.ullTotalPhys / (1024 ** 3)
    avail_gb = ms.ullAvailPhys / (1024 ** 3)
    used_gb = max(0.0, total_gb - avail_gb)
    return round(used_gb, 1), round(total_gb, 1), round(avail_gb, 1), int(ms.dwMemoryLoad)


def get_disk_info(drive: str = "C:\\") -> tuple[int, int, int]:
    free_avail = ctypes.c_uint64(0)
    total_bytes = ctypes.c_uint64(0)
    total_free = ctypes.c_uint64(0)
    ok = ctypes.windll.kernel32.GetDiskFreeSpaceExW(
        ctypes.c_wchar_p(drive),
        ctypes.byref(free_avail),
        ctypes.byref(total_bytes),
        ctypes.byref(total_free),
    )
    if not ok or total_bytes.value == 0:
        return 0, 0, 0
    free_gb = int(free_avail.value // (1024 ** 3))
    total_gb = int(total_bytes.value // (1024 ** 3))
    used_pct = max(0, min(100, int(round((total_bytes.value - free_avail.value) * 100.0 / total_bytes.value))))
    return free_gb, total_gb, used_pct


# ------------------------------------------------------------------ GPU (nvidia-smi)
_gpu_cache: tuple[float, dict[str, Any]] = (0.0, {
    "gpu_name": "GPU",
    "gpu_temp": 0,
    "gpu_pct": 0,
    "vram_used_gb": 0.0,
    "vram_total_gb": 0.0,
    "vram_pct": 0,
})


def get_gpu_info() -> dict[str, Any]:
    global _gpu_cache
    now = time.time()
    if now - _gpu_cache[0] < 2.0:
        return _gpu_cache[1]
    out = dict(_gpu_cache[1])
    try:
        res = subprocess.run(
            [
                "nvidia-smi",
                "--query-gpu=name,temperature.gpu,utilization.gpu,memory.used,memory.total",
                "--format=csv,noheader,nounits",
            ],
            capture_output=True,
            text=True,
            timeout=2,
            creationflags=CREATE_NO_WINDOW,
        )
        if res.returncode == 0 and res.stdout.strip():
            parts = [p.strip() for p in res.stdout.strip().splitlines()[0].split(",")]
            if len(parts) >= 5:
                raw_name = parts[0].replace("NVIDIA GeForce ", "").replace(" Laptop GPU", "").strip()
                temp = int(round(float(parts[1])))
                util = int(round(float(parts[2])))
                v_used = float(parts[3]) / 1024.0
                v_tot = float(parts[4]) / 1024.0
                v_pct = int(round(v_used * 100.0 / v_tot)) if v_tot > 0 else 0
                out = {
                    "gpu_name": raw_name[:18] or "GPU",
                    "gpu_temp": temp,
                    "gpu_pct": util,
                    "vram_used_gb": round(v_used, 1),
                    "vram_total_gb": round(v_tot, 1),
                    "vram_pct": max(0, min(100, v_pct)),
                }
    except Exception:
        pass
    _gpu_cache = (now, out)
    return out


# ------------------------------------------------------------------ FOREGROUND APP
def get_foreground_info() -> tuple[str, str]:
    """Return (process_exe_lower, window_title) of the foreground window."""
    try:
        u32 = ctypes.windll.user32
        hwnd = u32.GetForegroundWindow()
        if not hwnd:
            return "", ""
        tlen = u32.GetWindowTextLengthW(hwnd)
        title = ""
        if tlen > 0:
            tbuf = ctypes.create_unicode_buffer(tlen + 1)
            u32.GetWindowTextW(hwnd, tbuf, len(tbuf))
            title = " ".join(tbuf.value.split())
        pid = wintypes.DWORD(0)
        u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        exe = ""
        if pid.value:
            PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
            hproc = ctypes.windll.kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid.value)
            if hproc:
                try:
                    buf = ctypes.create_unicode_buffer(512)
                    size = wintypes.DWORD(len(buf))
                    if ctypes.windll.kernel32.QueryFullProcessImageNameW(hproc, 0, buf, ctypes.byref(size)):
                        exe = Path(buf.value).name.lower()
                finally:
                    ctypes.windll.kernel32.CloseHandle(hproc)
        return exe, title
    except Exception:
        return "", ""


def get_foreground_app() -> str:
    exe, _title = get_foreground_info()
    return exe


# ------------------------------------------------------------------ MIC ON AIR
def _check_mic_key(root_path: str) -> bool:
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, root_path) as key:
            i = 0
            while True:
                try:
                    sub_name = winreg.EnumKey(key, i)
                    i += 1
                except OSError:
                    break
                if sub_name == "NonPackaged":
                    if _check_mic_key(root_path + r"\NonPackaged"):
                        return True
                    continue
                try:
                    with winreg.OpenKey(key, sub_name) as sub:
                        start, _ = winreg.QueryValueEx(sub, "LastUsedTimeStart")
                        stop, _ = winreg.QueryValueEx(sub, "LastUsedTimeStop")
                        if int(start) > 0 and int(stop) == 0:
                            return True
                except OSError:
                    continue
    except OSError:
        pass
    return False


def is_mic_active() -> bool:
    return _check_mic_key(r"SOFTWARE\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone")


# ------------------------------------------------------------------ RENDER GUARD
RENDER_PROCS = {
    "adobe media encoder.exe": "Media Encoder",
    "aerender.exe": "AE Render",
    "ffmpeg.exe": "FFmpeg",
}
EDIT_PROCS = {
    "adobe premiere pro.exe": "Premiere Pro",
    "afterfx.exe": "After Effects",
    "resolve.exe": "DaVinci Resolve",
}


class RenderGuard:
    """Watches dedicated render processes or sustained Premiere/AE/Resolve render load."""

    def __init__(self):
        self._last_scan = 0.0
        self._procs: set[str] = set()
        self._active = False
        self._app = ""
        self._started_at = 0.0
        self._done_id = 0
        self._done_payload: dict[str, Any] | None = None
        self._done_until = 0.0

    def _scan_procs(self) -> set[str]:
        now = time.time()
        if now - self._last_scan < 3.0:
            return self._procs
        self._last_scan = now
        found: set[str] = set()
        try:
            res = subprocess.run(
                ["tasklist", "/FO", "CSV", "/NH"],
                capture_output=True,
                text=True,
                timeout=2,
                creationflags=CREATE_NO_WINDOW,
            )
            if res.returncode == 0:
                for line in res.stdout.splitlines():
                    if not line.startswith('"'):
                        continue
                    exe = line.split('"', 2)[1].strip().lower()
                    if exe in RENDER_PROCS or exe in EDIT_PROCS:
                        found.add(exe)
        except Exception:
            pass
        self._procs = found
        return found

    def poll(self, cpu_pct: int, gpu: dict[str, Any]) -> tuple[dict[str, Any] | None, dict[str, Any] | None, bool]:
        now = time.time()
        procs = self._scan_procs()

        detected_app = ""
        for exe, label in RENDER_PROCS.items():
            if exe in procs:
                detected_app = label
                break
        if not detected_app and (gpu["gpu_pct"] >= 55 or cpu_pct >= 75):
            for exe, label in EDIT_PROCS.items():
                if exe in procs:
                    detected_app = label
                    break

        is_rendering = bool(detected_app)
        if is_rendering:
            if not self._active:
                self._active = True
                self._started_at = now
            self._app = detected_app
        else:
            if self._active:
                dur_sec = int(now - self._started_at)
                if dur_sec >= 20:
                    self._done_id += 1
                    mins = max(1, dur_sec // 60)
                    self._done_payload = {
                        "id": self._done_id,
                        "app": self._app,
                        "dur": f"{dur_sec} sn" if dur_sec < 60 else f"{mins} dk",
                    }
                    self._done_until = now + 7.0
            self._active = False

        render_obj = None
        if self._active:
            sec = max(0, int(now - self._started_at))
            render_obj = {
                "active": True,
                "app": self._app,
                "elapsed": f"{sec // 60}:{sec % 60:02d}",
                "sec": sec,
                "gpu_temp": gpu["gpu_temp"],
                "gpu_pct": gpu["gpu_pct"],
                "vram_pct": gpu["vram_pct"],
                "break_tip": "Render sürüyor · 3 dk gözünü dinlendir, su iç!" if sec >= 120 else "",
            }

        done_obj = self._done_payload if (self._done_payload and now < self._done_until) else None
        has_editor_running = any(exe in procs for exe in EDIT_PROCS)
        return render_obj, done_obj, has_editor_running


class PCMonitor:
    def __init__(self):
        self.render_guard = RenderGuard()
        self.cpu_temp = CpuTempReader()
        self.cpu_freq = CpuFreqReader()
        self.net_mon = NetSpeedMonitor()
        get_cpu_percent()  # prime CPU delta
        self.cpu_temp.read_celsius()
        self.cpu_freq.read_ghz()

    def snapshot(self) -> dict[str, Any]:
        cpu_pct = get_cpu_percent()
        cpu_temp = self.cpu_temp.read_celsius()
        cpu_ghz = self.cpu_freq.read_ghz()
        ram_used, ram_tot, ram_avail, ram_pct = get_ram_details()
        disk_free, disk_tot, disk_pct = get_disk_info("C:\\")
        gpu = get_gpu_info()
        dl_kbps, ul_kbps = self.net_mon.poll()
        fg_app, fg_title = get_foreground_info()
        mic = is_mic_active()
        render_obj, render_done, _has_ed = self.render_guard.poll(cpu_pct, gpu)

        fg_clean = fg_app.replace(".exe", "").replace("adobe ", "").strip()[:16] or "masaüstü"
        grading = fg_app in EDIT_PROCS

        return {
            "pc": {
                "cpu_name": get_cpu_short_name(),
                "cpu_pct": cpu_pct,
                "cpu_temp": cpu_temp,
                "cpu_ghz": cpu_ghz,
                "ram_used": ram_used,
                "ram_total": ram_tot,
                "ram_avail": ram_avail,
                "ram_pct": ram_pct,
                "disk_free": disk_free,
                "disk_total": disk_tot,
                "disk_pct": disk_pct,
                "gpu_name": gpu["gpu_name"],
                "gpu_temp": gpu["gpu_temp"],
                "gpu_pct": gpu["gpu_pct"],
                "vram_used": gpu["vram_used_gb"],
                "vram_total": gpu["vram_total_gb"],
                "vram_pct": gpu["vram_pct"],
                "net_dl": _fmt_net(dl_kbps),
                "net_ul": _fmt_net(ul_kbps),
                "net_dl_kbps": round(dl_kbps, 1),
                "net_ul_kbps": round(ul_kbps, 1),
                "fg": fg_clean,
            },
            "render": render_obj,
            "render_done": render_done,
            "mic": mic,
            "grading": grading,
            "fg_app": fg_app,
            "fg_title": fg_title,
        }


if __name__ == "__main__":
    import json

    mon = PCMonitor()
    time.sleep(0.3)
    print(json.dumps(mon.snapshot(), ensure_ascii=False, indent=2))
