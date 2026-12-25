import unittest
from pathlib import Path
from unittest.mock import Mock, patch
from telegram_mgr import TelegramManager


class ExistingBotTests(unittest.TestCase):
    def setUp(self):
        self.bot = TelegramManager()
        self.bot.config_path = Path("studio-test.json")
        self.bot._shared_path = lambda: Path("shared-test.json")
        self.files = {self.bot._shared_path(): {"token": "dummy", "chat_id": "42"}}
        self.bot._read_json = lambda p: dict(self.files.get(p, {}))
        self.bot._write_config = lambda d: self.files.update({self.bot.config_path: d})
        self.bot._api_call = Mock(side_effect=[{"is_bot": True, "username": "test_bot"}, {"id": 42}])

    @patch.object(Path, "exists", return_value=False)
    def test_shared(self, _):
        status = self.bot.check_existing()
        self.assertTrue(status["configured"])
        self.assertNotIn("token", self.files[self.bot.config_path])
        self.assertNotIn("token", status)
        self.assertEqual([c.args[1] for c in self.bot._api_call.call_args_list], ["getMe", "getChat"])
        self.assertEqual(self.bot.load_credentials(), ("dummy", "42"))
        self.files[self.bot._shared_path()]["chat_id"] = "43"
        self.assertFalse(self.bot.is_configured())

    def test_local_first(self):
        self.files[self.bot.config_path] = {"token": "local", "chat_id": "42"}
        self.bot.check_existing()
        self.assertEqual(self.bot.load_credentials(), ("local", "42"))

    @patch.object(Path, "exists", return_value=False)
    def test_missing(self, _):
        self.files.clear()
        with self.assertRaises(ValueError):
            self.bot.check_existing()
        self.bot._api_call.assert_not_called()

    @patch.object(Path, "exists", return_value=False)
    def test_failure_preserves_settings(self, _):
        self.bot._api_call.side_effect = RuntimeError("dummy")
        with self.assertRaises(ValueError) as err:
            self.bot.check_existing()
        self.assertNotIn("dummy", str(err.exception))
        self.assertNotIn(self.bot.config_path, self.files)
