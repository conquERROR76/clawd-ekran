"""Google Calendar Agenda loader for Clawd Ekran.

Supports two zero-friction sources:
  1) bridge/agenda_cache.json (synced via Antigravity gcalendar CLI)
  2) Optional secret iCal (.ics) URLs in bridge/calendar_config.json (auto-refreshes every 15 min)
"""
from __future__ import annotations

from datetime import datetime, timedelta
import json
from pathlib import Path
import re
import subprocess
import threading
import time
from typing import Any
import urllib.request

TR_DAYS = ["Pzt", "Sal", "Çar", "Per", "Cum", "Cmt", "Paz"]
CREATE_NO_WINDOW = 0x08000000


def _clean_text(s: str, limit: int = 44) -> str:
    cleaned = "".join(ch for ch in (s or "") if ord(ch) < 0x2000)
    return cleaned.strip()[:limit]


def _parse_dt(s: str, all_day: bool) -> datetime | None:
    if not s:
        return None
    try:
        if all_day or len(s) == 10:
            return datetime.strptime(s[:10], "%Y-%m-%d").astimezone()
        return datetime.fromisoformat(s.replace("Z", "+00:00")).astimezone()
    except Exception:
        return None


def _parse_ics(text: str) -> list[dict[str, Any]]:
    """Minimal stdlib ICS parser for VEVENT SUMMARY/DTSTART/DTEND."""
    unfolded = re.sub(r"\r?\n[ \t]", "", text)
    events: list[dict[str, Any]] = []
    for block in unfolded.split("BEGIN:VEVENT")[1:]:
        body = block.split("END:VEVENT", 1)[0]
        summary = ""
        dtstart = ""
        dtend = ""
        all_day = False
        for line in body.splitlines():
            if line.startswith("SUMMARY:"):
                summary = line.split(":", 1)[1].strip()
            elif line.startswith("DTSTART"):
                val = line.split(":", 1)[1].strip()
                if len(val) == 8:
                    all_day = True
                    dtstart = f"{val[:4]}-{val[4:6]}-{val[6:8]}"
                elif len(val) >= 15:
                    dtstart = f"{val[:4]}-{val[4:6]}-{val[6:8]}T{val[9:11]}:{val[11:13]}:{val[13:15]}" + ("Z" if val.endswith("Z") else "+03:00")
            elif line.startswith("DTEND"):
                val = line.split(":", 1)[1].strip()
                if len(val) == 8:
                    dtend = f"{val[:4]}-{val[4:6]}-{val[6:8]}"
                elif len(val) >= 15:
                    dtend = f"{val[:4]}-{val[4:6]}-{val[6:8]}T{val[9:11]}:{val[11:13]}:{val[13:15]}" + ("Z" if val.endswith("Z") else "+03:00")
        if summary and dtstart:
            events.append({"src": "ics", "title": summary, "start": dtstart, "end": dtend, "all_day": all_day})
    return events


class AgendaLoader:
    def __init__(self, cache_path: Path, config_path: Path, on_change=None):
        self.cache_path = cache_path
        self.config_path = config_path
        self.on_change = on_change
        self._lock = threading.Lock()
        self._ics_events: list[dict[str, Any]] = []
        self._last_ics = 0.0
        self._syncing = False
        self._last_sync_date = self._read_last_sync_date()

    def _read_last_sync_date(self) -> str:
        try:
            data = json.loads(self.cache_path.read_text(encoding="utf-8"))
            return str(data.get("last_sync_date") or "")
        except Exception:
            return ""

    def get_ics_urls(self) -> list[str]:
        try:
            cfg = json.loads(self.config_path.read_text(encoding="utf-8"))
            urls = cfg.get("ics_urls") or []
            return [str(u).strip() for u in urls if isinstance(u, str) and str(u).strip()]
        except Exception:
            return []

    def set_ics_urls(self, urls: list[str]) -> list[str]:
        clean: list[str] = []
        for u in urls:
            s = str(u or "").strip()
            if s.startswith("webcal://"):
                s = "https://" + s[len("webcal://"):]
            if (s.startswith("https://") or s.startswith("http://")) and s not in clean:
                clean.append(s)
        try:
            cfg = json.loads(self.config_path.read_text(encoding="utf-8"))
            if not isinstance(cfg, dict):
                cfg = {}
        except Exception:
            cfg = {}
        cfg["ics_urls"] = clean[:8]
        self.config_path.parent.mkdir(parents=True, exist_ok=True)
        self.config_path.write_text(json.dumps(cfg, ensure_ascii=False, indent=2), encoding="utf-8")
        with self._lock:
            self._last_ics = 0.0
            self._ics_events = []
        self._refresh_ics()
        if self.on_change:
            try:
                self.on_change()
            except Exception:
                pass
        return list(cfg["ics_urls"])

    def sync_daily_if_needed(self, force: bool = False) -> None:
        today_s = datetime.now().strftime("%Y-%m-%d")
        with self._lock:
            if self._syncing:
                return
            if not force and self._last_sync_date == today_s:
                return
            self._syncing = True
        threading.Thread(target=self._sync_worker, args=(today_s,), name="clawd-gcal-sync", daemon=True).start()

    def _sync_worker(self, today_s: str) -> None:
        try:
            self._last_ics = 0.0
            self._refresh_ics()
            # Fetch primary + secondary calendars via official gcalendar CLI if available
            new_events: list[dict[str, Any]] = []
            cals = ["primary"]
            try:
                cr = subprocess.run(
                    ["gcalendar", "readonly", "calendars", "--json"],
                    capture_output=True, text=True, timeout=15, creationflags=CREATE_NO_WINDOW,
                )
                if cr.returncode == 0 and cr.stdout.strip():
                    cals = [c.get("id") for c in json.loads(cr.stdout) if isinstance(c, dict) and c.get("id") and "holiday" not in str(c.get("id"))] or cals
            except Exception:
                pass
            now_iso = datetime.now().astimezone().isoformat(timespec="seconds")
            end_iso = (datetime.now().astimezone() + timedelta(days=14)).isoformat(timespec="seconds")
            fetched_any = False
            for cid in cals[:4]:
                try:
                    er = subprocess.run(
                        ["gcalendar", "readonly", "events", "--cal", str(cid), "--start", now_iso, "--end", end_iso, "--max", "20", "--json"],
                        capture_output=True, text=True, timeout=15, creationflags=CREATE_NO_WINDOW,
                    )
                    if er.returncode == 0 and er.stdout.strip():
                        fetched_any = True
                        src_tag = "primary" if str(cid) == "primary" else "secondary"
                        for ev in json.loads(er.stdout):
                            if not isinstance(ev, dict) or not ev.get("summary"):
                                continue
                            st = ev.get("start") or {}
                            en = ev.get("end") or {}
                            all_day = "date" in st and "dateTime" not in st
                            new_events.append({
                                "src": src_tag,
                                "title": str(ev["summary"]),
                                "start": str(st.get("dateTime") or st.get("date") or ""),
                                "end": str(en.get("dateTime") or en.get("date") or ""),
                                "all_day": all_day,
                            })
                except Exception:
                    continue

            old_data: dict[str, Any] = {}
            try:
                old_data = json.loads(self.cache_path.read_text(encoding="utf-8"))
            except Exception:
                old_data = {}
            old_data["last_sync_date"] = today_s
            old_data["last_sync_at"] = datetime.now().strftime("%Y-%m-%d %H:%M")
            if fetched_any and new_events:
                old_data["events"] = new_events
                print(f"[takvim] Gunluk kontrol tamam -> {len(new_events)} etkinlik guncellendi.")
            else:
                print(f"[takvim] Gunluk kontrol tamam -> mevcut onbellek korundu.")
            self.cache_path.write_text(json.dumps(old_data, ensure_ascii=False, indent=2), encoding="utf-8")
            with self._lock:
                self._last_sync_date = today_s
            if self.on_change:
                self.on_change()
        except Exception as e:
            print(f"[takvim] senkron hatasi: {e}")
        finally:
            with self._lock:
                self._syncing = False

    def _refresh_ics(self) -> None:
        now = time.time()
        if now - self._last_ics < 900:
            return
        self._last_ics = now
        try:
            cfg = json.loads(self.config_path.read_text(encoding="utf-8"))
            urls = cfg.get("ics_urls") or []
        except Exception:
            return
        out: list[dict[str, Any]] = []
        for url in urls:
            if not isinstance(url, str) or not url.startswith("http"):
                continue
            try:
                req = urllib.request.Request(url, headers={"User-Agent": "clawd-ekran"})
                with urllib.request.urlopen(req, timeout=8) as resp:
                    out.extend(_parse_ics(resp.read().decode("utf-8", errors="ignore")))
            except Exception:
                continue
        if out:
            self._ics_events = out

    def get_upcoming(self, max_items: int = 4, *, now: datetime | None = None) -> tuple[list[dict[str, Any]], dict[str, Any] | None]:
        """Returns (up to 4 formatted agenda rows, optional <=10-min reminder alert)."""
        self.sync_daily_if_needed()
        self._refresh_ics()
        raw: list[dict[str, Any]] = []
        try:
            data = json.loads(self.cache_path.read_text(encoding="utf-8"))
            raw.extend(data.get("events") or [])
        except Exception:
            pass
        raw.extend(self._ics_events)

        now = now or datetime.now().astimezone()
        today = now.date()
        tomorrow = today + timedelta(days=1)

        parsed = []
        for ev in raw:
            all_day = bool(ev.get("all_day"))
            sdt = _parse_dt(str(ev.get("start") or ""), all_day)
            edt = _parse_dt(str(ev.get("end") or ""), all_day)
            if not sdt:
                continue
            if not all_day:
                sdt = sdt.astimezone(now.tzinfo)
                if edt:
                    edt = edt.astimezone(now.tzinfo)
            if all_day:
                if sdt.date() < today:
                    continue
                if sdt.date() > today + timedelta(days=10):
                    continue
            else:
                end_check = edt or (sdt + timedelta(hours=1))
                if end_check < now:
                    continue
            parsed.append((sdt, edt, all_day, ev))

        parsed.sort(key=lambda x: x[0])

        rows: list[dict[str, Any]] = []
        alert: dict[str, Any] | None = None
        for sdt, edt, all_day, ev in parsed[:max_items]:
            title = _clean_text(str(ev.get("title") or ""), 40)
            src = str(ev.get("src") or "primary")
            color = "#D97757" if src in ("ders", "secondary") else "#60A5FA"
            live = False
            if all_day:
                t_lbl = "TÜM GÜN"
                day_lbl = "Bugün" if sdt.date() == today else ("Yarın" if sdt.date() == tomorrow else f"{sdt.day} {TR_DAYS[sdt.weekday()]}")
            else:
                t_lbl = sdt.strftime("%H:%M")
                mins = int((sdt.timestamp() - now.timestamp()) // 60)
                if sdt <= now and (edt is None or now <= edt):
                    day_lbl = "ŞİMDİ"
                    live = True
                elif 0 <= mins <= 10:
                    day_lbl = f"{mins} dk"
                    if alert is None:
                        alert = {"title": title, "mins": mins, "time": t_lbl}
                elif sdt.date() == today:
                    day_lbl = f"{mins // 60}s {mins % 60}d" if mins >= 60 else f"{mins} dk"
                elif sdt.date() == tomorrow:
                    day_lbl = "Yarın"
                else:
                    day_lbl = f"{TR_DAYS[sdt.weekday()]} {sdt.day}"

            rows.append({
                "time": t_lbl,
                "title": title,
                "when": day_lbl,
                "color": color,
                "live": live,
            })

        return rows, alert
