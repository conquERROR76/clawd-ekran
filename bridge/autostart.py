"""Windows Auto-Start (HKCU Run) and pure stdlib Win32 System Tray icon for ClawdPad."""
from __future__ import annotations

import ctypes
from ctypes import wintypes
from pathlib import Path
import sys
import threading
from typing import Callable
import webbrowser
import winreg

RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"
VALUE_NAME = "ClawdPad"
STUDIO_URL = "http://127.0.0.1:8765"
DONATE_URL = "https://buymeacoffee.com/bykyo"
DESKTOP_GUIDE = Path.home() / "Desktop" / "ClawdPad_Kisayollar.html"


def _find_exe_path() -> Path | None:
    if getattr(sys, "frozen", False):
        return Path(sys.executable).resolve()
    cand = Path(__file__).resolve().parent.parent / "dist" / "ClawdPad_Studio" / "ClawdPad_Studio.exe"
    return cand if cand.exists() else None


def resolve_autostart_command() -> str:
    exe = _find_exe_path()
    if exe and exe.exists():
        return f'"{exe}" --background'
    py_dir = Path(sys.executable).resolve().parent
    pyw = py_dir / "pythonw.exe"
    runner = str(pyw if pyw.exists() else Path(sys.executable).resolve())
    launcher = Path(__file__).resolve().with_name("clawdpad_launcher.py")
    return f'"{runner}" "{launcher}" --background'


def is_autostart_enabled() -> bool:
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_READ) as k:
            val, _ = winreg.QueryValueEx(k, VALUE_NAME)
            return bool(str(val or "").strip())
    except FileNotFoundError:
        return False
    except Exception:
        return False


def set_autostart(enable: bool) -> tuple[bool, str]:
    try:
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_SET_VALUE | winreg.KEY_READ) as k:
            if enable:
                cmd = resolve_autostart_command()
                winreg.SetValueEx(k, VALUE_NAME, 0, winreg.REG_SZ, cmd)
                return True, cmd
            try:
                winreg.DeleteValue(k, VALUE_NAME)
            except FileNotFoundError:
                pass
            return False, ""
    except Exception as e:
        return is_autostart_enabled(), str(e)


# ------------------------------------------------------------------ Win32 Tray Icon
_u32 = ctypes.windll.user32
_k32 = ctypes.windll.kernel32
_shell32 = ctypes.windll.shell32

LRESULT = ctypes.c_ssize_t
WPARAM = ctypes.c_size_t
LPARAM = ctypes.c_ssize_t
WNDPROC = ctypes.WINFUNCTYPE(LRESULT, wintypes.HWND, wintypes.UINT, WPARAM, LPARAM)

_u32.DefWindowProcW.argtypes = [wintypes.HWND, wintypes.UINT, WPARAM, LPARAM]
_u32.DefWindowProcW.restype = LRESULT
_u32.LoadImageW.argtypes = [wintypes.HINSTANCE, wintypes.LPCWSTR, wintypes.UINT, ctypes.c_int, ctypes.c_int, wintypes.UINT]
_u32.LoadImageW.restype = wintypes.HANDLE
_u32.LoadIconW.argtypes = [wintypes.HINSTANCE, wintypes.LPCWSTR]
_u32.LoadIconW.restype = wintypes.HICON
_u32.CreateWindowExW.argtypes = [
    wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD,
    ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
    wintypes.HWND, wintypes.HMENU, wintypes.HINSTANCE, wintypes.LPVOID,
]
_u32.CreateWindowExW.restype = wintypes.HWND
_k32.GetModuleHandleW.argtypes = [wintypes.LPCWSTR]
_k32.GetModuleHandleW.restype = wintypes.HMODULE

WM_DESTROY = 0x0002
WM_COMMAND = 0x0111
WM_USER = 0x0400
WM_TRAYICON = WM_USER + 20
WM_LBUTTONDBLCLK = 0x0203
WM_RBUTTONUP = 0x0205
WM_CONTEXTMENU = 0x007B

NIM_ADD = 0x00000000
NIM_MODIFY = 0x00000001
NIM_DELETE = 0x00000002
NIF_MESSAGE = 0x00000001
NIF_ICON = 0x00000002
NIF_TIP = 0x00000004

IMAGE_ICON = 1
LR_LOADFROMFILE = 0x00000010
LR_DEFAULTSIZE = 0x00000040
MF_STRING = 0x00000000
MF_SEPARATOR = 0x00000800
MF_CHECKED = 0x00000008
TPM_RIGHTBUTTON = 0x0002
TPM_BOTTOMALIGN = 0x0020

IDM_OPEN_STUDIO = 1001
IDM_OPEN_GUIDE = 1002
IDM_TOGGLE_AUTOSTART = 1003
IDM_QUIT = 1004
IDM_DONATE = 1005


class _WNDCLASSW(ctypes.Structure):
    _fields_ = [
        ("style", wintypes.UINT),
        ("lpfnWndProc", WNDPROC),
        ("cbClsExtra", ctypes.c_int),
        ("cbWndExtra", ctypes.c_int),
        ("hInstance", wintypes.HINSTANCE),
        ("hIcon", wintypes.HICON),
        ("hCursor", wintypes.HANDLE),
        ("hbrBackground", wintypes.HBRUSH),
        ("lpszMenuName", wintypes.LPCWSTR),
        ("lpszClassName", wintypes.LPCWSTR),
    ]


class _NOTIFYICONDATAW(ctypes.Structure):
    _fields_ = [
        ("cbSize", wintypes.DWORD),
        ("hWnd", wintypes.HWND),
        ("uID", wintypes.UINT),
        ("uFlags", wintypes.UINT),
        ("uCallbackMessage", wintypes.UINT),
        ("hIcon", wintypes.HICON),
        ("szTip", ctypes.c_wchar * 128),
        ("dwState", wintypes.DWORD),
        ("dwStateMask", wintypes.DWORD),
        ("szInfo", ctypes.c_wchar * 256),
        ("uVersion", wintypes.UINT),
        ("szInfoTitle", ctypes.c_wchar * 64),
        ("dwInfoFlags", wintypes.DWORD),
    ]


class _POINT(ctypes.Structure):
    _fields_ = [("x", wintypes.LONG), ("y", wintypes.LONG)]


def _find_icon_path() -> Path | None:
    meipass = getattr(sys, "_MEIPASS", None)
    cands: list[Path] = []
    if meipass:
        cands.append(Path(meipass) / "clawdpad.ico")
    cands.append(Path(__file__).resolve().parent.parent / "assets" / "clawdpad.ico")
    for p in cands:
        if p.exists():
            return p
    return None


class TrayIcon:
    def __init__(self, on_quit: Callable[[], None]):
        self.on_quit = on_quit
        self._hwnd: wintypes.HWND | None = None
        self._tid: int | None = None
        self._thread: threading.Thread | None = None
        self._nid: _NOTIFYICONDATAW | None = None
        self._wndproc_ref = None
        self._tip = "ClawdPad · USB Bekleniyor"

    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, name="clawd-tray", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        if self._hwnd:
            _u32.PostMessageW(self._hwnd, WM_DESTROY, 0, 0)
        elif self._tid:
            _u32.PostThreadMessageW(self._tid, 0x0012, 0, 0)

    def set_tooltip(self, text: str) -> None:
        self._tip = (text or "ClawdPad")[:127]
        if self._nid and self._hwnd:
            self._nid.szTip = self._tip
            self._nid.uFlags = NIF_TIP
            _shell32.Shell_NotifyIconW(NIM_MODIFY, ctypes.byref(self._nid))

    def _open_guide(self) -> None:
        if DESKTOP_GUIDE.exists():
            webbrowser.open(DESKTOP_GUIDE.as_uri())
        else:
            webbrowser.open(STUDIO_URL)

    def _show_menu(self, hwnd: wintypes.HWND) -> None:
        menu = _u32.CreatePopupMenu()
        if not menu:
            return
        try:
            _u32.AppendMenuW(menu, MF_STRING, IDM_OPEN_STUDIO, "ClawdPad Studio'yu Aç")
            _u32.AppendMenuW(menu, MF_STRING, IDM_OPEN_GUIDE, "Kısayollar Rehberi")
            flags = MF_STRING | (MF_CHECKED if is_autostart_enabled() else 0)
            _u32.AppendMenuW(menu, flags, IDM_TOGGLE_AUTOSTART, "Windows Başlangıcında Çalıştır")
            _u32.AppendMenuW(menu, MF_STRING, IDM_DONATE, "Destek Ol (Buy Me a Coffee)")
            _u32.AppendMenuW(menu, MF_SEPARATOR, 0, None)
            _u32.AppendMenuW(menu, MF_STRING, IDM_QUIT, "Çıkış (ClawdPad'i Kapat)")
            pt = _POINT()
            _u32.GetCursorPos(ctypes.byref(pt))
            _u32.SetForegroundWindow(hwnd)
            _u32.TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, None)
            _u32.PostMessageW(hwnd, 0, 0, 0)
        finally:
            _u32.DestroyMenu(menu)

    def _run(self) -> None:
        self._tid = _k32.GetCurrentThreadId()
        hinst = _k32.GetModuleHandleW(None)
        cls_name = "ClawdPadTrayWindow"

        def _wndproc(hwnd: wintypes.HWND, msg: int, wparam: WPARAM, lparam: LPARAM) -> int:
            if msg == WM_TRAYICON:
                ev = lparam & 0xFFFF
                if ev == WM_LBUTTONDBLCLK:
                    webbrowser.open(STUDIO_URL)
                elif ev in (WM_RBUTTONUP, WM_CONTEXTMENU):
                    self._show_menu(hwnd)
                return 0
            if msg == WM_COMMAND:
                cmd_id = wparam & 0xFFFF
                if cmd_id == IDM_OPEN_STUDIO:
                    webbrowser.open(STUDIO_URL)
                elif cmd_id == IDM_OPEN_GUIDE:
                    self._open_guide()
                elif cmd_id == IDM_TOGGLE_AUTOSTART:
                    set_autostart(not is_autostart_enabled())
                elif cmd_id == IDM_DONATE:
                    webbrowser.open(DONATE_URL)
                elif cmd_id == IDM_QUIT:
                    self.on_quit()
                    _u32.DestroyWindow(hwnd)
                return 0
            if msg == WM_DESTROY:
                if self._nid:
                    _shell32.Shell_NotifyIconW(NIM_DELETE, ctypes.byref(self._nid))
                _u32.PostQuitMessage(0)
                return 0
            return _u32.DefWindowProcW(hwnd, msg, wparam, lparam)

        self._wndproc_ref = WNDPROC(_wndproc)
        wc = _WNDCLASSW()
        wc.lpfnWndProc = self._wndproc_ref
        wc.hInstance = hinst
        wc.lpszClassName = cls_name
        _u32.RegisterClassW(ctypes.byref(wc))

        hwnd = _u32.CreateWindowExW(0, cls_name, "ClawdPad Tray", 0, 0, 0, 0, 0, None, None, hinst, None)
        if not hwnd:
            return
        self._hwnd = hwnd

        hicon = None
        ico_path = _find_icon_path()
        if ico_path:
            hicon = _u32.LoadImageW(None, str(ico_path), IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE)
        if not hicon:
            hicon = _u32.LoadIconW(None, ctypes.cast(32512, wintypes.LPCWSTR))  # IDI_APPLICATION

        nid = _NOTIFYICONDATAW()
        nid.cbSize = ctypes.sizeof(_NOTIFYICONDATAW)
        nid.hWnd = hwnd
        nid.uID = 1
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP
        nid.uCallbackMessage = WM_TRAYICON
        nid.hIcon = hicon
        nid.szTip = self._tip[:127]
        self._nid = nid
        _shell32.Shell_NotifyIconW(NIM_ADD, ctypes.byref(nid))

        msg = wintypes.MSG()
        while _u32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
            _u32.TranslateMessage(ctypes.byref(msg))
            _u32.DispatchMessageW(ctypes.byref(msg))
