"""Recent Downloads Manager & Latest Render -> Telegram helper (pure stdlib)."""
from __future__ import annotations

from datetime import datetime
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import threading
import time
from typing import Any
import urllib.request
import uuid

_TG_SENDER_ENV = os.environ.get("CLAWDPAD_TG_SENDER", "").strip()
GONDER_PY = (
    Path(_TG_SENDER_ENV)
    if _TG_SENDER_ENV
    else (Path.home() / ".clawdpad" / "telegram" / "gonder.py")
)
TG_SECRET = Path.home() / ".claude" / "telegram" / "gizli.json"
CREATE_NO_WINDOW = 0x08000000

EXT_MAP = {
    ".mp4": "VID", ".mov": "VID", ".mkv": "VID", ".webm": "VID", ".avi": "VID",
    ".pdf": "PDF",
    ".png": "IMG", ".jpg": "IMG", ".jpeg": "IMG", ".webp": "IMG", ".gif": "IMG",
    ".zip": "ZIP", ".rar": "ZIP", ".7z": "ZIP",
    ".exe": "EXE", ".msi": "EXE",
    ".docx": "DOC", ".xlsx": "DOC", ".pptx": "DOC", ".txt": "TXT", ".md": "TXT",
}
SKIP_SUFFIX = {".tmp", ".crdownload", ".part", ".opdownload", ".ini"}
RENDER_EXTS = {".mp4", ".mov", ".mkv", ".webm", ".avi"}


def _fmt_size(n: int) -> str:
    if n >= 1024 * 1024:
        return f"{n / (1024 * 1024):.1f}M"
    return f"{max(1, n // 1024)}K"


def _send_doc_direct(file_path: Path, caption: str) -> None:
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
        f'--{boundary}\r\nContent-Disposition: form-data; name="caption"\r\n\r\n{caption}\r\n'.encode("utf-8"),
        (
            f'--{boundary}\r\nContent-Disposition: form-data; name="document"; filename="{file_path.name}"\r\n'
            f'Content-Type: application/octet-stream\r\n\r\n'
        ).encode("utf-8"),
        file_path.read_bytes(),
        f"\r\n--{boundary}--\r\n".encode("utf-8"),
    ]
    req = urllib.request.Request(
        f"https://api.telegram.org/bot{token}/sendDocument",
        data=b"".join(parts),
        headers={"Content-Type": f"multipart/form-data; boundary={boundary}"},
    )
    with urllib.request.urlopen(req, timeout=120) as resp:
        res = json.loads(resp.read().decode("utf-8", errors="ignore"))
        if not res.get("ok"):
            raise RuntimeError(res.get("description") or "sendDocument failed")


def _send_file_telegram(file_path: Path, title_prefix: str = "ClawdPad") -> None:
    if GONDER_PY.exists():
        py_exe = sys.executable
        if Path(py_exe).name.lower().startswith("clawdpad"):
            py_exe = shutil.which("python") or shutil.which("py") or ""
        if py_exe and Path(py_exe).exists():
            res = subprocess.run(
                [py_exe, "-I", str(GONDER_PY), str(file_path), "--baslik", f"{title_prefix} · {file_path.name}"],
                capture_output=True,
                text=True,
                timeout=180,
                creationflags=CREATE_NO_WINDOW,
            )
            if res.returncode == 0:
                return
    _send_doc_direct(file_path, f"📎 [{title_prefix}] {file_path.name}")


class DownloadsManager:
    def __init__(self, downloads_dir: Path | None = None):
        self.dir = downloads_dir or (Path.home() / "Downloads")
        self._lock = threading.RLock()
        self._items: list[dict[str, Any]] = []
        self._scroll = 0
        self._busy = False
        self._last_scan = 0.0

    def _scan(self, force: bool = False) -> None:
        now = time.time()
        if not force and (now - self._last_scan) < 2.5:
            return
        self._last_scan = now
        found: list[tuple[float, dict[str, Any]]] = []
        if self.dir.is_dir():
            try:
                for p in self.dir.iterdir():
                    if not p.is_file():
                        continue
                    if p.name.startswith(".") or p.suffix.lower() in SKIP_SUFFIX:
                        continue
                    try:
                        st = p.stat()
                    except OSError:
                        continue
                    if st.st_size <= 0:
                        continue
                    ext = EXT_MAP.get(p.suffix.lower(), "FILE")
                    hm = datetime.fromtimestamp(st.st_mtime).strftime("%H:%M")
                    found.append((
                        st.st_mtime,
                        {
                            "name": p.stem[:22] or p.name[:22],
                            "ext": ext,
                            "meta": f"{hm} · {_fmt_size(st.st_size)}",
                            "path": str(p),
                        },
                    ))
            except Exception:
                pass
        found.sort(key=lambda x: x[0], reverse=True)
        with self._lock:
            self._items = [it for _, it in found[:20]]
            max_sc = max(0, len(self._items) - 4)
            if self._scroll > max_sc:
                self._scroll = max_sc

    def scroll_by(self, delta: int) -> int:
        self._scan(force=True)
        with self._lock:
            max_sc = max(0, len(self._items) - 4)
            self._scroll = max(0, min(max_sc, self._scroll + delta))
            return self._scroll

    def get_payload(self) -> dict[str, Any]:
        self._scan()
        with self._lock:
            win = self._items[self._scroll : self._scroll + 4]
            return {
                "scroll": self._scroll,
                "total": len(self._items),
                "busy": self._busy,
                "items": [{"name": it["name"], "ext": it["ext"], "meta": it["meta"]} for it in win],
            }

    def open_visible(self, row_idx: int) -> str:
        self._scan(force=True)
        with self._lock:
            abs_i = self._scroll + row_idx
            if abs_i < 0 or abs_i >= len(self._items):
                return ""
            target = Path(self._items[abs_i]["path"])
            name = self._items[abs_i]["name"]
        if target.exists():
            subprocess.Popen(["explorer", "/select,", str(target)], creationflags=CREATE_NO_WINDOW)
            return name
        return ""

    def send_telegram_visible(self, row_idx: int, on_done=None) -> str:
        self._scan(force=True)
        with self._lock:
            if self._busy:
                return ""
            abs_i = self._scroll + row_idx
            if abs_i < 0 or abs_i >= len(self._items):
                return ""
            target = Path(self._items[abs_i]["path"])
            name = self._items[abs_i]["name"]
            if not target.exists():
                return ""
            self._busy = True
        if on_done:
            on_done()

        def _worker() -> None:
            try:
                _send_file_telegram(target, "İndirilenler")
                print(f"[downloads] Telegram gonderildi -> {target.name}")
            except Exception as e:
                print(f"[downloads] Telegram hata: {e}")
            finally:
                with self._lock:
                    self._busy = False
                if on_done:
                    on_done()

        threading.Thread(target=_worker, name="clawd-dl-tg", daemon=True).start()
        return name

    def send_latest_render_telegram(self, on_done=None) -> str:
        """Find newest exported video across Videos/Desktop/Downloads (last 45 min) & send to Telegram."""
        now = time.time()
        cands: list[tuple[float, Path]] = []
        home = Path.home()
        for folder in (home / "Videos", home / "Desktop", self.dir):
            if not folder.is_dir():
                continue
            try:
                for p in folder.iterdir():
                    if p.is_file() and p.suffix.lower() in RENDER_EXTS:
                        mt = p.stat().st_mtime
                        if (now - mt) <= 2700 and p.stat().st_size > 10_000:
                            cands.append((mt, p))
            except Exception:
                continue
        if not cands:
            return ""
        cands.sort(reverse=True)
        best = cands[0][1]
        with self._lock:
            if self._busy:
                return ""
            self._busy = True
        if on_done:
            on_done()

        def _worker() -> None:
            try:
                _send_file_telegram(best, "Son Export")
                print(f"[render-tg] Son export gonderildi -> {best.name}")
            except Exception as e:
                print(f"[render-tg] hata: {e}")
            finally:
                with self._lock:
                    self._busy = False
                if on_done:
                    on_done()

        threading.Thread(target=_worker, name="clawd-render-tg", daemon=True).start()
        return best.stem[:24]
