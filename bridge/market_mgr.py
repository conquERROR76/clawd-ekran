"""Live Market & Currency/Gold Manager for ClawdPad (Zero-dependency, keyless).

Sources:
- Truncgil Finans (`https://finans.truncgil.com/today.json`) for live Turkish
  FX & Gold spot rates (USD, EUR, GBP, CHF, Gram Altin, Ceyrek, Yarim, Tam, Gumus).
- Yahoo Finance Chart API (`v8/finance/chart`) for intraday/multi-timeframe
  historical points (1h, 1d, 1w, 1m, 1y) across FX, gold, BIST, crypto, and indices.
"""
from __future__ import annotations

import json
import threading
import time
from typing import Any
import urllib.request

MARKET_CATALOG: list[dict[str, Any]] = [
    {"id": "USD", "label": "Dolar (USD)", "short": "DOLAR", "unit": "TL", "tg": "USD", "yf": "USDTRY=X", "gold": 0.0, "silver": False},
    {"id": "EUR", "label": "Euro (EUR)", "short": "EUR", "unit": "TL", "tg": "EUR", "yf": "EURTRY=X", "gold": 0.0, "silver": False},
    {"id": "GBP", "label": "Sterlin (GBP)", "short": "GBP", "unit": "TL", "tg": "GBP", "yf": "GBPTRY=X", "gold": 0.0, "silver": False},
    {"id": "CHF", "label": "İsviçre Fr. (CHF)", "short": "CHF", "unit": "TL", "tg": "CHF", "yf": "CHFTRY=X", "gold": 0.0, "silver": False},
    {"id": "GRAM", "label": "Gram Altın", "short": "GRAM ALTIN", "unit": "TL", "tg": "gram-altin", "yf": "", "gold": 1.0, "silver": False},
    {"id": "CEYREK", "label": "Çeyrek Altın", "short": "CEYREK", "unit": "TL", "tg": "ceyrek-altin", "yf": "", "gold": 1.659, "silver": False},
    {"id": "YARIM", "label": "Yarım Altın", "short": "YARIM", "unit": "TL", "tg": "yarim-altin", "yf": "", "gold": 3.314, "silver": False},
    {"id": "TAM", "label": "Tam Altın", "short": "TAM", "unit": "TL", "tg": "tam-altin", "yf": "", "gold": 6.61, "silver": False},
    {"id": "GUMUS", "label": "Gram Gümüş", "short": "GUMUS", "unit": "TL", "tg": "gumus", "yf": "", "gold": 0.0, "silver": True},
    {"id": "BTC", "label": "Bitcoin (BTC)", "short": "BTC", "unit": "$", "tg": "", "yf": "BTC-USD", "gold": 0.0, "silver": False},
    {"id": "ETH", "label": "Ethereum (ETH)", "short": "ETH", "unit": "$", "tg": "", "yf": "ETH-USD", "gold": 0.0, "silver": False},
    {"id": "BIST100", "label": "BIST 100", "short": "BIST100", "unit": "", "tg": "", "yf": "XU100.IS", "gold": 0.0, "silver": False},
    {"id": "SP500", "label": "S&P 500", "short": "S&P500", "unit": "", "tg": "", "yf": "^GSPC", "gold": 0.0, "silver": False},
    {"id": "ONS", "label": "Ons Altın (USD)", "short": "ONS", "unit": "$", "tg": "", "yf": "GC=F", "gold": 0.0, "silver": False},
]

CATALOG_MAP: dict[str, dict[str, Any]] = {a["id"]: a for a in MARKET_CATALOG}

TF_SPECS: dict[str, tuple[str, str, int, float]] = {
    "1h": ("1d", "5m", 13, 60.0),
    "1d": ("1d", "15m", 96, 90.0),
    "1w": ("5d", "1h", 120, 180.0),
    "1m": ("1mo", "1d", 31, 300.0),
    "1y": ("1y", "1wk", 53, 600.0),
}


def _fetch_json(url: str, timeout: float = 6.0) -> Any:
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64)",
            "Accept": "application/json",
        },
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8", errors="ignore"))


def _parse_tr_float(raw: Any) -> float | None:
    if raw is None:
        return None
    if isinstance(raw, (int, float)):
        return float(raw)
    s = str(raw).strip().replace("$", "").replace("%", "").replace("TL", "").strip()
    if not s:
        return None
    # Handle Turkish thousands dot + decimal comma: "6.033,20" -> 6033.20
    if "," in s and "." in s:
        s = s.replace(".", "").replace(",", ".")
    elif "," in s:
        s = s.replace(",", ".")
    try:
        return float(s)
    except Exception:
        return None


def _fmt_price(val: float | None, unit: str = "") -> str:
    if val is None or val <= 0:
        return "--"
    if val >= 10000:
        s = f"{val:,.0f}".replace(",", ".")
    elif val >= 1000:
        s = f"{val:,.0f}".replace(",", ".")
    elif val >= 100:
        s = f"{val:.1f}"
    else:
        s = f"{val:.2f}"
    return f"{s} {unit}".strip() if unit else s


def _resample_points(series: list[float], target_n: int = 20) -> tuple[list[int], float, float, float]:
    if not series:
        return [50] * target_n, 0.0, 0.0, 0.0
    if len(series) == 1:
        v = series[0]
        return [50] * target_n, v, v, 0.0
    n = len(series)
    sampled: list[float] = []
    for i in range(target_n):
        pos = i * (n - 1) / max(1, target_n - 1)
        idx = int(pos)
        frac = pos - idx
        if idx + 1 < n:
            sampled.append(series[idx] * (1.0 - frac) + series[idx + 1] * frac)
        else:
            sampled.append(series[idx])
    mn = min(sampled)
    mx = max(sampled)
    span = mx - mn
    if span <= 1e-9:
        pts = [50] * target_n
    else:
        pts = [max(0, min(100, int(round((v - mn) * 100.0 / span)))) for v in sampled]
    chg = ((sampled[-1] - sampled[0]) / sampled[0] * 100.0) if sampled[0] else 0.0
    return pts, mn, mx, chg


class MarketManager:
    def __init__(self, initial_cfg: dict[str, Any] | None = None):
        self._lock = threading.Lock()
        self._wake = threading.Event()
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None

        cfg = dict(initial_cfg or {})
        self._main = self._valid_id(cfg.get("main"), "USD")
        self._left = self._valid_id(cfg.get("left"), "GRAM")
        raw_right = cfg.get("right") if isinstance(cfg.get("right"), list) else ["EUR", "CEYREK", "YARIM", "CHF"]
        self._right = [self._valid_id(x, d) for x, d in zip(list(raw_right)[:4] + ["EUR", "CEYREK", "YARIM", "CHF"], ["EUR", "CEYREK", "YARIM", "CHF"])][:4]
        tf = str(cfg.get("tf") or "1d").lower()
        self._tf = tf if tf in TF_SPECS else "1d"

        self._tg_cache: dict[str, tuple[float, float]] = {}  # id -> (spot, chg_pct)
        self._tg_ts = 0.0
        self._chart_cache: dict[tuple[str, str], tuple[float, list[float], float]] = {}  # (sym, tf) -> (ts, vals, spot)
        self._on_update = None

    @staticmethod
    def _valid_id(raw: Any, fallback: str) -> str:
        k = str(raw or "").upper().strip()
        return k if k in CATALOG_MAP else fallback

    def set_on_update(self, cb) -> None:
        self._on_update = cb

    def update_config(self, cfg: dict[str, Any]) -> None:
        if not isinstance(cfg, dict):
            return
        with self._lock:
            self._main = self._valid_id(cfg.get("main"), self._main)
            self._left = self._valid_id(cfg.get("left"), self._left)
            if isinstance(cfg.get("right"), list) and cfg["right"]:
                defs = ["EUR", "CEYREK", "YARIM", "CHF"]
                self._right = [
                    self._valid_id(cfg["right"][i] if i < len(cfg["right"]) else defs[i], defs[i])
                    for i in range(4)
                ]
            tf = str(cfg.get("tf") or "").lower()
            if tf in TF_SPECS:
                self._tf = tf
        self._wake.set()

    def set_tf(self, tf: str) -> str:
        k = str(tf or "").lower().strip()
        if k not in TF_SPECS:
            return self._tf
        with self._lock:
            self._tf = k
        self._wake.set()
        return k

    def request_refresh(self) -> None:
        with self._lock:
            self._tg_ts = 0.0
        self._wake.set()

    def start(self) -> None:
        if self._thread and self._thread.is_alive():
            return
        self._thread = threading.Thread(target=self._run, name="clawd-market", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._wake.set()

    def _fetch_truncgil_if_stale(self) -> None:
        now = time.time()
        if now - self._tg_ts < 55.0 and self._tg_cache:
            return
        try:
            data = _fetch_json("https://finans.truncgil.com/today.json", timeout=5.0)
            if not isinstance(data, dict):
                return
            parsed: dict[str, tuple[float, float]] = {}
            for aid, spec in CATALOG_MAP.items():
                tk = spec.get("tg")
                if not tk or tk not in data or not isinstance(data[tk], dict):
                    continue
                entry = data[tk]
                val = _parse_tr_float(entry.get("Satış")) or _parse_tr_float(entry.get("Alış"))
                chg = _parse_tr_float(entry.get("Değişim")) or 0.0
                if val and val > 0:
                    parsed[aid] = (val, chg)
            if parsed:
                with self._lock:
                    self._tg_cache = parsed
                    self._tg_ts = now
        except Exception:
            pass

    def _fetch_yf_series(self, sym: str, tf: str) -> tuple[list[float], float]:
        rng, interval, limit_n, ttl = TF_SPECS.get(tf, TF_SPECS["1d"])
        key = (sym, tf)
        now = time.time()
        with self._lock:
            cached = self._chart_cache.get(key)
        if cached and (now - cached[0]) < ttl:
            return cached[1], cached[2]
        try:
            url = f"https://query1.finance.yahoo.com/v8/finance/chart/{urllib.request.quote(sym)}?range={rng}&interval={interval}"
            raw = _fetch_json(url, timeout=6.0)
            res = raw["chart"]["result"][0]
            meta = res.get("meta") or {}
            spot = float(meta.get("regularMarketPrice") or 0.0)
            closes = [float(x) for x in (res["indicators"]["quote"][0].get("close") or []) if x is not None and x > 0]
            if limit_n and len(closes) > limit_n:
                closes = closes[-limit_n:]
            if not spot and closes:
                spot = closes[-1]
            if closes:
                with self._lock:
                    self._chart_cache[key] = (now, closes, spot)
                return closes, spot
        except Exception:
            pass
        if cached:
            return cached[1], cached[2]
        return [], 0.0

    def _series_for_asset(self, aid: str, tf: str) -> tuple[list[float], float, float | None]:
        spec = CATALOG_MAP[aid]
        tg_entry = self._tg_cache.get(aid)
        if spec["gold"] > 0:
            ons_s, ons_spot = self._fetch_yf_series("GC=F", tf)
            usd_s, usd_spot = self._fetch_yf_series("USDTRY=X", tf)
            n = min(len(ons_s), len(usd_s))
            series = [
                (ons_s[-n + i] * usd_s[-n + i] / 31.1034768) * spec["gold"]
                for i in range(n)
            ] if n > 0 else []
            spot = tg_entry[0] if tg_entry else ((ons_spot * usd_spot / 31.1034768) * spec["gold"] if ons_spot and usd_spot else 0.0)
            if tg_entry and series and series[-1] > 0:
                ratio = tg_entry[0] / series[-1]
                series = [v * ratio for v in series]
            return series, spot, tg_entry[1] if tg_entry else None
        if spec["silver"]:
            si_s, si_spot = self._fetch_yf_series("SI=F", tf)
            usd_s, usd_spot = self._fetch_yf_series("USDTRY=X", tf)
            n = min(len(si_s), len(usd_s))
            series = [
                (si_s[-n + i] * usd_s[-n + i] / 31.1034768)
                for i in range(n)
            ] if n > 0 else []
            spot = tg_entry[0] if tg_entry else ((si_spot * usd_spot / 31.1034768) if si_spot and usd_spot else 0.0)
            if tg_entry and series and series[-1] > 0:
                ratio = tg_entry[0] / series[-1]
                series = [v * ratio for v in series]
            return series, spot, tg_entry[1] if tg_entry else None
        series, yf_spot = self._fetch_yf_series(spec["yf"], tf)
        spot = tg_entry[0] if tg_entry else yf_spot
        if tg_entry and series and series[-1] > 0:
            ratio = tg_entry[0] / series[-1]
            series = [v * ratio for v in series]
        return series, spot, tg_entry[1] if tg_entry else None

    def refresh_once(self) -> None:
        with self._lock:
            main_id = self._main
            tf = self._tf
            left_id = self._left
            right_ids = list(self._right)
        self._fetch_truncgil_if_stale()
        self._series_for_asset(main_id, tf)
        # Ensure non-Truncgil extra assets (BTC, ETH, BIST100, SP500, ONS) also have fresh spots
        for aid in [left_id] + right_ids:
            spec = CATALOG_MAP[aid]
            if not spec.get("tg") and aid != main_id:
                self._series_for_asset(aid, "1d")

    def _run(self) -> None:
        while not self._stop.is_set():
            try:
                self.refresh_once()
                if self._on_update:
                    self._on_update()
            except Exception:
                pass
            self._wake.wait(timeout=35.0)
            self._wake.clear()

    def _spot_for(self, aid: str) -> tuple[float, float]:
        tg = self._tg_cache.get(aid)
        if tg:
            return tg[0], tg[1]
        spec = CATALOG_MAP[aid]
        if spec["gold"] > 0:
            g = self._chart_cache.get(("GC=F", "1d"))
            u = self._chart_cache.get(("USDTRY=X", "1d"))
            if g and u and g[2] and u[2]:
                return (g[2] * u[2] / 31.1034768) * spec["gold"], 0.0
        elif spec["silver"]:
            s = self._chart_cache.get(("SI=F", "1d"))
            u = self._chart_cache.get(("USDTRY=X", "1d"))
            if s and u and s[2] and u[2]:
                return (s[2] * u[2] / 31.1034768), 0.0
        elif spec["yf"]:
            for tf_try in (self._tf, "1d", "1w"):
                c = self._chart_cache.get((spec["yf"], tf_try))
                if c and c[2]:
                    chg = ((c[1][-1] - c[1][0]) / c[1][0] * 100.0) if len(c[1]) >= 2 and c[1][0] else 0.0
                    return c[2], chg
        return 0.0, 0.0

    def get_payload(self) -> dict[str, Any]:
        with self._lock:
            main_id = self._main
            left_id = self._left
            right_ids = list(self._right)
            tf = self._tf

        m_spec = CATALOG_MAP[main_id]
        # Read from in-memory caches cleanly (never block the main serial loop)
        series: list[float] = []
        spot, chg_tg = self._spot_for(main_id)
        if m_spec["gold"] > 0:
            g = self._chart_cache.get(("GC=F", tf))
            u = self._chart_cache.get(("USDTRY=X", tf))
            if g and u and g[1] and u[1]:
                n = min(len(g[1]), len(u[1]))
                series = [(g[1][-n + i] * u[1][-n + i] / 31.1034768) * m_spec["gold"] for i in range(n)]
        elif m_spec["silver"]:
            s = self._chart_cache.get(("SI=F", tf))
            u = self._chart_cache.get(("USDTRY=X", tf))
            if s and u and s[1] and u[1]:
                n = min(len(s[1]), len(u[1]))
                series = [(s[1][-n + i] * u[1][-n + i] / 31.1034768) for i in range(n)]
        elif m_spec["yf"]:
            c = self._chart_cache.get((m_spec["yf"], tf))
            if c and c[1]:
                series = list(c[1])
        if spot and series and series[-1] > 0:
            ratio = spot / series[-1]
            series = [v * ratio for v in series]

        pts, mn, mx, chg_series = _resample_points(series, target_n=20)
        chg = chg_series if (len(series) >= 2) else chg_tg
        chg_s = f"{'+' if chg >= 0 else ''}{chg:.2f}%" if (series or chg_tg) else "--"

        l_spec = CATALOG_MAP[left_id]
        l_val, _l_chg = self._spot_for(left_id)

        right_rows = []
        for rid in right_ids:
            rs = CATALOG_MAP[rid]
            rv, _rc = self._spot_for(rid)
            right_rows.append({
                "id": rid,
                "lbl": rs["short"],
                "val": _fmt_price(rv, rs["unit"]),
            })

        return {
            "tf": tf,
            "main": {
                "id": main_id,
                "lbl": m_spec["short"],
                "val": _fmt_price(spot, m_spec["unit"]),
                "chg": chg_s,
                "up": chg >= 0,
                "min": _fmt_price(mn, ""),
                "max": _fmt_price(mx, ""),
                "pts": pts,
            },
            "left": {
                "id": left_id,
                "lbl": l_spec["short"],
                "val": _fmt_price(l_val, l_spec["unit"]),
            },
            "right": right_rows,
        }
