"""Macro button Photo & Animated GIF storage and ESP32 RGB565-indexed encoder.

Uses Pillow (already required by ClawdPad) to decode PNG/JPG/WEBP/BMP/GIF files,
preserve transparency (palette index 0), extract up to 8 evenly-spaced frames
for animated GIFs, quantize into a shared <=128-color RGB565 palette, and pack
into a compact binary blob (<3.9 KB raw) for instant USB Serial / Wi-Fi sync to
the ESP32 CYD display.
"""
from __future__ import annotations

import base64
import hashlib
import io
from pathlib import Path
import struct
from typing import Any

from PIL import Image, ImageSequence

MAX_PIXELS_BYTES = 3600
MAX_PALETTE = 128  # index 0 reserved for transparent
ALLOWED_EXTS = {".png", ".jpg", ".jpeg", ".webp", ".bmp", ".gif"}
DISPLAY_MODES = ("text", "image", "image_text")

_ENCODE_CACHE: dict[tuple[str, float, str], tuple[str, bytes]] = {}


def _rgb888_to_565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def _fit_dims(src_w: int, src_h: int, max_side: int) -> tuple[int, int]:
    if src_w <= 0 or src_h <= 0:
        return max_side, max_side
    scale = min(max_side / float(src_w), max_side / float(src_h))
    w = max(8, min(max_side, int(round(src_w * scale))))
    h = max(8, min(max_side, int(round(src_h * scale))))
    return w, h


class MacroMediaStore:
    """Manages uploaded macro button photos/GIFs inside bridge/macro_media/."""

    def __init__(self, media_dir: Path | None = None):
        self.media_dir = media_dir or (Path(__file__).resolve().parent / "macro_media")
        self.media_dir.mkdir(parents=True, exist_ok=True)

    def resolve_path(self, filename: str) -> Path | None:
        clean = Path(str(filename or "")).name
        if not clean or clean in (".", ".."):
            return None
        p = self.media_dir / clean
        if p.is_file() and p.suffix.lower() in ALLOWED_EXTS:
            return p
        return None

    def save_upload(self, data: bytes, orig_name: str = "img.png") -> dict[str, Any]:
        if not data or len(data) > 10 * 1024 * 1024:
            raise ValueError("Dosya boş veya 10 MB sınırını aşıyor.")
        ext = Path(orig_name or "img.png").suffix.lower()
        # Validate image decodability with Pillow
        with Image.open(io.BytesIO(data)) as im:
            fmt = (im.format or "").upper()
            if ext not in ALLOWED_EXTS:
                ext = {
                    "GIF": ".gif",
                    "PNG": ".png",
                    "JPEG": ".jpg",
                    "WEBP": ".webp",
                    "BMP": ".bmp",
                }.get(fmt, ".png")
            is_anim = bool(getattr(im, "is_animated", False) and getattr(im, "n_frames", 1) > 1)
            w, h = im.size
        digest = hashlib.sha1(data).hexdigest()[:14]
        fname = f"m_{digest}{ext}"
        out_path = self.media_dir / fname
        if not out_path.exists():
            out_path.write_bytes(data)
        return {
            "filename": fname,
            "animated": is_anim,
            "width": w,
            "height": h,
            "url": f"/api/macro/media/{fname}",
        }

    def list_files(self) -> list[dict[str, Any]]:
        out: list[dict[str, Any]] = []
        if not self.media_dir.is_dir():
            return out
        for p in sorted(self.media_dir.iterdir(), key=lambda x: x.stat().st_mtime, reverse=True):
            if p.is_file() and p.suffix.lower() in ALLOWED_EXTS:
                out.append({
                    "filename": p.name,
                    "url": f"/api/macro/media/{p.name}",
                    "animated": p.suffix.lower() == ".gif",
                })
        return out[:48]

    def encode_for_device(self, filename: str, display_mode: str = "image") -> tuple[str, bytes] | None:
        """Encode photo or animated GIF into compact palette-indexed binary blob.

        Returns (content_hash, raw_bytes) or None if unavailable.
        """
        path = self.resolve_path(filename)
        if not path:
            return None
        try:
            mtime = path.stat().st_mtime
        except OSError:
            return None
        cache_key = (path.name, mtime, display_mode)
        if cache_key in _ENCODE_CACHE:
            return _ENCODE_CACHE[cache_key]

        raw_frames: list[Image.Image] = []
        durations: list[int] = []
        with Image.open(path) as im:
            n_src = getattr(im, "n_frames", 1) if getattr(im, "is_animated", False) else 1
            if n_src > 1:
                # Sample up to 6 frames evenly across the GIF loop
                target_n = min(6, n_src)
                step = n_src / float(target_n)
                picked_indices = sorted({min(n_src - 1, int(round(i * step))) for i in range(target_n)})
                all_frames = list(ImageSequence.Iterator(im))
                for idx in picked_indices:
                    fr = all_frames[idx]
                    raw_frames.append(fr.convert("RGBA"))
                    dur = int(fr.info.get("duration") or im.info.get("duration") or 120)
                    durations.append(max(60, min(1500, dur)))
                # Scale duration if frames were subsampled so animation tempo feels natural
                if len(picked_indices) < n_src:
                    ratio = n_src / float(max(1, len(picked_indices)))
                    durations = [max(70, min(1200, int(round(d * ratio)))) for d in durations]
            else:
                raw_frames.append(im.convert("RGBA"))
                durations.append(250)

        nframes = len(raw_frames)
        src_w, src_h = raw_frames[0].size

        # Choose maximum side fitting MAX_PIXELS_BYTES cleanly
        if nframes == 1:
            max_side = 56 if display_mode == "image" else 42
        elif nframes <= 4:
            max_side = 28
        else:
            max_side = 24

        w, h = _fit_dims(src_w, src_h, max_side)
        while w * h * nframes > MAX_PIXELS_BYTES and max(w, h) > 10:
            w = max(8, int(w * 0.9))
            h = max(8, int(h * 0.9))

        resized = [fr.resize((w, h), Image.Resampling.LANCZOS) for fr in raw_frames]

        # Build combined sprite sheet so all GIF frames share ONE optimal <=127-color palette
        sheet = Image.new("RGB", (w * nframes, h), (0, 0, 0))
        alpha_masks: list[bytes] = []
        for idx, fr in enumerate(resized):
            alpha_masks.append(fr.getchannel("A").tobytes())
            # Composite onto dark card background for clean anti-aliased edges
            bg = Image.new("RGBA", (w, h), (31, 30, 28, 255))
            comp = Image.alpha_composite(bg, fr).convert("RGB")
            sheet.paste(comp, (idx * w, 0))

        quant = sheet.quantize(colors=MAX_PALETTE - 1, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG)
        raw_pal = quant.getpalette() or []
        used_colors = min(MAX_PALETTE - 1, len(raw_pal) // 3)
        pal_count = max(2, used_colors + 1)

        pal_bytes = bytearray()
        pal_bytes += struct.pack("<H", 0x0000)  # index 0 = transparent
        for ci in range(used_colors):
            r = raw_pal[ci * 3]
            g = raw_pal[ci * 3 + 1]
            b = raw_pal[ci * 3 + 2]
            pal_bytes += struct.pack("<H", _rgb888_to_565(r, g, b))

        avg_dur = int(round(sum(durations) / max(1, len(durations))))
        delay10 = max(6, min(250, int(round(avg_dur / 10.0))))

        pix_bytes = bytearray()
        for idx in range(nframes):
            crop = quant.crop((idx * w, 0, (idx + 1) * w, h))
            indices = crop.tobytes()
            alphas = alpha_masks[idx]
            for px_i in range(w * h):
                if alphas[px_i] < 64:
                    pix_bytes.append(0)
                else:
                    cidx = indices[px_i] + 1
                    pix_bytes.append(cidx if cidx < pal_count else 1)

        header = struct.pack("BBBBBB", 0x4D, w, h, nframes, delay10, pal_count)
        blob = bytes(header) + bytes(pal_bytes) + bytes(pix_bytes)
        chash = hashlib.sha1(blob).hexdigest()[:12]
        _ENCODE_CACHE[cache_key] = (chash, blob)
        return chash, blob


def encode_blob_b64(blob: bytes) -> str:
    return base64.b64encode(blob).decode("ascii")
