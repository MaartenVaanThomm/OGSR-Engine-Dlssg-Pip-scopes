# Synthetic tests of highlight_check.py. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import numpy as np

import highlight_check as hc

LIMITS = {"bad_pixel": {"rgb_255": 6}}


def scene(high=200):
    encoded = np.full((20, 20, 3), 0.5, np.float32)
    encoded.reshape(-1, 3)[:high] = 1.8
    planes = {s: np.minimum(encoded, 1.0) * 0.9 for s in hc.STAGES}
    planes["encoded"] = encoded
    return planes


def run(other, ref=None, min_h=100):
    ref = ref or scene()
    geometry = np.ones((20, 20), bool)
    return hc.check([(ref, geometry, other, geometry)], LIMITS, min_h)


class Highlight(unittest.TestCase):
    def test_equal_passes_and_control_fails(self):
        report = run(scene())
        self.assertEqual(report["status"], "passed")
        self.assertEqual(report["control_clamped"]["status"], "failed")

    def test_small_h_is_invalid(self):
        self.assertEqual(run(scene(), min_h=201)["status"], "invalid")

    def test_clamped_side_fails(self):
        other = scene()
        other["encoded"] = np.minimum(other["encoded"], 1.0)
        self.assertNotEqual(run(other)["status"], "passed")

    def test_lost_over_limit(self):
        other = scene()
        other["encoded"].reshape(-1, 3)[:5] = 1.0  # 2.5% of H
        self.assertIn("<= 1.0", run(other)["failures"][0])

    def test_extra_over_limit(self):
        other = scene()
        other["encoded"].reshape(-1, 3)[200:205] = 1.03
        self.assertIn("only", run(other)["failures"][0])

    def test_bad_and_bias_at_a_display_stage(self):
        other = scene()
        other["output"] = other["output"] - 3 / 255
        self.assertIn("output: bias", run(other)["failures"][0])
        other["output"] = other["output"] - 10 / 255
        self.assertIn("output: 1.0000 bad", run(other)["failures"][0])

    def test_difference_outside_h_is_ignored(self):
        other = scene()
        other["toned"].reshape(-1, 3)[200:] = 0
        self.assertEqual(run(other)["status"], "passed")

    def test_one_step_over_one_is_no_crossing(self):
        ref = scene()
        ref["encoded"].reshape(-1, 3)[200:210] = 1.001  # not on H
        other = scene()
        other["encoded"].reshape(-1, 3)[200:210] = 1.0
        self.assertEqual(run(other, ref)["status"], "passed")

    def test_unsigned_frames_are_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "limits.json"
            for change in ({"status": "draft"}, {"approver": ""}, {"viewpoints": {"lamp": {"frames": []}}}):
                limits = {"status": "approved", "approver": "x", "viewpoints": {"lamp": {"frames": [900]}}, **change}
                path.write_text(json.dumps(limits))
                with contextlib.redirect_stderr(io.StringIO()) as err:
                    self.assertEqual(hc.main(["--side", "repeat", "--report", tmp, "--limits", str(path)]), 2)
                self.assertIn("not approved", err.getvalue())


if __name__ == "__main__":
    unittest.main()
