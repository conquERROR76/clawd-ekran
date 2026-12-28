"""ClawdPad parcel tracking. Only public, server-rendered status pages are polled."""
from __future__ import annotations

from datetime import datetime
import html
import re
import threading
import time
import unicodedata
from urllib.parse import quote
from urllib.request import HTTPRedirectHandler, Request, build_opener


def _carrier(cid, name, short, color, url_tpl):
    return dict(id=cid, name=name, short=short, color=color, url_tpl=url_tpl)


CARGO_CARRIERS = [
    _carrier("yurtici", "Yurtiçi Kargo", "Yurtiçi", "#0083CA",
             "https://selfservis.yurticikargo.com/reports/SSWDocumentDetail.aspx?DocId={code}"),
    _carrier("aras", "Aras Kargo", "Aras", "#E62937",
             "https://kargotakip.araskargo.com.tr/mainpage.aspx?code={code}"),
    _carrier("mng", "MNG / DHL eCommerce", "MNG", "#F58220",
             "https://www.dhlecommerce.com.tr/gonderitakip?takipNo={code}"),
    _carrier("surat", "Sürat Kargo", "Sürat", "#8664C6",
             "https://www.suratkargo.com.tr/KargoTakip/?kargotakipno={code}"),
    _carrier("ptt", "PTT Kargo", "PTT", "#FFCB05",
             "https://gonderitakip.ptt.gov.tr/Track/Verify?q={code}"),
    _carrier("hepsijet", "HepsiJet", "HepsiJet", "#FF6000",
             "https://www.hepsijet.com/gonderi-takibi/{code}"),
    _carrier("kolaygelsin", "KolayGelsin", "KolayGelsin", "#18B9AD",
             "https://kolaygelsin.com/tracking?trackingNumber={code}"),
    _carrier("trendyol", "Trendyol Express", "Trendyol", "#F27A1A",
             "https://kargotakip.trendyol.com/?orderNumber={code}"),
    _carrier("ups", "UPS", "UPS", "#FFB500",
             "https://www.ups.com/track?loc=tr_TR&tracknum={code}"),
    _carrier("dhl", "DHL Express", "DHL", "#FFCC00",
             "https://www.dhl.com/tr-tr/home/tracking.html?tracking-id={code}"),
    _carrier("fedex", "FedEx", "FedEx", "#9966CC",
             "https://www.fedex.com/fedextrack/?trknbr={code}"),
    # No official carrier exists for this choice. User-opened link only.
    _carrier("genel", "Diğer / Genel", "Kargo", "#38BDF8",
             "https://t.17track.net/tr#nums={code}"),
]
_BY_ID = {c["id"]: c for c in CARGO_CARRIERS}
_STAGES = ("Hazırlanıyor", "Kargoda", "Dağıtımda", "Teslim Edildi")
_PUBLIC_HTML = {"yurtici", "aras"}


def tracking_url(carrier: str, code: str) -> str:
    tpl = _BY_ID.get(carrier, _BY_ID["genel"])["url_tpl"]
    return tpl.format(code=quote(code, safe=""))


def _fold(text):
    s = unicodedata.normalize("NFKD", str(text or "").lower().replace("ı", "i"))
    s = "".join(ch for ch in s if not unicodedata.combining(ch))
    return " ".join(re.findall("[a-z0-9]+", s))


def _stage(text):
    s = _fold(text)
    if re.search(r"\b(teslim edilemedi|teslim edilmedi|not delivered|undelivered|delivery failed|delivery attempted)\b", s):
        return 2
    if re.search(r"\b(teslim edildi|teslim edilmistir|teslimat tamamlandi|delivered)\b", s):
        return 3
    if re.search(r"\b(dagitim\w*|kurye\w*|teslimat subesinde|varis subesinde|out for delivery|with courier|local delivery facility)\b", s):
        return 2
    if re.search(r"\b(kargoda|kargoya verildi|transfer\w*|cikis subesinde|aktarma\w*|yolda|sevk\w*|tasima\w*|teslim alindi|in transit|shipped|picked up|departed|sorting center)\b", s):
        return 1
    if re.search(r"\b(hazirlaniyor|bilgi\w* alindi|siparis alindi|preparing|order received|label created|information received)\b", s):
        return 0
    return None


def infer_stage(text: str) -> int:
    return _stage(text) or 0


def normalize_items(items):
    result, seen, ids = [], set(), set()
    for i, item in enumerate(items or []):
        if not isinstance(item, dict):
            continue
        code = "".join(str(item.get("code") or "").split())
        cid = str(item.get("carrier") or "").strip().lower()
        if cid not in _BY_ID:
            cid = "genel"
        key = cid, code.upper()
        if not code or key in seen:
            continue
        seen.add(key)
        uid = str(item.get("id") or "").strip()[:32] or f"{cid}_{code[:12]}_{i}"
        if uid in ids:
            uid = f"cargo_{i}"
            while uid in ids:
                uid += "_"
        ids.add(uid)
        manual = str(item.get("manual_stage")).strip()
        result.append(dict(id=uid, carrier=cid, code=code,
                           label=str(item.get("label") or "").strip(),
                           manual_stage=int(manual) if manual in ("0", "1", "2", "3") else None,
                           manual_note=str(item.get("manual_note") or "").strip()))
    return result


class _NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def _http_get(url, timeout):
    req = Request(url, headers={"User-Agent": "ClawdPad/1.0", "Accept": "text/html"})
    with build_opener(_NoRedirect()).open(req, timeout=timeout) as response:
        body = response.read(512001)
        if len(body) > 512000 or response.status != 200:
            return ""
        return body.decode(response.headers.get_content_charset() or "utf-8", "replace")


def _parse_status(page):
    if isinstance(page, bytes):
        page = page.decode("utf-8", "replace")
    if not page or re.search(r"captcha|cloudflare|cf-chl|access denied|enable javascript|güvenlik kodu|sonuç bulunamadı", page, re.I):
        return None
    # Ignore navigation, progress legends, recipient details and estimated dates.
    page = re.sub(r"<(script|style|template)\b[^>]*>.*?</\1>", "", page, flags=re.I | re.S)
    fields = {}
    for row in re.findall(r"<tr\b[^>]*>(.*?)</tr>", page, re.I | re.S):
        cells = re.findall(r"<t[dh]\b[^>]*>(.*?)</t[dh]>", row, re.I | re.S)
        if len(cells) == 2:
            key, value = [" ".join(html.unescape(re.sub("<[^>]+>", " ", c)).split()) for c in cells]
            fields[_fold(key)] = value

    def first(*keys):
        return next((fields[k] for k in keys if fields.get(k)), "")

    status = first("gonderi durumu", "kargo durumu", "son durum", "durumu", "durum")
    stage = _stage(status)
    if stage is None:
        return None
    location = first("son konum", "son islem birimi", "bulundugu sube", "son hareket subesi")
    stamp = first("son hareket tarihi", "son islem tarihi", "islem tarihi ve saati")
    if stage == 3:
        stamp = first("teslim tarihi ve saati", "teslim tarihi") or stamp
    return stage, location or status, stamp


def _row(item, movement=None):
    cid, code = item["carrier"], item["code"]
    carrier = _BY_ID[cid]
    manual = item["manual_stage"]
    st, loc, stamp = movement or (manual or 0, item["manual_note"], "")
    return dict(id=item["id"], cid=cid, car=carrier["short"], col=carrier["color"],
                lbl=item["label"] or carrier["short"], code=code, st=st,
                st_lbl=_STAGES[st], loc=loc, time=stamp, live=movement is not None,
                url=tracking_url(cid, code), manual_stage=manual, manual_note=item["manual_note"])


class CargoManager:
    def __init__(self, initial_items: list[dict] | None = None, poll_sec: float = 180.0,
                 http_get=None):
        self._lock = threading.Lock()
        self._fetch_lock = threading.Lock()
        self._http_get = http_get or _http_get
        self._poll_sec = max(1.0, float(poll_sec))
        self._items = normalize_items(initial_items)
        self._rows = [_row(i) for i in self._items]
        self._generation = 0
        self._running = False
        self._due = 0.0
        self._upd = ""
        self._cb = None

    def set_on_update(self, cb):
        with self._lock:
            self._cb = cb

    def configure(self, items: list[dict]):
        new = normalize_items(items)
        with self._lock:
            if new == self._items:
                return
            self._items = new
            self._rows = [_row(i) for i in new]
            self._generation += 1
            self._upd = ""
            self._due = 0.0
        self.force_refresh()

    def force_refresh(self):
        self._schedule(True)

    def poll_if_needed(self):
        self._schedule(False)

    def _schedule(self, force):
        with self._lock:
            if self._running or (not force and time.monotonic() < self._due):
                return
            self._running = True
        threading.Thread(target=self._worker, name="cargo-refresh", daemon=True).start()

    def _worker(self):
        while True:
            with self._lock:
                version = self._generation
            self.refresh_sync()
            with self._lock:
                if version == self._generation:
                    self._running = False
                    return

    def _fetch(self, item):
        if item["carrier"] not in _PUBLIC_HTML or item["manual_stage"] is not None:
            return None
        try:
            url = tracking_url(item["carrier"], item["code"])
            return _parse_status(self._http_get(url, 6.0))
        except Exception:
            # Isolate network/decoding failures per parcel. Never log tracking URLs.
            return None

    def refresh_sync(self):
        with self._fetch_lock:
            with self._lock:
                items, version = self._items, self._generation
            rows = [_row(i, self._fetch(i)) for i in items]
            with self._lock:
                if version != self._generation:
                    return
                self._rows = rows
                self._upd = datetime.now().strftime("%H:%M")
                self._due = time.monotonic() + self._poll_sec
                cb = self._cb
        if cb:
            try:
                cb()
            except Exception:
                pass

    def get_studio_payload(self) -> dict:
        with self._lock:
            return dict(ok=True, upd=self._upd, cnt=len(self._rows),
                        items=[r.copy() for r in self._rows],
                        carriers=[c.copy() for c in CARGO_CARRIERS])

    def get_device_payload(self, max_items: int = 8) -> dict:
        with self._lock:
            rows = self._rows[:max(0, max_items)]
            payload = dict(ok=True, upd=self._upd, cnt=len(self._rows), items=[])
        limits = {"car": 12, "lbl": 18, "code": 24, "st_lbl": 22, "loc": 26, "time": 16}
        for row in rows:
            out = {k: row[k] for k in ("id", "cid", "col", "st", "live")}
            out.update({k: row[k][:n] for k, n in limits.items()})
            payload["items"].append(out)
        return payload
