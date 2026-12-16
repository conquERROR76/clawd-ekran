"""Windows SMTC (GlobalSystemMediaTransportControls) reader for Clawd Ekran.

Always picks the actively PLAYING media session first (Spotify, Chrome/YouTube,
Edge, Brave, Firefox, VLC, Apple Music, etc.), then falls back to paused sessions.
Extracts track metadata, real player name, and 80x80 RGB565 little-endian album art.
"""
from __future__ import annotations

import asyncio
import ctypes
from ctypes import wintypes
import hashlib
import io
import time
from typing import Any

from PIL import Image, ImageOps

ART_SIZE = 80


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
    if "vlc" in low:
        return "VLC"
    if "apple" in low and "music" in low:
        return "APPLE MUSIC"
    if "zunemusic" in low or "mediaplayer" in low:
        return "MEDYA OYNATICI"
    if "tidal" in low:
        return "TIDAL"
    if "deezer" in low:
        return "DEEZER"
    if "soundcloud" in low:
        return "SOUNDCLOUD"
    # Extract clean short name from exe/AUMID if unknown
    base = (aumid or "").split("!")[-1].split("\\")[-1].split(".")[0].strip()
    if base and len(base) <= 16:
        return base.upper()
    return "MEDYA"


def _refine_browser_platform(base_app: str, title: str, artist: str) -> str:
    """Distinguish YouTube / Twitch / Netflix / Kick / Prime / Disney inside browsers."""
    if base_app not in ("CHROME", "EDGE", "BRAVE", "OPERA", "FIREFOX"):
        return base_app
    blob = f"{title} {artist}".lower()
    checks = [
        ("youtube", "YOUTUBE"),
        ("twitch", "TWITCH"),
        ("netflix", "NETFLIX"),
        ("kick", "KICK"),
        ("prime video", "PRIME"),
        ("disney+", "DISNEY"),
        ("soundcloud", "SOUNDCLOUD"),
        ("spotify", "SPOTIFY"),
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

    # 1) Prioritize any session that is actively PLAYING right now
    chosen = None
    for s in sessions:
        pb = s.get_playback_info()
        if pb and pb.playback_status == PlaybackStatus.PLAYING:
            chosen = s
            break
    # 2) Otherwise prefer Windows current session, or Spotify, or first session
    if chosen is None:
        chosen = mgr.get_current_session()
    if chosen is None:
        for s in sessions:
            if "spotify" in (s.source_app_user_model_id or "").lower():
                chosen = s
                break
    if chosen is None:
        chosen = sessions[0]

    info = await chosen.try_get_media_properties_async()
    pb = chosen.get_playback_info()
    tl = chosen.get_timeline_properties()

    title = (info.title or "").strip() if info else ""
    artist = (info.artist or "").strip() if info else ""
    if not title:
        return None

    playing = bool(pb and pb.playback_status == PlaybackStatus.PLAYING)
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

    app_name = _refine_browser_platform(
        _friendly_app_name(chosen.source_app_user_model_id or ""),
        title,
        artist,
    )
    return {
        "app": app_name,
        "title": title,
        "artist": artist,
        "playing": playing,
        "pos": pos_sec,
        "dur": dur_sec,
        "pos_f": round(pos_f, 3),
        "dur_f": round(dur_f, 3),
        "art_bytes": art_bytes,
        "art_hash": art_hash,
    }


def poll_media() -> dict[str, Any] | None:
    """Synchronous wrapper to fetch current Windows media session & cover art."""
    try:
        return asyncio.run(_poll_smtc_async())
    except Exception:
        return None


if __name__ == "__main__":
    data = poll_media()
    if not data:
        print("Aktif medya yok.")
    else:
        print(
            f"{data['app']} | {data['title']} - {data['artist']} | "
            f"playing={data['playing']} | {data['pos']}/{data['dur']}s | "
            f"art={'OK ' + data['art_hash'] if data['art_bytes'] else 'YOK'}"
        )
