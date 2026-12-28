"""Unit tests (mocked) and live API smoke tests for bridge/quake_mgr.py."""
from __future__ import annotations

from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import sys
import threading
import time
import unittest

BRIDGE_DIR = Path(__file__).resolve().parent
if str(BRIDGE_DIR) not in sys.path:
    sys.path.insert(0, str(BRIDGE_DIR))

import quake_mgr as qm


SAMPLE_AFAD_JSON = [
    {
        "eventID": "739341",
        "location": "Ege Denizi - [144.13 km] Datça (Muğla)",
        "latitude": "35.68183",
        "longitude": "26.4435",
        "depth": "10.94",
        "type": "MW",
        "magnitude": "4.8",
        "date": "2026-12-28T11:26:33",
    },
    {
        "eventID": "739339",
        "location": "Ege Denizi, Midilli Adası (Lesvos) - [28.42 km] Dikili (İzmir)",
        "latitude": "39.1123",
        "longitude": "26.6412",
        "depth": "7.2",
        "type": "ML",
        "magnitude": "3.5",
        "date": "2026-12-28T09:10:00",
    },
    {
        "eventID": "739338",
        "location": "Muradiye (Van)",
        "latitude": "38.93817",
        "longitude": "43.721",
        "depth": "13.43",
        "type": "ML",
        "magnitude": "3.49",
        "date": "2026-12-28T08:00:00",
    },
    {
        "eventID": "739337",
        "location": "Sındırgı (Balıkesir)",
        "latitude": "39.24",
        "longitude": "28.18",
        "depth": "8.5",
        "type": "ML",
        "magnitude": "2.9",
        "date": "2026-12-28T07:30:00",
    },
]

SAMPLE_KOERI_HTML = """<HTML>
<meta http-equiv="Content-Type" content="text/html; charset=windows-1254">
<BODY><pre>
Tarih      Saat      Enlem(N)  Boylam(E) Derinlik(km)  MD   ML   Mw    Yer                                             Çözüm Niteliği
---------- --------  --------  -------   ----------    ------------    --------------                                  --------------
2026.12.28 16:21:55  35.3808   26.6067        7.4      -.-  3.5  3.7   GIRIT ADASI (AKDENIZ)                             İlksel
2026.12.28 14:26:30  35.4685   26.5905        5.0      -.-  4.6  4.9   GIRIT ADASI (AKDENIZ)                             REVIZE01   (2026.12.28 14:26:30)
2026.12.28 12:05:10  38.5762   30.7602        7.7      -.-  3.4  -.-   KIZILDAG-(AFYONKARAHISAR)                         İlksel
2026.12.28 08:54:46  38.9115   43.7865        5.0      -.-  4.2  4.4   BEYDAGI-MURADIYE (VAN)                            İlksel
2026.12.28 07:12:00  40.1817   27.3697        5.4      3.5  -.-  -.-   CAMIALAN-BIGA (CANAKKALE)                         İlksel
</pre></BODY></HTML>"""

SAMPLE_ORHAN_JSON = {
    "status": True,
    "httpStatus": 200,
    "result": [
        {
            "earthquake_id": "E7LzPhlVL8ar8",
            "provider": "kandilli",
            "title": "GIRIT ADASI (AKDENIZ)",
            "mag": 4.7,
            "depth": 5.5,
            "geojson": {"type": "Point", "coordinates": [26.5953, 35.479]},
            "date_time": "2026-12-28 13:27:13",
            "created_at": int(
                datetime(2026, 12, 28, 10, 27, 13, tzinfo=timezone.utc).timestamp()
            ),
        },
        {
            "earthquake_id": "small1",
            "provider": "kandilli",
            "title": "EGE DENIZI",
            "mag": 3.1,
            "depth": 8.0,
            "geojson": {"type": "Point", "coordinates": [26.6, 35.5]},
            "date_time": "2026-12-28 14:00:00",
        },
    ],
}

SAMPLE_USGS_JSON = {
    "type": "FeatureCollection",
    "features": [
        {
            "id": "us7000u8zz",
            "type": "Feature",
            "properties": {
                "mag": 5.0,
                "place": "29 km W of Fry, Greece",
                "time": int(
                    datetime(2026, 12, 28, 11, 26, 32, tzinfo=timezone.utc).timestamp()
                    * 1000
                ),
            },
            "geometry": {
                "type": "Point",
                "coordinates": [26.6019, 35.4687, 10.0],
            },
        },
        {
            "id": "us7000low",
            "type": "Feature",
            "properties": {
                "mag": 3.4,
                "place": "15 km S of Bodrum, Turkey",
                "time": int(
                    datetime(2026, 12, 28, 12, 0, 0, tzinfo=timezone.utc).timestamp()
                    * 1000
                ),
            },
            "geometry": {
                "type": "Point",
                "coordinates": [27.4, 36.9, 12.3],
            },
        },
    ],
}


class QuakeManagerUnitTests(unittest.TestCase):
    def test_defaults_and_clamp(self) -> None:
        self.assertEqual(qm.DEFAULT_MIN_MAG, 3.5)
        self.assertEqual(qm.clamp_min_mag(0.2), 1.0)
        self.assertEqual(qm.clamp_min_mag(9.9), 8.0)
        self.assertEqual(qm.clamp_min_mag(3.56), 3.6)
        self.assertEqual(qm.clamp_min_mag("invalid"), 3.5)
        self.assertEqual(qm.clamp_min_mag(None), 3.5)

    def test_format_ago(self) -> None:
        self.assertEqual(qm.format_ago(0), "<1dk")
        self.assertEqual(qm.format_ago(59), "<1dk")
        self.assertEqual(qm.format_ago(60), "1dk")
        self.assertEqual(qm.format_ago(5 * 60 + 20), "5dk")
        self.assertEqual(qm.format_ago(59 * 60), "59dk")
        self.assertEqual(qm.format_ago(2 * 3600 + 15), "2s")
        self.assertEqual(qm.format_ago(23 * 3600), "23s")
        self.assertEqual(qm.format_ago(3 * 86400 + 600), "3g")

    def test_parse_afad_strict_filter_and_tr_time(self) -> None:
        raw_bytes = json.dumps(SAMPLE_AFAD_JSON).encode("utf-8")
        events = qm.parse_afad(raw_bytes, min_mag=3.5)
        self.assertEqual(len(events), 2)

        # First event: 11:26:33 UTC -> 14:26 TR (UTC+3)
        ev0 = events[0]
        self.assertEqual(ev0["m"], 4.8)
        self.assertEqual(ev0["t"], "14:26")
        self.assertEqual(ev0["dt"], "28.12 14:26")
        self.assertEqual(ev0["dep"], 10.9)
        self.assertEqual(ev0["src"], "afad")
        self.assertLessEqual(len(ev0["loc"]), 28)
        self.assertIn("Datça", ev0["loc"])
        self.assertEqual(ev0["full_loc"], "Ege Denizi - [144.13 km] Datça (Muğla)")

        # Second event: M=3.5 exact boundary must pass, M=3.49 must be excluded
        ev1 = events[1]
        self.assertEqual(ev1["m"], 3.5)
        self.assertEqual(ev1["t"], "12:10")
        self.assertLessEqual(len(ev1["loc"]), 28)
        self.assertIn("Dikili", ev1["loc"])

        # Lower threshold to 3.0 -> includes 3.49 too, excludes 2.9
        events_30 = qm.parse_afad(SAMPLE_AFAD_JSON, min_mag=3.0)
        self.assertEqual(len(events_30), 3)

        # Invalid non-list JSON must raise
        with self.assertRaises(ValueError):
            qm.parse_afad({"error": "bad"})

    def test_parse_koeri_windows1254_and_precedence(self) -> None:
        raw_bytes = SAMPLE_KOERI_HTML.encode("windows-1254")
        events = qm.parse_koeri(raw_bytes, min_mag=3.5)
        # Expect 4 events: 3.7, 4.9 (REVIZE01), 4.4, 3.5 (MD). The 3.4 row is excluded.
        self.assertEqual(len(events), 4)

        self.assertEqual(events[0]["m"], 3.7)
        self.assertEqual(events[0]["t"], "16:21")
        self.assertEqual(events[0]["dt"], "28.12 16:21")
        self.assertEqual(events[0]["src"], "kandilli")
        self.assertNotIn("İlksel", events[0]["full_loc"])
        self.assertEqual(events[0]["loc"], "Girit Adasi (Akdeniz)")

        self.assertEqual(events[1]["m"], 4.9)
        self.assertNotIn("REVIZE", events[1]["full_loc"])

        self.assertEqual(events[2]["m"], 4.4)
        self.assertEqual(events[2]["t"], "08:54")

        self.assertEqual(events[3]["m"], 3.5)  # MD fallback when ML/Mw are -.-
        self.assertEqual(events[3]["t"], "07:12")

        # Valid feed with no matching quakes >= 6.5 returns [] cleanly
        self.assertEqual(qm.parse_koeri(raw_bytes, min_mag=6.5), [])

        # Corrupted HTML with 0 earthquake rows must raise
        with self.assertRaises(ValueError):
            qm.parse_koeri("<html><body>Service unavailable</body></html>", min_mag=3.5)

    def test_parse_kandilli_api_and_usgs(self) -> None:
        k_events = qm.parse_kandilli_api(SAMPLE_ORHAN_JSON, min_mag=3.5)
        self.assertEqual(len(k_events), 1)
        self.assertEqual(k_events[0]["m"], 4.7)
        self.assertEqual(k_events[0]["t"], "13:27")
        self.assertEqual(k_events[0]["src"], "kandilli")
        self.assertAlmostEqual(k_events[0]["lat"], 35.479, places=3)
        self.assertAlmostEqual(k_events[0]["lon"], 26.5953, places=4)

        u_events = qm.parse_usgs(SAMPLE_USGS_JSON, min_mag=3.5)
        self.assertEqual(len(u_events), 1)
        self.assertEqual(u_events[0]["m"], 5.0)
        self.assertEqual(u_events[0]["t"], "14:26")
        self.assertEqual(u_events[0]["dt"], "28.12 14:26")
        self.assertEqual(u_events[0]["dep"], 10.0)
        self.assertEqual(u_events[0]["src"], "usgs")
        self.assertEqual(u_events[0]["loc"], "29 km W of Fry, Greece")

    def test_fallback_chain_afad_to_koeri_to_orhan_to_usgs(self) -> None:
        # 1) AFAD fails -> KOERI succeeds
        calls: list[str] = []

        def fake_koeri(url: str, timeout: float):
            calls.append(url)
            if "afad.gov.tr" in url:
                raise RuntimeError("AFAD 503")
            if "koeri.boun.edu.tr" in url:
                return SAMPLE_KOERI_HTML.encode("windows-1254")
            raise AssertionError("Should stop after KOERI succeeds")

        mgr = qm.QuakeManager(http_get=fake_koeri)
        self.assertTrue(mgr.refresh_sync())
        dev = mgr.get_device_payload()
        self.assertTrue(dev["ok"])
        self.assertEqual(dev["src"], "kandilli")
        self.assertEqual(dev["cnt"], 4)
        self.assertEqual(len(calls), 2)

        # 2) AFAD + KOERI fail -> Kandilli API succeeds (canonical src='kandilli')
        calls2: list[str] = []

        def fake_orhan(url: str, timeout: float):
            calls2.append(url)
            if "orhanaydogdu.com.tr" in url:
                return json.dumps(SAMPLE_ORHAN_JSON).encode("utf-8")
            raise RuntimeError("upstream down")

        mgr2 = qm.QuakeManager(http_get=fake_orhan)
        self.assertTrue(mgr2.refresh_sync())
        dev2 = mgr2.get_device_payload()
        self.assertTrue(dev2["ok"])
        self.assertEqual(dev2["src"], "kandilli")
        self.assertEqual(dev2["cnt"], 1)
        self.assertEqual(len(calls2), 3)

        # 3) AFAD + KOERI + Orhan fail -> USGS succeeds
        calls3: list[str] = []

        def fake_usgs(url: str, timeout: float):
            calls3.append(url)
            if "earthquake.usgs.gov" in url:
                return json.dumps(SAMPLE_USGS_JSON).encode("utf-8")
            raise RuntimeError("upstream down")

        mgr3 = qm.QuakeManager(http_get=fake_usgs)
        self.assertTrue(mgr3.refresh_sync())
        dev3 = mgr3.get_device_payload()
        self.assertTrue(dev3["ok"])
        self.assertEqual(dev3["src"], "usgs")
        self.assertEqual(dev3["cnt"], 1)
        self.assertEqual(len(calls3), 4)

        # 4) All fail -> ok=False with error message
        mgr_fail = qm.QuakeManager(http_get=lambda u, t: (_ for _ in ()).throw(RuntimeError("offline")))
        self.assertFalse(mgr_fail.refresh_sync())
        dev_fail = mgr_fail.get_device_payload()
        self.assertFalse(dev_fail["ok"])
        self.assertEqual(dev_fail["cnt"], 0)
        self.assertTrue(bool(dev_fail["err"]))

    def test_afad_widens_window_to_30d_when_14d_empty(self) -> None:
        seen_urls: list[str] = []

        def fake_afad(url: str, timeout: float):
            seen_urls.append(url)
            if len(seen_urls) == 1:
                return b"[]"
            return json.dumps(SAMPLE_AFAD_JSON[:1]).encode("utf-8")

        mgr = qm.QuakeManager(sources=("afad",), http_get=fake_afad)
        self.assertTrue(mgr.refresh_sync())
        self.assertEqual(len(seen_urls), 2)
        self.assertEqual(mgr.get_device_payload()["cnt"], 1)

    def test_payload_schemas_and_limits(self) -> None:
        mgr = qm.QuakeManager(
            sources=("afad",),
            http_get=lambda u, t: SAMPLE_AFAD_JSON,
        )
        self.assertTrue(mgr.refresh_sync())

        # Fixed reference timestamp: 2026-12-28 11:40:33 UTC -> 14 min after 11:26:33 UTC
        ref_ts = datetime(2026, 12, 28, 11, 40, 33, tzinfo=timezone.utc).timestamp()

        dev = mgr.get_device_payload(limit=1, now_ts=ref_ts)
        self.assertEqual(set(dev.keys()), {"ok", "src", "min", "cnt", "upd", "err", "items"})
        self.assertTrue(dev["ok"])
        self.assertEqual(dev["src"], "afad")
        self.assertEqual(dev["min"], 3.5)
        self.assertEqual(dev["cnt"], 2)  # Total matching events, even when limit=1
        self.assertEqual(len(dev["items"]), 1)
        item = dev["items"][0]
        self.assertEqual(set(item.keys()), {"m", "loc", "dep", "t", "dt", "ago", "lat", "lon"})
        self.assertEqual(item["m"], 4.8)
        self.assertEqual(item["dep"], 10.9)
        self.assertEqual(item["t"], "14:26")
        self.assertEqual(item["dt"], "28.12 14:26")
        self.assertEqual(item["ago"], "14dk")
        self.assertEqual(item["lat"], 35.68)
        self.assertEqual(item["lon"], 26.44)
        self.assertLessEqual(len(item["loc"]), 28)

        # Verify strict JSON serializability
        encoded = json.dumps(dev, ensure_ascii=False)
        self.assertIn("Datça", encoded)

        studio = mgr.get_studio_payload(limit=25, now_ts=ref_ts)
        self.assertEqual(studio["cnt"], 2)
        self.assertEqual(len(studio["items"]), 2)
        s0 = studio["items"][0]
        self.assertEqual(
            set(s0.keys()),
            {"m", "loc", "full_loc", "dep", "t", "dt", "ago", "lat", "lon", "src"},
        )
        self.assertEqual(s0["full_loc"], "Ege Denizi - [144.13 km] Datça (Muğla)")
        self.assertEqual(s0["src"], "afad")

    def test_non_blocking_poll_configure_and_callback(self) -> None:
        gate = threading.Event()
        updated_ev = threading.Event()
        calls = {"n": 0}

        def slow_http(url: str, timeout: float):
            calls["n"] += 1
            gate.wait(timeout=3.0)
            return SAMPLE_AFAD_JSON

        mgr = qm.QuakeManager(min_mag=3.5, poll_sec=60.0, sources=("afad",), http_get=slow_http)
        mgr.set_on_update(updated_ev.set)

        # poll_if_needed must return immediately while HTTP call is blocked
        t0 = time.monotonic()
        started = mgr.poll_if_needed()
        elapsed = time.monotonic() - t0
        self.assertTrue(started)
        self.assertLess(elapsed, 0.25)

        # Second poll while in flight returns False
        self.assertFalse(mgr.poll_if_needed())

        # Release HTTP gate and await callback
        gate.set()
        self.assertTrue(updated_ev.wait(timeout=2.0))
        self.assertTrue(mgr.get_device_payload()["ok"])
        self.assertEqual(mgr.get_device_payload()["cnt"], 2)

        # Within poll_sec, poll_if_needed should not re-fetch
        self.assertFalse(mgr.poll_if_needed())

        # configure() with new threshold resets cache and triggers background refresh
        updated_ev.clear()
        clamped = mgr.configure(4.5)
        self.assertEqual(clamped, 4.5)
        self.assertTrue(updated_ev.wait(timeout=2.0))
        dev_after = mgr.get_device_payload()
        self.assertEqual(dev_after["min"], 4.5)
        self.assertEqual(dev_after["cnt"], 1)  # Only M4.8 passes >= 4.5
        self.assertEqual(dev_after["items"][0]["m"], 4.8)

        # force_refresh triggers immediate background update even within poll_sec
        prev_calls = calls["n"]
        updated_ev.clear()
        mgr.force_refresh()
        self.assertTrue(updated_ev.wait(timeout=2.0))
        self.assertGreater(calls["n"], prev_calls)


class QuakeManagerLiveSmokeTests(unittest.TestCase):
    """Live network smoke tests against real official earthquake endpoints."""

    def test_live_default_manager_refresh(self) -> None:
        mgr = qm.QuakeManager(min_mag=qm.DEFAULT_MIN_MAG, timeout_sec=12.0)
        ok = mgr.refresh_sync()
        self.assertTrue(ok, f"Live refresh failed: {mgr.get_device_payload()}")

        dev = mgr.get_device_payload(limit=8)
        self.assertTrue(dev["ok"])
        self.assertIn(dev["src"], ("afad", "kandilli", "usgs"))
        self.assertEqual(dev["min"], 3.5)
        self.assertRegex(dev["upd"], r"^\d{2}:\d{2}$")

        for item in dev["items"]:
            self.assertGreaterEqual(item["m"], 3.5)
            self.assertLessEqual(len(item["loc"]), 28)
            self.assertRegex(item["t"], r"^\d{2}:\d{2}$")
            self.assertRegex(item["dt"], r"^\d{2}\.\d{2} \d{2}:\d{2}$")

        studio = mgr.get_studio_payload(limit=25)
        self.assertEqual(studio["cnt"], dev["cnt"])
        for item in studio["items"]:
            self.assertGreaterEqual(item["m"], 3.5)
            self.assertTrue(bool(item["full_loc"]))
            self.assertIn(item["src"], ("afad", "kandilli", "usgs"))

    def test_live_each_official_source_individually(self) -> None:
        for src in ("afad", "kandilli", "usgs"):
            with self.subTest(source=src):
                mgr = qm.QuakeManager(min_mag=3.5, sources=(src,), timeout_sec=12.0)
                ok = mgr.refresh_sync()
                self.assertTrue(ok, f"Live source {src} failed: {mgr.get_device_payload()}")
                dev = mgr.get_device_payload(limit=5)
                self.assertEqual(dev["src"], qm.canonical_source_name(src))
                for item in dev["items"]:
                    self.assertGreaterEqual(item["m"], 3.5)


if __name__ == "__main__":
    unittest.main(verbosity=2)
