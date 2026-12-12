import csv
from pathlib import Path
import tempfile
import subprocess
import sys
import unittest

from audit import audit, timing_summary, HEADER


def zone(name, start, end):
    return [name, "source", str(start), str(end - start)]


def scene(prefix, start):
    return [zone(prefix + "rr_gpu_" + name, start + offset, start + offset + 2)
            for name, offset in (("gbuffer", 1), ("lights", 4), ("combine", 7))]


class AuditTests(unittest.TestCase):
    def run_audit(self, rows, timings=False):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "trace.csv"
            with path.open("w", newline="", encoding="utf-8") as stream:
                writer = csv.writer(stream)
                writer.writerow(HEADER)
                writer.writerows(rows)
            return audit(path, timings=timings)

    def base(self):
        return ([zone("Render", 0, 10)] + scene("", 0)
                + [zone("pip_render", 20, 30), zone("Render", 20, 30)] + scene("pip_", 20))

    def test_equal_edges_and_unsorted_rows(self):
        self.assertEqual(self.run_audit(list(reversed(self.base()))), (1, 1, 0))

    def test_startup_missing_lights(self):
        rows = self.base()
        rows = [r for r in rows if r[0] != "rr_gpu_lights"]
        self.assertEqual(self.run_audit(rows), (0, 1, 1))
        rows += [zone("Render", 40, 50)] + [r for r in scene("", 40) if r[0] != "rr_gpu_lights"]
        with self.assertRaises(ValueError):
            self.run_audit(rows)

    def test_missing_lights_without_pip_is_not_before_first_pip(self):
        with self.assertRaises(ValueError):
            self.run_audit([zone("Render", 0, 10)] + [r for r in scene("", 0) if r[0] != "rr_gpu_lights"])

    def test_timing_populations_incomplete_and_unordered(self):
        rows = [zone("Render", 0, 10_000_000)] + [r for r in scene("", 0) if r[0] != "rr_gpu_lights"]
        rows += [zone("Render", 20_000_000, 30_000_000),
                 zone("rr_gpu_gbuffer", 21_000_000, 22_000_000),
                 zone("rr_gpu_lights", 24_000_000, 25_000_000),
                 zone("rr_gpu_combine", 26_000_000, 27_000_000)]
        rows += [zone("pip_render", 40_000_000, 60_000_000), zone("Render", 40_000_000, 60_000_000),
                 zone("pip_rr_gpu_gbuffer", 41_000_000, 42_000_000),
                 zone("pip_rr_gpu_lights", 42_000_000, 43_000_000),
                 zone("pip_rr_gpu_combine", 44_000_000, 45_000_000)]
        counts, samples = self.run_audit(list(reversed(rows)), timings=True)
        self.assertEqual(counts, (1, 1, 1))
        main, pip = timing_summary(samples["main"]), timing_summary(samples["PiP"])
        self.assertEqual(main["render_ms"], (10, 10, 10, 10))
        self.assertEqual(main["gap_ms"], (2, 2, 2, 2))
        self.assertEqual(main["gap_share"], 0.2)
        self.assertEqual(pip["render_ms"], (20, 20, 20, 20))
        self.assertEqual(pip["gap_ms"], (0, 0, 0, 0))
        self.assertEqual(pip["gap_share"], 0)

    def test_nearest_rank_and_slowest_ties(self):
        samples = [(i, i * 1_000_000, i * 10_000) for i in range(1, 21)]
        samples += [(21, 20_000_000, 999_000)]
        result = timing_summary(list(reversed(samples)))
        self.assertEqual(result["render_ms"][1:], (11, 20, 20))
        self.assertEqual(result["slow_count"], 2)
        self.assertEqual(result["slow_render_ms"], 20)
        self.assertAlmostEqual(result["slow_gap_ms"], 0.5995)
        # With one slow slot, an equal-duration tie selects the earlier timestamp.
        tie = timing_summary([(2, 10_000_000, 9_000_000), (1, 10_000_000, 1_000_000)])
        self.assertEqual(tie["slow_gap_ms"], 1)
        self.assertIsNone(timing_summary([]))

    def test_cli_optional_timings_and_empty_population(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "trace.csv"
            with path.open("w", newline="", encoding="utf-8") as stream:
                writer = csv.writer(stream)
                writer.writerow(HEADER)
                writer.writerows([zone("Render", 0, 10)] + scene("", 0))
            script = Path(__file__).with_name("audit.py")
            default = subprocess.run([sys.executable, str(script), str(path)], capture_output=True, text=True, check=True)
            timed = subprocess.run([sys.executable, str(script), "--timings", str(path)], capture_output=True, text=True, check=True)
            self.assertEqual(default.stdout.count("\n"), 1)
            self.assertTrue(timed.stdout.startswith(default.stdout))
            self.assertIn("PiP: no complete views", timed.stdout)
            self.assertIn("gap share of aggregate Render time=", timed.stdout)

    def test_invalid_cases(self):
        base = self.base()
        cases = {
            "duplicate": base + [zone("rr_gpu_gbuffer", 1, 3)],
            "orphan": base + [zone("rr_gpu_lights", 50, 52)],
            "mixed": base + [zone("pip_rr_gpu_lights", 4, 6)],
            "no wrapper": [r for r in base if r[0] != "pip_render"],
            "orphan wrapper": base + [zone("pip_render", 40, 50)],
            "overlapping render": base + [zone("Render", 9, 15)],
            "overlapping wrapper": base + [zone("pip_render", 29, 40)],
            "overlapping inner": base + [zone("unknown", 0, 1)],
            "malformed": base + [["Render", "source", "bad", "1"]],
            "bad row": base + [["Render"]],
            "zero duration": base + [zone("Render", 50, 50)],
            "wrapper crosses previous render": base + [zone("pip_render", 9, 19)],
        }
        cases["overlapping inner"] = [r if r[0] != "rr_gpu_lights" else zone("rr_gpu_lights", 2, 5) for r in base]
        cases["wrong order"] = [r if r[0] != "rr_gpu_lights" else zone("rr_gpu_lights", 0, 1) for r in base]
        for name, rows in cases.items():
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.run_audit(rows)


if __name__ == "__main__":
    unittest.main()
