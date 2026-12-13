import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scope_matrix as matrix


class Matrix(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.dest = self.root / "ref"
        self.case = {"control": False, "radius": None}

    def record(self):
        self.dest.mkdir()
        (self.dest / "video").write_bytes(b"recorded")

    def test_partial_resume_and_tamper(self):
        with patch.object(
            matrix.shutil, "disk_usage", return_value=Mock(free=22 * matrix.GIB)
        ):
            matrix.step(self.dest, self.record)
        self.assertIsNone(matrix.verify(self.root, self.case))
        matrix.step(self.dest, self.fail)
        (self.dest / "video").write_bytes(b"edited")
        with self.assertRaisesRegex(ValueError, "changed"):
            matrix.step(self.dest, self.fail)
        with self.assertRaisesRegex(ValueError, "changed"):
            matrix.verify(self.root, self.case)

    def test_unsealed(self):
        self.record()
        with self.assertRaisesRegex(ValueError, "Unsealed"):
            matrix.step(self.dest, self.fail)

    def test_reserve(self):
        with (
            patch.object(
                matrix.shutil, "disk_usage", return_value=Mock(free=22 * matrix.GIB - 1)
            ),
            self.assertRaises(OSError),
        ):
            matrix.step(self.dest, self.fail)
        self.assertFalse(self.dest.exists())

    def test_missing_evidence(self):
        matrix.write(self.root / "result.json", {})
        with self.assertRaisesRegex(ValueError, "Missing evidence"):
            matrix.verify(self.root, self.case)

    def test_interrupted_schedule(self):
        case = {**self.case, "video": "route", "timing": "still"}
        plan = {
            "cases": {"example": case},
            "orders": list(matrix.pilot_timing.ORDERS),
            "unpaired": ["orphan"],
        }
        calls = []

        def fake_launch(data, script, dest, side, video):
            if len(calls) == 5 and not resume:
                raise TimeoutError("busy")
            calls.append((side, video))
            dest.mkdir()
            (dest / "scenario.imr").write_bytes(script.read_bytes())

        audit = {"fps": {"A": 90, "B": 100}, "gates": {}, "samples": []}
        folder = self.root / "example"
        with (
            patch.object(
                matrix.shutil, "disk_usage", return_value=Mock(free=30 * matrix.GIB)
            ),
            patch.object(matrix, "launch", side_effect=fake_launch),
            patch.object(matrix.pilot_timing, "audit", return_value=audit),
        ):
            resume = False
            with self.assertRaises(TimeoutError):
                matrix.execute(plan, self.root, "example")
            self.assertIsNone(matrix.verify(folder, case))
            resume = True
            matrix.execute(plan, self.root, "example")
        self.assertEqual(
            calls, [(s, True) for s in "AAB"] + [(s, False) for s in "ABBA" * 3]
        )
        self.assertEqual(matrix.verify(folder, case)["visual"], "mask_required")
        matrix.report(self.root, plan)
        self.assertIn("Mask required", (self.root / "index.html").read_text())
        (folder / "result.json").write_text("{}")
        with self.assertRaisesRegex(ValueError, "Changed summary"):
            matrix.verify(folder, case)

    def test_coverage(self):
        pairs = [
            {
                "host": h,
                "scope": "test",
                "runtime_scope": "test",
                "runtime_host": h,
                "enabled_hint": "true",
            }
            for h in ["one", "two"]
        ]
        cases = matrix.cases({"pairs": pairs})
        self.assertEqual(len(cases), 8)
        self.assertEqual(sum(c["representative"] for c in cases.values()), 7)
        self.assertEqual(len(matrix.expected_steps(self.case)), 15)
        self.assertEqual(len(matrix.expected_steps(dict(self.case, control=True))), 17)
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            matrix.cases({"pairs": pairs * 2})
