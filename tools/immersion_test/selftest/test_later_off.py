import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "archive"))
import repeat_ab
import still_probe


class LaterOff(unittest.TestCase):
    def test_require_matched_still(self):
        report = {"matched": [249], "segments": ["still"] * 251}
        with (
            patch.object(still_probe.matrix, "read", return_value=report),
            patch.object(still_probe, "still") as decode,
        ):
            with self.assertRaisesRegex(ValueError, "Unmatched still"):
                still_probe.probe(Path("."), "example", 250)
            decode.assert_not_called()

    def test_later_off_identity_and_resume(self):
        matrix = repeat_ab.matrix
        plan = {
            "cases": {
                "example": {"radius": 57, "representative": True, "control": False}
            }
        }

        def analyze(left, right, dest, radius):
            self.assertEqual(left, base / "repeat/video")
            self.assertEqual(right, base / "candidate/video")
            dest.mkdir()
            return {"capture": [{"mode": "Off"}, {"mode": "On"}], "centers": [{}, {}]}

        video = Mock()
        video.analyze.side_effect = analyze
        with (
            tempfile.TemporaryDirectory() as tmp,
            patch.object(matrix, "verify", return_value={"human": "pending"}),
            patch.object(
                matrix.shutil, "disk_usage", return_value=Mock(free=30 * matrix.GIB)
            ),
            patch.object(
                matrix.pilot_coverage,
                "summarize",
                return_value={"flags": {}, "excluded": {}},
            ),
            patch.object(repeat_ab.screen, "analyzer", return_value=video),
        ):
            root = Path(tmp)
            base = root / "example"
            base.mkdir()
            for key in ["repeat", "candidate"]:
                (base / (key + ".sha256.json")).write_text("original")
            for _ in range(2):
                repeat_ab.compare(root, plan, "example", root / "out")
            video.analyze.assert_called_once()
            (base / "repeat.sha256.json").write_text("changed")
            with self.assertRaisesRegex(ValueError, "Inputs changed"):
                repeat_ab.compare(root, plan, "example", root / "out")
