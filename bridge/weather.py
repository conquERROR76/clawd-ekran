"""Open-Meteo Weather & European Air Quality fetcher (zero API key, pure stdlib)."""
from __future__ import annotations

from datetime import datetime
import json
import threading
import time
from typing import Any, Callable
import urllib.parse
import urllib.request

DEFAULT_WEATHER = {"city": "İstanbul", "lat": 41.0082, "lon": 28.9784}


def _wmo_to_tr(code: int) -> tuple[int, str]:
    """Map WMO weather code -> (compact icon_id 0..6, Turkish short description)."""
    if code == 0:
        return 0, "Açık"
    if code in (1, 2):
        return 1, "Az Bulutlu" if code == 1 else "Parçalı Bulutlu"
    if code == 3:
        return 2, "Bulutlu"
    if code in (45, 48):
        return 3, "Sisli"
    if code in (51, 53, 55, 56, 57):
        return 4, "Çiseleme"
    if code in (61, 63, 65, 66, 67):
        return 4, "Yağmurlu"
    if code in (80, 81, 82):
        return 4, "Sağanak"
    if code in (71, 73, 75, 77, 85, 86):
        return 6, "Karlı"
    if code in (95, 96, 99):
        return 5, "Fırtına"
    return 1, "Değişken"


def _aqi_label(aqi: int) -> str:
    if aqi < 0:
        return "--"
    if aqi <= 20:
        return "Çok İyi"
    if aqi <= 40:
        return "İyi"
    if aqi <= 60:
        return "Orta"
    if aqi <= 80:
        return "Kötü"
    return "Çok Kötü"


def search_cities(query: str) -> list[dict[str, Any]]:
    q = (query or "").strip()
    if len(q) < 2:
        return []
    url = (
        "https://geocoding-api.open-meteo.com/v1/search?"
        + urllib.parse.urlencode({"name": q, "count": 6, "language": "tr", "format": "json"})
    )
    try:
        req = urllib.request.Request(url, headers={"User-Agent": "ClawdPad/1.2"})
        with urllib.request.urlopen(req, timeout=6) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        out: list[dict[str, Any]] = []
        for it in data.get("results") or []:
            out.append({
                "name": str(it.get("name") or "")[:32],
                "admin1": str(it.get("admin1") or "")[:32],
                "country": str(it.get("country") or "")[:24],
                "lat": round(float(it.get("latitude") or 0.0), 4),
                "lon": round(float(it.get("longitude") or 0.0), 4),
            })
        return out
    except Exception:
        return []


def fetch_weather_once(city: str, lat: float, lon: float) -> dict[str, Any] | None:
    try:
        w_url = (
            f"https://api.open-meteo.com/v1/forecast?latitude={lat:.4f}&longitude={lon:.4f}"
            "&current=temperature_2m,weather_code,relative_humidity_2m,wind_speed_10m,apparent_temperature&hourly=temperature_2m,precipitation_probability"
            "&forecast_days=1&timezone=auto"
        )
        a_url = (
            f"https://air-quality-api.open-meteo.com/v1/air-quality?latitude={lat:.4f}&longitude={lon:.4f}"
            "&current=european_aqi&timezone=auto"
        )
        req_w = urllib.request.Request(w_url, headers={"User-Agent": "ClawdPad/1.2"})
        with urllib.request.urlopen(req_w, timeout=7) as resp:
            w_data = json.loads(resp.read().decode("utf-8"))

        cur = w_data.get("current") or {}
        temp = int(round(float(cur.get("temperature_2m", 0))))
        wmo = int(cur.get("weather_code", 0))
        icon_id, desc = _wmo_to_tr(wmo)

        rain = 0
        t_morn: int | None = None
        t_eve: int | None = None
        hourly = w_data.get("hourly") or {}
        times = hourly.get("time") or []
        probs = hourly.get("precipitation_probability") or []
        temps = hourly.get("temperature_2m") or []
        if times and probs:
            now_hour = datetime.now().strftime("%Y-%m-%dT%H:00")
            idx = 0
            if now_hour in times:
                idx = times.index(now_hour)
            else:
                idx = min(datetime.now().hour, len(probs) - 1)
            if 0 <= idx < len(probs) and probs[idx] is not None:
                rain = max(0, min(100, int(round(float(probs[idx])))))
        if temps:
            if len(temps) > 9 and temps[9] is not None:
                t_morn = int(round(float(temps[9])))
            if len(temps) > 21 and temps[21] is not None:
                t_eve = int(round(float(temps[21])))
            elif temps[-1] is not None:
                t_eve = int(round(float(temps[-1])))

        aqi = -1
        try:
            req_a = urllib.request.Request(a_url, headers={"User-Agent": "ClawdPad/1.2"})
            with urllib.request.urlopen(req_a, timeout=6) as resp_a:
                a_data = json.loads(resp_a.read().decode("utf-8"))
            val = (a_data.get("current") or {}).get("european_aqi")
            if val is not None:
                aqi = max(0, int(round(float(val))))
        except Exception:
            pass

        return {
            "city": city[:24] or "İstanbul",
            "temp": temp,
            "humidity": round(cur["relative_humidity_2m"]),
            "wind": round(cur["wind_speed_10m"]),
            "feels": round(cur["apparent_temperature"]),
            "t_morn": t_morn if t_morn is not None else temp,
            "t_eve": t_eve if t_eve is not None else temp,
            "code": icon_id,
            "desc": desc,
            "aqi": aqi,
            "aqi_lbl": _aqi_label(aqi),
            "rain": rain,
        }
    except Exception:
        return None


class WeatherFetcher:
    """15-minute cached weather + AQI fetcher with background refresh."""

    def __init__(
        self,
        city: str = DEFAULT_WEATHER["city"],
        lat: float = DEFAULT_WEATHER["lat"],
        lon: float = DEFAULT_WEATHER["lon"],
        interval_sec: float = 900.0,
        on_change: Callable[[], None] | None = None,
    ):
        self.city = city or DEFAULT_WEATHER["city"]
        self.lat = float(lat)
        self.lon = float(lon)
        self.interval_sec = interval_sec
        self.on_change = on_change
        self._lock = threading.Lock()
        self._last = 0.0
        self._busy = False
        self._cached: dict[str, Any] = {
            "city": self.city[:24],
            "temp": 0,
            "t_morn": 0,
            "t_eve": 0,
            "code": 1,
            "desc": "Yükleniyor...",
            "aqi": -1,
            "aqi_lbl": "--",
            "rain": 0,
        }

    def set_location(self, city: str, lat: float, lon: float) -> None:
        with self._lock:
            changed = (
                city != self.city
                or abs(float(lat) - self.lat) > 0.0005
                or abs(float(lon) - self.lon) > 0.0005
            )
            self.city = (city or DEFAULT_WEATHER["city"])[:32]
            self.lat = float(lat)
            self.lon = float(lon)
            if changed:
                self._cached = dict(city=self.city[:24], temp=0, code=1, desc="Yükleniyor...", aqi=-1, rain=0)
                self._last = 0.0
        if changed:
            self.get_payload(force=False)

    def _refresh_bg(self, city: str, lat: float, lon: float) -> None:
        try:
            res = fetch_weather_once(city, lat, lon)
            if res:
                with self._lock:
                    if city == self.city and abs(lat - self.lat) < 0.001 and abs(lon - self.lon) < 0.001:
                        self._cached = res
                        self._last = time.time()
                if self.on_change:
                    self.on_change()
        finally:
            with self._lock:
                self._busy = False

    def get_payload(self, force: bool = False) -> dict[str, Any]:
        now = time.time()
        if force:
            with self._lock:
                city, lat, lon = self.city, self.lat, self.lon
            res = fetch_weather_once(city, lat, lon)
            if res:
                with self._lock:
                    self._cached = res
                    self._last = now
        else:
            with self._lock:
                need = (self._last == 0.0) or ((now - self._last) >= self.interval_sec)
                if need and not self._busy:
                    self._busy = True
                    threading.Thread(
                        target=self._refresh_bg,
                        args=(self.city, self.lat, self.lon),
                        name="clawd-weather",
                        daemon=True,
                    ).start()
        with self._lock:
            return dict(self._cached)


if __name__ == "__main__":
    wf = WeatherFetcher()
    print("CITY:", json.dumps(wf.get_payload(force=True), ensure_ascii=False, indent=2))
    print("SEARCH:", json.dumps(search_cities("Istanbul")[:2], ensure_ascii=False, indent=2))
