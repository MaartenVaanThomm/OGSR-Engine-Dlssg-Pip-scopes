import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "archive"))
import masks


class Masks(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.name = "calibration__example"
        self.case = {"video": "route", "control": False, "representative": True}
        self.plan = {"cases": {self.name: self.case}}

    def stage(self, launch):
        return masks.reference(self.root, self.plan, self.name, launch)

    def test_offline_never_launches(self):
        with patch.object(masks.matrix, "launch") as launch:
            with self.assertRaisesRegex(ValueError, "Missing reference"):
                self.stage(False)
            launch.assert_not_called()

    def test_control_rejected(self):
        self.case["control"] = True
        with self.assertRaisesRegex(ValueError, "PiP representative"):
            self.stage(True)

    def test_jumps_skip_gaps_and_ignore_confidence(self):
        fits = {1: (0, 0, 0.1), 2: (4, 0, 0.9), 4: (0, 3, 0.2), 5: (4, 0, 0.2)}
        self.assertEqual(masks.jumps(fits), {5: 5.0})

    def test_seal_and_resume(self):
        def fake(plan, script, dest, mode, video):
            self.assertEqual((mode, video), ("A", True))
            (dest / "video").mkdir(parents=True)
            (dest / "video/video.mp4").write_bytes(b"sample")

        with (
            patch.object(masks.matrix, "launch", side_effect=fake) as launch,
            patch.object(
                masks.matrix.shutil,
                "disk_usage",
                return_value=Mock(free=30 * masks.matrix.GIB),
            ),
        ):
            folder = self.stage(True)
            self.assertEqual(self.stage(False), folder)
            self.assertEqual(self.stage(True), folder)
            launch.assert_called_once()
            (folder / "video.mp4").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "Reference changed"):
                self.stage(False)
            with self.assertRaisesRegex(ValueError, "Evidence changed"):
                self.stage(True)
