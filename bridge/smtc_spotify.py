"""Windows SMTC + WASAPI universal media reader for Clawd Ekran.

1. Reads all Windows SMTC (GlobalSystemMediaTransportControls) sessions and picks
   the best actively PLAYING session (Spotify, iTunes, Apple Music, YouTube/Chrome,
   Edge, Brave, Firefox, VLC, Foobar2000, Tidal, Deezer, etc.) with cover art.
2. If no SMTC session is actively playing, falls back to Windows Core Audio
   (WASAPI IAudioSessionManager2) to detect any application actively outputting
   audio on the default render device (e.g. classic iTunes, VLC, mpv, PotPlayer,
   Winamp, MusicBee, or browser tabs without SMTC), using its process name and
   window title so playing media is never missed.
3. If nothing is actively playing, falls back to the best paused SMTC session.
"""
from __future__ import annotations

import asyncio
import ctypes
from ctypes import wintypes
import hashlib
import io
import os
import re
import time
from typing import Any
import uuid

from PIL import Image, ImageOps

ART_SIZE = 80

_WASAPI_PEAK_THRESHOLD = 0.002
_WASAPI_HOLD_SEC = 2.5
_wasapi_last_active: dict[str, Any] | None = None
_wasapi_last_ts: float = 0.0

_IGNORED_AUDIO_EXES = {
    "audiodg",
    "svchost",
    "explorer",
    "searchhost",
    "shellexperiencehost",
    "startmenuexperiencehost",
    "runtimebroker",
    "applicationframehost",
    "systemsettings",
    "textinputhost",
    "lockapp",
    "clawdpad_studio",
    "handy",
    "python",
    "pythonw",
}


class _GUID(ctypes.Structure):
    _fields_ = [
        ("Data1", wintypes.ULONG),
        ("Data2", wintypes.USHORT),
        ("Data3", wintypes.USHORT),
        ("Data4", ctypes.c_ubyte * 8),
    ]

    @classmethod
    def from_str(cls, s: str) -> "_GUID":
        u = uuid.UUID(s)
        g = cls()
        ctypes.memmove(ctypes.byref(g), u.bytes_le, 16)
        return g


_CLSID_MMDEV = _GUID.from_str("{BCDE0395-E52F-467C-8E3D-C4579291692E}")
_IID_IMMDEV = _GUID.from_str("{A95664D2-9614-4F35-A746-DE8DB63617E6}")
_IID_AUDIO_SESSION_MGR2 = _GUID.from_str("{77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F}")
_IID_AUDIO_SESSION_CTRL2 = _GUID.from_str("{BFB7FF88-7239-4FC9-8FA2-07C950BE9C6D}")
_IID_AUDIO_METER = _GUID.from_str("{C02216F6-8C67-4B5B-9D00-D008E73E0064}")

_PREFERRED_PAUSED_APPS = ("SPOTIFY", "APPLE MUSIC", "ITUNES", "YT MUSIC", "TIDAL", "DEEZER")


def _rgb888_to_rgb565_le(img: Image.Image) -> bytes:
    """Convert an 80x80 RGB Pillow Image into 12,800 bytes of little-endian RGB565."""
    rgb = ImageOps.fit(img.convert("RGB"), (ART_SIZE, ART_SIZE), method=Image.Resampling.LANCZOS)
    raw = rgb.tobytes()
    out = bytearray(ART_SIZE * ART_SIZE * 2)
    j = 0
    for i in range(0, len(raw), 3):
        r, g, b = raw[i], raw[i + 1], raw[i + 2]
        v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        out[j] = v & 0xFF
        out[j + 1] = (v >> 8) & 0xFF
        j += 2
    return bytes(out)


def _friendly_app_name(aumid: str) -> str:
    low = (aumid or "").lower()
    if "spotify" in low:
        return "SPOTIFY"
    if "itunes" in low:
        return "ITUNES"
    if ("apple" in low and "music" in low) or "applemusic" in low:
        return "APPLE MUSIC"
    if "ytmdesktop" in low or ("youtube" in low and "music" in low):
        return "YT MUSIC"
    if "youtube" in low:
        return "YOUTUBE"
    if "chrome" in low:
        return "CHROME"
    if "msedge" in low or "edge" in low:
        return "EDGE"
    if "brave" in low:
        return "BRAVE"
    if "firefox" in low:
        return "FIREFOX"
    if "opera" in low:
        return "OPERA"
    if "vivaldi" in low:
        return "VIVALDI"
    if "arc" == low or low.endswith("arc.exe") or "!arc" in low:
        return "ARC"
    if "zen" == low or low.endswith("zen.exe"):
        return "ZEN"
    if "vlc" in low:
        return "VLC"
    if "foobar2000" in low or "foobar" in low:
        return "FOOBAR2000"
    if "aimp" in low:
        return "AIMP"
    if "winamp" in low:
        return "WINAMP"
    if "musicbee" in low:
        return "MUSICBEE"
    if "potplayer" in low:
        return "POTPLAYER"
    if "mpv" == low or low.endswith("mpv.exe") or "\\mpv." in low:
        return "MPV"
    if "mpc-hc" in low or "mpc-be" in low:
        return "MPC"
    if "plex" in low:
        return "PLEX"
    if "zunemusic" in low or "mediaplayer" in low or "wmplayer" in low:
        return "MEDYA OYNATICI"
    if "tidal" in low:
        return "TIDAL"
    if "deezer" in low:
        return "DEEZER"
    if "soundcloud" in low:
        return "SOUNDCLOUD"
    if "amazon" in low and "music" in low:
        return "AMAZON MUSIC"
    # Extract clean short name from exe/AUMID if unknown
    base = (aumid or "").split("!")[-1].split("\\")[-1].split("/")[-1].split(".")[0].strip()
    if base and len(base) <= 16:
        return base.upper()
    return "MEDYA"


def _refine_browser_platform(base_app: str, title: str, artist: str) -> str:
    """Distinguish YouTube / Twitch / Netflix / Apple Music / etc. inside browsers."""
    if base_app not in ("CHROME", "EDGE", "BRAVE", "OPERA", "FIREFOX", "VIVALDI", "ARC", "ZEN"):
        return base_app
    blob = f"{title} {artist}".lower()
    checks = [
        ("youtube music", "YT MUSIC"),
        ("music.youtube", "YT MUSIC"),
        ("youtube", "YOUTUBE"),
        ("apple music", "APPLE MUSIC"),
        ("twitch", "TWITCH"),
        ("netflix", "NETFLIX"),
        ("kick", "KICK"),
        ("prime video", "PRIME"),
        ("disney+", "DISNEY"),
        ("soundcloud", "SOUNDCLOUD"),
        ("spotify", "SPOTIFY"),
        ("deezer", "DEEZER"),
        ("tidal", "TIDAL"),
        ("bandcamp", "BANDCAMP"),
        ("mixcloud", "MIXCLOUD"),
    ]
    for needle, label in checks:
        if needle in blob:
            return label

    # Inspect visible browser window titles for the active tab site
    u32 = ctypes.windll.user32
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)
    wins: list[str] = []

    def _cb(hwnd: int, _lp: int) -> bool:
        if not u32.IsWindowVisible(hwnd):
            return True
        n = u32.GetWindowTextLengthW(hwnd)
        if n > 0:
            buf = ctypes.create_unicode_buffer(n + 1)
            u32.GetWindowTextW(hwnd, buf, len(buf))
            wins.append(buf.value.lower())
        return True

    try:
        u32.EnumWindows(WNDENUMPROC(_cb), 0)
        t_low = title[:24].lower().strip()
        for w in wins:
            if t_low and t_low not in w:
                continue
            for needle, label in checks:
                if needle in w:
                    return label
    except Exception:
        pass
    return base_app


def _clean_window_title(raw: str) -> str:
    """Strip common browser/player suffixes from a window title."""
    title = (raw or "").strip()
    if not title:
        return ""
    suffixes = (
        " - Google Chrome",
        " - Microsoft Edge",
        " - Brave",
        " - Mozilla Firefox",
        " - Opera",
        " - Vivaldi",
        " - YouTube",
        " - VLC media player",
        " - VLC ortam oynatıcısı",
        " - PotPlayer",
        " - foobar2000",
        " - MusicBee",
        " - AIMP",
        " - iTunes",
        " - Apple Music",
        " - Media Player",
        " - Medya Oynatıcı",
    )
    changed = True
    while changed:
        changed = False
        for sfx in suffixes:
            if title.lower().endswith(sfx.lower()) and len(title) > len(sfx) + 1:
                title = title[:-len(sfx)].strip()
                changed = True
    title = re.sub(r"^\(\d+\)\s*", "", title).strip()
    return title


def _pid_exe_stem(pid: int) -> str:
    if pid <= 0:
        return ""
    k32 = ctypes.windll.kernel32
    PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
    handle = k32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, int(pid))
    if not handle:
        return ""
    try:
        size = wintypes.DWORD(512)
        buf = ctypes.create_unicode_buffer(size.value)
        if k32.QueryFullProcessImageNameW(handle, 0, buf, ctypes.byref(size)):
            return os.path.splitext(os.path.basename(buf.value))[0]
    except Exception:
        pass
    finally:
        k32.CloseHandle(handle)
    return ""


def _pid_window_title(pid: int) -> str:
    if pid <= 0:
        return ""
    u32 = ctypes.windll.user32
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)
    found: list[str] = []

    def _cb(hwnd: int, _lp: int) -> bool:
        if not u32.IsWindowVisible(hwnd):
            return True
        wpid = wintypes.DWORD(0)
        u32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value != pid:
            return True
        n = u32.GetWindowTextLengthW(hwnd)
        if n > 0:
            buf = ctypes.create_unicode_buffer(n + 1)
            u32.GetWindowTextW(hwnd, buf, len(buf))
            txt = buf.value.strip()
            if txt:
                found.append(txt)
        return True

    try:
        u32.EnumWindows(WNDENUMPROC(_cb), 0)
    except Exception:
        return ""
    return found[0] if found else ""


def _vt_call(ptr: ctypes.c_void_p, idx: int, restype, argtypes, *args):
    vtbl = ctypes.cast(ptr, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
    proto = ctypes.WINFUNCTYPE(restype, ctypes.c_void_p, *argtypes)
    return proto(vtbl[idx])(ptr, *args)


def _release(ptr: ctypes.c_void_p | None) -> None:
    if ptr and ptr.value:
        try:
            _vt_call(ptr, 2, wintypes.ULONG, ())
        except Exception:
            pass


def _enumerate_wasapi_active_sessions() -> list[dict[str, Any]]:
    """Return active non-system WASAPI render sessions with their peak level and PID."""
    ole32 = ctypes.windll.ole32
    hr_init = ole32.CoInitializeEx(None, 0)
    need_uninit = hr_init in (0, 1)
    enum_ptr = ctypes.c_void_p()
    dev_ptr = ctypes.c_void_p()
    mgr_ptr = ctypes.c_void_p()
    ses_enum = ctypes.c_void_p()
    results: list[dict[str, Any]] = []
    try:
        if ole32.CoCreateInstance(
            ctypes.byref(_CLSID_MMDEV), None, 23,
            ctypes.byref(_IID_IMMDEV), ctypes.byref(enum_ptr),
        ) != 0 or not enum_ptr.value:
            return []
        if _vt_call(
            enum_ptr, 4, ctypes.HRESULT,
            (ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_void_p)),
            0, 1, ctypes.byref(dev_ptr),
        ) != 0 or not dev_ptr.value:
            return []
        if _vt_call(
            dev_ptr, 3, ctypes.HRESULT,
            (ctypes.POINTER(_GUID), wintypes.DWORD, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)),
            ctypes.byref(_IID_AUDIO_SESSION_MGR2), 23, None, ctypes.byref(mgr_ptr),
        ) != 0 or not mgr_ptr.value:
            return []
        if _vt_call(
            mgr_ptr, 5, ctypes.HRESULT,
            (ctypes.POINTER(ctypes.c_void_p),),
            ctypes.byref(ses_enum),
        ) != 0 or not ses_enum.value:
            return []

        count = ctypes.c_int(0)
        if _vt_call(ses_enum, 3, ctypes.HRESULT, (ctypes.POINTER(ctypes.c_int),), ctypes.byref(count)) != 0:
            return []

        for i in range(max(0, count.value)):
            ctrl = ctypes.c_void_p()
            ctrl2 = ctypes.c_void_p()
            meter = ctypes.c_void_p()
            try:
                if _vt_call(
                    ses_enum, 4, ctypes.HRESULT,
                    (ctypes.c_int, ctypes.POINTER(ctypes.c_void_p)),
                    i, ctypes.byref(ctrl),
                ) != 0 or not ctrl.value:
                    continue
                state = ctypes.c_int(0)
                if _vt_call(ctrl, 3, ctypes.HRESULT, (ctypes.POINTER(ctypes.c_int),), ctypes.byref(state)) != 0:
                    continue
                # AudioSessionStateActive == 1
                if state.value != 1:
                    continue

                if _vt_call(
                    ctrl, 0, ctypes.HRESULT,
                    (ctypes.POINTER(_GUID), ctypes.POINTER(ctypes.c_void_p)),
                    ctypes.byref(_IID_AUDIO_SESSION_CTRL2), ctypes.byref(ctrl2),
                ) != 0 or not ctrl2.value:
                    continue

                # IsSystemSoundsSession returns S_OK (0) when it IS system sounds
                if _vt_call(ctrl2, 15, ctypes.HRESULT, ()) == 0:
                    continue

                pid = wintypes.DWORD(0)
                if _vt_call(ctrl2, 14, ctypes.HRESULT, (ctypes.POINTER(wintypes.DWORD),), ctypes.byref(pid)) != 0:
                    continue
                if pid.value == 0:
                    continue

                peak = 0.0
                if _vt_call(
                    ctrl, 0, ctypes.HRESULT,
                    (ctypes.POINTER(_GUID), ctypes.POINTER(ctypes.c_void_p)),
                    ctypes.byref(_IID_AUDIO_METER), ctypes.byref(meter),
                ) == 0 and meter.value:
                    val = ctypes.c_float(0.0)
                    if _vt_call(meter, 3, ctypes.HRESULT, (ctypes.POINTER(ctypes.c_float),), ctypes.byref(val)) == 0:
                        peak = float(val.value)

                if peak < _WASAPI_PEAK_THRESHOLD:
                    continue

                exe = _pid_exe_stem(int(pid.value))
                if not exe or exe.lower() in _IGNORED_AUDIO_EXES:
                    continue
                win_title = _pid_window_title(int(pid.value))
                results.append({
                    "pid": int(pid.value),
                    "exe": exe,
                    "peak": peak,
                    "window_title": win_title,
                })
            finally:
                _release(meter)
                _release(ctrl2)
                _release(ctrl)
    except Exception:
        return []
    finally:
        _release(ses_enum)
        _release(mgr_ptr)
        _release(dev_ptr)
        _release(enum_ptr)
        if need_uninit:
            try:
                ole32.CoUninitialize()
            except Exception:
                pass
    return results


def _select_wasapi_media(sessions: list[dict[str, Any]]) -> dict[str, Any] | None:
    """Pick the loudest/most relevant active WASAPI audio session as a media payload."""
    if not sessions:
        return None
    best = max(sessions, key=lambda s: (bool(s.get("window_title")), float(s.get("peak", 0.0))))
    exe = str(best.get("exe") or "")
    raw_win = str(best.get("window_title") or "")
    base_app = _friendly_app_name(exe)
    app_name = _refine_browser_platform(base_app, raw_win, "")
    clean_title = _clean_window_title(raw_win)
    title = clean_title or app_name
    artist = app_name if clean_title and clean_title.upper() != app_name else "Windows Ses"
    return {
        "app": app_name,
        "title": title,
        "artist": artist,
        "playing": True,
        "pos": 0,
        "dur": 0,
        "pos_f": 0.0,
        "dur_f": 0.0,
        "art_bytes": None,
        "art_hash": "",
        "source": "wasapi",
    }


def _poll_wasapi_fallback(now: float | None = None) -> dict[str, Any] | None:
    global _wasapi_last_active, _wasapi_last_ts
    ts = time.monotonic() if now is None else now
    picked = _select_wasapi_media(_enumerate_wasapi_active_sessions())
    if picked:
        _wasapi_last_active = picked
        _wasapi_last_ts = ts
        return picked
    if _wasapi_last_active and (ts - _wasapi_last_ts) <= _WASAPI_HOLD_SEC:
        return dict(_wasapi_last_active)
    _wasapi_last_active = None
    return None


def _rank_smtc_candidate(cand: dict[str, Any]) -> tuple[int, int, int, int, float]:
    """Higher tuple wins when picking among multiple SMTC sessions."""
    playing = 1 if cand["playing"] else 0
    has_title = 1 if cand["title"] else 0
    is_current = 1 if cand["is_current"] else 0
    preferred = 1 if cand["app"] in _PREFERRED_PAUSED_APPS else 0
    return (playing, has_title, is_current, preferred, float(cand.get("updated_ts", 0.0)))


def _choose_smtc_candidate(candidates: list[dict[str, Any]]) -> dict[str, Any] | None:
    valid = [c for c in candidates if c.get("playing") or c.get("title")]
    if not valid:
        return None
    return max(valid, key=_rank_smtc_candidate)


async def _poll_smtc_async() -> dict[str, Any] | None:
    try:
        from winrt.windows.media.control import (
            GlobalSystemMediaTransportControlsSessionManager as SessionManager,
            GlobalSystemMediaTransportControlsSessionPlaybackStatus as PlaybackStatus,
        )
        from winrt.windows.storage.streams import DataReader
    except Exception:
        return None

    mgr = await SessionManager.request_async()
    sessions = list(mgr.get_sessions() or [])
    if not sessions:
        return None

    cur_session = mgr.get_current_session()
    cur_aumid = (cur_session.source_app_user_model_id or "").lower() if cur_session else ""

    candidates: list[dict[str, Any]] = []
    for idx, s in enumerate(sessions):
        try:
            pb = s.get_playback_info()
            playing = bool(pb and pb.playback_status == PlaybackStatus.PLAYING)
            info = await s.try_get_media_properties_async()
            tl = s.get_timeline_properties()
        except Exception:
            continue

        title = (info.title or "").strip() if info else ""
        artist = (info.artist or "").strip() if info else ""
        if not title and not playing:
            continue

        aumid = s.source_app_user_model_id or ""
        base_app = _friendly_app_name(aumid)
        app_name = _refine_browser_platform(base_app, title, artist)
        updated_ts = 0.0
        if tl and tl.last_updated_time:
            try:
                updated_ts = float(tl.last_updated_time.timestamp())
            except Exception:
                updated_ts = 0.0

        candidates.append({
            "session": s,
            "info": info,
            "tl": tl,
            "app": app_name,
            "title": title,
            "artist": artist,
            "playing": playing,
            "is_current": bool(cur_aumid and aumid.lower() == cur_aumid),
            "updated_ts": updated_ts or float(len(sessions) - idx),
        })

    chosen = _choose_smtc_candidate(candidates)
    if not chosen:
        return None

    info = chosen["info"]
    tl = chosen["tl"]
    title = chosen["title"] or chosen["app"]
    artist = chosen["artist"]
    playing = chosen["playing"]

    pos_sec = 0
    dur_sec = 0
    pos_f = 0.0
    dur_f = 0.0
    if tl:
        try:
            start_s = tl.start_time.total_seconds()
            raw_pos = max(0.0, tl.position.total_seconds() - start_s)
            dur_f = max(0.0, tl.end_time.total_seconds() - start_s)
            pos_f = raw_pos
            if playing and tl.last_updated_time:
                delta = time.time() - tl.last_updated_time.timestamp()
                if -2.0 < delta < 3600.0:
                    pos_f = raw_pos + max(0.0, delta)
            if dur_f > 0:
                pos_f = min(dur_f, pos_f)
            pos_sec = int(round(pos_f))
            dur_sec = int(round(dur_f))
        except Exception:
            pass

    art_bytes: bytes | None = None
    art_hash = ""
    if info and info.thumbnail:
        try:
            stream = await info.thumbnail.open_read_async()
            size = int(stream.size)
            if 0 < size < 5_000_000:
                reader = DataReader(stream)
                await reader.load_async(size)
                buf = bytearray(size)
                reader.read_bytes(buf)
                img = Image.open(io.BytesIO(bytes(buf)))
                art_bytes = _rgb888_to_rgb565_le(img)
                art_hash = hashlib.sha1(art_bytes).hexdigest()[:12]
        except Exception:
            art_bytes = None

    return {
        "app": chosen["app"],
        "title": title,
        "artist": artist,
        "playing": playing,
        "pos": pos_sec,
        "dur": dur_sec,
        "pos_f": round(pos_f, 3),
        "dur_f": round(dur_f, 3),
        "art_bytes": art_bytes,
        "art_hash": art_hash,
        "source": "smtc",
    }


def poll_media() -> dict[str, Any] | None:
    """Synchronous wrapper to fetch current Windows media session (SMTC + WASAPI fallback)."""
    smtc: dict[str, Any] | None = None
    try:
        smtc = asyncio.run(_poll_smtc_async())
    except Exception:
        smtc = None

    if smtc and smtc.get("playing"):
        return smtc

    wasapi = _poll_wasapi_fallback()
    if wasapi:
        return wasapi

    return smtc


if __name__ == "__main__":
    data = poll_media()
    if not data:
        print("Aktif medya yok.")
    else:
        print(
            f"[{data.get('source', 'smtc')}] {data['app']} | {data['title']} - {data['artist']} | "
            f"playing={data['playing']} | {data['pos']}/{data['dur']}s | "
            f"art={'OK ' + data['art_hash'] if data['art_bytes'] else 'YOK'}"
        )
