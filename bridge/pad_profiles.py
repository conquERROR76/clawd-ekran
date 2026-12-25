"""Named Studio snapshots, separate from device credentials and live settings."""
import json
import os
from pathlib import Path
import threading
import time
import uuid

from user_config import normalize_config

LOCAL = ("telegram_setup_status", "voice_setup")
FORMAT = "clawdpad.profile/1"


def snapshot(raw):
    if not isinstance(raw, dict) or not isinstance(raw.get("screens"), list) or not raw["screens"]:
        raise ValueError("Geçerli bir ClawdPad yapılandırması seç.")
    try:
        cfg = normalize_config(raw)
        json.dumps(cfg, allow_nan=False)
    except (TypeError, ValueError, AttributeError, OverflowError, KeyError, IndexError):
        raise ValueError("Profilde geçersiz ayar var.") from None
    for key in LOCAL:
        cfg.pop(key, None)
    return cfg


class Profiles:
    def __init__(self, path: Path):
        self.path = path
        self.lock = threading.RLock()
        self.current = ""
        self.sign = None
        self.modern = False
        self.revision = 0

    def _read(self):
        if not self.path.exists():
            return {}
        try:
            items = json.loads(self.path.read_text(encoding="utf-8"))
            if isinstance(items, dict) and all(isinstance(v, dict) and "name" in v and "config" in v for v in items.values()):
                return items
        except (ValueError, OSError):
            pass
        raise ValueError("Profil dosyası okunamadı. Kayıtlar korunuyor.")

    def _write(self, items):
        tmp = self.path.with_name(self.path.name + ".new")
        tmp.write_text(json.dumps(items, ensure_ascii=False, indent=2, allow_nan=False), encoding="utf-8")
        os.replace(tmp, self.path)

    def save(self, name, raw, key=None):
        name = str(name or "").strip()
        if not name or len(name) > 48:
            raise ValueError("Profil adı 1–48 karakter olmalı.")
        cfg = snapshot(raw)
        with self.lock:
            items = self._read()
            if key and (key not in items or key == "previous"):
                raise ValueError("Bu kayıt güncellenemiyor.")
            if any(k != key and v["name"].casefold() == name.casefold() for k,v in items.items()):
                raise ValueError("Bu ad kullanılıyor. Başka bir ad seç veya kayıtlı profili güncelle.")
            key = key or uuid.uuid4().hex
            items[key] = dict(name=name, config=cfg, saved=int(time.time()))
            self._write(items)
            return key

    def list(self):
        with self.lock:
            result = []
            for key, item in self._read().items():
                cfg = item["config"]
                screens = [s for s in cfg["screens"] if s["enabled"]]
                result.append(dict(id=key, name=item["name"], saved=item["saved"],
                    count=len(screens), start=next((s["label"] for s in screens if s["id"] == cfg["start_screen"]), "—"),
                    city=" · ".join(w["city"] for w in (cfg["weather"], cfg["weather2"]) if w),
                    team=cfg["sports"]["team_name"], frame=cfg["frame"]["folder"],
                    signs=15+len(cfg["custom_signs"])-len(cfg["hidden_signs"])))
            return sorted(result, key=lambda i:(i["id"] != "previous",i["saved"]),reverse=True)

    def export(self, key):
        with self.lock:
            item = self._read().get(key)
            if not item:
                raise ValueError("Profil bulunamadı.")
            return dict(format=FORMAT, name=item["name"], config=snapshot(item["config"]))

    def apply(self, key, user):
        with self.lock:
            items = self._read()
            if key not in items:
                raise ValueError("Profil bulunamadı.")
            cfg = snapshot(items[key]["config"])
            before = user.get_copy()
            prior = snapshot(before)
            if self.current in {s["id"] for s in prior["screens"] if s["enabled"]}:
                prior["start_screen"] = self.current
            if self.sign is not None:
                prior["sign_mode"] = self.sign
            items["previous"] = dict(name="Yüklemeden önceki ayarlar", saved=int(time.time()), config=prior)
            self._write(items)
            cfg.update({k:before[k] for k in LOCAL})
            saved = user.update(cfg)
            self.revision = (self.revision % 1000000) + 1
            return saved
