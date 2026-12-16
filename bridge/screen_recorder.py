"""Windows 11 Built-in Snipping Tool Full-Screen Recorder -> Telegram / Recycle Bin.

Uses Win+Shift+R (Print Screen video recorder), drags full primary monitor
coordinates (0,0 -> W,H) so it NEVER records in single-window mode, clicks
Start/Stop via UI Automation, and either sends the resulting MP4 to Telegram
or moves it safely to the Windows Recycle Bin (FOF_ALLOWUNDO).
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import threading
import time
from typing import Any, Callable
import urllib.request
import uuid

try:
    from monitors import get_virtual_bounds, resolve_capture_rect
except ImportError:
    get_virtual_bounds = None  # type: ignore
    resolve_capture_rect = None  # type: ignore

_u32 = ctypes.windll.user32
_k32 = ctypes.windll.kernel32
_shell32 = ctypes.windll.shell32

CREATE_NO_WINDOW = 0x08000000
INPUT_MOUSE = 0
INPUT_KEYBOARD = 1
KEYEVENTF_KEYUP = 0x0002
MOUSEEVENTF_MOVE = 0x0001
MOUSEEVENTF_LEFTDOWN = 0x0002
MOUSEEVENTF_LEFTUP = 0x0004
MOUSEEVENTF_VIRTUALDESK = 0x4000
MOUSEEVENTF_ABSOLUTE = 0x8000

VK_SHIFT = 0x10
VK_RETURN = 0x0D
VK_LWIN = 0x5B
VK_R = 0x52

GONDER_ENV = os.environ.get("CLAWDPAD_TG_SENDER", "").strip()
GONDER_PY = Path(GONDER_ENV) if GONDER_ENV else (Path.home() / ".clawdpad" / "telegram" / "gonder.py")
TG_SECRET = Path.home() / ".claude" / "telegram" / "gizli.json"


class _MOUSEINPUT(ctypes.Structure):
    _fields_ = [
        ("dx", wintypes.LONG),
        ("dy", wintypes.LONG),
        ("mouseData", wintypes.DWORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


class _KEYBDINPUT(ctypes.Structure):
    _fields_ = [
        ("wVk", wintypes.WORD),
        ("wScan", wintypes.WORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


class _INPUT_UNION(ctypes.Union):
    _fields_ = [("mi", _MOUSEINPUT), ("ki", _KEYBDINPUT)]


class _INPUT(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("union", _INPUT_UNION)]


class _SHFILEOPSTRUCTW(ctypes.Structure):
    _fields_ = [
        ("hwnd", wintypes.HWND),
        ("wFunc", wintypes.UINT),
        ("pFrom", wintypes.LPCWSTR),
        ("pTo", wintypes.LPCWSTR),
        ("fFlags", wintypes.WORD),
        ("fAnyOperationsAborted", wintypes.BOOL),
        ("hNameMappings", ctypes.c_void_p),
        ("lpszProgressTitle", wintypes.LPCWSTR),
    ]


def _enable_dpi_aware() -> None:
    try:
        _u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    except Exception:
        try:
            _u32.SetProcessDPIAware()
        except Exception:
            pass


def _send_key_combo(*vks: int) -> None:
    inputs: list[_INPUT] = []
    for vk in vks:
        inputs.append(_INPUT(type=INPUT_KEYBOARD, union=_INPUT_UNION(ki=_KEYBDINPUT(wVk=vk, wScan=0, dwFlags=0, time=0, dwExtraInfo=0))))
    for vk in reversed(vks):
        inputs.append(_INPUT(type=INPUT_KEYBOARD, union=_INPUT_UNION(ki=_KEYBDINPUT(wVk=vk, wScan=0, dwFlags=KEYEVENTF_KEYUP, time=0, dwExtraInfo=0))))
    arr = (_INPUT * len(inputs))(*inputs)
    _u32.SendInput(len(inputs), arr, ctypes.sizeof(_INPUT))


def _mouse_abs_px(x: int, y: int, flags: int) -> None:
    _enable_dpi_aware()
    if get_virtual_bounds is not None:
        vb = get_virtual_bounds()
        vx, vy, vw, vh = vb["left"], vb["top"], max(1, vb["width"]), max(1, vb["height"])
    else:
        vx, vy = 0, 0
        vw = max(1, _u32.GetSystemMetrics(0))
        vh = max(1, _u32.GetSystemMetrics(1))
    ax = max(0, min(65535, int(round((x - vx) * 65535.0 / max(1, vw - 1)))))
    ay = max(0, min(65535, int(round((y - vy) * 65535.0 / max(1, vh - 1)))))
    inp = _INPUT(
        type=INPUT_MOUSE,
        union=_INPUT_UNION(mi=_MOUSEINPUT(dx=ax, dy=ay, mouseData=0, dwFlags=MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | flags, time=0, dwExtraInfo=0)),
    )
    _u32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(_INPUT))


def _click_px(x: int, y: int) -> None:
    _mouse_abs_px(x, y, MOUSEEVENTF_MOVE)
    time.sleep(0.05)
    _mouse_abs_px(x, y, MOUSEEVENTF_MOVE | MOUSEEVENTF_LEFTDOWN)
    time.sleep(0.05)
    _mouse_abs_px(x, y, MOUSEEVENTF_MOVE | MOUSEEVENTF_LEFTUP)


def _drag_fullscreen(monitor_sel: str | int = "1") -> None:
    _enable_dpi_aware()
    if resolve_capture_rect is not None:
        rect = resolve_capture_rect(monitor_sel)
        x1, y1 = int(rect["left"]) + 2, int(rect["top"]) + 2
        x2, y2 = int(rect["right"]) - 2, int(rect["bottom"]) - 2
    else:
        x1, y1 = 1, 1
        x2 = max(100, _u32.GetSystemMetrics(0)) - 2
        y2 = max(100, _u32.GetSystemMetrics(1)) - 2
    _mouse_abs_px(x1, y1, MOUSEEVENTF_MOVE)
    time.sleep(0.08)
    _mouse_abs_px(x1, y1, MOUSEEVENTF_MOVE | MOUSEEVENTF_LEFTDOWN)
    time.sleep(0.08)
    steps = 8
    for i in range(1, steps + 1):
        cx = int(x1 + (x2 - x1) * i / steps)
        cy = int(y1 + (y2 - y1) * i / steps)
        _mouse_abs_px(cx, cy, MOUSEEVENTF_MOVE)
        time.sleep(0.025)
    time.sleep(0.06)
    _mouse_abs_px(x2, y2, MOUSEEVENTF_MOVE | MOUSEEVENTF_LEFTUP)


def _snipping_overlay_open() -> bool:
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)
    found = [False]

    def _cb(hwnd: int, _lparam: int) -> bool:
        if not _u32.IsWindowVisible(hwnd):
            return True
        pid = wintypes.DWORD(0)
        _u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        if not pid.value:
            return True
        hp = _k32.OpenProcess(0x1000, False, pid.value)
        if not hp:
            return True
        try:
            buf = ctypes.create_unicode_buffer(260)
            sz = wintypes.DWORD(len(buf))
            if _k32.QueryFullProcessImageNameW(hp, 0, buf, ctypes.byref(sz)):
                if "screenclippinghost" in buf.value.lower():
                    found[0] = True
                    return False
        finally:
            _k32.CloseHandle(hp)
        return True

    _u32.EnumWindows(WNDENUMPROC(_cb), 0)
    return found[0]


def _uia_find_snipping_button(action: str) -> tuple[int, int] | None:
    """Find Start or Stop button center on Snipping Tool / ScreenClippingHost via UIA."""
    if action == "start":
        pattern = r"^(Başlat|Start|Record|Kaydet)"
        aid_pat = r"Start|Record"
    else:
        pattern = r"^(Durdur|Stop)"
        aid_pat = r"Stop"

    ps = rf"""
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$root = [System.Windows.Automation.AutomationElement]::RootElement
$procs = Get-Process -Name 'SnippingTool','ScreenClippingHost' -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Id
if (-not $procs) {{ exit 1 }}
$cond = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Button)
$wins = $root.FindAll([System.Windows.Automation.TreeScope]::Children, [System.Windows.Automation.Condition]::TrueCondition)
foreach ($w in $wins) {{
  if ($procs -contains $w.Current.ProcessId) {{
    $btns = $w.FindAll([System.Windows.Automation.TreeScope]::Descendants, $cond)
    foreach ($b in $btns) {{
      $nm = [string]$b.Current.Name
      $aid = [string]$b.Current.AutomationId
      if (($nm -match '{pattern}') -or ($aid -match '{aid_pat}')) {{
        $r = $b.Current.BoundingRectangle
        if ($r.Width -gt 4 -and $r.Height -gt 4) {{
          $cx = [int]($r.Left + $r.Width / 2)
          $cy = [int]($r.Top + $r.Height / 2)
          Write-Output "$cx,$cy"
          exit 0
        }}
      }}
    }}
  }}
}}
exit 2
"""
    try:
        res = subprocess.run(
            ["powershell", "-STA", "-NoProfile", "-NonInteractive", "-Command", ps],
            capture_output=True,
            text=True,
            timeout=5,
            creationflags=CREATE_NO_WINDOW,
        )
        if res.returncode == 0:
            line = res.stdout.strip().splitlines()[-1]
            xs, ys = line.split(",", 1)
            return int(xs), int(ys)
    except Exception:
        pass
    return None


def _recording_dirs() -> list[Path]:
    home = Path.home()
    cands = [
        home / "Videos" / "Ekran Kayıtları",
        home / "Videos" / "Screen Recordings",
        home / "Videolar" / "Ekran Kayıtları",
    ]
    return [d for d in cands if d.is_dir()]


def _all_mp4s() -> dict[Path, float]:
    out: dict[Path, float] = {}
    for d in _recording_dirs():
        try:
            for p in d.glob("*.mp4"):
                out[p] = p.stat().st_mtime
        except Exception:
            continue
    return out


def move_to_recycle_bin(path: Path) -> bool:
    if not path.exists():
        return False
    op = _SHFILEOPSTRUCTW()
    op.hwnd = None
    op.wFunc = 3  # FO_DELETE
    op.pFrom = str(path) + "\0\0"
    op.pTo = None
    op.fFlags = 0x0040 | 0x0010 | 0x0004  # FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT
    op.fAnyOperationsAborted = False
    op.hNameMappings = None
    op.lpszProgressTitle = None
    rc = _shell32.SHFileOperationW(ctypes.byref(op))
    return rc == 0 and not op.fAnyOperationsAborted


def _send_video_direct(mp4: Path) -> None:
    if not TG_SECRET.exists():
        raise FileNotFoundError("Telegram gizli.json bulunamadı")
    sec = json.loads(TG_SECRET.read_text(encoding="utf-8"))
    token = sec.get("token")
    chat_id = sec.get("chat_id")
    if not token or not chat_id:
        raise ValueError("Telegram token veya chat_id eksik")
    boundary = uuid.uuid4().hex
    parts = [
        f'--{boundary}\r\nContent-Disposition: form-data; name="chat_id"\r\n\r\n{chat_id}\r\n'.encode("utf-8"),
        f'--{boundary}\r\nContent-Disposition: form-data; name="caption"\r\n\r\n🎥 [ClawdPad] Ekran Kaydı · {mp4.name}\r\n'.encode("utf-8"),
        (
            f'--{boundary}\r\nContent-Disposition: form-data; name="video"; filename="{mp4.name}"\r\n'
            f'Content-Type: video/mp4\r\n\r\n'
        ).encode("utf-8"),
        mp4.read_bytes(),
        f"\r\n--{boundary}--\r\n".encode("utf-8"),
    ]
    req = urllib.request.Request(
        f"https://api.telegram.org/bot{token}/sendVideo",
        data=b"".join(parts),
        headers={"Content-Type": f"multipart/form-data; boundary={boundary}"},
    )
    with urllib.request.urlopen(req, timeout=120) as resp:
        res = json.loads(resp.read().decode("utf-8", errors="ignore"))
        if not res.get("ok"):
            raise RuntimeError(res.get("description") or "sendVideo failed")


def _send_video_telegram(mp4: Path) -> None:
    if GONDER_PY.exists():
        py_exe = sys.executable
        if Path(py_exe).name.lower().startswith("clawdpad"):
            py_exe = shutil.which("python") or shutil.which("py") or ""
        if py_exe and Path(py_exe).exists():
            res = subprocess.run(
                [py_exe, "-I", str(GONDER_PY), str(mp4), "--baslik", f"ClawdPad Ekran Kaydı ({mp4.stem})"],
                capture_output=True,
                text=True,
                timeout=180,
                creationflags=CREATE_NO_WINDOW,
            )
            if res.returncode == 0:
                return
    _send_video_direct(mp4)


class ScreenRecorder:
    def __init__(self, on_change: Callable[[], None] | None = None):
        self.on_change = on_change
        self._lock = threading.RLock()
        self._state = "idle"  # idle | starting | rec | sending | trashing
        self._started_at = 0.0
        self._pre_files: set[Path] = set()
        self._last_mp4: Path | None = None
        self._last_msg = ""

    def _notify(self) -> None:
        if self.on_change:
            try:
                self.on_change()
            except Exception:
                pass

    def _wait_new_mp4(self, since_ts: float, pre: set[Path], timeout: float = 10.0) -> Path | None:
        deadline = time.time() + timeout
        cand: Path | None = None
        while time.time() < deadline:
            cur = _all_mp4s()
            fresh = [
                (mt, p) for p, mt in cur.items()
                if (p not in pre and mt >= since_ts - 3.0) or (mt >= since_ts + 0.2)
            ]
            if fresh:
                fresh.sort(reverse=True)
                cand = fresh[0][1]
                try:
                    sz1 = cand.stat().st_size
                    time.sleep(0.45)
                    sz2 = cand.stat().st_size
                    if sz1 > 0 and sz1 == sz2:
                        return cand
                except Exception:
                    pass
            time.sleep(0.35)
        return cand

    def start_recording(self, monitor_sel: str | int = "1") -> str:
        with self._lock:
            if self._state != "idle":
                return self._state
            self._state = "starting"
            self._started_at = time.time()
            self._pre_files = set(_all_mp4s().keys())
            self._last_msg = ""
        self._notify()

        def _worker() -> None:
            try:
                _send_key_combo(VK_LWIN, VK_SHIFT, VK_R)
                t0 = time.time()
                while time.time() - t0 < 3.0:
                    if _snipping_overlay_open():
                        break
                    time.sleep(0.12)
                time.sleep(0.25)
                _drag_fullscreen(monitor_sel=monitor_sel)
                time.sleep(0.45)
                pos = _uia_find_snipping_button("start")
                if pos:
                    _click_px(*pos)
                else:
                    _send_key_combo(VK_RETURN)
                with self._lock:
                    self._state = "rec"
                    self._started_at = time.time()
                    self._last_msg = "Kaydediliyor"
                print("[capture] Windows ekran kaydi basladi (Tam Ekran)")
            except Exception as e:
                with self._lock:
                    self._state = "idle"
                    self._last_msg = f"Hata: {e}"
                print(f"[capture] start err: {e}")
            self._notify()

        threading.Thread(target=_worker, name="clawd-rec-start", daemon=True).start()
        return "starting"

    def _stop_snipping(self) -> Path | None:
        pos = _uia_find_snipping_button("stop")
        if pos:
            _click_px(*pos)
        with self._lock:
            since = self._started_at or (time.time() - 30.0)
            pre = set(self._pre_files)
        mp4 = self._wait_new_mp4(since, pre, timeout=10.0)
        if mp4:
            with self._lock:
                self._last_mp4 = mp4
        return mp4

    def stop_and_send_telegram(self) -> str:
        with self._lock:
            was_rec = self._state in ("rec", "starting")
            if self._state in ("sending", "trashing"):
                return self._state
            self._state = "sending"
        self._notify()

        def _worker() -> None:
            try:
                mp4 = self._stop_snipping() if was_rec else self._last_mp4
                if not mp4 or not mp4.exists():
                    # Fallback: most recent mp4 created in last 2 min
                    now = time.time()
                    recent = [(mt, p) for p, mt in _all_mp4s().items() if now - mt <= 120]
                    recent.sort(reverse=True)
                    mp4 = recent[0][1] if recent else None
                if not mp4 or not mp4.exists():
                    raise FileNotFoundError("Ekran kaydı MP4 bulunamadı")
                _send_video_telegram(mp4)
                with self._lock:
                    self._last_mp4 = mp4
                    self._last_msg = f"TG'ye atıldı: {mp4.name}"
                print(f"[capture] Kayit Telegram'a atildi -> {mp4.name}")
            except Exception as e:
                with self._lock:
                    self._last_msg = f"Hata: {e}"
                print(f"[capture] send err: {e}")
            finally:
                with self._lock:
                    self._state = "idle"
                self._notify()

        threading.Thread(target=_worker, name="clawd-rec-tg", daemon=True).start()
        return "sending"

    def stop_and_trash(self) -> str:
        with self._lock:
            was_rec = self._state in ("rec", "starting")
            if self._state in ("sending", "trashing"):
                return self._state
            self._state = "trashing"
        self._notify()

        def _worker() -> None:
            try:
                mp4 = self._stop_snipping() if was_rec else self._last_mp4
                if not mp4 or not mp4.exists():
                    now = time.time()
                    recent = [(mt, p) for p, mt in _all_mp4s().items() if now - mt <= 300]
                    recent.sort(reverse=True)
                    mp4 = recent[0][1] if recent else None
                if not mp4 or not mp4.exists():
                    raise FileNotFoundError("Taşınacak kayıt bulunamadı")
                ok = move_to_recycle_bin(mp4)
                with self._lock:
                    if ok:
                        self._last_mp4 = None
                        self._last_msg = "Çöp Kutusuna Taşındı"
                        print(f"[capture] Kayit cop kutusuna tasindi -> {mp4.name}")
                    else:
                        self._last_msg = "Çöp kutusu hatası"
            except Exception as e:
                with self._lock:
                    self._last_msg = f"Hata: {e}"
                print(f"[capture] trash err: {e}")
            finally:
                with self._lock:
                    self._state = "idle"
                self._notify()

        threading.Thread(target=_worker, name="clawd-rec-trash", daemon=True).start()
        return "trashing"

    def status(self) -> dict[str, Any]:
        with self._lock:
            sec = int(max(0, time.time() - self._started_at)) if self._state == "rec" else 0
            return {
                "state": self._state,
                "sec": sec,
                "msg": self._last_msg[:40],
            }
