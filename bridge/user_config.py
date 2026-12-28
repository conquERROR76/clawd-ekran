"""Thread-safe persistent user configuration for Clawd Ekran Studio & Bridge.

Stores macro pages (dynamic cols x rows grids), Antigravity 4-quota gauges,
and room sign preferences in bridge/config_user.json. Auto-seeds sensible defaults
if config_user.json does not exist yet so fresh GitHub clones work immediately.
"""
from __future__ import annotations

import copy
from pad_clock import DEFAULT_ZONE, zones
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
            "media": "",
            "display": "text",
        })
    return out


def _default_voice_dir() -> str:
    return str(Path.home() / "Documents" / "ClawdPad_Sesli_Notlar")


DEFAULT_SCREENS: list[dict[str, Any]] = [
    {"id": "home", "label": "Ana Ekran (Maskot & Oturum)", "enabled": True},
    {"id": "dash", "label": "Saat, Takvim & Hava", "enabled": True},
    {"id": "pc", "label": "PC Durumu (CPU/RAM)", "enabled": True},
    {"id": "tasks", "label": "Görev Yöneticisi (Top CPU/RAM)", "enabled": True},
    {"id": "antigravity", "label": "Antigravity Kota (4 Halka)", "enabled": True},
    {"id": "agenda", "label": "Ajanda & Hatırlatıcı", "enabled": True},
    {"id": "music", "label": "Medya Kontrol (Plak & Söz)", "enabled": True},
    {"id": "radio", "label": "Claude Radyo", "enabled": True},
    {"id": "frame", "label": "Resim Çerçevesi", "enabled": True},
    {"id": "capture", "label": "Ekran Görüntüsü & Kayıt (Telegram)", "enabled": True},
    {"id": "color", "label": "Canlı Renk Seçici", "enabled": True},
    {"id": "market", "label": "Canlı Piyasa & Grafik", "enabled": True},
    {"id": "forecast", "label": "Hava Durumu", "enabled": True},
    {"id": "news", "label": "Türkiye & Dünya Haberleri", "enabled": True},
    {"id": "sports", "label": "Maç Skoru & Puan Durumu", "enabled": True},
    {"id": "radar", "label": "Canlı Uçak Radarı (Uçuş Takip)", "enabled": True},
    {"id": "quake", "label": "Deprem Radarı (M≥3.5 AFAD/Kandilli)", "enabled": True},
    {"id": "cargo", "label": "Kargo & Paket Takip Paneli", "enabled": True},
    {"id": "macros", "label": "Makro Pedi 1", "enabled": True},
    {"id": "macros2", "label": "Makro Pedi 2 (Sistem & Ses)", "enabled": True},
    {"id": "games", "label": "Mini Oyunlar (Zar, Çark, Refleks)", "enabled": True},
    {"id": "pet", "label": "Tamagotchi (Sanal Arkadaş)", "enabled": True},
    {"id": "scenes", "label": "Çalışma Sahneleri (4 Mod)", "enabled": True},
    {"id": "pomodoro", "label": "Pomodoro & Mola Zamanlayıcı", "enabled": True},
    {"id": "mixer", "label": "Mini Sistem Ses Mikseri", "enabled": True},
    {"id": "clipboard", "label": "Anında Pano & QR", "enabled": True},
    {"id": "downloads", "label": "Son İndirilenler (Downloads)", "enabled": True},
    {"id": "exports", "label": "Telegram Export Geçmişi", "enabled": True},
    {"id": "voice", "label": "Sesli Not", "enabled": True},
    {"id": "assistant", "label": "Gemini Asistan", "enabled": True},
    {"id": "timer", "label": "Kurgu Süresi", "enabled": True},
    {"id": "calc", "label": "Kurgu Hesap", "enabled": True},
    {"id": "checklist", "label": "Export Kontrol Listesi", "enabled": True},
    {"id": "limits", "label": "AI Limitler (Claude/AGY/Codex)", "enabled": True},
    {"id": "sign", "label": "Oda Tabelası (15 Mod)", "enabled": True},
]

_SIGN_MASCOTS = (
    "claude", "antigravity", "codex", "t3code", "video",
    "design", "browser", "chatgpt", "cursor", "auto",
)

_DEFAULT_LED: dict[str, Any] = {
    "mode": "off",
    "color": "#D97757",
    "brightness": 80,
}

_LED_MODES = ("auto", "solid", "rainbow", "breath", "warm", "d65", "cyber", "off")
_ORIENTATIONS = ("landscape", "portrait", "landscape_inv", "portrait_inv")
_VOICE_ENGINES = ("handy", "wispr", "windows", "clawd_whisper", "custom_hotkey")
_AI_TARGETS = (
    "gemini", "claude", "chatgpt", "perplexity", "grok", "deepseek",
    "copilot", "mistral", "poe", "meta", "notebooklm", "aistudio",
    "qwen", "kimi", "phind", "you", "huggingchat", "custom",
)
_BROWSERS = ("auto", "chrome", "edge", "brave", "firefox", "default")


def _macro2_default_pages() -> list[dict[str, Any]]:
    return [
        {
            "name": "Sistem & Ses 1",
            "match_exe": "",
            "cols": 3,
            "rows": 2,
            "buttons": [
                {"label": "Ses Çıkışı", "color": "#38BDF8", "type": "sys", "value": "audio_next"},
                {"label": "Mik Sustur", "color": "#E63946", "type": "sys", "value": "mic_mute"},
                {"label": "Ekran Kilit", "color": "#A8A49C", "type": "sys", "value": "lock_pc"},
                {"label": "Parlak %60", "color": "#F2C14E", "type": "sys", "value": "bright_set_60"},
                {"label": "Parlak %100", "color": "#D97757", "type": "sys", "value": "bright_set_100"},
                {"label": "Sesi Kapat", "color": "#E63946", "type": "media", "value": "mute"},
            ],
        },
        {
            "name": "Sistem & Ses 2",
            "match_exe": "",
            "cols": 3,
            "rows": 2,
            "buttons": [
                {"label": "Odak (DND)", "color": "#A78BFA", "type": "sys", "value": "dnd_toggle"},
                {"label": "Gece Işığı", "color": "#F2C14E", "type": "sys", "value": "night_light"},
                {"label": "Ses -%5", "color": "#60A5FA", "type": "sys", "value": "vol_down_5"},
                {"label": "Ses +%5", "color": "#60A5FA", "type": "sys", "value": "vol_up_5"},
                {"label": "Ekran Seç", "color": "#5CC8C8", "type": "sys", "value": "capture_mon"},
                {"label": "Pomodoro", "color": "#8FC27A", "type": "sys", "value": "pomo_toggle"},
            ],
        },
    ]


DEFAULT_CHECKLIST: dict[str, Any] = {
    "title": "EXPORT KONTROL",
    "items": [
        "Ses -14 LUFS kontrol edildi",
        "4K / H.264 25+ Mbps render",
        "Alt yazılar & güvenli alan",
        "Renk ve luma (0-100 IRE)",
        "İlk 3 sn kanca ve ritim",
        "Dosya adı & sürüm kontrol",
    ],
}


def default_config() -> dict[str, Any]:
    now = int(time.time())
    return {
        "auto_switch_macros": True,
        "active_macro_page": 0,
        "active_macro_page_2": 0,
        "macro2_from_m1": -1,
        "macro2_pages": _macro2_default_pages(),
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
        "weather": {
            "city": "Istanbul",
            "lat": 41.0082,
            "lon": 28.9784,
        },
        "voice_dir": _default_voice_dir(),
        "voice_setup": False, "weather2": None,
        "frame": {"folder":"", "ext":"jpg,jpeg,png,webp,bmp,mp4,mkv,mov,avi,webm", "kind":"all",
                  "seconds":8, "effect":"fade", "fit":"contain", "shuffle":False, "recursive":False},
        "face_theme": 0,
        "sign_mode": 0,
        "start_screen": "home",
        "timezone": DEFAULT_ZONE,
        "dst_enabled": False,
        "hidden_signs": [],
        "custom_signs": [],
        "sign_mascot": "claude",
        "capture_monitor": "1",
        "lang": "tr",
        "orientation": "landscape",
        "cyd_bright": 100,
        "ui_theme": 0,
        "ai_alert_level": 1,
        "assistant": {
            "engine": "handy",
            "ai_target": "gemini",
            "custom_url": "",
            "browser": "auto",
            "hotkey": "ctrl+win",
        },
        "pinned_snippets": [
            "Revize tamamlandı, kontrol edebilir misiniz?",
            "Birazdan dönüş yapacağım.",
            "Dosyayı paylaştım.",
        ],
        "market": {
            "main": "USD",
            "left": "GRAM",
            "right": ["EUR", "CEYREK", "YARIM", "CHF"],
            "tf": "1d",
        },
        "sports": {
            "league": "esp.1",
            "team_id": "86",
            "team_name": "Real Madrid",
            "demo_live": False,
        },
        "radar": {
            "label": "İstanbul",
            "lat_min": 40.35,
            "lat_max": 41.65,
            "lon_min": 27.95,
            "lon_max": 30.05,
            "center_lat": 41.0082,
            "center_lon": 28.9784,
            "zoom": 9,
            "theme": "bykyo",
            "bg_color": "#0D0D0F",
            "plane_color": "#FFDD00",
            "sweep_color": "#22C55E",
            "sweep_mode": "circle",
            "show_rings": True,
            "ring_color": "#1E5B45",
            "show_grid": True,
            "show_labels": True,
            "ui_mode": "full_ui",
        },
        "quake": {
            "min_mag": 3.5,
        },
        "cargo": [],
        "telegram_setup_status": "pending",
        "wheel": ["Pizza", "Burger", "Tavuk", "Makarna", "Suşi", "Ev Yemeği"],
        "led": copy.deepcopy(_DEFAULT_LED),
        "screens": copy.deepcopy(DEFAULT_SCREENS),
        "checklist": copy.deepcopy(DEFAULT_CHECKLIST),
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


def _normalize_screens(raw_screens: Any) -> list[dict[str, Any]]:
    meta = {s["id"]: s for s in DEFAULT_SCREENS}
    seen: set[str] = set()
    out: list[dict[str, Any]] = []
    if isinstance(raw_screens, list):
        for item in raw_screens:
            if not isinstance(item, dict):
                continue
            sid = str(item.get("id") or "").strip().lower()
            if sid in meta and sid not in seen:
                seen.add(sid)
                out.append({
                    "id": sid,
                    "label": meta[sid]["label"],
                    "enabled": bool(item.get("enabled", True)),
                })
    for s in DEFAULT_SCREENS:
        if s["id"] not in seen:
            anchor = {
                "forecast": "market",
                "assistant": "voice",
                "radio": "music",
                "frame": "radio",
                "tasks": "pc",
                "radar": "sports",
                "quake": "radar",
                "cargo": "quake",
            }.get(s["id"])
            pos = next((i+1 for i,v in enumerate(out) if v["id"] == anchor), len(out))
            out.insert(pos, dict(s))
    if not any(x["enabled"] for x in out):
        out[0]["enabled"] = True
    return out


def _normalize_checklist(raw_cl: Any) -> dict[str, Any]:
    base = DEFAULT_CHECKLIST
    if not isinstance(raw_cl, dict):
        return copy.deepcopy(base)
    title = str(raw_cl.get("title") or base["title"]).strip()[:24] or base["title"]
    items_in = raw_cl.get("items")
    items: list[str] = []
    if isinstance(items_in, list):
        for it in items_in[:6]:
            s = str(it or "").strip()[:48]
            if s:
                items.append(s)
    if not items:
        items = list(base["items"])
    return {"title": title, "items": items}


def _normalize_led(raw_led: Any) -> dict[str, Any]:
    if not isinstance(raw_led, dict):
        return copy.deepcopy(_DEFAULT_LED)
    mode = str(raw_led.get("mode") or "off").strip().lower()
    if mode not in _LED_MODES:
        mode = "off"
    col = str(raw_led.get("color") or "#D97757").strip()
    if not (col.startswith("#") and len(col) == 7):
        col = "#D97757"
    try:
        br = max(10, min(100, int(raw_led.get("brightness", 80))))
    except Exception:
        br = 80
    return {"mode": mode, "color": col, "brightness": br}


def _normalize_pinned(raw_pins: Any, base_pins: list[str]) -> list[str]:
    if not isinstance(raw_pins, list):
        return list(base_pins)
    out: list[str] = []
    for item in raw_pins[:4]:
        s = str(item or "").strip()[:160]
        if s:
            out.append(s)
    return out


def _normalize_market(raw_mk: Any, base_mk: dict[str, Any]) -> dict[str, Any]:
    if not isinstance(raw_mk, dict):
        return copy.deepcopy(base_mk)
    tf = str(raw_mk.get("tf") or base_mk["tf"]).lower().strip()
    if tf not in ("1h", "1d", "1w", "1m", "1y"):
        tf = "1d"
    defs = base_mk["right"]
    raw_r = raw_mk.get("right") if isinstance(raw_mk.get("right"), list) else defs
    right = [str((raw_r[i] if i < len(raw_r) else defs[i]) or defs[i]).upper()[:10] for i in range(4)]
    return {
        "main": str(raw_mk.get("main") or base_mk["main"]).upper()[:10] or "USD",
        "left": str(raw_mk.get("left") or base_mk["left"]).upper()[:10] or "GRAM",
        "right": right,
        "tf": tf,
    }


def _normalize_sports(raw_sp: Any, base_sp: dict[str, Any]) -> dict[str, Any]:
    if not isinstance(raw_sp, dict):
        return copy.deepcopy(base_sp)
    return {
        "league": str(raw_sp.get("league") or base_sp["league"]).strip()[:24] or "esp.1",
        "team_id": str(raw_sp.get("team_id") or base_sp["team_id"]).strip()[:16] or "86",
        "team_name": str(raw_sp.get("team_name") or base_sp["team_name"]).strip()[:28] or "Real Madrid",
        "demo_live": bool(raw_sp.get("demo_live", False)),
    }


def _normalize_radar(raw_rd: Any, base_rd: dict[str, Any]) -> dict[str, Any]:
    if not isinstance(raw_rd, dict):
        return copy.deepcopy(base_rd)
    try:
        lat_min = max(-85.0, min(85.0, float(raw_rd.get("lat_min", base_rd["lat_min"]))))
        lat_max = max(-85.0, min(85.0, float(raw_rd.get("lat_max", base_rd["lat_max"]))))
        lon_min = max(-180.0, min(180.0, float(raw_rd.get("lon_min", base_rd["lon_min"]))))
        lon_max = max(-180.0, min(180.0, float(raw_rd.get("lon_max", base_rd["lon_max"]))))
    except Exception:
        return copy.deepcopy(base_rd)
    if lat_min >= lat_max:
        lat_min, lat_max = base_rd["lat_min"], base_rd["lat_max"]
    if lon_min >= lon_max:
        lon_min, lon_max = base_rd["lon_min"], base_rd["lon_max"]
    try:
        clat = float(raw_rd.get("center_lat", (lat_min + lat_max) / 2.0))
        clon = float(raw_rd.get("center_lon", (lon_min + lon_max) / 2.0))
    except Exception:
        clat = (lat_min + lat_max) / 2.0
        clon = (lon_min + lon_max) / 2.0
    try:
        zoom = max(3, min(14, int(round(float(raw_rd.get("zoom", base_rd["zoom"]))))))
    except Exception:
        zoom = base_rd["zoom"]
    label = str(raw_rd.get("label") or base_rd["label"]).strip()[:24] or base_rd["label"]
    theme = str(raw_rd.get("theme") or base_rd.get("theme", "bykyo")).strip().lower()
    if theme not in ("bykyo", "fr24", "classic", "white", "custom"):
        theme = "bykyo"
    sweep_mode = str(raw_rd.get("sweep_mode") or base_rd.get("sweep_mode", "circle")).strip().lower()
    if sweep_mode not in ("off", "circle", "full"):
        sweep_mode = "circle"
    ui_mode = str(raw_rd.get("ui_mode") or base_rd.get("ui_mode", "full_ui")).strip().lower()
    if ui_mode not in ("full_ui", "fullscreen", "header_only", "no_footer", "info_only", "no_info"):
        ui_mode = "full_ui"

    def _hex(val: Any, fb: str) -> str:
        s = str(val or "").strip()
        if len(s) == 7 and s.startswith("#"):
            try:
                int(s[1:], 16)
                return s.upper()
            except ValueError:
                pass
        return fb

    return {
        "label": label,
        "lat_min": round(lat_min, 4),
        "lat_max": round(lat_max, 4),
        "lon_min": round(lon_min, 4),
        "lon_max": round(lon_max, 4),
        "center_lat": round(max(-85.0, min(85.0, clat)), 4),
        "center_lon": round(max(-180.0, min(180.0, clon)), 4),
        "zoom": zoom,
        "theme": theme,
        "bg_color": _hex(raw_rd.get("bg_color"), base_rd.get("bg_color", "#0D0D0F")),
        "plane_color": _hex(raw_rd.get("plane_color"), base_rd.get("plane_color", "#FFDD00")),
        "sweep_color": _hex(raw_rd.get("sweep_color"), base_rd.get("sweep_color", "#22C55E")),
        "sweep_mode": sweep_mode,
        "show_rings": bool(raw_rd.get("show_rings", base_rd.get("show_rings", True))),
        "ring_color": _hex(raw_rd.get("ring_color"), base_rd.get("ring_color", "#1E5B45")),
        "show_grid": bool(raw_rd.get("show_grid", base_rd.get("show_grid", True))),
        "show_labels": bool(raw_rd.get("show_labels", base_rd.get("show_labels", True))),
        "ui_mode": ui_mode,
    }


def _normalize_quake(raw_q: Any, base_q: dict[str, Any]) -> dict[str, Any]:
    if not isinstance(raw_q, dict):
        return copy.deepcopy(base_q)
    try:
        mm = float(raw_q.get("min_mag", base_q.get("min_mag", 3.5)))
    except Exception:
        mm = 3.5
    return {"min_mag": round(max(1.0, min(8.0, mm)), 1)}


def _normalize_cargo(raw_c: Any) -> list[dict[str, Any]]:
    if not isinstance(raw_c, list):
        return []
    out: list[dict[str, Any]] = []
    seen: set[str] = set()
    for idx, item in enumerate(raw_c[:12]):
        if not isinstance(item, dict):
            continue
        code = "".join(str(item.get("code") or "").split())[:32]
        if not code:
            continue
        carrier = str(item.get("carrier") or "genel").strip().lower()[:20] or "genel"
        cid = str(item.get("id") or f"{carrier}_{code[:12]}_{idx}").strip()[:32]
        dedup_key = f"{carrier}:{code.upper()}"
        if dedup_key in seen:
            continue
        seen.add(dedup_key)
        raw_st = item.get("manual_stage")
        m_stage = None
        if raw_st is not None and raw_st != "" and raw_st != -1:
            try:
                ms = int(raw_st)
                if 0 <= ms <= 3:
                    m_stage = ms
            except Exception:
                m_stage = None
        out.append({
            "id": cid,
            "carrier": carrier,
            "code": code,
            "label": str(item.get("label") or "").strip()[:20],
            "manual_stage": m_stage,
            "manual_note": str(item.get("manual_note") or "").strip()[:48],
        })
    return out


def _normalize_wheel(raw_w: Any, base_w: list[str]) -> list[str]:
    if not isinstance(raw_w, list):
        return list(base_w)
    out = [str(x or "").strip()[:18] for x in raw_w[:8] if str(x or "").strip()]
    return out if len(out) >= 2 else list(base_w)


def _normalize_assistant(raw_ast: Any) -> dict[str, Any]:
    if not isinstance(raw_ast, dict):
        raw_ast = {}
    eng = str(raw_ast.get("engine") or "handy").strip().lower()
    if eng not in _VOICE_ENGINES:
        eng = "handy"
    ai = str(raw_ast.get("ai_target") or "gemini").strip().lower()
    if ai not in _AI_TARGETS:
        ai = "gemini"
    br = str(raw_ast.get("browser") or "auto").strip().lower()
    if br not in _BROWSERS:
        br = "auto"
    hk = str(raw_ast.get("hotkey") or "ctrl+win").strip().lower()[:32] or "ctrl+win"
    curl = str(raw_ast.get("custom_url") or "").strip()[:200]
    return {
        "engine": eng,
        "ai_target": ai,
        "custom_url": curl,
        "browser": br,
        "hotkey": hk,
    }


def normalize_config(raw: dict[str, Any]) -> dict[str, Any]:
    base = default_config()
    lang_val = str(raw.get("lang") or base["lang"]).strip().lower()
    if lang_val not in ("tr", "en"):
        lang_val = "tr"
    orient_val = str(raw.get("orientation") or base["orientation"]).strip().lower()
    if orient_val not in _ORIENTATIONS:
        orient_val = "landscape"
    sm_val = str(raw.get("sign_mascot") or base["sign_mascot"]).strip().lower()
    if sm_val not in _SIGN_MASCOTS:
        sm_val = "claude"
    cfg: dict[str, Any] = {
        "auto_switch_macros": bool(raw.get("auto_switch_macros", base["auto_switch_macros"])),
        "active_macro_page": int(raw.get("active_macro_page", 0)),
        "active_macro_page_2": int(raw.get("active_macro_page_2", base["active_macro_page_2"])),
        "macro2_from_m1": int(raw.get("macro2_from_m1", -1) if raw.get("macro2_from_m1") is not None else -1),
        "macro2_pages": [],
        "macro_pages": [],
        "antigravity": {},
        "voice_dir": str(raw.get("voice_dir") or base["voice_dir"]).strip(),
        "face_theme": max(0, min(11, int(raw.get("face_theme", 0) or 0))),
        "sign_mascot": sm_val,
        "timezone": raw.get("timezone") if raw.get("timezone") in zones() else DEFAULT_ZONE,
        "dst_enabled": raw.get("dst_enabled") is True,
        "capture_monitor": str(raw.get("capture_monitor") or "1").strip().lower()[:8] or "1",
        "lang": lang_val,
        "orientation": orient_val,
        "cyd_bright": max(10, min(100, int(raw.get("cyd_bright", 100) or 100))),
        "ui_theme": max(0, min(3, int(raw.get("ui_theme", 0) or 0))),
        "ai_alert_level": max(1, min(4, int(raw.get("ai_alert_level", 1) or 1))),
        "assistant": _normalize_assistant(raw.get("assistant")),
        "telegram_setup_status": (
            str(raw.get("telegram_setup_status") or "pending").strip().lower()
            if str(raw.get("telegram_setup_status") or "pending").strip().lower() in ("pending", "configured", "declined")
            else "pending"
        ),
        "pinned_snippets": _normalize_pinned(raw.get("pinned_snippets"), base["pinned_snippets"]),
        "market": _normalize_market(raw.get("market"), base["market"]),
        "sports": _normalize_sports(raw.get("sports"), base["sports"]),
        "radar": _normalize_radar(raw.get("radar"), base["radar"]),
        "quake": _normalize_quake(raw.get("quake"), base["quake"]),
        "cargo": _normalize_cargo(raw.get("cargo")),
        "wheel": _normalize_wheel(raw.get("wheel"), base["wheel"]),
        "led": _normalize_led(raw.get("led")),
        "screens": _normalize_screens(raw.get("screens")),
        "checklist": _normalize_checklist(raw.get("checklist")),
    }

    enabled = [s["id"] for s in cfg["screens"] if s["enabled"]]
    start = raw.get("start_screen")
    cfg["start_screen"] = start if start in enabled else enabled[0]
    custom = raw.get("custom_signs")
    cfg["custom_signs"] = []
    if isinstance(custom, list):
        for item in custom[:8]:
            if isinstance(item, dict) and str(item.get("title") or "").strip():
                cfg["custom_signs"].append(dict(title=str(item["title"]).strip()[:24],
                                                sub=str(item.get("sub") or "").strip()[:44]))
    count = 15 + len(cfg["custom_signs"])
    hidden = raw.get("hidden_signs")
    off = {i for i in hidden if type(i) is int and 0 <= i < count} if isinstance(hidden,list) else set()
    if len(off) == count:
        off.discard(0)
    cfg["hidden_signs"] = sorted(off)
    selected = int(raw.get("sign_mode") or 0)
    cfg["sign_mode"] = selected if 0 <= selected < count and selected not in off else next(i for i in range(count) if i not in off)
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
            if btype not in ("hotkey", "media", "open", "text", "ss_tg", "sys"):
                btype = "hotkey"
            col = str(b.get("color") or "#D97757").strip()
            if not (col.startswith("#") and len(col) == 7):
                col = "#D97757"
            disp = str(b.get("display") or "text").strip().lower()
            if disp not in ("text", "image", "image_text"):
                disp = "text"
            media = Path(str(b.get("media") or "")).name[:64] if b.get("media") else ""
            clean_btns.append({
                "label": str(b.get("label") or "")[:14],
                "color": col,
                "type": btype,
                "value": str(b.get("value") or "")[:200],
                "media": media,
                "display": disp,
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
    n_pages = len(cfg["macro_pages"])
    cfg["active_macro_page"] = max(0, min(n_pages - 1, cfg["active_macro_page"]))

    # Normalize Makro 2's own dedicated pages (separate from Makro 1)
    m2_in = raw.get("macro2_pages")
    if not isinstance(m2_in, list) or not m2_in:
        m2_in = base["macro2_pages"]
    for idx, p in enumerate(m2_in[:8]):
        if not isinstance(p, dict):
            continue
        cols = max(2, min(4, int(p.get("cols", 3) or 3)))
        rows = max(2, min(3, int(p.get("rows", 2) or 2)))
        raw_btns = p.get("buttons") if isinstance(p.get("buttons"), list) else []
        clean_btns = []
        for b in raw_btns[: cols * rows]:
            if not isinstance(b, dict):
                continue
            btype = str(b.get("type") or "sys").lower()
            if btype not in ("hotkey", "media", "open", "text", "ss_tg", "sys"):
                btype = "sys"
            col = str(b.get("color") or "#38BDF8").strip()
            if not (col.startswith("#") and len(col) == 7):
                col = "#38BDF8"
            disp = str(b.get("display") or "text").strip().lower()
            if disp not in ("text", "image", "image_text"):
                disp = "text"
            media = Path(str(b.get("media") or "")).name[:64] if b.get("media") else ""
            clean_btns.append({
                "label": str(b.get("label") or "")[:14],
                "color": col,
                "type": btype,
                "value": str(b.get("value") or "")[:200],
                "media": media,
                "display": disp,
            })
        cfg["macro2_pages"].append({
            "name": str(p.get("name") or f"Sistem {idx + 1}")[:18],
            "match_exe": "",
            "cols": cols,
            "rows": rows,
            "buttons": _pad_buttons(clean_btns, cols, rows),
        })
    if not cfg["macro2_pages"]:
        cfg["macro2_pages"] = base["macro2_pages"]
    cfg["active_macro_page_2"] = max(0, min(len(cfg["macro2_pages"]) - 1, cfg["active_macro_page_2"]))
    if cfg["macro2_from_m1"] >= n_pages:
        cfg["macro2_from_m1"] = -1

    cfg["voice_setup"] = bool(raw.get("voice_setup"))
    f = raw.get("frame")
    cfg["frame"] = dict(base["frame"])
    if isinstance(f, dict):
        for k, v in base["frame"].items():
            if type(f.get(k)) is type(v):
                cfg["frame"][k] = f[k]
    cfg["frame"]["seconds"] = max(2,min(3600,cfg["frame"]["seconds"]))
    cfg["weather2"] = None
    w2 = raw.get("weather2")
    if isinstance(w2, dict):
        try:
            lat, lon = float(w2["lat"]), float(w2["lon"])
            if -90 <= lat <= 90 and -180 <= lon <= 180:
                cfg["weather2"] = dict(city=str(w2["city"])[:24],lat=lat,lon=lon)
        except (ValueError, TypeError, KeyError):
            pass
    w_in = raw.get("weather") if isinstance(raw.get("weather"), dict) else {}
    w_base = base["weather"]
    try:
        w_lat = float(w_in.get("lat", w_base["lat"]))
    except Exception:
        w_lat = w_base["lat"]
    try:
        w_lon = float(w_in.get("lon", w_base["lon"]))
    except Exception:
        w_lon = w_base["lon"]
    cfg["weather"] = {
        "city": str(w_in.get("city") or w_base["city"]).strip()[:32] or w_base["city"],
        "lat": round(max(-90.0, min(90.0, w_lat)), 4),
        "lon": round(max(-180.0, min(180.0, w_lon)), 4),
    }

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
        from pad_profiles import Profiles
        self.profiles = Profiles(self.path.with_name("clawdpad_profiles.json"))

    def _load_or_init(self) -> dict[str, Any]:
        if self.path.exists():
            try:
                raw = json.loads(self.path.read_text(encoding="utf-8"))
                if isinstance(raw, dict):
                    cfg = normalize_config(raw)
                    # Merge newly introduced app macro templates without disturbing existing pages
                    existing_exes = {p.get("match_exe") for p in cfg["macro_pages"] if p.get("match_exe")}
                    existing_names = {p.get("name") for p in cfg["macro_pages"]}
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
            n = max(1, len(pages))
            clamped = idx % n
            self._data["active_macro_page"] = clamped
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return clamped

    def set_active_page_2(self, idx: int, avoid_idx: int | None = None, from_m1: int | None = None) -> int:
        with self._lock:
            if from_m1 is not None:
                m1_len = max(1, len(self._data["macro_pages"]))
                self._data["macro2_from_m1"] = (from_m1 % m1_len) if from_m1 >= 0 else -1
            pages2 = self._data.get("macro2_pages") or _macro2_default_pages()
            n2 = max(1, len(pages2))
            clamped = idx % n2
            self._data["active_macro_page_2"] = clamped
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return clamped

    def set_capture_monitor(self, sel: str) -> str:
        with self._lock:
            clean = str(sel or "1").strip().lower()[:8] or "1"
            self._data["capture_monitor"] = clean
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return clean

    def set_lang(self, lang: str) -> str:
        with self._lock:
            val = "en" if str(lang or "").strip().lower() == "en" else "tr"
            self._data["lang"] = val
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return val

    def set_orientation(self, orient: str) -> str:
        with self._lock:
            val = str(orient or "landscape").strip().lower()
            if val not in _ORIENTATIONS:
                val = "landscape"
            self._data["orientation"] = val
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return val

    def set_cyd_bright(self, pct: int) -> int:
        with self._lock:
            val = max(10, min(100, int(pct)))
            self._data["cyd_bright"] = val
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return val

    def set_ui_theme(self, theme_idx: int) -> int:
        with self._lock:
            val = max(0, min(3, int(theme_idx)))
            self._data["ui_theme"] = val
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return val

    def set_ai_alert_level(self, level: int) -> int:
        with self._lock:
            val = max(1, min(4, int(level)))
            self._data["ai_alert_level"] = val
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return val

    def set_telegram_setup(self, status: str, enable_tg_screens: bool | None = None) -> dict[str, Any]:
        with self._lock:
            st = str(status or "pending").strip().lower()
            if st not in ("pending", "configured", "declined"):
                st = "pending"
            self._data["telegram_setup_status"] = st
            if enable_tg_screens is not None:
                tg_ids = {"capture", "exports"}
                for s in self._data.get("screens", []):
                    if isinstance(s, dict) and s.get("id") in tg_ids:
                        s["enabled"] = bool(enable_tg_screens)
                if not any(bool(s.get("enabled")) for s in self._data.get("screens", []) if isinstance(s, dict)):
                    if self._data.get("screens"):
                        self._data["screens"][0]["enabled"] = True
            self._version += 1
            self.path.write_text(json.dumps(self._data, ensure_ascii=False, indent=2), encoding="utf-8")
            return copy.deepcopy(self._data)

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
