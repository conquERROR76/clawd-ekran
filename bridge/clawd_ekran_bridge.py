r"""Clawd Ekran PC Bridge — feeds the ESP32 CYD display over Wi-Fi or USB Serial.

Reads:
  1) Existing Clawd session states from C:\isler\clawd\durum\*.json (never conflicts with clawd.py)
  2) Multi-AI quotas (Claude Code live OAuth, ChatGPT/Codex logs, Antigravity manual/config)
  3) Spotify / Windows SMTC live track + 80x80 RGB565 album cover
  4) Global Windows hotkeys (Ctrl+Alt+Right / Left / M / F) for instant page switching
"""
from __future__ import annotations

import argparse
import base64
import ctypes
from datetime import datetime
import json
from pathlib import Path
import queue
import sys
import time
from typing import Any
import urllib.request

from ai_limits import QuotaCache
from hotkeys import HotkeyListener
from smtc_spotify import poll_media

DEFAULT_DURUM_DIR = Path(r"C:\isler\clawd\durum")
DEFAULT_AKSESUAR_PATH = Path(r"C:\isler\clawd\aksesuar.json")

TR_MONTHS = ["Oca", "Şub", "Mar", "Nis", "May", "Haz", "Tem", "Ağu", "Eyl", "Eki", "Kas", "Ara"]
TR_DAYS_SHORT = ["Pzt", "Sal", "Çar", "Per", "Cum", "Cmt", "Paz"]


def format_tr_datetime() -> str:
    now = datetime.now()
    return f"{now.day} {TR_MONTHS[now.month - 1]} {TR_DAYS_SHORT[now.weekday()]} · {now.strftime('%H:%M')}"


def detect_cyd_port() -> str | None:
    """Auto-detect ESP32 CYD USB-Serial port (CH340 / CP210x) on any COM number."""
    try:
        import serial.tools.list_ports as lp  # type: ignore

        for p in lp.comports():
            hwid = (p.hwid or "").upper()
            desc = (p.description or "").upper()
            if ("1A86:7523" in hwid or "10C4:EA60" in hwid or "CH340" in desc or "CP210" in desc):
                return p.device
    except Exception:
        pass
    return None

STATUS_TR = {
    "calisma": ("working", "Çalışıyor"),
    "kod": ("working", "Kod yazıyor"),
    "arama": ("working", "Arıyor"),
    "video": ("working", "Video işliyor"),
    "dusun": ("working", "Düşünüyor"),
    "plan": ("working", "Planlıyor"),
    "ajan": ("working", "Ajan çalışıyor"),
    "kurulum": ("working", "Kuruyor"),
    "hata": ("working", "Hata düzeltiyor"),
    "onay": ("waiting", "Onay bekliyor"),
    "bitti": ("done", "Bitti"),
    "kutlama": ("done", "Tamamlandı"),
    "bosta": ("idle", "Boşta"),
}

_TR_FOLD = str.maketrans("çğıİöşüÇĞÖŞÜ", "cgiiösuCGOSU".replace("ö", "o"))


def _fold_tr(s: str) -> str:
    return s.translate(_TR_FOLD).lower()


def resolve_gear(title: str, cwd: str, job: str, aksesuar_path: Path = DEFAULT_AKSESUAR_PATH) -> dict[str, str]:
    """Match Clawd accessories from C:\\isler\\clawd\\aksesuar.json (first match per slot)."""
    gear: dict[str, str] = {"job": job or ""}
    try:
        rules = json.loads(aksesuar_path.read_text(encoding="utf-8")).get("kurallar", [])
    except Exception:
        return gear
    t_fold = _fold_tr(title or "")
    p_fold = _fold_tr((title or "") + " " + (cwd or ""))
    for rule in rules:
        hay = p_fold if rule.get("proje") else t_fold
        keys = [_fold_tr(str(k)) for k in rule.get("anahtar", [])]
        if any(k and k in hay for k in keys):
            for slot in ("kafa", "boyun", "yuz", "el", "govde"):
                if slot in rule and slot not in gear:
                    gear[slot] = str(rule[slot])
    return gear


def _clean_text(s: str, limit: int = 80) -> str:
    if not s:
        return ""
    # Strip emojis/non-BMP characters that u8g2 Latin Extended-A cannot draw
    cleaned = "".join(ch for ch in s if ord(ch) < 0x2000)
    return cleaned.strip()[:limit]


def read_clawd_sessions(durum_dir: Path) -> dict[str, Any]:
    now = time.time()
    sessions = []
    primary_mode = "idle"
    home_title = "Boşta"
    home_project = "Clawd hazır"
    home_sub = "Aktif oturum yok"
    home_gear: dict[str, str] = {}
    attention = None

    if durum_dir.is_dir():
        files = sorted(durum_dir.glob("*.json"), key=lambda p: p.stat().st_mtime, reverse=True)
        for fp in files[:6]:
            try:
                d = json.loads(fp.read_text(encoding="utf-8"))
                mtime = fp.stat().st_mtime
                age_sec = max(0, int(now - mtime))
                if age_sec > 3600 * 6:
                    continue
                cat = str(d.get("kategori") or d.get("durum") or "bosta").lower()
                st, st_lbl = STATUS_TR.get(cat, ("working", cat.title()))
                if age_sec > 300 and st == "working":
                    st, st_lbl = "idle", "Boşta"
                raw_lbl = str(d.get("etiket") or "").strip()
                cwd_str = str(d.get("cwd") or "")
                if not raw_lbl or raw_lbl.startswith("<"):
                    raw_lbl = Path(cwd_str or fp.stem).name
                label = _clean_text(raw_lbl, 36)
                ago = "şimdi" if age_sec < 60 else (f"{age_sec // 60} dk" if age_sec < 3600 else f"{age_sec // 3600} sa")
                gear = resolve_gear(label, cwd_str, cat)
                sessions.append({
                    "name": label or fp.stem[:12],
                    "tool": "Claude Code",
                    "status": st,
                    "status_label": st_lbl,
                    "ago": ago,
                    "prompt": label,
                    "stats": [],
                    "last": st_lbl,
                    "_gear": gear,
                })
                if st == "waiting" and attention is None:
                    attention = {
                        "title": f"{label} onay bekliyor",
                        "cmd": "",
                        "meta": f"Claude Code · {ago}",
                    }
            except Exception:
                continue

    working = [s for s in sessions if s["status"] == "working"]
    waiting = [s for s in sessions if s["status"] == "waiting"]
    if waiting:
        primary_mode = "waiting"
        home_title = "Onay bekliyor"
        home_project = waiting[0]["name"]
        home_sub = f"+{len(waiting) - 1} onay daha" if len(waiting) > 1 else "Bilgisayara bak"
        home_gear = waiting[0]["_gear"]
    elif working:
        primary_mode = "working"
        home_title = working[0]["status_label"]
        home_project = working[0]["name"]
        home_sub = f"+{len(working) - 1} iş daha" if len(working) > 1 else "Aktif oturum"
        home_gear = working[0]["_gear"]
    elif sessions:
        primary_mode = "idle"
        home_title = "Boşta"
        home_project = sessions[0]["name"]
        home_sub = f"{len(sessions)} oturum açık"
        home_gear = sessions[0]["_gear"]

    clean_sessions = [{k: v for k, v in s.items() if k != "_gear"} for s in sessions]
    return {
        "mode": primary_mode,
        "home": {"title": home_title, "project": home_project, "sub": home_sub, "gear": home_gear},
        "attention": attention,
        "sessions": clean_sessions,
    }


def trigger_media_play_pause() -> None:
    """Send Windows VK_MEDIA_PLAY_PAUSE key press to toggle Spotify/media playback."""
    VK_MEDIA_PLAY_PAUSE = 0xB3
    KEYEVENTF_KEYUP = 0x0002
    ctypes.windll.user32.keybd_event(VK_MEDIA_PLAY_PAUSE, 0, 0, 0)
    ctypes.windll.user32.keybd_event(VK_MEDIA_PLAY_PAUSE, 0, KEYEVENTF_KEYUP, 0)


class Transport:
    def __init__(self, host: str | None, port: str | None, auto_usb: bool = False, baud: int = 460800):
        self.host = host
        self.port = port
        self.auto_usb = auto_usb
        self.baud = baud
        self._ser = None
        self._connected_port: str | None = None

    def _close_serial(self):
        try:
            if self._ser:
                self._ser.close()
        except Exception:
            pass
        self._ser = None
        self._connected_port = None

    def _ensure_serial(self):
        if not self.port and not self.auto_usb:
            return None
        if self._ser and self._ser.is_open:
            return self._ser
        target_port = self.port or detect_cyd_port()
        if not target_port:
            return None
        import serial  # type: ignore

        try:
            self._ser = serial.Serial(target_port, self.baud, timeout=0.05)
            self._connected_port = target_port
            time.sleep(0.15)
            print(f"[usb] CYD baglandi -> {target_port} ({self.baud} baud)")
            return self._ser
        except Exception:
            self._close_serial()
            return None

    def is_serial_connected(self) -> bool:
        return bool(self._ser and self._ser.is_open)

    def poll_events(self) -> list[str]:
        """Read any event lines sent back from the ESP32 over USB Serial."""
        events: list[str] = []
        if not self.port and not self.auto_usb:
            return events
        try:
            ser = self._ensure_serial()
            while ser and ser.in_waiting:
                raw = ser.readline().decode("utf-8", errors="ignore").strip()
                if raw.startswith("{") and '"ev"' in raw:
                    obj = json.loads(raw)
                    ev = obj.get("ev")
                    if isinstance(ev, str):
                        events.append(ev)
        except Exception:
            self._close_serial()
        return events

    def send_state(self, payload: dict[str, Any]) -> bool:
        raw = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        if self.port or self.auto_usb:
            try:
                ser = self._ensure_serial()
                if not ser:
                    return False
                ser.write(raw + b"\n")
                return True
            except Exception:
                self._close_serial()
                return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/state",
                    data=raw,
                    headers={"Content-Type": "application/json"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=3) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] state err: {e}")
                return False
        return False

    def send_cmd(self, cmd: str) -> bool:
        raw = json.dumps({"cmd": cmd}, separators=(",", ":")).encode("utf-8")
        if self.port or self.auto_usb:
            try:
                ser = self._ensure_serial()
                if not ser:
                    return False
                ser.write(raw + b"\n")
                return True
            except Exception:
                self._close_serial()
                return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/cmd",
                    data=raw,
                    headers={"Content-Type": "application/json"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=2) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] cmd err: {e}")
                return False
        return False

    def send_art(self, rgb565_bytes: bytes) -> bool:
        if self.port or self.auto_usb:
            try:
                ser = self._ensure_serial()
                if not ser:
                    return False
                b64 = base64.b64encode(rgb565_bytes)
                ser.write(b"ART:" + b64 + b"\n")
                return True
            except Exception:
                self._close_serial()
                return False
        if self.host:
            try:
                req = urllib.request.Request(
                    f"http://{self.host}/art",
                    data=rgb565_bytes,
                    headers={"Content-Type": "application/octet-stream"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=4) as resp:
                    return resp.status == 200
            except Exception as e:
                print(f"[wifi] art err: {e}")
                return False
        return False


def main() -> int:
    ap = argparse.ArgumentParser(description="Clawd Ekran PC Bridge")
    ap.add_argument("--host", default=None, help="ESP32 Wi-Fi IP or hostname (e.g. clawd-desk.local)")
    ap.add_argument("--port", default=None, help="Specific USB COM port (e.g. COM9)")
    ap.add_argument("--auto", action="store_true", help="Auto-detect CYD USB port & auto-reconnect")
    ap.add_argument("--durum-dir", default=str(DEFAULT_DURUM_DIR))
    ap.add_argument("--test-once", action="store_true", help="Print one JSON snapshot and exit")
    args = ap.parse_args()

    manual_path = Path(__file__).with_name("limits_manual.json")
    quotas = QuotaCache(manual_path)
    durum_dir = Path(args.durum_dir)

    if args.test_once:
        cs = read_clawd_sessions(durum_dir)
        media = poll_media()
        payload = {
            "v": 2,
            "lang": "tr",
            "clock": format_tr_datetime(),
            "mode": cs["mode"],
            "home": cs["home"],
            "limits": quotas.get_limits(force=True),
            "music": {
                "app": media["app"],
                "title": _clean_text(media["title"], 48),
                "artist": _clean_text(media["artist"], 48),
                "playing": media["playing"],
                "pos": media["pos"],
                "dur": media["dur"],
            } if media else None,
            "attention": cs["attention"],
            "sessions": cs["sessions"],
        }
        print(json.dumps(payload, ensure_ascii=False, indent=2))
        if media and media.get("art_bytes"):
            print(f"[art] 80x80 RGB565 hazir ({len(media['art_bytes'])} byte, hash={media['art_hash']})")
        return 0

    use_auto = args.auto or (not args.host and not args.port)
    transport = Transport(host=args.host if not (args.port or use_auto) else None, port=args.port, auto_usb=use_auto)
    cmd_q: queue.Queue[str] = queue.Queue()
    hotkeys = HotkeyListener(on_cmd=lambda c: cmd_q.put(c))
    hotkeys.start()

    target = f"USB {args.port}" if args.port else ("USB OTO-ALGI" if use_auto else f"Wi-Fi http://{args.host}")
    print(f"Clawd Ekran Koprusu basladi -> {target}")
    print("Kisayollar: Ctrl+Shift+Alt + Sag/Sol (sayfa) | M (muzik) | F (yuz ac/kapa) | W (USB/Wi-Fi) | L (RGB LED)")

    last_art_hash = ""
    was_connected = False
    last_push = 0.0
    try:
        while True:
            # Reset art cache on reconnect so album art is re-sent immediately
            connected = transport.is_serial_connected() if (args.port or use_auto) else True
            if connected and not was_connected:
                last_art_hash = ""
            was_connected = connected

            # Handle touch events sent back from the screen (e.g. Play/Pause)
            for ev in transport.poll_events():
                if ev == "play_pause":
                    trigger_media_play_pause()
                    print("[screen] Play/Pause tetiklendi")

            # Flush hotkey commands immediately
            while not cmd_q.empty():
                cmd = cmd_q.get_nowait()
                ok = transport.send_cmd(cmd)
                print(f"[hotkey] {cmd} -> {'OK' if ok else 'FAIL'}")

            now = time.time()
            if now - last_push >= 1.2:
                last_push = now
                cs = read_clawd_sessions(durum_dir)
                media = poll_media()

                if media and media.get("art_bytes") and media["art_hash"] != last_art_hash:
                    if transport.send_art(media["art_bytes"]):
                        last_art_hash = media["art_hash"]
                        print(f"[art] yeni kapak gonderildi: {media['title']} ({last_art_hash})")

                payload = {
                    "v": 2,
                    "lang": "tr",
                    "clock": format_tr_datetime(),
                    "mode": cs["mode"],
                    "home": cs["home"],
                    "limits": quotas.get_limits(),
                    "music": {
                        "app": media["app"],
                        "title": _clean_text(media["title"], 48),
                        "artist": _clean_text(media["artist"], 48),
                        "playing": media["playing"],
                        "pos": media["pos"],
                        "dur": media["dur"],
                    } if media else None,
                    "attention": cs["attention"],
                    "sessions": cs["sessions"],
                }
                transport.send_state(payload)
            time.sleep(0.05)
    except KeyboardInterrupt:
        hotkeys.stop()
        print("\nDurduruldu.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
