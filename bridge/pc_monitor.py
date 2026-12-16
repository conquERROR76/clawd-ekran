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
    ms = _MEMORYSTATUSEX()
    ms.dwLength = ctypes.sizeof(ms)
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(ms)):
        return 0.0, 0.0, 0
    total_gb = ms.ullTotalPhys / (1024 ** 3)
    used_gb = (ms.ullTotalPhys - ms.ullAvailPhys) / (1024 ** 3)
    return round(used_gb, 1), round(total_gb, 1), int(ms.dwMemoryLoad)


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
def get_foreground_app() -> str:
    try:
        hwnd = ctypes.windll.user32.GetForegroundWindow()
        if not hwnd:
            return ""
        pid = wintypes.DWORD(0)
        ctypes.windll.user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        if not pid.value:
            return ""
        PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
        hproc = ctypes.windll.kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid.value)
        if not hproc:
            return ""
        try:
            buf = ctypes.create_unicode_buffer(512)
            size = wintypes.DWORD(len(buf))
            if ctypes.windll.kernel32.QueryFullProcessImageNameW(hproc, 0, buf, ctypes.byref(size)):
                return Path(buf.value).name.lower()
        finally:
            ctypes.windll.kernel32.CloseHandle(hproc)
    except Exception:
        pass
    return ""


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
        get_cpu_percent()  # prime CPU delta

    def snapshot(self) -> dict[str, Any]:
        cpu_pct = get_cpu_percent()
        ram_used, ram_tot, ram_pct = get_ram_info()
        disk_free, disk_tot, disk_pct = get_disk_info("C:\\")
        gpu = get_gpu_info()
        fg_app = get_foreground_app()
        mic = is_mic_active()
        render_obj, render_done, _has_ed = self.render_guard.poll(cpu_pct, gpu)

        fg_clean = fg_app.replace(".exe", "").replace("adobe ", "").strip()[:16] or "masaüstü"
        grading = fg_app in EDIT_PROCS

        return {
            "pc": {
                "cpu_pct": cpu_pct,
                "ram_used": ram_used,
                "ram_total": ram_tot,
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
                "fg": fg_clean,
            },
            "render": render_obj,
            "render_done": render_done,
            "mic": mic,
            "grading": grading,
            "fg_app": fg_app,
        }


if __name__ == "__main__":
    import json

    mon = PCMonitor()
    time.sleep(0.3)
    print(json.dumps(mon.snapshot(), ensure_ascii=False, indent=2))
