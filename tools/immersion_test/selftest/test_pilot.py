import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import pilot_coverage
import pilot_timing
import scope_pilot
import scope_route


class Pilot(unittest.TestCase):
    def test_intervals(self):
        for values, expected in [
            ([1] * 6, "within"),
            ([3] * 6, "regression"),
            ([0, 4] * 3, "inconclusive"),
        ]:
            self.assertEqual(pilot_timing.interval(values, 2)["status"], expected)
        for values in [[1] * 5, [float("nan")] * 6]:
            with self.assertRaises(ValueError):
                pilot_timing.interval(values, 2)

    def test_coverage(self):
        report = {
            "ticks": 4,
            "segments": ["", "pan", "pan", "pan"],
            "matched": [0, 2],
            "invalid": {"1": "capture", "3": "pose_or_state"},
            "events": {"3": ["transition"]},
            "transitions": [[1], [2]],
            "position_delta": [0, 0, 0, 0.2],
            "metrics": {"2": {"edge": [5, 20, 0]}},
            "capture": [{"missing": [1], "longest_gap_ms": 42}],
        }
        result = pilot_coverage.summarize(report)
        self.assertEqual(result["unmatched_transition_window"], [1, 3])
        self.assertEqual(result["segments"]["pan"]["flagged"], 1)
        self.assertEqual(result["segments"]["pan"]["matched"], 1)
        self.assertEqual(result["max_mean_and_patch"]["edge"], [5, 20])
        for bad in ([0], [0, 2, 2], [0, 1, 2]):
            with self.assertRaises(ValueError):
                pilot_coverage.summarize({**report, "matched": bad})

    def test_pilot(self):
        pairs = {}
        for suffix, host, _, _ in scope_pilot.CASES.values():
            scope = suffix if host == suffix else "wpn_addon_scope_" + suffix
            pairs[scope] = {
                "scope": scope,
                "host": host,
                "runtime_host": host,
                "enabled_hint": "false" if suffix == "eotech" else "true",
            }
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "pilot"
            data = {"pairs": list(pairs.values())}
            scope_pilot.generate(data, out)
            for name, count in [
                ("range", 2101),
                ("walk", 1351),
                ("shadow", 1351),
                ("special", 951),
                ("interior", 951),
                ("window", 951),
                ("control", 951),
            ]:
                script = (out / (name + ".imr")).read_text()
                self.assertIn(
                    "settle 10500" if name == "window" else "settle 8000", script
                )
                self.assertEqual(len(scope_route.schedule(script)), count)
                self.assertEqual("dry control" in script, name == "control")
            with self.assertRaises(FileExistsError):
                scope_pilot.generate(data, out)
