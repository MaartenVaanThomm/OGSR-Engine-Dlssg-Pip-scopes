# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import numpy as np

import score_v3_r4 as s

W, H = 8, 4  # columns: 0-1 trees, 2 unlit, 3-6 opaque, 7 sky
MATRIX = [float(i + 1) for i in range(16)]
# position.w as packed by gbuf_pack_hemi_mtl, rounded to float16 like the render target.
W_BASE = np.float16(np.array([0x40000000 | (100 << 13) | (3 << 21) | 0x04000000], "<u4").view("<f4")[0])


def plane(path, array):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(array.tobytes())


def gbuffer(depth=None, albedo=100):
    position = np.zeros((H, W, 4), "<f2")
    position[..., 0:2] = 0.5
    position[..., 2] = 10
    position[:, 7, 2] = 0
    position[..., 3] = W_BASE
    if depth is not None:
        depth(position)
    return position, np.full((H, W, 4), albedo, "u1")


def hashes(run, ltx="L"):
    run.mkdir(parents=True, exist_ok=True)
    entries = [{"Path": f"x\\a.{e}", "Hash": ltx if e == "ltx" else e} for e in ("exe", "imr", "ltx", "sav")]
    (run / "hashes.json").write_text(json.dumps(entries))


def switches(run, found):
    lines = ["x N7LATEBONES armed", f"x Test switches count={len(found)}"] + [f"x Test switch {k}={v}" for k, v in found.items()]
    run.mkdir(parents=True, exist_ok=True)
    (run / "game.log").write_text("\n".join(lines) + "\n")


VK = {"OGSR_VK_NO_GRASS": "1", "OGSR_VK_WORLD_CAPTURE": "D:\\o\\a run\\m"}


def wind_line(run):
    with (run / "game.log").open("a") as log:
        log.write("x R4DUMP wind play=250 v=1,2\n")


def r4(run, position, color, scene=0.5, matrix=MATRIX, aa="none", ltx="L"):
    hashes(run, ltx)
    switches(run, {})
    lines = [json.dumps({"kind": "run"})]
    scene_plane = np.full((H, W, 4), scene, "<f2")
    if scene == 0.25:
        scene_plane[:, 2] = 0.5
    for stage, role, array in (("gbuffer", "position", position), ("gbuffer", "color", color),
                               ("pre_aa", "scene_color", scene_plane)):
        plane(run / "dump" / f"{role}.raw", array)
        lines.append(json.dumps({"kind": "dump", "play_frame": 250, "view": "main", "stage": stage, "role": role,
                                 "width": W, "height": H, "file": f"{role}.raw", "view_projection": matrix,
                                 "taa": {"aa_mode": aa, "jitter_valid": False}}))
    (run / "dump" / "manifest.jsonl").write_text("\n".join(lines) + "\n")
    wind_line(run)


def vk(run, position, color, matrix=MATRIX):
    hashes(run)
    switches(run, VK)
    folder = run / "m" / "f250"
    ids = np.full((H, W), 7, "<u4")
    ids[:, 0:2] = 42
    plane(folder / "main.id.raw", ids)
    plane(folder / "main.position.raw", position)
    plane(folder / "main.albedo.raw", color)
    (folder / "main.issued").write_text("0 41 1 0 0 32 0 3 0 3\n1 6 1 0 0 32 0 3 0 3\n")
    plane(folder / "main.trees", np.array([0, 0, 1] + [0] * 16, "<u4"))
    plane(run / "l" / "f250" / "main.vp", np.array(matrix, "<f4"))
    wind_line(run)


class Score(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        limits = json.loads(s.LIMITS.read_text())
        limits["min_class_pixels"] = {"trees": 8, "opaque": 16, "unlit": 4}
        previous = s.LIMITS
        self.addCleanup(setattr, s, "LIMITS", previous)
        s.LIMITS = self.root / "limits.json"
        self.limits = limits
        s.LIMITS.write_text(json.dumps(limits))
        position, color = gbuffer()
        r4(self.root / "still", position, color)
        r4(self.root / "still-b", position, color)
        wind = color.copy()
        wind[:, 1, 0] = 200
        self.wind = wind
        r4(self.root / "wind", position, wind)
        r4(self.root / "wind-b", position, wind)
        r4(self.root / "sunless", position, color, scene=0.25, ltx="S")
        vk(self.root / "vk", position, wind)
        grass, _ = gbuffer(lambda p: p.__setitem__((slice(None), 3, 2), 9))
        r4(self.root / "grass", grass, color)
        previous_grass = s.GRASS_MIN_PIXELS
        self.addCleanup(setattr, s, "GRASS_MIN_PIXELS", previous_grass)
        s.GRASS_MIN_PIXELS = H

    def run_score(self, *extra, drop=None):
        r = self.root
        args = []
        for flag, name in (("--still", "still"), ("--still-b", "still-b"), ("--wind", "wind"), ("--wind-b", "wind-b"),
                           ("--sunless", "sunless"), ("--vk", "vk"), ("--grass-on", "grass")):
            if flag != drop:
                args += [flag, str(r / name)]
        args += ["--frames", "250", "--out", str(r / "out.json"), *extra]
        err = io.StringIO()
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(err):
            code = s.main(args)
        self.stderr = err.getvalue()
        return code, json.loads((r / "out.json").read_text()) if code != 2 else None

    def vk_with(self, change):
        position, color = gbuffer()
        color = self.wind.copy()
        change(position, color)
        vk(self.root / "vk", position, color)
        return self.run_score()

    def test_test_switches_must_be_the_controls(self):
        vk_run = self.root / "vk"
        for found, message in (({}, "OGSR_VK_NO_GRASS is not set"),
                               ({**VK, "OGSR_VK_NO_GRASS": "0"}, "OGSR_VK_NO_GRASS is 0"),
                               ({**VK, "OGSR_VK_INJECT_OUT_OF_DATE": "present:2"}, "does not call for it"),
                               ({**VK, "OGSR_VK_DROP_CASTER": "0:offview"}, "does not call for it")):
            switches(vk_run, found)
            self.assertEqual(self.run_score()[0], 2)
            self.assertIn(message, self.stderr)
        switches(vk_run, VK)
        for name in ("OGSR_VK_PROOF", "OGSR_VK_SHADOW", "OGSR_VK_TWIN", "OGSR_VK_OUTPUT"):
            switches(self.root / "still", {name: "1"})
            self.assertEqual(self.run_score()[0], 2)
            self.assertIn(f"still: {name}=1 is set", self.stderr)
        (self.root / "still" / "game.log").write_text("an older exe\n")
        self.assertEqual(self.run_score()[0], 2)
        self.assertIn("does not list the test switches", self.stderr)

    def test_late_bone_calc_on_a_scored_frame_is_refused(self):
        for name in ("still", "vk"):
            path = self.root / name / "game.log"
            kept = path.read_text()
            path.write_text(kept + "x N7LATEBONES play=999 dev=1 model=a pass=r4_main\n")
            self.assertEqual(self.run_score()[0], 0)
            path.write_text(kept + "x N7LATEBONES play=250 dev=1 model=a pass=r4_main\n")
            self.assertEqual(self.run_score()[0], 2)
            self.assertIn(f"{name}: invalid run", self.stderr)
            path.write_text(kept.replace("N7LATEBONES armed", ""))
            self.assertEqual(self.run_score()[0], 2)
            self.assertIn("no late bone watch", self.stderr)
            path.write_text(kept)

    def test_grass_run_must_differ_from_the_still_run(self):
        self.assertEqual(self.run_score()[1]["frames"]["250"]["grass_pixels"], H)
        self.assertEqual(self.run_score(drop="--grass-on")[0], 2)
        position, color = gbuffer()
        r4(self.root / "grass", position, color)
        code, report = self.run_score()
        self.assertEqual(code, 1)
        self.assertIn("grass run differs", report["failures"][0])

    def test_approved_limits(self):
        limits = json.loads(Path(s.__file__).with_name("v3_r4_limits.json").read_text())
        self.assertEqual(limits["approver"], "Vulkan lead (Claude Opus 5.6)")
        self.assertEqual(limits["max_bad_ratio"], {"opaque": 0.01, "unlit": 0.01, "trees": 0.03})
        self.assertEqual(limits["min_class_pixels"], {"trees": 20000, "opaque": 20000, "unlit": 20000})

    def test_classes_pass_and_planted_fault(self):
        code, report = self.run_score()
        self.assertEqual(code, 0, report or self.stderr)
        classes = report["frames"]["250"]["vk_wind"]
        self.assertEqual({k: v["pixels"] for k, v in classes.items()}, {"sky": 4, "trees": 8, "unlit": 4, "opaque": 16})
        self.assertEqual(report["planted"], {"r4": 0.5, "vk": 0.5})

    def test_still_vulkan_fails_revision_2(self):
        position, color = gbuffer()
        vk(self.root / "vk", position, color)
        code, report = self.run_score()
        self.assertEqual(code, 1)
        self.assertEqual(report["failures"], ["frame 250 Vulkan trees: 0.50000",
                                              "planted fault (vk): tree pixels only -0.50000 worse"])

    def test_wind_vulkan_fails_revision_1(self):
        code, report = self.run_score()
        self.assertEqual(code, 0, report or self.stderr)
        entry, limit = report["frames"]["250"], self.limits["max_bad_ratio"]["trees"]
        self.assertGreater(entry["vk_still"]["trees"]["bad_ratio"], limit)  # revision 1's gated comparison
        self.assertLess(entry["vk_wind"]["trees"]["bad_ratio"] - entry["vk_still"]["trees"]["bad_ratio"],
                        self.limits["planted_min_increase"])  # revision 1's planted fault

    def test_wind_repeat_is_gated(self):
        position, color = gbuffer()
        r4(self.root / "wind-b", position, color)
        code, report = self.run_score("--r4-only")
        self.assertEqual((code, report["failures"]), (1, ["frame 250 R4 wind repeat trees: 0.50000"]))

    def test_wind_values_must_match(self):
        for name in ("vk", "wind", "wind-b"):
            path = self.root / name / "game.log"
            kept = path.read_text()
            for changed in (kept.replace("v=1,2", "v=1,3"), kept.replace("R4DUMP wind play=250", "x")):
                path.write_text(changed)
                self.assertEqual(self.run_score()[0], 2)
                self.assertIn("wind of frame 250 is missing or differs", self.stderr)
            path.write_text(kept)
        for name in ("wind", "wind-b"):
            path = self.root / name / "game.log"
            kept = path.read_text()
            path.write_text(kept + "x R4 still_wind on: shade\n")
            self.assertEqual(self.run_score()[0], 2)
            self.assertIn("ran with -r4_still_wind", self.stderr)
            path.write_text(kept)

    def test_each_criterion_counts(self):
        def pixel(channel, value):
            return lambda position, color: position.__setitem__((0, 3, channel), value)

        other_w = lambda bits: np.float16(np.array([bits], "<u4").view("<f4")[0])
        base = 0x40000000 | 0x04000000
        changes = {
            "albedo_rgb": lambda p, c: c.__setitem__((0, 3, 1), 105),
            "alpha": lambda p, c: c.__setitem__((0, 3, 3), 105),
            "depth": pixel(2, 10.1),
            "normal": pixel(0, 0.6),
            "hemi": pixel(3, other_w(base | (120 << 13) | (3 << 21))),
            "material": pixel(3, other_w(base | (100 << 13) | (4 << 21))),
        }
        for criterion, change in changes.items():
            with self.subTest(criterion):
                code, report = self.vk_with(change)
                opaque = report["frames"]["250"]["vk_wind"]["opaque"]
                self.assertEqual((code, opaque["bad"], opaque[criterion]), (1, 1, 1 / 16))

    def test_geometry_on_one_side_is_bad_in_a_gated_class(self):
        for column, depth in ((3, 0), (7, 10)):
            with self.subTest(column=column):
                code, report = self.vk_with(lambda p, c: p.__setitem__((0, column, 2), depth))
                opaque = report["frames"]["250"]["vk_wind"]["opaque"]
                self.assertEqual((code, opaque["bad"], opaque["coverage"] > 0), (1, 1, True))

    def test_non_finite_depth_or_normal_is_bad_on_either_side(self):
        for channel in (0, 1, 2):
            for value in (np.nan, np.inf):
                for column in (3, 7):  # geometry, sky
                    with self.subTest(side="vk", channel=channel, value=value, column=column):
                        code, report = self.vk_with(lambda p, c: p.__setitem__((0, column, channel), value))
                        opaque = report["frames"]["250"]["vk_wind"]["opaque"]
                        self.assertEqual((code, opaque["bad"], opaque["coverage"] > 0), (1, 1, True))
        position, color = gbuffer(lambda p: p.__setitem__((0, 3, 0), np.nan))
        vk(self.root / "vk", position, color)
        for run in ("still", "still-b", "wind", "wind-b"):  # the same NaN on both R4 sides still counts
            r4(self.root / run, position, color)
        code, report = self.run_score()
        self.assertEqual((code, report["frames"]["250"]["r4_repeat"]["opaque"]["bad"]), (1, 1))

    def test_minimum_pixels_and_missed_planted_fault(self):
        self.limits["min_class_pixels"]["unlit"] = 100
        s.LIMITS.write_text(json.dumps(self.limits))
        position, color = gbuffer()
        r4(self.root / "wind", position, color)
        r4(self.root / "wind-b", position, color)
        code, report = self.run_score("--r4-only")
        self.assertEqual(code, 1)
        self.assertEqual(len(report["failures"]), 2, report["failures"])

    def test_r4_only_does_not_score_vulkan_colour(self):
        position, color = gbuffer(albedo=200)
        vk(self.root / "vk", position, color)
        code, report = self.run_score("--r4-only")
        self.assertEqual(code, 0, report or self.stderr)
        self.assertNotIn("vk_still", report["frames"]["250"])

    def test_refusals(self):
        position, color = gbuffer()
        for flag in ("--still", "--still-b", "--wind", "--wind-b", "--sunless", "--vk"):
            with self.subTest(missing=flag), self.assertRaises(SystemExit):
                self.run_score(drop=flag)
        moved = list(MATRIX)
        moved[12] *= 1 + 1e-5
        vk(self.root / "vk", position, color, matrix=moved)
        self.assertEqual(self.run_score()[0], 2)
        vk(self.root / "vk", position[:2], color)
        self.assertEqual(self.run_score()[0], 2)
        vk(self.root / "vk", position, color)
        r4(self.root / "wind", position, color, aa="taa")
        self.assertEqual(self.run_score()[0], 2)
        r4(self.root / "wind", position, color, ltx="other")
        self.assertEqual(self.run_score()[0], 2)


if __name__ == "__main__":
    unittest.main()
