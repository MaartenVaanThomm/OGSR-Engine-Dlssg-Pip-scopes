import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "archive"))
import review
from review import matrix


class Review(unittest.TestCase):
    def test_flag_phases(self):
        data = {
            "transitions": [[54, 804], [54, 804]],
            "events": dict.fromkeys(["0", "52", "56", "57", "802", "807"]),
        }
        self.assertIn(
            "active 1 · transition ±2 ticks 3 · inactive 2", review.phases(data)
        )
        data["transitions"][1][0] = 55
        self.assertIn("differ", review.phases(data))
        data["transitions"] = [[], []]
        self.assertEqual(review.phases(data), "No PiP transitions")

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.name = "calibration__control__test"
        plan = {
            "exe_sha256": "abcd",
            "cases": {self.name: {"representative": True, "control": True}},
            "unpaired": [],
        }
        matrix.write(self.root / "manifest.json", plan)
        self.queue = {
            "selection": review.selected.selection(plan),
            "manifest_sha256": matrix.sha(self.root / "manifest.json"),
            "cases": {},
        }
        self.folder = self.root / "timing-only" / self.name
        self.folder.mkdir(parents=True)
        self.audit = {
            "exe_sha256": "abcd",
            "fps": {"A": 98, "B": 101},
            "gates": {
                "mean_ms": {
                    "delta_pct": -3,
                    "ci95_pct": [-10, 4],
                    "status": "inconclusive",
                }
            },
            "samples": [{"A": {"mean_ms": 10}, "B": {"mean_ms": 9}}],
        }
        matrix.write(self.folder / "timing.json", self.audit)

    def test_wait_for_queue_confirmation(self):
        self.assertIn("0/1 measured", review.snapshot(self.root))
        self.queue["cases"][self.name] = self.audit
        matrix.write(self.root / "queue.json", self.queue)
        page = review.snapshot(self.root)
        self.assertIn("1/1 measured", page)
        self.assertIn("inconclusive 1", page)
        self.assertIn("Timing only", page)
        self.audit["fps"]["A"] = 999
        matrix.write(self.folder / "timing.json", self.audit)
        with self.assertRaisesRegex(ValueError, "Mismatched timing"):
            review.snapshot(self.root)

    def test_manifest_mismatch(self):
        self.queue["manifest_sha256"] = "wrong"
        matrix.write(self.root / "queue.json", self.queue)
        with self.assertRaisesRegex(ValueError, "manifest differ"):
            review.snapshot(self.root)

    def test_partial_and_changed_screen(self):
        self.assertIsNone(review.visual(self.root, self.folder, "aa", "abcd"))
        (self.folder / "aa").mkdir()
        matrix.write(self.folder / "aa/report.json", {})
        matrix.write(self.folder / "aa.sha256.json", {"report.json": "wrong"})
        with self.assertRaisesRegex(ValueError, "Changed report"):
            review.visual(self.root, self.folder, "aa", "abcd")
