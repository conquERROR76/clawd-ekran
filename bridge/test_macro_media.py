"""Unit tests for macro_media.py (photo + animated GIF upload & ESP32 encoding)."""
from __future__ import annotations

import io
from pathlib import Path
import struct
import tempfile
import unittest

from PIL import Image

from macro_media import MAX_PIXELS_BYTES, MacroMediaStore, encode_blob_b64


class MacroMediaTests(unittest.TestCase):
    def test_static_png_with_transparency(self):
        with tempfile.TemporaryDirectory() as tmp:
            store = MacroMediaStore(Path(tmp))
            im = Image.new("RGBA", (120, 80), (0, 0, 0, 0))
            for y in range(20, 60):
                for x in range(20, 100):
                    im.putpixel((x, y), (255, 221, 0, 255))
            buf = io.BytesIO()
            im.save(buf, format="PNG")
            meta = store.save_upload(buf.getvalue(), "bykyo.png")
            self.assertFalse(meta["animated"])
            self.assertTrue(meta["filename"].endswith(".png"))

            res = store.encode_for_device(meta["filename"], "image")
            self.assertIsNotNone(res)
            chash, blob = res
            self.assertEqual(len(chash), 12)
            magic, w, h, nframes, delay10, pal_cnt = struct.unpack("BBBBBB", blob[:6])
            self.assertEqual(magic, 0x4D)
            self.assertEqual(nframes, 1)
            self.assertLessEqual(w * h * nframes, MAX_PIXELS_BYTES)
            self.assertGreaterEqual(pal_cnt, 2)
            self.assertLessEqual(pal_cnt, 128)
            expected_len = 6 + pal_cnt * 2 + w * h * nframes
            self.assertEqual(len(blob), expected_len)
            # Corner pixel should be transparent (index 0)
            pix_off = 6 + pal_cnt * 2
            self.assertEqual(blob[pix_off], 0)
            # Center pixel should be opaque (non-zero index)
            self.assertGreater(blob[pix_off + (h // 2) * w + (w // 2)], 0)

    def test_animated_gif_multi_frame(self):
        with tempfile.TemporaryDirectory() as tmp:
            store = MacroMediaStore(Path(tmp))
            frames = []
            colors = [(255, 0, 0), (0, 255, 0), (0, 128, 255), (255, 221, 0), (160, 80, 255), (255, 255, 255), (255, 120, 40)]
            for c in colors:
                f = Image.new("RGB", (96, 96), c)
                frames.append(f)
            buf = io.BytesIO()
            frames[0].save(buf, format="GIF", save_all=True, append_images=frames[1:], duration=90, loop=0)
            meta = store.save_upload(buf.getvalue(), "dance.gif")
            self.assertTrue(meta["animated"])

            res = store.encode_for_device(meta["filename"], "image_text")
            self.assertIsNotNone(res)
            _chash, blob = res
            magic, w, h, nframes, delay10, pal_cnt = struct.unpack("BBBBBB", blob[:6])
            self.assertEqual(magic, 0x4D)
            self.assertGreaterEqual(nframes, 2)
            self.assertLessEqual(nframes, 6)
            self.assertLessEqual(w * h * nframes, MAX_PIXELS_BYTES)
            self.assertGreaterEqual(delay10, 6)
            b64 = encode_blob_b64(blob)
            self.assertLess(len(b64), 6000)


if __name__ == "__main__":
    unittest.main(verbosity=2)
