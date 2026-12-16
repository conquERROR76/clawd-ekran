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
import time
from typing import Any
import urllib.request

TR_DAYS = ["Pzt", "Sal", "Çar", "Per", "Cum", "Cmt", "Paz"]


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
    def __init__(self, cache_path: Path, config_path: Path):
        self.cache_path = cache_path
        self.config_path = config_path
        self._ics_events: list[dict[str, Any]] = []
        self._last_ics = 0.0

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

    def get_upcoming(self, max_items: int = 4) -> tuple[list[dict[str, Any]], dict[str, Any] | None]:
        """Returns (up to 4 formatted agenda rows, optional <=10-min reminder alert)."""
        self._refresh_ics()
        raw: list[dict[str, Any]] = []
        try:
            data = json.loads(self.cache_path.read_text(encoding="utf-8"))
            raw.extend(data.get("events") or [])
        except Exception:
            pass
        raw.extend(self._ics_events)

        now = datetime.now().astimezone()
        today = now.date()
        tomorrow = today + timedelta(days=1)

        parsed = []
        for ev in raw:
            all_day = bool(ev.get("all_day"))
            sdt = _parse_dt(str(ev.get("start") or ""), all_day)
            edt = _parse_dt(str(ev.get("end") or ""), all_day)
            if not sdt:
                continue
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
            color = "#D97757" if src == "ders" else "#60A5FA"
            live = False
            if all_day:
                t_lbl = "TÜM GÜN"
                day_lbl = "Bugün" if sdt.date() == today else ("Yarın" if sdt.date() == tomorrow else f"{sdt.day} {TR_DAYS[sdt.weekday()]}")
            else:
                t_lbl = sdt.strftime("%H:%M")
                mins = int((sdt - now).total_seconds() // 60)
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
