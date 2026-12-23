import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "archive"))
import screen
import selected


class Selected(unittest.TestCase):
    def test_selection(self):
        plan = {"cases": {}}
        for scene in ["calibration", "night"]:
            for scope, host, control, rep in [
                ("wpn_addon_scope_pso", "wpn_ak74", False, True),
                ("wpn_addon_scope_eotech", "test", True, True),
                ("neg", "test", True, True),
                ("pos", "test", False, True),
                ("alias", "test", False, False),
            ]:
                plan["cases"][f"{scene}__{scope}__{host}"] = {
                    "control": control,
                    "representative": rep,
                }
        self.assertEqual(
            list(selected.selection(plan).values()),
            [
                "video",
                "video",
                "timing",
                "video",
                "video",
                "timing",
                "timing",
                "timing",
            ],
        )

    def test_capture_free_resume(self):
        plan = {"cases": {"a": {"timing": "sample"}}, "orders": ["AB", "BA"]}

        def record(plan, script, dest, mode, video):
            self.assertFalse(video)
            dest.mkdir()
            (dest / "data").write_text(mode)

        m = selected.matrix
        with (
            tempfile.TemporaryDirectory() as tmp,
            patch.object(m, "launch", side_effect=record) as launch,
            patch.object(m.shutil, "disk_usage", return_value=Mock(free=30 * m.GIB)),
            patch.object(
                m.pilot_timing, "audit", return_value={"fps": {}, "gates": {}}
            ),
        ):
            root = Path(tmp)
            self.assertIsNone(selected.process(plan, root, "a", "timing", False))
            launch.assert_not_called()
            for active in (True, False, True):
                self.assertEqual(
                    selected.process(plan, root, "a", "timing", active)["visual"],
                    "not sampled",
                )
            self.assertEqual([x.args[3] for x in launch.call_args_list], list("ABBA"))
            (root / "timing-only/a/1/A/data").write_text("bad")
            with self.assertRaisesRegex(ValueError, "Evidence changed"):
                selected.process(plan, root, "a", "timing", False)

    def test_narrow_rim(self):
        try:
            import numpy as np
            import scope_video
        except ImportError:
            self.skipTest("Requires the video environment")
        original = scope_video.track
        y, x = np.ogrid[:360, :640]
        frame = np.full((360, 640), 150, np.uint8)
        frame[abs(np.hypot(x - 315, y - 187) - 60) < 1.5] = 10
        video = screen.analyzer(60, True)
        self.assertEqual(video.track(frame, 67)[:2], (315, 187))
        self.assertIs(scope_video.track, original)
        self.assertTrue(video.regions((315, 187), 67)["edge"][187, 382])

    def test_queue_stops_on_regression_and_pause(self):
        plan = {"base": "x", "cases": {"first": {}, "second": {}}}
        sample = {"second": "video", "first": "timing"}
        with (
            tempfile.TemporaryDirectory() as tmp,
            patch.object(selected.matrix, "plan", return_value=plan),
            patch.object(
                selected,
                "process",
                return_value={
                    "fps": {},
                    "gates": {"mean_ms": {"status": "regression"}},
                },
            ) as process,
        ):
            root = Path(tmp)
            (root / "manifest.json").write_text("{}")
            with self.assertRaisesRegex(ValueError, "regression"):
                selected.queue(root, plan, sample)
            self.assertEqual(
                selected.matrix.read(root / "queue.json")["remaining"], ["second"]
            )
            (root / "PAUSE").touch()
            selected.queue(root, plan, sample)
            process.assert_called_once_with(plan, root, "first", "timing", True)

    def test_prelaunch_retry_only_after_busy_process_exits(self):
        failure = selected.subprocess.CalledProcessError(1, ["pwsh"])
        with (
            tempfile.TemporaryDirectory() as tmp,
            patch.object(
                selected.matrix, "launch", side_effect=[failure, None, failure, failure]
            ) as launch,
            patch.object(
                selected.subprocess, "run", return_value=Mock(returncode=0)
            ) as wait,
        ):
            dest = Path(tmp) / "A"
            selected.launch_timing({}, None, dest, "A")
            self.assertEqual(launch.call_count, 2)
            wait.return_value.returncode = 1
            with self.assertRaises(selected.subprocess.CalledProcessError):
                selected.launch_timing({}, None, dest, "A")
            dest.mkdir()
            with self.assertRaises(selected.subprocess.CalledProcessError):
                selected.launch_timing({}, None, dest, "A")
            self.assertEqual(wait.call_count, 2)
