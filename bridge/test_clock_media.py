"""Unit tests for timezone/DST clock logic and universal SMTC + WASAPI media detection."""
from datetime import datetime, timezone
import unittest
from unittest.mock import patch

import pad_clock
from pad_profiles import snapshot
import smtc_spotify as media
from user_config import normalize_config


class ClockTests(unittest.TestCase):
    def test_defaults_are_turkey_no_dst(self):
        cfg = normalize_config({})
        self.assertEqual(cfg["timezone"], "Europe/Istanbul")
        self.assertFalse(cfg["dst_enabled"])

    def test_istanbul_stays_utc3_year_round(self):
        jan = datetime(2026, 1, 15, 12, 0, tzinfo=timezone.utc)
        jul = datetime(2026, 7, 15, 12, 0, tzinfo=timezone.utc)
        for dst in (False, True):
            cfg = {"timezone": "Europe/Istanbul", "dst_enabled": dst}
            self.assertEqual(pad_clock.display_time(cfg, jan).hour, 15)
            self.assertEqual(pad_clock.display_time(cfg, jul).hour, 15)

    def test_dst_toggle_changes_summer_offset(self):
        jul = datetime(2026, 7, 15, 12, 0, tzinfo=timezone.utc)
        berlin_std = pad_clock.display_time({"timezone": "Europe/Berlin", "dst_enabled": False}, jul)
        berlin_dst = pad_clock.display_time({"timezone": "Europe/Berlin", "dst_enabled": True}, jul)
        self.assertEqual(berlin_std.hour, 13)  # UTC+1
        self.assertEqual(berlin_dst.hour, 14)  # UTC+2

        ny_std = pad_clock.display_time({"timezone": "America/New_York", "dst_enabled": False}, jul)
        ny_dst = pad_clock.display_time({"timezone": "America/New_York", "dst_enabled": True}, jul)
        self.assertEqual(ny_std.hour, 7)   # UTC-5
        self.assertEqual(ny_dst.hour, 8)   # UTC-4

    def test_invalid_zone_falls_back_to_istanbul(self):
        cfg = normalize_config({"timezone": "Mars/Olympus", "dst_enabled": "yes"})
        self.assertEqual(cfg["timezone"], "Europe/Istanbul")
        self.assertFalse(cfg["dst_enabled"])

    def test_profile_snapshot_keeps_clock_settings(self):
        cfg = normalize_config({"timezone": "Europe/London", "dst_enabled": True})
        snap = snapshot(cfg)
        self.assertEqual(snap["timezone"], "Europe/London")
        self.assertTrue(snap["dst_enabled"])


class UniversalMediaTests(unittest.TestCase):
    def test_friendly_app_names(self):
        self.assertEqual(media._friendly_app_name("AppleInc.iTunes_nzyj5cx40ttqa!iTunes"), "ITUNES")
        self.assertEqual(media._friendly_app_name("AppleInc.AppleMusicWin_nzyj5cx40ttqa!App"), "APPLE MUSIC")
        self.assertEqual(media._friendly_app_name("vlc.exe"), "VLC")
        self.assertEqual(media._friendly_app_name("foobar2000.exe"), "FOOBAR2000")
        self.assertEqual(media._friendly_app_name("PotPlayerMini64.exe"), "POTPLAYER")
        self.assertEqual(media._friendly_app_name("Spotify.exe"), "SPOTIFY")

    def test_smtc_skips_empty_title_when_better_session_exists(self):
        cands = [
            {"app": "CHROME", "title": "", "artist": "", "playing": True, "is_current": True, "updated_ts": 100.0},
            {"app": "ITUNES", "title": "Bohemian Rhapsody", "artist": "Queen", "playing": True, "is_current": False, "updated_ts": 50.0},
        ]
        chosen = media._choose_smtc_candidate(cands)
        self.assertEqual(chosen["app"], "ITUNES")
        self.assertEqual(chosen["title"], "Bohemian Rhapsody")

    def test_wasapi_selection_and_title_cleaning(self):
        sessions = [
            {"pid": 123, "exe": "iTunes", "peak": 0.25, "window_title": "Starboy - iTunes"},
            {"pid": 456, "exe": "chrome", "peak": 0.05, "window_title": ""},
        ]
        picked = media._select_wasapi_media(sessions)
        self.assertIsNotNone(picked)
        self.assertEqual(picked["app"], "ITUNES")
        self.assertEqual(picked["title"], "Starboy")
        self.assertTrue(picked["playing"])
        self.assertEqual(picked["source"], "wasapi")

    def test_poll_media_prefers_wasapi_over_paused_smtc(self):
        paused_smtc = {"app": "SPOTIFY", "title": "Old Song", "artist": "A", "playing": False, "source": "smtc"}
        active_wasapi = {"app": "ITUNES", "title": "New Song", "artist": "ITUNES", "playing": True, "source": "wasapi"}

        async def _fake_smtc():
            return paused_smtc

        with patch.object(media, "_poll_smtc_async", side_effect=_fake_smtc), \
             patch.object(media, "_poll_wasapi_fallback", return_value=active_wasapi):
            res = media.poll_media()
            self.assertEqual(res["app"], "ITUNES")
            self.assertTrue(res["playing"])

    def test_poll_media_prefers_playing_smtc_over_wasapi(self):
        playing_smtc = {"app": "SPOTIFY", "title": "Live Song", "artist": "B", "playing": True, "source": "smtc"}
        active_wasapi = {"app": "VLC", "title": "Clip", "artist": "VLC", "playing": True, "source": "wasapi"}

        async def _fake_smtc():
            return playing_smtc

        with patch.object(media, "_poll_smtc_async", side_effect=_fake_smtc), \
             patch.object(media, "_poll_wasapi_fallback", return_value=active_wasapi):
            res = media.poll_media()
            self.assertEqual(res["app"], "SPOTIFY")
            self.assertEqual(res["source"], "smtc")


if __name__ == "__main__":
    unittest.main()
