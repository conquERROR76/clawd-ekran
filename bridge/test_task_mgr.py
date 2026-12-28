"""Run with python -B bridge/test_task_mgr.py on Windows."""
import time
import unittest
from unittest.mock import patch

if __package__:
    from . import task_mgr as tm
else:
    import task_mgr as tm


class TaskManagerTests(unittest.TestCase):
    def test_peak_dominant(self):
        cases = [(100, 0), (1, 100), (60, 60), (80, 5)]
        self.assertEqual([tm._score(*pair) for pair in cases], [100, 100.15, 69, 80.75])
        self.assertEqual(sorted(cases, key=lambda p: -tm._score(*p)),
                         [(1, 100), (100, 0), (80, 5), (60, 60)])
        self.assertEqual([tm._dominant(*pair) for pair in cases], ["cpu", "ram", "both", "cpu"])
        self.assertEqual(tm._dominant(15, 25), "both")
        self.assertEqual(tm._dominant(14, 15), "ram")

    @patch.object(tm.os, "cpu_count", return_value=4)
    def test_group_delta_and_ema(self, _):
        monitor = tm.TaskManagerMonitor()

        def sample(now, ticks, created=1):
            workers = [tm._Process(8, created, "Chrome.EXE", ticks, 100 * tm._MIB),
                       tm._Process(9, created, "chrome.exe", ticks, 200 * tm._MIB)]
            return monitor._sample(workers, now, 1000 * tm._MIB, 0)["apps"]

        self.assertEqual(sample(0, 123)[0]["c"], 0)
        self.assertEqual(sample(2, 20_000_123), [
            dict(n="Chrome", exe="chrome.exe", c=50, r=30, mb=300, sc=54.5, d="cpu", k=2)])
        self.assertEqual(sample(4, 20_000_123)[0]["c"], 22.5)
        self.assertEqual(sample(6, 80_000_000, created=2)[0]["c"], 10.1)

    def test_live_windows(self):
        monitor = tm.TaskManagerMonitor()
        initial = tm.get_cpu_freq_ghz()
        first = monitor.snapshot(1)
        self.assertEqual(len(first["apps"]), 1)
        with patch.object(monitor, "_processes", side_effect=AssertionError("cache miss")):
            self.assertEqual(len(monitor.snapshot()["apps"]), 8)
            self.assertEqual(monitor.snapshot(0)["apps"], [])
        time.sleep(1.05)
        middle = tm.get_cpu_freq_ghz()
        time.sleep(1.05)
        start = time.perf_counter()
        result = monitor.snapshot(5)
        ms = (time.perf_counter() - start) * 1000
        last = tm.get_cpu_freq_ghz()
        print(f"GHz: {initial}, {middle}, {last}. Poll: {ms:.2f} ms")
        print(result)
        self.assertTrue(all(0 < value < 15 for value in (initial, middle, last)))
        self.assertGreater(result["ram_total_gb"], result["ram_avail_gb"])
        rows = result["apps"]
        self.assertEqual(len(rows), 5)
        self.assertEqual(len({r["exe"] for r in rows}), 5)
        self.assertGreaterEqual(result["total_procs"], sum(r["k"] for r in rows))
        self.assertEqual(rows, sorted(rows, key=lambda r: -r["sc"]))
        for row in rows:
            self.assertTrue(0 <= row["c"] <= 100 and 0 <= row["r"] <= 100)
            self.assertLessEqual(len(row["n"]), 14)
            self.assertNotIn(row["exe"].removesuffix(".exe"), tm._SKIP)


if __name__ == "__main__":
    unittest.main(verbosity=2)

