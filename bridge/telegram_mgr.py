"""Centralized Telegram bot manager & setup wizard backend (pure stdlib).

Stores user credentials locally in telegram_config.json (never committed to git)
and delivery history in telegram_exports.log. Supports an interactive BotFather
setup wizard without ever exposing the bot token in public status payloads.
"""
from __future__ import annotations

from datetime import datetime
import hashlib
import json
import mimetypes
import os
from pathlib import Path
import threading
from typing import Any
import urllib.error
import urllib.parse
import urllib.request
import uuid

TELEGRAM_SCREEN_IDS: tuple[str, ...] = ("capture", "exports")
MAX_UPLOAD_BYTES = 49 * 1024 * 1024  # Telegram Bot API limit is 50 MB
VIDEO_EXTS = {".mp4", ".mov", ".mkv", ".webm", ".avi", ".m4v"}


class TelegramManager:
    """Thread-safe Telegram Bot API client, credential store, and setup wizard."""

    def __init__(self, data_dir: Path | None = None):
        base = Path(data_dir) if data_dir is not None else Path(__file__).resolve().parent
        cfg_env = os.environ.get("CLAWDPAD_TG_CONFIG", "").strip()
        log_env = os.environ.get("CLAWDPAD_TG_LOG", "").strip()
        self.config_path = Path(cfg_env) if cfg_env else (base / "telegram_config.json")
        self.log_path = Path(log_env) if log_env else (base / "telegram_exports.log")
        self._lock = threading.RLock()
        self._pending: dict[str, Any] | None = None

    def _shared_path(self) -> Path:
        return Path.home() / ".claude" / "telegram" / "gizli.json"

    @staticmethod
    def _read_json(path: Path) -> dict[str, Any]:
        try:
            data = json.loads(path.read_text(encoding="utf-8-sig"))
            return data if isinstance(data, dict) else {}
        except (OSError, ValueError):
            return {}

    @staticmethod
    def _binding(cfg: dict[str, Any]) -> str:
        pair = [str(cfg.get(k) or "").strip() for k in ("token", "chat_id")]
        return hashlib.sha256(json.dumps(pair).encode()).hexdigest()

    def _read_config(self) -> dict[str, Any]:
        cfg = self._read_json(self.config_path)
        if cfg.get("source") == "shared":
            shared = self._read_json(self._shared_path())
            if self._binding(shared) != cfg.get("binding"):
                return {}
            cfg.update(token=shared.get("token"), chat_id=shared.get("chat_id"))
        return cfg

    def check_existing(self) -> dict[str, Any]:
        with self._lock:
            original = self._read_json(self.config_path)
            shared = (not original or original.get("source") == "shared") and self.config_path != self._shared_path()
            if shared and not original and self.config_path.exists() and self.config_path.read_text(encoding="utf-8-sig").strip() != "{}":
                raise ValueError("Studio bot ayarları okunamadı. Kayıtlı dosyayı kontrol et.")
            cfg = self._read_json(self._shared_path()) if shared else original
            token = str(cfg.get("token") or "").strip()
            chat = str(cfg.get("chat_id") or "").strip()
        if not token or not chat:
            raise ValueError("Kayıtlı bot bulunamadı. Önceki kurulumdaki telegram_config.json dosyasını Studio klasörüne koy veya botu kur.")
        try:
            bot = self._api_call(token, "getMe", timeout=8)
            target = self._api_call(token, "getChat", {"chat_id": chat}, timeout=8)
            valid = bot.get("is_bot") and bot.get("username") and str(target.get("id")) == chat
        except Exception:
            valid = False
        if not valid:
            raise ValueError("Bot veya sohbet doğrulanamadı. İnternet bağlantısını ve kayıtlı bot ayarlarını kontrol et.")
        saved = {"source":"shared", "binding":self._binding(cfg)} if shared else dict(original)
        saved.update(bot_username=bot["username"], user_name=target.get("title") or target.get("first_name") or target.get("username") or "")
        with self._lock:
            if self._read_json(self.config_path) != original or (shared and self._binding(self._read_json(self._shared_path())) != saved["binding"]):
                raise ValueError("Ayarlar değişti. Tekrar kontrol et.")
            self._write_config(saved)
            self._pending = None
            return self.get_public_status("configured")

    def _write_config(self, data: dict[str, Any]) -> None:
        self.config_path.parent.mkdir(parents=True, exist_ok=True)
        self.config_path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")

    def is_configured(self) -> bool:
        with self._lock:
            cfg = self._read_config()
            token = str(cfg.get("token") or "").strip()
            chat_id = str(cfg.get("chat_id") or "").strip()
            return bool(token and chat_id)

    def get_public_status(self, setup_status: str = "pending") -> dict[str, Any]:
        with self._lock:
            cfg = self._read_config()
            configured = bool(str(cfg.get("token") or "").strip() and str(cfg.get("chat_id") or "").strip())
            status = "configured" if configured else (
                setup_status if setup_status in ("pending", "declined", "configured") else "pending"
            )
            if not configured and status == "configured":
                status = "pending"
            return {
                "configured": configured,
                "setup_status": status,
                "bot_username": str(cfg.get("bot_username") or ""),
                "user_name": str(cfg.get("user_name") or ""),
                "tg_screens": list(TELEGRAM_SCREEN_IDS),
            }

    def load_credentials(self) -> tuple[str, str]:
        with self._lock:
            cfg = self._read_config()
            token = str(cfg.get("token") or "").strip()
            chat_id = str(cfg.get("chat_id") or "").strip()
            if not token or not chat_id:
                raise RuntimeError(
                    "Telegram botu kurulu değil. ClawdPad Studio → Kurulum sekmesinden bağlayabilirsin."
                )
            return token, chat_id

    @staticmethod
    def _api_call(token: str, method: str, params: dict[str, Any] | None = None, timeout: int = 25) -> Any:
        url = f"https://api.telegram.org/bot{token}/{method}"
        data = urllib.parse.urlencode(params).encode("utf-8") if params else None
        req = urllib.request.Request(url, data=data)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                body = json.loads(resp.read().decode("utf-8", errors="ignore"))
                if not body.get("ok"):
                    raise RuntimeError(body.get("description") or f"Telegram API hatası ({method})")
                return body.get("result")
        except urllib.error.HTTPError as err:
            try:
                detail = json.loads(err.read() or b"{}").get("description", str(err.code))
            except Exception:
                detail = str(err.code)
            raise RuntimeError(f"Telegram hatası: {detail}") from None
        except urllib.error.URLError as err:
            raise RuntimeError(f"Bağlantı hatası: {err.reason}") from None

    @staticmethod
    def _api_multipart(
        token: str,
        method: str,
        fields: dict[str, str],
        file_field: str,
        file_path: Path,
        timeout: int = 120,
    ) -> Any:
        boundary = uuid.uuid4().hex
        parts: list[bytes] = []
        for k, v in fields.items():
            parts.append(
                f'--{boundary}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode("utf-8")
            )
        ctype = mimetypes.guess_type(file_path.name)[0] or "application/octet-stream"
        parts.append(
            (
                f'--{boundary}\r\nContent-Disposition: form-data; name="{file_field}"; '
                f'filename="{file_path.name}"\r\nContent-Type: {ctype}\r\n\r\n'
            ).encode("utf-8")
        )
        parts.append(file_path.read_bytes())
        parts.append(f"\r\n--{boundary}--\r\n".encode("utf-8"))
        req = urllib.request.Request(
            f"https://api.telegram.org/bot{token}/{method}",
            data=b"".join(parts),
            headers={"Content-Type": f"multipart/form-data; boundary={boundary}"},
        )
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                body = json.loads(resp.read().decode("utf-8", errors="ignore"))
                if not body.get("ok"):
                    raise RuntimeError(body.get("description") or f"Telegram {method} başarısız")
                return body.get("result")
        except urllib.error.HTTPError as err:
            try:
                detail = json.loads(err.read() or b"{}").get("description", str(err.code))
            except Exception:
                detail = str(err.code)
            raise RuntimeError(f"Telegram hatası: {detail}") from None
        except urllib.error.URLError as err:
            raise RuntimeError(f"Bağlantı hatası: {err.reason}") from None

    def verify_token(self, token: str) -> dict[str, Any]:
        clean = str(token or "").strip().strip('"').strip()
        if not clean or ":" not in clean:
            raise ValueError("Geçerli bir BotFather API Token gir (ör. 123456789:AA...).")
        bot = self._api_call(clean, "getMe", timeout=15)
        bot_username = str(bot.get("username") or "").strip()
        bot_name = str(bot.get("first_name") or bot_username).strip()
        if not bot_username:
            raise RuntimeError("Bot kullanıcı adı alınamadı.")
        try:
            old_updates = self._api_call(clean, "getUpdates", {"timeout": 0}, timeout=10) or []
            offset = int(old_updates[-1]["update_id"]) + 1 if old_updates else 0
        except Exception:
            offset = 0
        with self._lock:
            self._pending = {
                "token": clean,
                "bot_username": bot_username,
                "bot_name": bot_name,
                "offset": offset,
                "candidate": None,
            }
        return {
            "ok": True,
            "bot_username": bot_username,
            "bot_name": bot_name,
            "bot_url": f"https://t.me/{bot_username}",
        }

    def poll_start_message(self) -> dict[str, Any]:
        with self._lock:
            pend = dict(self._pending) if self._pending else None
        if not pend:
            raise RuntimeError("Önce geçerli bir Bot Token doğrula.")
        updates = self._api_call(
            pend["token"],
            "getUpdates",
            {"offset": pend["offset"], "timeout": 2},
            timeout=10,
        ) or []
        new_offset = pend["offset"]
        found: dict[str, Any] | None = None
        for upd in updates:
            uid = int(upd.get("update_id", 0))
            if uid + 1 > new_offset:
                new_offset = uid + 1
            msg = upd.get("message") or {}
            chat = msg.get("chat") or {}
            if chat.get("type") == "private" and chat.get("id") is not None:
                first = str(chat.get("first_name") or "").strip()
                last = str(chat.get("last_name") or "").strip()
                uname = str(chat.get("username") or "").strip()
                name = " ".join(p for p in (first, last) if p) or uname or "Telegram Kullanıcısı"
                found = {
                    "chat_id": str(chat["id"]),
                    "name": name,
                    "username": uname,
                }
                break
        with self._lock:
            if self._pending and self._pending.get("token") == pend["token"]:
                self._pending["offset"] = new_offset
                if found:
                    self._pending["candidate"] = found
        if found:
            return {
                "ok": True,
                "found": True,
                "name": found["name"],
                "username": found["username"],
            }
        return {"ok": True, "found": False}

    def confirm_setup(self, manual_chat_id: str | None = None) -> dict[str, Any]:
        with self._lock:
            pend = dict(self._pending) if self._pending else None
        if not pend:
            raise RuntimeError("Önce geçerli bir Bot Token doğrula.")
        manual = str(manual_chat_id or "").strip()
        cand = pend.get("candidate") or {}
        chat_id = manual or str(cand.get("chat_id") or "").strip()
        if not chat_id:
            raise ValueError("Chat ID henüz bulunamadı. Bota /start yaz veya Chat ID'yi manuel gir.")
        user_name = str(cand.get("name") or "").strip()
        if not user_name and cand.get("username"):
            user_name = f"@{cand['username']}"
        if not user_name:
            user_name = f"ID: {chat_id}"

        token = pend["token"]
        bot_username = pend["bot_username"]
        self._api_call(
            token,
            "sendMessage",
            {
                "chat_id": chat_id,
                "text": (
                    "✅ ClawdPad v1 Telegram bağlantısı tamam! "
                    "Ekran görüntüleri, ekran kayıtları ve gönderilen dosyalar buraya gelecek."
                ),
            },
            timeout=15,
        )
        with self._lock:
            self._write_config({
                "token": token,
                "chat_id": chat_id,
                "bot_username": bot_username,
                "user_name": user_name,
            })
            self._pending = None
        return self.get_public_status("configured")

    def reset_config(self) -> None:
        with self._lock:
            self._pending = None
            self._write_config({})

    def _append_log(self, file_path: Path, status: str = "gönderildi") -> None:
        try:
            self.log_path.parent.mkdir(parents=True, exist_ok=True)
            with self.log_path.open("a", encoding="utf-8") as fh:
                fh.write(f"{datetime.now():%Y-%m-%d %H:%M:%S}\t{status}\t{file_path}\n")
        except Exception:
            pass

    def send_message(self, text: str) -> Any:
        token, chat_id = self.load_credentials()
        return self._api_call(
            token,
            "sendMessage",
            {"chat_id": chat_id, "text": str(text or "")[:4096]},
            timeout=20,
        )

    def send_document(self, file_path: Path, caption: str = "") -> Any:
        p = Path(file_path)
        if not p.is_file():
            raise FileNotFoundError(f"Dosya bulunamadı: {p}")
        sz = p.stat().st_size
        if sz > MAX_UPLOAD_BYTES:
            raise ValueError(f"Dosya Telegram Bot limitini (50 MB) aşıyor: {sz / (1024 * 1024):.1f} MB")
        token, chat_id = self.load_credentials()
        fields = {"chat_id": chat_id}
        if caption:
            fields["caption"] = caption[:1024]
        res = self._api_multipart(token, "sendDocument", fields, "document", p, timeout=120)
        self._append_log(p)
        return res

    def send_video(self, file_path: Path, caption: str = "") -> Any:
        p = Path(file_path)
        if not p.is_file():
            raise FileNotFoundError(f"Video bulunamadı: {p}")
        sz = p.stat().st_size
        if sz > MAX_UPLOAD_BYTES:
            raise ValueError(f"Video Telegram Bot limitini (50 MB) aşıyor: {sz / (1024 * 1024):.1f} MB")
        token, chat_id = self.load_credentials()
        fields = {"chat_id": chat_id, "supports_streaming": "true"}
        if caption:
            fields["caption"] = caption[:1024]
        res = self._api_multipart(token, "sendVideo", fields, "video", p, timeout=180)
        self._append_log(p)
        return res

    def send_file_auto(self, file_path: Path, caption: str = "") -> Any:
        p = Path(file_path)
        if p.suffix.lower() in VIDEO_EXTS:
            return self.send_video(p, caption)
        return self.send_document(p, caption)
