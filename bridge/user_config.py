"""Thread-safe persistent user configuration for Clawd Ekran Studio & Bridge.

Stores macro pages (dynamic cols x rows grids), Antigravity 4-quota gauges,
and dorm sign preferences in bridge/config_user.json. Auto-seeds sensible defaults
if config_user.json does not exist yet so fresh GitHub clones work immediately.
"""
from __future__ import annotations

import copy
import json
from pathlib import Path
import threading
import time
from typing import Any


def _pad_buttons(buttons: list[dict[str, Any]], cols: int, rows: int) -> list[dict[str, Any]]:
    need = cols * rows
    out = [dict(b) for b in buttons[:need]]
    while len(out) < need:
        out.append({
            "label": f"Tuş {len(out) + 1}",
            "color": "#38BDF8",
            "type": "hotkey",
            "value": "",
        })
    return out


def default_config() -> dict[str, Any]:
    now = int(time.time())
    return {
        "auto_switch_macros": True,
        "active_macro_page": 0,
        "macro_pages": [
            {
                "name": "Premiere Pro",
                "match_exe": "adobe premiere pro.exe",
                "cols": 3,
                "rows": 2,
                "buttons": [
                    {"label": "Kaydet", "color": "#D97757", "type": "hotkey", "value": "ctrl+s"},
                    {"label": "Kes (C)", "color": "#38BDF8", "type": "hotkey", "value": "c"},
                    {"label": "Seç (V)", "color": "#8FC27A", "type": "hotkey", "value": "v"},
                    {"label": "Marker", "color": "#F2C14E", "type": "hotkey", "value": "m"},
                    {"label": "Oynat", "color": "#A78BFA", "type": "hotkey", "value": "space"},
                    {"label": "Tam Ekran", "color": "#A8A49C", "type": "hotkey", "value": "tilde"},
                ],
            },
            {
                "name": "After Effects",
                "match_exe": "afterfx.exe",
                "cols": 3,
                "rows": 2,
                "buttons": [
                    {"label": "Kaydet", "color": "#D97757", "type": "hotkey", "value": "ctrl+s"},
                    {"label": "Pre-Comp", "color": "#A78BFA", "type": "hotkey", "value": "ctrl+shift+c"},
                    {"label": "Önizleme", "color": "#8FC27A", "type": "hotkey", "value": "space"},
                    {"label": "Anchor", "color": "#38BDF8", "type": "hotkey", "value": "ctrl+alt+home"},
                    {"label": "Katman Böl", "color": "#F2C14E", "type": "hotkey", "value": "ctrl+shift+d"},
                    {"label": "Render Kuy", "color": "#E63946", "type": "hotkey", "value": "ctrl+m"},
                ],
            },
            {
                "name": "DaVinci Resolve",
                "match_exe": "resolve.exe",
                "cols": 3,
                "rows": 2,
                "buttons": [
                    {"label": "Kaydet", "color": "#D97757", "type": "hotkey", "value": "ctrl+s"},
                    {"label": "Kes (Ctrl+B)", "color": "#38BDF8", "type": "hotkey", "value": "ctrl+b"},
                    {"label": "Marker", "color": "#F2C14E", "type": "hotkey", "value": "m"},
                    {"label": "Oynat", "color": "#8FC27A", "type": "hotkey", "value": "space"},
                    {"label": "Geri Al", "color": "#A78BFA", "type": "hotkey", "value": "ctrl+z"},
                    {"label": "Tam Ekran", "color": "#A8A49C", "type": "hotkey", "value": "ctrl+f"},
                ],
            },
            {
                "name": "Photoshop",
                "match_exe": "photoshop.exe",
                "cols": 3,
                "rows": 2,
                "buttons": [
                    {"label": "Kaydet", "color": "#38BDF8", "type": "hotkey", "value": "ctrl+s"},
                    {"label": "Fırça (B)", "color": "#D97757", "type": "hotkey", "value": "b"},
                    {"label": "Seçim (V)", "color": "#8FC27A", "type": "hotkey", "value": "v"},
                    {"label": "Yeni Katman", "color": "#F2C14E", "type": "hotkey", "value": "ctrl+shift+n"},
                    {"label": "Dönüştür", "color": "#A78BFA", "type": "hotkey", "value": "ctrl+t"},
                    {"label": "Geri Al", "color": "#A8A49C", "type": "hotkey", "value": "ctrl+z"},
                ],
            },
            {
                "name": "Illustrator",
                "match_exe": "illustrator.exe",
                "cols": 3,
                "rows": 2,
                "buttons": [
                    {"label": "Kaydet", "color": "#F2C14E", "type": "hotkey", "value": "ctrl+s"},
                    {"label": "Kalem (P)", "color": "#D97757", "type": "hotkey", "value": "p"},
                    {"label": "Seçim (V)", "color": "#8FC27A", "type": "hotkey", "value": "v"},
                    {"label": "Doğrudan (A)", "color": "#38BDF8", "type": "hotkey", "value": "a"},
                    {"label": "Grup (Ctrl+G)", "color": "#A78BFA", "type": "hotkey", "value": "ctrl+g"},
                    {"label": "Geri Al", "color": "#A8A49C", "type": "hotkey", "value": "ctrl+z"},
                ],
            },
            {
                "name": "CapCut",
                "match_exe": "capcut.exe",
                "cols": 3,
                "rows": 2,
                "buttons": [
                    {"label": "Böl (Ctrl+B)", "color": "#38BDF8", "type": "hotkey", "value": "ctrl+b"},
                    {"label": "Oynat", "color": "#8FC27A", "type": "hotkey", "value": "space"},
                    {"label": "Sil (Del)", "color": "#E63946", "type": "hotkey", "value": "delete"},
                    {"label": "Geri Al", "color": "#A78BFA", "type": "hotkey", "value": "ctrl+z"},
                    {"label": "Yakınlaş", "color": "#F2C14E", "type": "hotkey", "value": "ctrl+="},
                    {"label": "Dışa Aktar", "color": "#D97757", "type": "hotkey", "value": "ctrl+e"},
                ],
            },
            {
                "name": "Genel & Medya",
                "match_exe": "",
                "cols": 3,
                "rows": 2,
                "buttons": [
                    {"label": "Oynat/Dur", "color": "#8FC27A", "type": "media", "value": "play_pause"},
                    {"label": "Sonraki", "color": "#38BDF8", "type": "media", "value": "next"},
                    {"label": "Sessiz", "color": "#E63946", "type": "media", "value": "mute"},
                    {"label": "Ekran Al", "color": "#F2C14E", "type": "hotkey", "value": "win+shift+s"},
                    {"label": "Kaydet", "color": "#D97757", "type": "hotkey", "value": "ctrl+s"},
                    {"label": "Geri Al", "color": "#A78BFA", "type": "hotkey", "value": "ctrl+z"},
                ],
            },
        ],
        "antigravity": {
            "gem_w": 43,
            "gem_w_reset_ts": now + 5 * 86400 + 3 * 3600,
            "gem_5": 63,
            "gem_5_reset_ts": now + 4 * 3600 + 6 * 60,
            "cg_w": 82,
            "cg_w_reset_ts": now + 6 * 86400 + 21 * 3600,
            "cg_5": 64,
            "cg_5_reset_ts": now + 2 * 3600 + 47 * 60,
        },
        "voice_dir": r"C:\ikincibeyin\📥 000-Inbox\Sesli-Notlar",
        "face_theme": 0,
        "sign_mode": 0,
    }


def _fmt_rem(reset_ts: float) -> str:
    if not reset_ts:
        return "-"
    rem = int(round(reset_ts - time.time()))
    if rem <= 0:
        return "0d"
    hrs = rem // 3600
    mins = (rem % 3600) // 60
    if hrs >= 24:
        days = hrs // 24
        return f"{days}g {hrs % 24}s"
    if hrs > 0:
        return f"{hrs}s {mins}d"
    return f"{mins}d"


def _clamp_pct(val: Any, default: int = 0) -> int:
    try:
        return max(0, min(100, int(round(float(val)))))
    except Exception:
        return default


def normalize_config(raw: dict[str, Any]) -> dict[str, Any]:
    base = default_config()
    cfg: dict[str, Any] = {
        "auto_switch_macros": bool(raw.get("auto_switch_macros", base["auto_switch_macros"])),
        "active_macro_page": int(raw.get("active_macro_page", 0)),
        "macro_pages": [],
        "antigravity": {},
        "voice_dir": str(raw.get("voice_dir") or base["voice_dir"]).strip(),
        "face_theme": max(0, min(5, int(raw.get("face_theme", 0) or 0))),
        "sign_mode": max(0, min(9, int(raw.get("sign_mode", 0) or 0))),
    }

    pages = raw.get("macro_pages")
    if not isinstance(pages, list) or not pages:
        pages = base["macro_pages"]
    for idx, p in enumerate(pages[:12]):
        if not isinstance(p, dict):
            continue
        cols = max(2, min(4, int(p.get("cols", 3) or 3)))
        rows = max(2, min(3, int(p.get("rows", 2) or 2)))
        raw_btns = p.get("buttons") if isinstance(p.get("buttons"), list) else []
        clean_btns = []
        for b in raw_btns[: cols * rows]:
            if not isinstance(b, dict):
                continue
            btype = str(b.get("type") or "hotkey").lower()
            if btype not in ("hotkey", "media", "open", "text", "ss_tg"):
                btype = "hotkey"
            col = str(b.get("color") or "#D97757").strip()
            if not (col.startswith("#") and len(col) == 7):
                col = "#D97757"
            clean_btns.append({
                "label": str(b.get("label") or "")[:14],
                "color": col,
                "type": btype,
                "value": str(b.get("value") or "")[:200],
            })
        cfg["macro_pages"].append({
            "name": str(p.get("name") or f"Sayfa {idx + 1}")[:18],
            "match_exe": str(p.get("match_exe") or "").strip().lower()[:64],
            "cols": cols,
            "rows": rows,
            "buttons": _pad_buttons(clean_btns, cols, rows),
        })
    if not cfg["macro_pages"]:
        cfg["macro_pages"] = base["macro_pages"]
    cfg["active_macro_page"] = max(0, min(len(cfg["macro_pages"]) - 1, cfg["active_macro_page"]))

    ag_in = raw.get("antigravity") if isinstance(raw.get("antigravity"), dict) else {}
    ag_base = base["antigravity"]
    cfg["antigravity"] = {
        "gem_w": _clamp_pct(ag_in.get("gem_w"), ag_base["gem_w"]),
        "gem_w_reset_ts": float(ag_in.get("gem_w_reset_ts") or ag_base["gem_w_reset_ts"]),
        "gem_5": _clamp_pct(ag_in.get("gem_5"), ag_base["gem_5"]),
        "gem_5_reset_ts": float(ag_in.get("gem_5_reset_ts") or ag_base["gem_5_reset_ts"]),
        "cg_w": _clamp_pct(ag_in.get("cg_w"), ag_base["cg_w"]),
        "cg_w_reset_ts": float(ag_in.get("cg_w_reset_ts") or ag_base["cg_w_reset_ts"]),
        "cg_5": _clamp_pct(ag_in.get("cg_5"), ag_base["cg_5"]),
        "cg_5_reset_ts": float(ag_in.get("cg_5_reset_ts") or ag_base["cg_5_reset_ts"]),
    }
    return cfg


class UserConfig:
    """Thread-safe holder backed by bridge/config_user.json."""

    def __init__(self, path: Path | None = None):
        self.path = path or Path(__file__).with_name("config_user.json")
        self._lock = threading.RLock()
        self._version = 1
        self._data = self._load_or_init()

    def _load_or_init(self) -> dict[str, Any]:
        if self.path.exists():
            try:
                raw = json.loads(self.path.read_text(encoding="utf-8"))
                if isinstance(raw, dict):
                    cfg = normalize_config(raw)
                    # Merge newly introduced app macro templates without disturbing existing pages
                    existing_exes = {p.get("match_exe") for p in cfg["macro_pages"] if p.get("match_exe")}
                    added = False
                    for dp in default_config()["macro_pages"]:
                        mexe = dp.get("match_exe")
                        if mexe and mexe not in existing_exes and len(cfg["macro_pages"]) < 12:
                            cfg["macro_pages"].append(dp)
                            existing_exes.add(mexe)
                            added = True
                    if added:
                        self.path.write_text(json.dumps(cfg, ensure_ascii=False, indent=2), encoding="utf-8")
                    return cfg
            except Exception:
                pass
        cfg = normalize_config(default_config())
        try:
            self.path.write_text(json.dumps(cfg, ensure_ascii=False, indent=2), encoding="utf-8")
        except Exception:
            pass
        return cfg

    @property
    def version(self) -> int:
        with self._lock:
            return self._version

    def get_copy(self) -> dict[str, Any]:
        with self._lock:
            return copy.deepcopy(self._data)

    def update(self, new_raw: dict[str, Any]) -> dict[str, Any]:
        with self._lock:
            cfg = normalize_config(new_raw)
            self._data = cfg
            self._version += 1
            self.path.write_text(json.dumps(cfg, ensure_ascii=False, indent=2), encoding="utf-8")
            return copy.deepcopy(cfg)

    def set_active_page(self, idx: int) -> int:
        with self._lock:
            pages = self._data["macro_pages"]
            clamped = idx % max(1, len(pages))
            self._data["active_macro_page"] = clamped
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return clamped

    def get_antigravity_payload(self) -> dict[str, Any]:
        with self._lock:
            ag = self._data["antigravity"]
            return {
                "gem_w": ag["gem_w"],
                "gem_wr": _fmt_rem(ag["gem_w_reset_ts"]),
                "gem_5": ag["gem_5"],
                "gem_5r": _fmt_rem(ag["gem_5_reset_ts"]),
                "cg_w": ag["cg_w"],
                "cg_wr": _fmt_rem(ag["cg_w_reset_ts"]),
                "cg_5": ag["cg_5"],
                "cg_5r": _fmt_rem(ag["cg_5_reset_ts"]),
            }
