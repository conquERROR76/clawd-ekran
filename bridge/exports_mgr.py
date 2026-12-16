"""Telegram Export History & One-Tap Resend Manager for ClawdPad.

Reads configurable Telegram notification log (CLAWDPAD_TG_LOG or ~/.clawdpad/telegram),
collects recent exports delivered since Windows boot, and resends via gonder.py if present.
"""
from __future__ import annotations

import ctypes
from datetime import datetime
import os
from pathlib import Path
import shutil
import subprocess
import sys
import threading
import time
from typing import Any

_TG_LOG_ENV = os.environ.get("CLAWDPAD_TG_LOG", "").strip()
_TG_SENDER_ENV = os.environ.get("CLAWDPAD_TG_SENDER", "").strip()
DEFAULT_LOG = Path(_TG_LOG_ENV) if _TG_LOG_ENV else (Path.home() / ".clawdpad" / "telegram" / "gonderilenler.log")
GONDER_PY = Path(_TG_SENDER_ENV) if _TG_SENDER_ENV else (Path.home() / ".clawdpad" / "telegram" / "gonder.py")
CREATE_NO_WINDOW = 0x08000000

EXT_BADGE = {
    ".mp4": "VID", ".mov": "VID", ".m4v": "VID", ".webm": "VID", ".mkv": "VID",
    ".pdf": "PDF",
    ".png": "IMG", ".jpg": "IMG", ".jpeg": "IMG", ".webp": "IMG",
}


def _boot_epoch() -> float:
    up_ms = ctypes.windll.kernel32.GetTickCount64()
    return time.time() - (up_ms / 1000.0)


def _fmt_size(n: int) -> str:
    if n >= 1024 * 1024:
        return f"{n / (1024 * 1024):.1f}M"
    return f"{max(1, n // 1024)}K"


class ExportsManager:
    def __init__(self, log_path: Path = DEFAULT_LOG):
        self.log_path = log_path
        self._lock = threading.RLock()
        self._items: list[dict[str, Any]] = []
        self._boot_cnt = 0
        self._last_scan = 0.0
        self._scroll = 0
        self._sending = False

    def _scan(self) -> None:
        now = time.time()
        if (now - self._last_scan) < 4.0 and self._items:
            return
        self._last_scan = now
        if not self.log_path.exists():
            return
        boot_ts = _boot_epoch()
        seen: set[str] = set()
        boot_list: list[dict[str, Any]] = []
        older_list: list[dict[str, Any]] = []
        try:
            lines = self.log_path.read_text(encoding="utf-8", errors="ignore").splitlines()
        except Exception:
            return
        for line in reversed(lines):
            parts = line.split("\t", 2)
            if len(parts) != 3:
                continue
            ts_str, status, fpath_str = parts[0].strip(), parts[1].strip().lower(), parts[2].strip()
            if "nderildi" not in status and "gonderildi" not in status:
                continue
            key = fpath_str.lower()
            if key in seen:
                continue
            seen.add(key)
            p = Path(fpath_str)
            if not p.is_file():
                continue
            try:
                ts = datetime.strptime(ts_str, "%Y-%m-%d %H:%M:%S").timestamp()
                sz = p.stat().st_size
            except Exception:
                ts = 0.0
                sz = 0
            badge = EXT_BADGE.get(p.suffix.lower(), "DOC")
            hm = ts_str[11:16] if len(ts_str) >= 16 else "--:--"
            entry = {
                "path": str(p),
                "name": p.stem[:26],
                "ext": badge,
                "meta": f"{hm} · {_fmt_size(sz)}",
            }
            if ts >= boot_ts:
                boot_list.append(entry)
            else:
                older_list.append(entry)

        # Include all exports sent since PC boot; pad with recent history if < 4
        combined = list(boot_list)
        if len(combined) < 4:
            combined.extend(older_list[: max(4, 12 - len(combined))])
        with self._lock:
            self._boot_cnt = len(boot_list)
            self._items = combined[:24]
            max_sc = max(0, len(self._items) - 4)
            if self._scroll > max_sc:
                self._scroll = max_sc

    def scroll_by(self, delta: int) -> int:
        self._scan()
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
                "boot": self._boot_cnt,
                "busy": self._sending,
                "items": [{"name": it["name"], "ext": it["ext"], "meta": it["meta"]} for it in win],
            }

    def resend_visible(self, row_idx: int, on_done=None) -> str:
        self._scan()
        with self._lock:
            abs_i = self._scroll + row_idx
            if abs_i < 0 or abs_i >= len(self._items):
                return ""
            item = dict(self._items[abs_i])
            self._sending = True
        if on_done:
            on_done()

        def _worker() -> None:
            try:
                if GONDER_PY.exists():
                    py_exe = sys.executable
                    if Path(py_exe).name.lower().startswith("clawdpad"):
                        py_exe = shutil.which("python") or shutil.which("py") or ""
                    if not py_exe:
                        return
                    baslik = f"ClawdPad üzerinden tekrar atıldı · {item['name']}"
                    cmd = [
                        py_exe, "-I", str(GONDER_PY),
                        item["path"],
                        "--kaynak", "Antigravity",
                        "--baslik", baslik,
                    ]
                    res = subprocess.run(cmd, capture_output=True, text=True, timeout=180, creationflags=CREATE_NO_WINDOW)
                    print(f"[export] Telegram tekrar gonderildi ({res.returncode}): {Path(item['path']).name}")
            except Exception as e:
                print(f"[export] hata: {e}")
            finally:
                with self._lock:
                    self._sending = False
                if on_done:
                    on_done()

        threading.Thread(target=_worker, name="clawd-export-tg", daemon=True).start()
        return item["name"]
