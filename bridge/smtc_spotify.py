"""Windows SMTC (GlobalSystemMediaTransportControls) reader for Clawd Ekran.

Prioritizes Spotify when running, otherwise falls back to the active media session.
Extracts track metadata and converts album art into 80x80 RGB565 little-endian bytes.
"""
from __future__ import annotations

import asyncio
import hashlib
import io
import time
from typing import Any

from PIL import Image, ImageOps

ART_SIZE = 80


def _rgb888_to_rgb565_le(img: Image.Image) -> bytes:
    """Convert an 80x80 RGB Pillow Image into 12,800 bytes of little-endian RGB565."""
    rgb = ImageOps.fit(img.convert("RGB"), (ART_SIZE, ART_SIZE), method=Image.Resampling.LANCZOS)
    pixels = rgb.getdata()
    out = bytearray(ART_SIZE * ART_SIZE * 2)
    idx = 0
    for r, g, b in pixels:
        v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        out[idx] = v & 0xFF
        out[idx + 1] = (v >> 8) & 0xFF
        idx += 2
    return bytes(out)


def _friendly_app_name(aumid: str) -> str:
    low = (aumid or "").lower()
    if "spotify" in low:
        return "SPOTIFY"
    if "chrome" in low or "msedge" in low or "firefox" in low or "brave" in low:
        return "TARAYICI"
    if "music" in low or "apple" in low:
        return "MUZIK"
    return "MEDYA"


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
    sessions = mgr.get_sessions()
    if not sessions:
        return None

    chosen = None
    # Prefer Spotify if present and playing/paused
    for s in sessions:
        aumid = (s.source_app_user_model_id or "").lower()
        if "spotify" in aumid:
            chosen = s
            break
    if chosen is None:
        chosen = mgr.get_current_session() or sessions[0]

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
    if tl:
        try:
            pos_sec = max(0, int(tl.position.total_seconds()))
            dur_sec = max(0, int(tl.end_time.total_seconds()))
            # Interpolate elapsed time since last timeline update while playing
            if playing and tl.last_updated_time:
                delta = time.time() - tl.last_updated_time.timestamp()
                if 0 < delta < 600:
                    pos_sec = min(dur_sec, pos_sec + int(delta)) if dur_sec > 0 else pos_sec + int(delta)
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
        "app": _friendly_app_name(chosen.source_app_user_model_id or ""),
        "title": title,
        "artist": artist,
        "playing": playing,
        "pos": pos_sec,
        "dur": dur_sec,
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
