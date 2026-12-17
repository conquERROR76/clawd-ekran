"""Serious Turkey & World News RSS Fetcher for ClawdPad (Zero-dependency, keyless).

Left column (`tr`): Top 5 major Turkey national/economy/policy headlines from TRT Haber Gundem (fallback BBC Turkce).
Right column (`world`): Top 5 major World headlines from TRT Haber Dunya (fallback BBC Turkce).
Filters out tabloid/gossip/horoscope/reality-TV items cleanly.
"""
from __future__ import annotations

import html
import threading
import time
from typing import Any
import urllib.request
import xml.etree.ElementTree as ET

TR_FEEDS = (
    "https://www.trthaber.com/gundem_articles.rss",
    "https://feeds.bbci.co.uk/turkce/rss.xml",
)
WORLD_FEEDS = (
    "https://www.trthaber.com/dunya_articles.rss",
    "https://feeds.bbci.co.uk/turkce/rss.xml",
)

TABLOID_BLOCKLIST = (
    "magazin", "ünlü", "burç", "astroloji", "survivor", "gelin", "boşandı",
    "evlendi", "dedikodu", "kimdir", "fragman", "dizisi", "aşk", "sevgilisi",
    "kıyafeti", "estetik", "tiktok", "masterchef", "izdivaç",
)


def _clean_headline(raw: str, limit: int = 64) -> str:
    txt = html.unescape(raw or "")
    txt = " ".join(txt.split()).strip()
    if len(txt) <= limit:
        return txt
    return txt[: limit - 2].rstrip() + ".."


def _is_serious(title: str) -> bool:
    low = title.lower()
    if len(low) < 10:
        return False
    return not any(bad in low for bad in TABLOID_BLOCKLIST)


def _fetch_rss(url: str, max_items: int = 5) -> list[str]:
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64)",
            "Accept": "application/rss+xml, application/xml, text/xml",
        },
    )
    with urllib.request.urlopen(req, timeout=7.0) as resp:
        xml_bytes = resp.read()
    root = ET.fromstring(xml_bytes)
    out: list[str] = []
    seen: set[str] = set()
    for item in root.findall(".//item"):
        title = item.findtext("title") or ""
        cleaned = _clean_headline(title, 64)
        if not cleaned or cleaned in seen or not _is_serious(cleaned):
            continue
        seen.add(cleaned)
        out.append(cleaned)
        if len(out) >= max_items:
            break
    return out


class NewsManager:
    def __init__(self, interval_sec: float = 600.0):
        self._interval = interval_sec
        self._lock = threading.Lock()
        self._wake = threading.Event()
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self._on_update = None
        self._payload: dict[str, list[str]] = {"tr": [], "world": []}

    def set_on_update(self, cb) -> None:
        self._on_update = cb

    def request_refresh(self) -> None:
        self._wake.set()

    def start(self) -> None:
        if self._thread and self._thread.is_alive():
            return
        self._thread = threading.Thread(target=self._run, name="clawd-news", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._wake.set()

    def refresh_once(self) -> None:
        tr_list: list[str] = []
        world_list: list[str] = []
        for u in TR_FEEDS:
            try:
                tr_list = _fetch_rss(u, 5)
                if len(tr_list) >= 3:
                    break
            except Exception:
                continue
        for u in WORLD_FEEDS:
            try:
                world_list = _fetch_rss(u, 5)
                if len(world_list) >= 3:
                    break
            except Exception:
                continue
        if tr_list or world_list:
            with self._lock:
                if tr_list:
                    self._payload["tr"] = tr_list[:5]
                if world_list:
                    self._payload["world"] = world_list[:5]

    def _run(self) -> None:
        while not self._stop.is_set():
            try:
                self.refresh_once()
                if self._on_update:
                    self._on_update()
            except Exception:
                pass
            self._wake.wait(timeout=self._interval)
            self._wake.clear()

    def get_payload(self) -> dict[str, list[str]]:
        with self._lock:
            return {"tr": list(self._payload["tr"]), "world": list(self._payload["world"])}
