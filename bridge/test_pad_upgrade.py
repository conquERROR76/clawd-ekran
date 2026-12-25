import unittest
from pathlib import Path
from unittest.mock import Mock, patch
from PIL import Image
import pad_media
from user_config import normalize_config


class UpgradeTests(unittest.TestCase):
    def test_migration(self):
        old = {"screens":[{"id":"market","enabled":False},{"id":"voice"},{"id":"music"}],
               "voice_dir":"D:/Ideas", "weather":{"city":"Ankara","lat":39.9,"lon":32.9}}
        c = normalize_config(old)
        order = [s["id"] for s in c["screens"]]
        self.assertEqual(order[:7], ["market","forecast","voice","assistant","music","radio","frame"])
        self.assertEqual(len(order), len(set(order)))
        self.assertFalse(c["screens"][0]["enabled"])
        self.assertEqual(c["voice_dir"], old["voice_dir"])
        self.assertEqual(c["weather"]["city"], "Ankara")
        self.assertEqual(c["led"]["mode"], "off")
        self.assertEqual(normalize_config(c)["screens"], c["screens"])

    def test_settings(self):
        c = normalize_config({"weather2":{"city":"İzmir","lat":38,"lon":27},
                              "frame":{"seconds":0,"recursive":True}})
        self.assertEqual(c["frame"]["seconds"], 2)
        self.assertEqual(c["weather2"]["city"], "İzmir")
        self.assertIsNone(normalize_config({"weather2":{"lat":95,"lon":0,"city":"a"}})["weather2"])

    def test_photo(self):
        cfg = normalize_config({})["frame"]
        cfg.update(folder=str(Path(__file__).resolve().parents[1] / "docs" / "images"),kind="photo",ext=".PNG")
        files = pad_media.playlist(cfg)
        self.assertTrue(files)
        for fit in ("cover","contain"):
            im = pad_media.photo(files[0],fit)
            self.assertEqual(im.size,(320,240))
            self.assertLess(len(pad_media.encode(im)),18001)
        cfg["kind"]="video"
        self.assertFalse(pad_media.playlist(cfg))

    @patch("pad_media.gemini_active",return_value=True)
    @patch("pad_media.find_app",side_effect=lambda name,rel:name)
    @patch("pad_media.subprocess.check_output",return_value=b"handy.exe")
    @patch("pad_media.subprocess.Popen")
    def test_assistant(self,launch,*_):
        a=pad_media.Assistant(Mock(),Mock())
        a.toggle()
        self.assertTrue(a.listening)
        a.toggle()
        self.assertFalse(a.listening)
        self.assertEqual(launch.call_args_list[0].args[0][-1],"https://gemini.google.com/app")
        self.assertEqual(launch.call_count,3)


if __name__ == "__main__":
    unittest.main()
