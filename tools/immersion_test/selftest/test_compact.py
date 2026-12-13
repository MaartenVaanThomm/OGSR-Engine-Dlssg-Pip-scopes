import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "archive"))
import compact


class Compact(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.src = self.root / "recording.mp4"
        self.src.write_bytes(b"source")
        self.out = self.root / "review.mp4"

    def test_refuse_overwrite(self):
        self.out.write_bytes(b"previous")
        with self.assertRaises(ValueError):
            compact.proxy(self.src, self.out)
        self.assertEqual(self.out.read_bytes(), b"previous")

    def test_tag_and_pts_checks(self):
        original = ((2560, 1440), [(0, None), (10000, 1)])
        for changed in [
            ((1280, 720), original[1]),
            (original[0], [(0, None)]),
            (original[0], [(0, None), (10001, 1)]),
            (original[0], [(0, None), (10000, 2)]),
        ]:
            with (
                patch.object(compact.subprocess, "run"),
                patch.object(compact, "timeline", side_effect=[original, changed]),
                self.assertRaisesRegex(ValueError, "timestamps"),
            ):
                compact.proxy(self.src, self.out)

    def test_trace_bundle(self):
        case = self.root / "case"
        case.mkdir()
        (self.root / "manifest.json").write_text('{"cases":{"case":{}}}')
        (case / "trace.csv").write_bytes(b"key,value")
        for suffix in ["avi", "mp4", "png"]:
            (case / ("image." + suffix)).write_bytes(b"media")
        out = self.root / "trace.zip"
        with patch.object(compact.matrix, "verify", return_value={"human": "pending"}):
            result = compact.traces(self.root, "case", out)
            with self.assertRaises(FileExistsError):
                compact.traces(self.root, "case", out)
        self.assertEqual(result["files"], 2)
        with zipfile.ZipFile(out) as z:
            self.assertEqual(z.read("case/trace.csv"), b"key,value")
            self.assertEqual(set(z.namelist()), {"manifest.json", "case/trace.csv"})
