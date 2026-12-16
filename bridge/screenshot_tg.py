"""Lossless One-Tap Screenshot -> Telegram Original Quality (`sendDocument`).

Captures full native resolution PNG (DPI-aware, zero compression/resizing), saves
into screenshots/, and sends as a Telegram Document so quality is 100% preserved.
"""
from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime
import json
import os
from pathlib import Path
import threading
from typing import Any
import urllib.error
import urllib.request
import uuid

from PIL import ImageGrab

try:
    from monitors import resolve_capture_rect
except ImportError:
    resolve_capture_rect = None  # type: ignore

SECRET = Path.home() / ".claude" / "telegram" / "gizli.json"
TG_LOG_ENV = os.environ.get("CLAWDPAD_TG_LOG", "").strip()
TG_LOG = Path(TG_LOG_ENV) if TG_LOG_ENV else (Path.home() / ".clawdpad" / "telegram" / "gonderilenler.log")


def _enable_dpi_aware() -> None:
    try:
        # DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 (-4)
        ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    except Exception:
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except Exception:
            pass


def _active_window_title() -> str:
    try:
        u32 = ctypes.windll.user32
        hwnd = u32.GetForegroundWindow()
        n = u32.GetWindowTextLengthW(hwnd) if hwnd else 0
        if n <= 0:
            return "Masaüstü"
        buf = ctypes.create_unicode_buffer(n + 1)
        u32.GetWindowTextW(hwnd, buf, len(buf))
        return " ".join(buf.value.split())[:72] or "Masaüstü"
    except Exception:
        return "Masaüstü"


def capture_lossless_png(out_dir: Path, monitor_sel: str | int = "1") -> tuple[Path, int, int, str]:
    _enable_dpi_aware()
    out_dir.mkdir(parents=True, exist_ok=True)
    title = _active_window_title()
    if resolve_capture_rect is not None:
        rect = resolve_capture_rect(monitor_sel)
        bbox = (rect["left"], rect["top"], rect["right"], rect["bottom"])
        img = ImageGrab.grab(bbox=bbox, all_screens=True)
    else:
        img = ImageGrab.grab(all_screens=(str(monitor_sel).lower() == "all"))
    w, h = img.size
    out_path = out_dir / f"ClawdPad_SS_{datetime.now():%Y-%m-%d_%H-%M-%S}.png"
    img.save(out_path, format="PNG", compress_level=6)
    return out_path, w, h, title


def _send_telegram_document(token: str, chat_id: str, file_path: Path, caption_txt: str) -> None:
    boundary = uuid.uuid4().hex
    parts = [
        f'--{boundary}\r\nContent-Disposition: form-data; name="chat_id"\r\n\r\n{chat_id}\r\n'.encode("utf-8"),
        f'--{boundary}\r\nContent-Disposition: form-data; name="caption"\r\n\r\n{caption_txt}\r\n'.encode("utf-8"),
        (
            f'--{boundary}\r\nContent-Disposition: form-data; name="document"; filename="{file_path.name}"\r\n'
            f'Content-Type: image/png\r\n\r\n'
        ).encode("utf-8"),
        file_path.read_bytes(),
        f"\r\n--{boundary}--\r\n".encode("utf-8"),
    ]
    body = b"".join(parts)
    req = urllib.request.Request(
        f"https://api.telegram.org/bot{token}/sendDocument",
        data=body,
        headers={"Content-Type": f"multipart/form-data; boundary={boundary}"},
    )
    with urllib.request.urlopen(req, timeout=60) as resp:
        res = json.loads(resp.read().decode("utf-8", errors="ignore"))
        if not res.get("ok"):
            raise RuntimeError(res.get("description") or "Telegram sendDocument failed")


def capture_and_send(out_dir: Path, dry: bool = False, monitor_sel: str | int = "1") -> dict[str, Any]:
    png_path, w, h, win_title = capture_lossless_png(out_dir, monitor_sel=monitor_sel)
    kb = max(1, png_path.stat().st_size // 1024)
    caption_txt = (
        f"📸 [ClawdPad] Ekran Görüntüsü (Orijinal Kalite · {w}x{h} · {kb} KB)\n"
        f"{png_path.name}\n"
        f"🪟 Pencere: {win_title}"
    )
    if dry:
        return {"ok": True, "path": str(png_path), "size": f"{w}x{h}", "kb": kb, "win": win_title}

    if not SECRET.exists():
        raise FileNotFoundError("Telegram gizli.json bulunamadı")
    sec = json.loads(SECRET.read_text(encoding="utf-8"))
    token = sec.get("token")
    chat_id = sec.get("chat_id")
    if not token or not chat_id:
        raise ValueError("Telegram token veya chat_id eksik")

    _send_telegram_document(token, str(chat_id), png_path, caption_txt)
    try:
        if TG_LOG.parent.exists():
            with TG_LOG.open("a", encoding="utf-8") as fh:
                fh.write(f"{datetime.now():%Y-%m-%d %H:%M:%S}\tgönderildi\t{png_path}\n")
    except Exception:
        pass
    return {"ok": True, "path": str(png_path), "size": f"{w}x{h}", "kb": kb, "win": win_title}


class ScreenshotSender:
    def __init__(self, out_dir: Path, on_done=None):
        self.out_dir = out_dir
        self.on_done = on_done
        self._lock = threading.Lock()
        self.busy = False
        self.last_msg = ""

    def trigger(self, monitor_sel: str | int = "1") -> bool:
        with self._lock:
            if self.busy:
                return False
            self.busy = True
        if self.on_done:
            try:
                self.on_done()
            except Exception:
                pass

        def _worker() -> None:
            try:
                res = capture_and_send(self.out_dir, dry=False, monitor_sel=monitor_sel)
                self.last_msg = f"SS atıldı ({res['size']})"
                print(f"[ss] Orijinal kalite Telegram'a gonderildi -> {Path(res['path']).name} ({res['size']}, {res['kb']} KB)")
            except Exception as e:
                self.last_msg = f"SS Hata: {e}"
                print(f"[ss] hata: {e}")
            finally:
                with self._lock:
                    self.busy = False
                if self.on_done:
                    try:
                        self.on_done()
                    except Exception:
                        pass

        threading.Thread(target=_worker, name="clawd-ss-tg", daemon=True).start()
        return True


def main() -> int:
    ap = argparse.ArgumentParser(description="ClawdPad Lossless Screenshot -> Telegram")
    ap.add_argument("--dry", action="store_true", help="Only capture PNG, do not upload")
    ap.add_argument("--monitor", default="1", help="Monitor selection (1, 2, all)")
    ap.add_argument("--out-dir", default=str(Path(__file__).resolve().parent.parent / "screenshots"))
    args = ap.parse_args()
    res = capture_and_send(Path(args.out_dir), dry=args.dry, monitor_sel=args.monitor)
    print(json.dumps(res, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
