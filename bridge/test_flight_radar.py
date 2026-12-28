"""Unit tests (mocked) and live API smoke tests for bridge/flight_radar.py."""
from __future__ import annotations

import json
import sys
import threading
import time
import unittest
from pathlib import Path

BRIDGE_DIR = Path(__file__).resolve().parent
if str(BRIDGE_DIR) not in sys.path:
    sys.path.insert(0, str(BRIDGE_DIR))

import flight_radar as fr


class FlightRadarUnitTests(unittest.TestCase):
    def test_default_config_and_validation(self) -> None:
        cfg = fr.normalize_radar_config(None)
        self.assertEqual(cfg["label"], "Istanbul")
        self.assertEqual(cfg["zoom"], 9)
        self.assertLess(cfg["lat_min"], cfg["lat_max"])
        self.assertLess(cfg["lon_min"], cfg["lon_max"])

        # Swapped bounds should be normalized so lat_min < lat_max and lon_min < lon_max
        swapped = fr.normalize_radar_config({
            "lat_min": 42.0,
            "lat_max": 40.0,
            "lon_min": 31.0,
            "lon_max": 28.0,
            "zoom": 99,
            "label": "   Very Long Region Name Exceeding Limit   ",
        })
        self.assertEqual(swapped["lat_min"], 40.0)
        self.assertEqual(swapped["lat_max"], 42.0)
        self.assertEqual(swapped["lon_min"], 28.0)
        self.assertEqual(swapped["lon_max"], 31.0)
        self.assertEqual(swapped["center_lat"], 41.0)
        self.assertEqual(swapped["center_lon"], 29.5)
        self.assertEqual(swapped["zoom"], 15)
        self.assertLessEqual(len(swapped["label"]), 20)

        # Degenerate bounds fall back to base
        degen = fr.normalize_radar_config({
            "lat_min": 41.0,
            "lat_max": 41.0,
            "lon_min": 29.0,
            "lon_max": 29.0,
        })
        self.assertEqual(degen["lat_min"], fr.DEFAULT_RADAR_CONFIG["lat_min"])
        self.assertEqual(degen["lat_max"], fr.DEFAULT_RADAR_CONFIG["lat_max"])
        self.assertEqual(degen["lon_min"], fr.DEFAULT_RADAR_CONFIG["lon_min"])
        self.assertEqual(degen["lon_max"], fr.DEFAULT_RADAR_CONFIG["lon_max"])

    def test_parse_fr24(self) -> None:
        cfg = fr.normalize_radar_config(None)
        mock_data = {
            "full_count": 2,
            "version": 4,
            "abc123": [
                "4BC848", 41.0082, 28.9784, 204, 15300, 358, "", "F-IST1",
                "A21N", "TC-RBH", 1700000000, "IST", "LHR", "TK1985",
                0, 1800, "THY1985", 0, "THY",
            ],
            "on_ground": [
                "4BC999", 41.26, 28.74, 90, 0, 12, "", "F-IST1",
                "B738", "TC-JYZ", 1700000000, "IST", "ESB", "TK2100",
                1, 0, "THY2100", 0, "THY",
            ],
            "out_of_bounds": [
                "111111", 51.5, -0.1, 180, 35000, 450, "", "F-LHR1",
                "A388", "G-XLEA", 1700000000, "LHR", "JFK", "BA117",
                0, 0, "BAW117", 0, "BAW",
            ],
        }
        planes = fr.parse_fr24(mock_data, cfg)
        self.assertEqual(len(planes), 1)
        p = planes[0]
        self.assertEqual(p["callsign"], "THY1985")
        self.assertEqual(p["flight"], "TK1985")
        self.assertEqual(p["reg"], "TC-RBH")
        self.assertEqual(p["type"], "A21N")
        self.assertEqual(p["orig"], "IST")
        self.assertEqual(p["dest"], "LHR")
        self.assertEqual(p["alt"], 15300)
        self.assertEqual(p["spd"], 358)
        self.assertEqual(p["hdg"], 204)

    def test_parse_readsb_v2(self) -> None:
        cfg = fr.normalize_radar_config(None)
        mock_data = {
            "ac": [
                {
                    "hex": "89618a",
                    "flight": "UAE1J   ",
                    "r": "A6-EEK",
                    "t": "A388",
                    "alt_baro": 39000,
                    "gs": 532.4,
                    "track": 129.6,
                    "lat": 41.14,
                    "lon": 28.76,
                    "baro_rate": -512,
                },
                {
                    "hex": "4bc001",
                    "flight": "THY001",
                    "alt_baro": "ground",
                    "lat": 41.25,
                    "lon": 28.74,
                },
                {
                    "hex": "4bc002",
                    "r": "TC-ABC",
                    "t": "B738",
                    "alt_geom": 22000,
                    "tas": 410.0,
                    "true_heading": 359.7,
                    "lat": 40.90,
                    "lon": 29.10,
                },
                {
                    "hex": "999999",
                    "lat": 35.0,
                    "lon": 29.0,
                    "alt_baro": 30000,
                },
            ]
        }
        planes = fr.parse_readsb_v2(mock_data, cfg)
        self.assertEqual(len(planes), 2)
        self.assertEqual(planes[0]["callsign"], "UAE1J")
        self.assertEqual(planes[0]["reg"], "A6-EEK")
        self.assertEqual(planes[0]["type"], "A388")
        self.assertEqual(planes[0]["alt"], 39000)
        self.assertEqual(planes[0]["spd"], 532)
        self.assertEqual(planes[0]["hdg"], 130)
        self.assertEqual(planes[1]["callsign"], "TC-ABC")
        self.assertEqual(planes[1]["alt"], 22000)
        self.assertEqual(planes[1]["hdg"], 0)  # 360 % 360 == 0

    def test_parse_opensky(self) -> None:
        cfg = fr.normalize_radar_config(None)
        mock_data = {
            "time": 1700000000,
            "states": [
                [
                    "4bc848", "PGT628  ", "Turkey", 1700000000, 1700000000,
                    29.1688, 40.8435, 3048.0, False, 100.0, 216.87, 5.0,
                    None, 3100.0, "2365", False, 0,
                ],
                [
                    "4bc849", "GND01   ", "Turkey", 1700000000, 1700000000,
                    28.80, 41.20, 0.0, True, 5.0, 90.0, 0.0,
                    None, 0.0, "1000", False, 0,
                ],
            ],
        }
        planes = fr.parse_opensky(mock_data, cfg)
        self.assertEqual(len(planes), 1)
        p = planes[0]
        self.assertEqual(p["callsign"], "PGT628")
        self.assertEqual(p["alt"], 10000)  # 3048m == 10000ft
        self.assertEqual(p["spd"], 194)    # 100 m/s ~= 194.38 kt
        self.assertEqual(p["hdg"], 217)

        # states=None should return [] cleanly
        self.assertEqual(fr.parse_opensky({"time": 1, "states": None}, cfg), [])

    def test_projection_and_ranking(self) -> None:
        cfg = fr.normalize_radar_config({
            "lat_min": 40.0,
            "lat_max": 42.0,
            "lon_min": 28.0,
            "lon_max": 30.0,
            "center_lat": 41.0,
            "center_lon": 29.0,
            "label": "Marmara",
        })
        self.assertEqual(fr._project_xy(42.0, 28.0, cfg), (0, 0))
        self.assertEqual(fr._project_xy(40.0, 30.0, cfg), (1000, 1000))
        self.assertEqual(fr._project_xy(41.0, 29.0, cfg), (500, 500))

        planes = [
            {
                "id": "EDGE", "callsign": "", "flight": "", "reg": "", "type": "",
                "orig": "", "dest": "", "lat": 40.05, "lon": 28.05,
                "hdg": 0, "alt": 35000, "spd": 450, "vspd": 0,
            },
            {
                "id": "MID_RICH", "callsign": "THY1", "flight": "TK1", "reg": "TC-LGA",
                "type": "A359", "orig": "IST", "dest": "JFK",
                "lat": 41.02, "lon": 29.01, "hdg": 310, "alt": 32000, "spd": 480, "vspd": 0,
            },
            {
                "id": "EDGE_RICH", "callsign": "DLH1", "flight": "LH1", "reg": "D-ABCD",
                "type": "A320", "orig": "FRA", "dest": "IST",
                "lat": 41.95, "lon": 28.10, "hdg": 120, "alt": 28000, "spd": 410, "vspd": 0,
            },
        ]
        ranked = fr._rank_planes(planes, cfg)
        self.assertEqual(ranked[0]["id"], "MID_RICH")
        self.assertEqual(ranked[-1]["id"], "EDGE")

    def test_fallback_chain_order(self) -> None:
        calls: list[str] = []

        def fake_http_opensky(url: str, timeout: float):
            calls.append(url)
            if "flightradar24" in url:
                raise RuntimeError("fr24 timeout")
            if "adsb.lol" in url:
                raise RuntimeError("adsb.lol 503")
            if "opensky-network" in url:
                return {
                    "time": 1700000000,
                    "states": [[
                        "4bc123", "THY77   ", "Turkey", 0, 0,
                        28.98, 41.01, 6096.0, False, 200.0, 90.0, 0.0,
                    ]],
                }
            raise AssertionError("Should not reach airplanes.live when opensky succeeds")

        mgr = fr.FlightRadarManager(http_get_json=fake_http_opensky)
        self.assertTrue(mgr.refresh_sync())
        dev = mgr.get_device_payload()
        self.assertTrue(dev["ok"])
        self.assertEqual(dev["src"], "opensky")
        self.assertEqual(dev["cnt"], 1)
        self.assertEqual(dev["p"][0]["cs"], "THY77")
        self.assertEqual(len(calls), 3)

        # Now fail all sources
        def fake_all_fail(url: str, timeout: float):
            raise RuntimeError("network down")

        mgr_fail = fr.FlightRadarManager(http_get_json=fake_all_fail)
        self.assertFalse(mgr_fail.refresh_sync())
        dev_fail = mgr_fail.get_device_payload()
        self.assertFalse(dev_fail["ok"])
        self.assertEqual(dev_fail["cnt"], 0)
        self.assertTrue(bool(dev_fail["err"]))

    def test_non_blocking_poll_configure_and_force_refresh(self) -> None:
        gate = threading.Event()
        fetch_count = {"n": 0}

        def slow_http(url: str, timeout: float):
            fetch_count["n"] += 1
            gate.wait(timeout=2.0)
            if "flightradar24" in url:
                # Return a plane inside whichever bounding box was requested
                q = url.split("bounds=")[1].split("&")[0]
                lat_max, lat_min, lon_min, lon_max = [float(x) for x in q.split(",")]
                c_lat = (lat_min + lat_max) / 2.0
                c_lon = (lon_min + lon_max) / 2.0
                return {
                    "p1": [
                        "4BC111", c_lat, c_lon, 45, 25000, 420, "", "F-TEST",
                        "B738", "TC-TST", 1700000000, "IST", "AMS", "TK1951",
                        0, 0, "THY1951", 0, "THY",
                    ]
                }
            raise RuntimeError("unused")

        mgr = fr.FlightRadarManager(poll_sec=60.0, http_get_json=slow_http)
        t0 = time.monotonic()
        started = mgr.poll_if_needed()
        elapsed = time.monotonic() - t0
        self.assertTrue(started)
        self.assertLess(elapsed, 0.1, "poll_if_needed must never block caller")

        # Release fetch and wait briefly for background worker
        gate.set()
        for _ in range(50):
            if mgr.get_device_payload()["ok"]:
                break
            time.sleep(0.02)

        dev = mgr.get_device_payload(max_planes=16)
        self.assertTrue(dev["ok"])
        self.assertEqual(dev["src"], "fr24")
        self.assertEqual(dev["cnt"], 1)
        self.assertEqual(dev["p"][0]["cs"], "THY1951")
        self.assertEqual(dev["p"][0]["t"], "B738")
        self.assertEqual(dev["p"][0]["o"], "IST")
        self.assertEqual(dev["p"][0]["d"], "AMS")

        studio = mgr.get_studio_payload(max_planes=80)
        self.assertTrue(studio["ok"])
        self.assertEqual(studio["source"], "fr24")
        self.assertEqual(studio["count"], 1)
        self.assertEqual(studio["label"], "Istanbul")
        self.assertIn("bounds", studio)
        self.assertEqual(studio["planes"][0]["reg"], "TC-TST")

        # Within poll_sec window, poll_if_needed does not launch again
        self.assertFalse(mgr.poll_if_needed())

        # Reconfiguring bounding box resets cache and triggers background refresh
        gate.clear()
        mgr.configure({
            "lat_min": 39.4,
            "lat_max": 40.4,
            "lon_min": 32.0,
            "lon_max": 33.6,
            "zoom": 9,
            "label": "Ankara",
        })
        dev_reset = mgr.get_device_payload()
        self.assertFalse(dev_reset["ok"])
        self.assertEqual(dev_reset["cnt"], 0)
        self.assertEqual(dev_reset["lbl"], "Ankara")

        gate.set()
        for _ in range(50):
            if mgr.get_device_payload()["ok"]:
                break
            time.sleep(0.02)
        dev_ank = mgr.get_device_payload()
        self.assertTrue(dev_ank["ok"])
        self.assertEqual(dev_ank["lbl"], "Ankara")
        self.assertEqual(dev_ank["p"][0]["x"], 500)
        self.assertEqual(dev_ank["p"][0]["y"], 500)

        # force_refresh triggers a new fetch immediately even inside poll_sec
        before = fetch_count["n"]
        mgr.force_refresh()
        for _ in range(50):
            if fetch_count["n"] > before:
                break
            time.sleep(0.02)
        self.assertGreater(fetch_count["n"], before)


class FlightRadarLiveSmokeTests(unittest.TestCase):
    def test_live_istanbul_smoke(self) -> None:
        mgr = fr.FlightRadarManager()
        ok = mgr.refresh_sync()
        dev = mgr.get_device_payload(max_planes=16)
        studio = mgr.get_studio_payload(max_planes=80)

        self.assertTrue(ok, f"Live radar fetch failed across all sources: {dev['err']}")
        self.assertTrue(dev["ok"])
        self.assertIn(dev["src"], ("fr24", "adsb.lol", "opensky", "airplanes.live"))
        self.assertEqual(dev["lbl"], "Istanbul")
        self.assertEqual(len(dev["b"]), 4)
        self.assertRegex(dev["upd"], r"^\d{2}:\d{2}$")
        self.assertLessEqual(len(dev["p"]), 16)

        # Verify JSON compactness and per-plane field bounds
        encoded = json.dumps(dev, separators=(",", ":"))
        self.assertLess(len(encoded), 4096)
        for p in dev["p"]:
            self.assertLessEqual(len(p["cs"]), 8)
            self.assertGreaterEqual(p["x"], 0)
            self.assertLessEqual(p["x"], 1000)
            self.assertGreaterEqual(p["y"], 0)
            self.assertLessEqual(p["y"], 1000)
            self.assertGreaterEqual(p["h"], 0)
            self.assertLess(p["h"], 360)
            self.assertGreaterEqual(p["a"], 0)
            self.assertGreaterEqual(p["s"], 0)
            self.assertLessEqual(len(p["t"]), 6)
            self.assertLessEqual(len(p["o"]), 4)
            self.assertLessEqual(len(p["d"]), 4)

        self.assertEqual(studio["source"], dev["src"])
        self.assertEqual(studio["count"], dev["cnt"])
        for sp in studio["planes"]:
            self.assertIn("lat", sp)
            self.assertIn("lon", sp)
            self.assertIn("reg", sp)
            self.assertIn("callsign", sp)
            self.assertIn("orig", sp)
            self.assertIn("dest", sp)


if __name__ == "__main__":
    unittest.main(verbosity=2)
