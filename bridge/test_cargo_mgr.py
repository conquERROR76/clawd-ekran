"""Offline regression tests for ClawdPad parcel tracking."""
import json
import threading
import unittest
from unittest.mock import Mock
from urllib.parse import urlsplit

if __package__:
    from . import cargo_mgr as cargo
else:
    import cargo_mgr as cargo


DETAIL = """
<table><tr><td><label>Gönderi Durumu</label></td><td>Dağıtıma çıktı</td></tr>
<tr><td>Son İşlem Birimi</td><td>İzmir &amp; Merkez</td></tr>
<tr><td>Son Hareket Tarihi</td><td>29.12.2026 11:23:00</td></tr>
<tr><td>Tahmini Teslim Tarihi</td><td>30.12.2026</td></tr></table>
"""


def parcel(code="123", carrier="yurtici", **kwargs):
    return dict(code=code, carrier=carrier, **kwargs)


class CargoTests(unittest.TestCase):
    def test_stages(self):
        for stage, texts in enumerate([
            ["Hazırlanıyor", "Bilgi Alındı", "Sipariş Alındı", "Label created", "Order received"],
            ["Kargoda", "TRANSFER", "ÇIKIŞ ŞUBESİNDE", "Aktarma", "In transit", "Shipped"],
            ["DAĞITIMDA", "Kuryede", "Teslimat Şubesinde", "Out for delivery", "Not delivered"],
            ["TESLİM EDİLDİ", "Delivered", "Teslim edilmiştir"],
        ]):
            for text in texts:
                with self.subTest(text=text):
                    self.assertEqual(cargo.infer_stage(text), stage)

    def test_catalog_and_urls(self):
        self.assertEqual(len({c["id"] for c in cargo.CARGO_CARRIERS}), 12)
        for c in cargo.CARGO_CARRIERS:
            self.assertLessEqual(len(c["short"]), 12)
            self.assertRegex(c["color"], "^#[A-F0-9]{6}$")
            url = cargo.tracking_url(c["id"], "AB/?&+#")
            self.assertEqual(urlsplit(url).scheme, "https")
            self.assertIn("AB%2F%3F%26%2B%23", url)

    def test_normalize(self):
        rows = cargo.normalize_items([
            None, {}, parcel("  "), parcel(" a b ", " ARAS ", id="same", manual_stage=-1),
            parcel("AB", "aras"), parcel("AB", "ups", id="same", manual_stage="2"),
            parcel("A", "missing", manual_stage=4),
        ])
        self.assertEqual([r["carrier"] for r in rows], ["aras", "ups", "genel"])
        self.assertEqual(rows[0]["code"], "ab")
        self.assertEqual([r["manual_stage"] for r in rows], [None, 2, None])
        self.assertEqual(len({r["id"] for r in rows}), 3)

    def test_public_status(self):
        get = Mock(side_effect=[DETAIL, DETAIL.replace("Gönderi Durumu", "Son Durum")
                                .replace("Dağıtıma çıktı", "Teslim edildi")])
        mgr = cargo.CargoManager([parcel(), parcel("456", "aras")], http_get=get)
        mgr.refresh_sync()
        data = mgr.get_device_payload()
        self.assertRegex(data["upd"], r"^\d\d:\d\d$")
        first, second = data["items"]
        self.assertTrue(first["live"])
        self.assertEqual((first["st"], first["loc"], first["time"]),
                         (2, "İzmir & Merkez", "29.12.2026 11:23"))
        self.assertEqual(second["st"], 3)
        self.assertEqual(get.call_count, 2)

    def test_fail_closed(self):
        for reply in ["captcha" + DETAIL, "Cloudflare" + DETAIL, "enable JavaScript" + DETAIL,
                      "Teslim edildi", DETAIL.replace("Dağıtıma çıktı", ""), TimeoutError()]:
            with self.subTest(reply=str(reply)[:20]):
                get = Mock(side_effect=[reply])
                mgr = cargo.CargoManager([parcel(manual_note="Bekliyorum")], http_get=get)
                mgr.refresh_sync()
                row = mgr.get_studio_payload()["items"][0]
                self.assertFalse(row["live"])
                self.assertEqual(row["loc"], "Bekliyorum")
                self.assertTrue(row["url"].endswith("DocId=123"))
                self.assertEqual(get.call_count, 1)

    def test_manual_and_link_only(self):
        items = [parcel(str(i), manual_stage=i, manual_note="Şube") for i in range(4)]
        items += [parcel("ABC", c["id"]) for c in cargo.CARGO_CARRIERS
                  if c["id"] not in ("yurtici", "aras")]
        get = Mock(return_value=DETAIL)
        mgr = cargo.CargoManager(items, http_get=get)
        mgr.refresh_sync()
        get.assert_not_called()
        rows = mgr.get_studio_payload()["items"]
        self.assertTrue(all(not r["live"] for r in rows))
        for i, row in enumerate(rows[:4]):
            self.assertEqual((row["st"], row["manual_stage"], row["loc"]), (i, i, "Şube"))

    def test_payloads(self):
        mgr = cargo.CargoManager([parcel("A" * 30 + str(i), label="Ğ" * 20,
                                         manual_note="Ş" * 48) for i in range(10)])
        device = mgr.get_device_payload()
        self.assertEqual((device["cnt"], len(device["items"])), (10, 8))
        row = device["items"][0]
        self.assertEqual([len(row[k]) for k in ("lbl", "code", "loc")], [18, 24, 26])
        self.assertNotIn("url", row)
        studio = mgr.get_studio_payload()
        self.assertEqual(len(studio["items"]), 10)
        self.assertEqual(len(studio["items"][0]["code"]), 31)
        studio["items"][0]["code"] = ""
        self.assertTrue(mgr.get_studio_payload()["items"][0]["code"])
        json.dumps(device, ensure_ascii=False)

    def test_background_change_during_fetch(self):
        started, release, done = threading.Event(), threading.Event(), threading.Event()

        def slow_get(url, timeout):
            started.set()
            release.wait(2)
            return DETAIL

        get = Mock(side_effect=slow_get)
        mgr = cargo.CargoManager([parcel()], http_get=get)
        mgr.set_on_update(done.set)
        mgr.poll_if_needed()
        self.assertTrue(started.wait(1))
        mgr.force_refresh()
        mgr.configure([parcel("new", manual_stage=1)])
        release.set()
        self.assertTrue(done.wait(1))
        mgr.poll_if_needed()
        row = mgr.get_device_payload()["items"][0]
        self.assertEqual((row["code"], row["st"], row["live"]), ("new", 1, False))
        self.assertEqual(get.call_count, 1)


if __name__ == "__main__":
    unittest.main()
