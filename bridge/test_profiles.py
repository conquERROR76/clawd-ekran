"""Profile storage, normalization and recovery without touching real user settings."""
import copy
import unittest
from pathlib import Path
from unittest.mock import Mock
from pad_profiles import Profiles, snapshot
from user_config import normalize_config


class ProfileTests(unittest.TestCase):
    def setUp(self):
        self.store = Profiles(Path("unused.json"))
        self.items = {}
        self.store._read = lambda: copy.deepcopy(self.items)
        self.store._write = lambda data: self.items.update(copy.deepcopy(data))
        self.before = normalize_config({"telegram_setup_status":"declined","voice_setup":True})
        self.user = Mock()
        self.user.get_copy.side_effect = lambda: copy.deepcopy(self.before)
        self.user.update.side_effect = lambda c: normalize_config(c)

    def test_full_round_trip(self):
        cfg = copy.deepcopy(self.before)
        cfg["screens"].reverse()
        cfg["screens"][1]["enabled"] = False
        cfg.update(start_screen="forecast", custom_signs=[{"title":"Çekimde","sub":"Sonra gel"}],
                   sign_mode=15, hidden_signs=[1,3], weather2={"city":"İzmir","lat":38,"lon":27})
        cfg["frame"].update(folder="D:/Kareler",seconds=23)
        cfg["sports"].update(team_id="23",team_name="Deneme")
        cfg["voice_dir"]="D:/Fikir"
        cfg["token"]="not-for-export"
        key = self.store.save("Akşam",cfg)
        exported = self.store.export(key)["config"]
        self.assertNotIn("token",exported)
        self.assertNotIn("telegram_setup_status",exported)
        self.assertNotIn("voice_setup",exported)
        self.assertEqual(self.store.list()[0]["signs"],14)
        self.assertEqual(self.store.apply(key,self.user),normalize_config(cfg))
        self.assertEqual(self.store.apply("previous",self.user),self.before)

    def test_update_is_explicit(self):
        key = self.store.save("İş", self.before)
        with self.assertRaises(ValueError):
            self.store.save("İş", self.before)
        self.store.save("Masa",self.before,key)
        self.assertEqual(len(self.store.list()),1)
        self.assertEqual(self.store.list()[0]["name"],"Masa")

    def test_hidden_and_disabled(self):
        cfg=copy.deepcopy(self.before)
        cfg["screens"][0]["enabled"]=False
        cfg["hidden_signs"]=list(range(15))
        normalized=snapshot(cfg)
        self.assertEqual(normalized["start_screen"],"dash")
        self.assertNotIn(normalized["sign_mode"],normalized["hidden_signs"])

    def test_bad_file(self):
        with self.assertRaises(ValueError):
            self.store.save("Bozuk",{"screens":[]})
        self.assertFalse(self.items)

    def test_recovery_tracks_physical_screen(self):
        key=self.store.save("Oyun",self.before)
        self.store.current="frame"
        self.store.sign=9
        self.store.apply(key,self.user)
        recovery=self.store.export("previous")["config"]
        self.assertEqual((recovery["start_screen"],recovery["sign_mode"]),("frame",9))
