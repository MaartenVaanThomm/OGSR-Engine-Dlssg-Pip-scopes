"""Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D"""
import json
import tempfile
import unittest
from pathlib import Path

import check_run
import trim_v6_replays as t

REPLAY = "fixed_dt 0.01\nsettle 3000\nwait 1000\naction torch down\nmouse_smooth 0 5 200\nwait 11000\nquit\n"


class Trim(unittest.TestCase):
    def test_ends_thirty_frames_after_the_last_scored(self):
        new = t.trim(REPLAY, 800)
        self.assertEqual(new, REPLAY.replace("wait 11000", "wait 7090"))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "a.imr"
            path.write_text(new)
            self.assertEqual(check_run.replay_frames(path), 830)

    def test_never_lengthens(self):
        self.assertEqual(t.trim(REPLAY, 1200), REPLAY)

    def test_refuses_a_frame_before_the_last_input(self):
        with self.assertRaisesRegex(ValueError, "last input"):
            t.trim(REPLAY, 90)

    def test_writes_the_replays_and_the_play_frames(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            views = check_run.PLAY_FRAMES["v6"]
            for view in views:
                (root / f"{view}.imr").write_text(REPLAY, newline="\n")
            limits = root / "limits.json"
            limits.write_text(json.dumps({"viewpoints": {v: {"frames": [700, 800]} for v in views}}))
            source = root / "check_run.py"
            source.write_bytes(Path(check_run.__file__).read_bytes())
            args = ["--views", folder, "--limits", str(limits), "--check-run", str(source), "--write"]
            self.assertEqual(t.main(args), 0)
            self.assertIn('"v6": {"day": 830, "night": 830, "sun": 830, "pond": 830, "shots": 830, "lamp": 830}',
                          source.read_text(encoding="utf-8"))
            self.assertIn("wait 7090", (root / "day.imr").read_text())
            self.assertEqual((root / "day.imr.bak-pretrim").read_text(), REPLAY)


if __name__ == "__main__":
    unittest.main()
