# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import numpy as np

import score_v3_r4 as s

W, H = 8, 4  # columns: 0-1 trees, 2 grass, 3 water, 4 shadow, 5-6 opaque, 7 sky


def plane(path, array):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(array.tobytes())


def dump(root, albedo, depth, scene):
    lines = [json.dumps({"kind": "run"})]
    position = np.zeros((H, W, 4), "<f2")
    position[..., 2] = depth
    for role, array in (("position", position), ("color", np.repeat(albedo[..., None], 4, 2).astype("u1")),
                        ("scene_color", np.repeat(scene[..., None], 4, 2).astype("<f2"))):
        plane(root / f"{role}.raw", array)
        lines.append(json.dumps({"kind": "dump", "play_frame": 250, "view": "main", "stage": s.STAGES[role],
                                 "role": role, "width": W, "height": H, "file": f"{role}.raw"}))
    (root / "manifest.jsonl").write_text("\n".join(lines) + "\n")


class Score(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        albedo = np.full((H, W), 100)
        depth = np.full((H, W), 10.0)
        depth[:, 7] = 0
        scene = np.full((H, W), 0.5)
        dump(self.root / "still", albedo, depth, scene)
        wind = albedo.copy()
        wind[:, 1] = 200
        dump(self.root / "wind", wind, depth, scene)
        grass_off = depth.copy()
        grass_off[:, 2] = 30
        dump(self.root / "nograss", albedo, grass_off, scene)
        sunless = np.full((H, W), 0.25)
        sunless[:, 4] = 0.5
        dump(self.root / "sunless", albedo, depth, sunless)
        folder = self.root / "vk" / "f250"
        ids = np.zeros((H, W), "<u4")
        ids[:, 0:2] = 42
        ids[:, 2:7] = 7
        plane(folder / "main.id.raw", ids)
        position = np.zeros((H, W, 4), "<f2")
        position[..., 2] = depth
        plane(folder / "main.position.raw", position)
        plane(folder / "main.albedo.raw", np.full((H, W, 4), 100, "u1"))
        (folder / "main.issued").write_text("0 41 1 0 0 32 0 3 0 3\n1 6 1 0 0 32 0 3 0 3\n")
        plane(folder / "main.trees", np.array([0, 0, 1] + [0] * 16, "<u4"))
        plane(self.root / "water.bin", np.tile((np.arange(W) == 3).astype("u1"), (H, 1)))
        self.limits = {"status": "approved", "albedo_tolerance": 0.02, "depth_relative": 0.005,
                       "max_bad_ratio": {"trees": 0.03, "opaque": 0.01}, "planted_min_increase": 0.01,
                       "min_class_pixels": 4}

    def run_score(self, wind="wind", **changes):
        (self.root / "limits.json").write_text(json.dumps(dict(self.limits, **changes)))
        r = self.root
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            code = s.main(["--r4", str(r / "still"), "--vk", str(r / "vk"), "--frames", "250",
                           "--wind", str(r / wind), "--grass-off", str(r / "nograss"),
                           "--sunless", str(r / "sunless"), "--water-mask", f"250={r / 'water.bin'}",
                           "--limits", str(r / "limits.json"), "--out", str(r / "out.json")])
        return code, json.loads((r / "out.json").read_text()) if code != 2 else None

    def test_classes_and_planted_fault(self):
        code, report = self.run_score()
        self.assertEqual(code, 0, report)
        still = report["frames"]["250"]["still"]
        self.assertEqual({k: v["pixels"] for k, v in still.items()},
                         {"sky": 4, "trees": 8, "grass": 4, "water": 4, "shadow": 4, "opaque": 8})
        self.assertEqual(report["planted"]["result"], "detected")
        self.assertEqual(report["planted"]["wind_bad_ratio"], 0.5)

    def test_planted_fault_that_does_not_score_worse_fails(self):
        code, report = self.run_score(wind="still")
        self.assertEqual((code, report["planted"]["result"]), (1, "missed"))

    def test_too_few_tree_pixels_is_inconclusive(self):
        code, report = self.run_score(min_class_pixels=100)
        self.assertEqual((code, report["planted"]["result"]), (1, "inconclusive"))

    def test_bad_tree_pixels_fail_the_gate(self):
        plane(self.root / "vk" / "f250" / "main.albedo.raw", np.full((H, W, 4), 150, "u1"))
        code, report = self.run_score()
        self.assertEqual(code, 1)
        self.assertTrue(any("trees" in f for f in report["failures"]))

    def test_proposed_limits_and_truncated_planes_are_refused(self):
        self.assertEqual(self.run_score(status="proposed")[0], 2)
        (self.root / "vk" / "f250" / "main.id.raw").write_bytes(b"\0" * 4)
        self.assertEqual(self.run_score()[0], 2)


if __name__ == "__main__":
    unittest.main()
