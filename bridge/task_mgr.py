"""Windows application load and effective CPU frequency. No external dependencies."""
from __future__ import annotations

import ctypes as ct
import os
import threading
import time
import winreg
from ctypes import wintypes as w
from typing import NamedTuple

_MIB = 1 << 20
_GIB = 1 << 30
_NAMES = {
    "vmmemwindowssandbox": "Win Sandbox", "vmmemwsl": "WSL",
    "clawdpad_studio.exe": "Clawd Studio", "bdservicehost.exe": "Bitdefender",
    "chrome.exe": "Chrome", "msedge.exe": "Edge", "code.exe": "VS Code",
    "adobe premiere pro.exe": "Premiere", "afterfx.exe": "AfterFX",
    "discord.exe": "Discord", "spotify.exe": "Spotify", "antigravity.exe": "Antigravity",
    "t3 code (beta).exe": "T3 Code", "resolve.exe": "Resolve", "photoshop.exe": "Photoshop", "firefox.exe": "Firefox",
    "explorer.exe": "Explorer", "msedgewebview2.exe": "Edge WebView",
    "adobe media encoder.exe": "Media Encoder", "obs64.exe": "OBS",
}
_SKIP = {"registry", "memory compression", "secure system", "system idle process",
         "system", "idle", "vmmem", "memcompression"}


class _Memory(ct.Structure):
    _fields_ = [("length", w.DWORD), ("load", w.DWORD), ("total", ct.c_uint64),
                ("available", ct.c_uint64), ("rest", ct.c_uint64 * 5)]


class _ProcessInfo(ct.Structure):
    # SYSTEM_PROCESS_INFORMATION prefix. Private working set avoids counting
    # shared DLL pages repeatedly across browser workers.
    _fields_ = [
        ("next", w.DWORD), ("threads", w.DWORD), ("private_ws", ct.c_int64),
        ("faults", w.DWORD), ("peak_threads", w.DWORD), ("cycles", ct.c_uint64),
        ("created", ct.c_int64), ("user", ct.c_int64), ("kernel", ct.c_int64),
        ("length", w.WORD), ("capacity", w.WORD), ("name", ct.c_void_p),
        ("priority", w.LONG), ("pid", ct.c_size_t),
    ]


class _Process(NamedTuple):
    pid: int
    created: int
    exe: str
    ticks: int
    memory: int


_query = ct.WinDLL("ntdll").NtQuerySystemInformation
_query.argtypes = [w.ULONG, ct.c_void_p, w.ULONG, ct.POINTER(w.ULONG)]
_query.restype = w.ULONG
_memory_status = ct.WinDLL("kernel32", use_last_error=True).GlobalMemoryStatusEx
_memory_status.argtypes = [ct.POINTER(_Memory)]
_memory_status.restype = w.BOOL


def _score(cpu: float, ram: float) -> float:
    return max(cpu, ram) + 0.15 * min(cpu, ram)


def _dominant(cpu: float, ram: float) -> str:
    if min(cpu, ram) >= 15 and abs(cpu - ram) <= 10:
        return "both"
    return "cpu" if cpu >= ram else "ram"


class TaskManagerMonitor:
    def __init__(self):
        self._lock = threading.Lock()
        self._buffer = ct.create_string_buffer(_MIB)
        self._previous = {}
        self._ema = {}
        self._stamp = None
        self._cache = {}

    def _processes(self):
        needed = w.ULONG()
        while True:
            status = _query(5, self._buffer, len(self._buffer), ct.byref(needed))
            if status != 0xC0000004:  # STATUS_INFO_LENGTH_MISMATCH
                break
            self._buffer = ct.create_string_buffer(needed.value + _MIB)
        if status:
            raise OSError(f"NtQuerySystemInformation: 0x{status:08x}")
        offset = 0
        while True:
            p = _ProcessInfo.from_buffer(self._buffer, offset)
            if p.pid not in (0, 4) and p.name and p.length:
                name = ct.wstring_at(p.name, p.length // 2)
                if name.lower().removesuffix(".exe") not in _SKIP:
                    yield _Process(p.pid, p.created, name, p.user + p.kernel, max(0, p.private_ws))
            if not p.next:
                break
            offset += p.next

    def _sample(self, processes, now, total, available):
        # NT CPU times are in 100 ns units. Creation time disambiguates reused PIDs.
        elapsed = now - self._stamp if self._stamp is not None else 0
        capacity = elapsed * 10_000_000 * (os.cpu_count() or 1)
        current, groups = {}, {}
        for p in processes:
            key = (p.pid, p.created)
            current[key] = p.ticks
            delta = max(0, p.ticks - self._previous.get(key, p.ticks))
            group = groups.setdefault(p.exe.lower(), [0, 0, 0])
            group[0] += delta
            group[1] += p.memory
            group[2] += 1

        rows, ema = [], {}
        for exe, (ticks, memory, count) in groups.items():
            cpu = min(100.0, 100 * ticks / capacity) if capacity > 0 else 0.0
            if capacity > 0:
                cpu = ema[exe] = 0.55 * cpu + 0.45 * self._ema.get(exe, cpu)
            ram = min(100.0, memory * 100 / total)
            rows.append({
                "n": _NAMES.get(exe, exe.removesuffix(".exe"))[:14], "exe": exe,
                "c": round(cpu, 1), "r": round(ram, 1), "mb": round(memory / _MIB),
                "sc": round(_score(cpu, ram), 2), "d": _dominant(cpu, ram), "k": count,
            })
        rows.sort(key=lambda row: (-row["sc"], -row["mb"], row["exe"]))
        self._previous, self._ema, self._stamp = current, ema, now
        return {"apps": rows, "total_procs": len(current),
                "ram_total_gb": round(total / _GIB, 1), "ram_avail_gb": round(available / _GIB, 1)}

    def snapshot(self, limit: int = 8) -> dict:
        """First sample establishes CPU baselines. Cache the full ranking for two seconds."""
        with self._lock:
            now = time.monotonic()
            if self._stamp is None or now - self._stamp >= 2.0:
                mem = _Memory(ct.sizeof(_Memory))
                if not _memory_status(ct.byref(mem)):
                    raise ct.WinError(ct.get_last_error())
                self._cache = self._sample(self._processes(), now, mem.total, mem.available)
            return {**self._cache, "apps": [r.copy() for r in self._cache["apps"][:max(0, limit)]]}


class _Value(ct.Structure):
    _fields_ = [("status", w.DWORD), ("value", ct.c_double)]


class CpuFreqReader:
    """Persistent PDH query. First read uses nominal GHz until a delta is available."""

    def __init__(self):
        self._lock = threading.Lock()
        self._query = w.HANDLE()
        self._counter = w.HANDLE()
        self._base = 0.0
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                                r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
                self._base = winreg.QueryValueEx(key, "~MHz")[0] / 1000
            self._pdh = ct.WinDLL("pdh")
            if self._pdh.PdhOpenQueryW(None, 0, ct.byref(self._query)) == 0:
                path = r"\Processor Information(_Total)\% Processor Performance"
                if (self._pdh.PdhAddEnglishCounterW(self._query, path, 0, ct.byref(self._counter))
                        or self._pdh.PdhCollectQueryData(self._query)):
                    self.close()
        except (OSError, AttributeError):
            self.close()
        self._value = round(self._base, 2)
        self._last = time.monotonic()

    def read_ghz(self) -> float:
        with self._lock:
            now = time.monotonic()
            if self._query and now - self._last >= 0.5:
                self._last = now
                result = _Value()
                # PDH_FMT_DOUBLE | PDH_FMT_NOCAP100 preserves turbo frequencies.
                if (not self._pdh.PdhCollectQueryData(self._query)
                        and not self._pdh.PdhGetFormattedCounterValue(
                            self._counter, 0x8200, None, ct.byref(result))
                        and result.status in (0, 1) and result.value > 0):
                    self._value = round(self._base * result.value / 100, 2)
                else:
                    self._value = round(self._base, 2)
            return self._value

    def close(self):
        with self._lock:
            if self._query:
                self._pdh.PdhCloseQuery(self._query)
                self._query = w.HANDLE()

    def __del__(self):
        self.close()


_freq_reader = CpuFreqReader()


def get_cpu_freq_ghz() -> float:
    return _freq_reader.read_ghz()
