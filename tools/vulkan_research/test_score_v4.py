# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
import contextlib
import io
import json
import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np

import score_v4 as s
import test_score_v3_r4 as v3t

W, H = v3t.W, v3t.H  # columns: 0-1 trees, 2 unlit, 3-6 opaque, 7 sky
ENCODED = 0.5


def encoded(value=ENCODED):
    out = np.full((H, W, 4), value, "<f2")
    return out


SCALE = 1.0


def log(run, wind="1,2"):
    old = (run / "game.log").read_text().splitlines(True)
    (run / "game.log").write_text("".join(x for x in old if "Test switch" in x or "N7LATEBONES" in x) +
                                  f"x R4DUMP wind play=250 v={wind}\n"
                                  "x R4DUMP tonemap play=250 aces=1 exposure=1 saturation=1 cg=0.5,0.5,0.5\n")


def toned(plane):
    out = np.ones((H, W, 4), "<f2")
    out[..., :3] = s.tone.tonemap(plane[..., :3].astype(np.float32), SCALE)
    return out


def shifted(plane, delta):
    """A pre-tonemap plane whose tone-mapped result differs from plane's by about delta."""
    lo, hi = 0.0, 4.0
    target = float(toned(plane)[0, 0, 1]) + delta
    for _ in range(40):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if float(toned(encoded(mid))[0, 0, 1]) < target else (lo, mid)
    return encoded(mid)


def linear(plane):
    out = plane.astype(np.float32) ** 2.2
    return out.astype("<f2")


DROPS = {"offview": "0:visual=2874", "cutout": "1:tree=10756"}


class Score(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        limits = json.loads(s.LIMITS.read_text())
        limits["min_class_pixels"] = {"opaque": 16, "unlit": 4, "trees": 8, "local_lit": 1}
        limits["min_frame_gate_pixels"] = 1
        limits["removed_caster"] = {"min_good_to_bad": 4, "min_good_to_bad_per_bad_to_good": 20}
        previous = s.LIMITS
        self.addCleanup(setattr, s, "LIMITS", previous)
        s.LIMITS = self.root / "limits.json"
        s.LIMITS.write_text(json.dumps(limits))
        position, color = v3t.gbuffer()
        for name in ("r4-a", "r4-b"):
            self.r4(name, encoded())
        sunless = encoded(0.25)
        sunless[:, 2] = ENCODED  # column 2 does not change with the sun: unlit
        self.r4("sunless", sunless, ltx="S")
        for name in ("vk", "vk-b"):
            self.vk(name, encoded())
        dropped = encoded()
        dropped[:, 3:5] = 0.25
        for name in ("offview", "cutout"):
            self.vk(name, dropped)

    def limit(self, key, value):
        limits = json.loads(s.LIMITS.read_text())
        limits[key] = value
        s.LIMITS.write_text(json.dumps(limits))

    def r4(self, name, colour, ltx="L"):
        run = self.root / name
        v3t.r4(run, *v3t.gbuffer(), ltx=ltx)
        (run / "dump" / "scene_color.raw").write_bytes(toned(colour).tobytes())
        (run / "dump" / "pre.raw").write_bytes(colour.tobytes())
        (run / "dump" / "scale.raw").write_bytes(np.array([SCALE], "<f4").tobytes())
        with (run / "dump" / "manifest.jsonl").open("a") as manifest:
            for role, name, fmt, size in (("scene_color", "pre.raw", "r16g16b16a16_float", (W, H)),
                                          ("exposure", "scale.raw", "r32_float", (1, 1))):
                manifest.write(json.dumps({"kind": "dump", "play_frame": 250, "view": "main", "stage": "pre_tonemap",
                                           "role": role, "file": name, "format": fmt, "width": size[0],
                                           "height": size[1]}) + "\n")
        log(run)

    def vk(self, name, colour):
        run = self.root / name
        v3t.vk(run, *v3t.gbuffer())
        if name in DROPS:
            v3t.switches(run, {**v3t.VK, "OGSR_VK_DROP_CASTER": DROPS[name]})
        (run / "m" / "f250" / "main.scene.raw").write_bytes(linear(colour).tobytes())
        rows = np.zeros(1, s.lit.LIGHT)
        rows["position"], rows["inv_range2"], rows["color"], rows["kind"] = (0, 0, 8), 1e-4, 1, s.lit.POINT
        projection = np.array([[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 1], [0, 0, -1, 0]], "<f4")
        (run / "l" / "f250" / "main.lights").write_bytes(
            b"R5LT" + struct.pack("<I", 1) + np.eye(4, dtype="<f4").tobytes() + projection.tobytes() + rows.tobytes())
        log(run)

    def run_score(self, *extra, casters=True):
        argv = []
        for flag, name in (("--r4-a", "r4-a"), ("--r4-b", "r4-b"), ("--sunless", "sunless"), ("--vk", "vk"),
                           ("--vk-b", "vk-b")):
            argv += [flag, str(self.root / name)]
        for name in ("offview", "cutout") if casters is True else casters or ():
            argv += [f"--{name}", str(self.root / name)]
        argv += ["--frames", "250", *extra, "--out", str(self.root / "report.json")]
        err = io.StringIO()
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(err):
            code = s.main(argv)
        report = json.loads((self.root / "report.json").read_text()) if code != 2 else None
        return code, report, err.getvalue()

    def test_matching_runs_pass_with_a_report_per_class_and_channel(self):
        code, report, _ = self.run_score()
        self.assertEqual((code, report["failures"]), (0, []))
        frame = report["frames"]["250"]
        self.assertEqual({k: v["pixels"] for k, v in frame["vk"].items()},
                         {"sky": 4, "trees": 8, "unlit": 4, "opaque": 16})
        opaque = frame["vk"]["opaque"]
        self.assertEqual(set(opaque["error_255"]), {"p50", "p95", "p99", "max"})
        self.assertLess(opaque["error_255"]["max"], 1)
        self.assertEqual(set(opaque["channels"]), {"r", "g", "b"})
        self.assertEqual(report["removed_caster"]["offview"], {"good_to_bad": 8, "bad_to_good": 0})
        self.assertEqual((report["not_run"], report["status"]), ([], "gate_passed"))
        self.assertEqual(frame["lights"], {"rows": 1, "point": 1, "spot": 0, "omni_face": 0, "shadowed": 0})

    def test_missing_caster_run_is_incomplete(self):
        for casters, missing in ((("offview",), ["vk-cutout"]), (("cutout",), ["vk-offview"]),
                                 (False, ["vk-offview", "vk-cutout"])):
            code, report, _ = self.run_score(casters=casters)
            self.assertEqual((code, report["status"], report["not_run"]), (3, "incomplete", missing))
        code, report, _ = self.run_score("--r4-only", casters=False)
        self.assertEqual((code, report["status"]), (0, "gate_passed"))

    def test_small_classes_are_gated_over_all_frames_only(self):
        self.limit("min_frame_gate_pixels", 16)  # opaque has 16 pixels, trees 8, unlit 4
        for name in ("vk", "vk-b"):
            self.vk(name, shifted(encoded(), 4 / 255))
        _, report, _ = self.run_score()
        bias = [f for f in report["failures"] if "bias" in f]
        self.assertTrue(any(f.startswith("frame 250 Vulkan opaque") for f in bias))
        self.assertFalse(any(f.startswith(("frame 250 Vulkan trees", "frame 250 Vulkan unlit")) for f in bias))
        for name in ("opaque", "trees", "unlit"):
            self.assertTrue(any(f.startswith(f"all frames Vulkan {name}") for f in bias), name)
        self.r4("r4-b", shifted(encoded(), 8 / 255))
        _, report, _ = self.run_score()
        self.assertFalse(any(f.startswith("frame 250 R4 repeat trees") for f in report["failures"]))
        self.assertIn("all frames R4 repeat trees: bad 1.00000", report["failures"])

    def test_r4_repeat_bias_fails_without_a_bad_pixel(self):
        self.r4("r4-b", shifted(encoded(), 4 / 255))
        code, report, _ = self.run_score("--r4-only")
        self.assertEqual(code, 1)
        self.assertEqual(report["frames"]["250"]["r4_repeat"]["opaque"]["bad"], 0)
        for where in ("frame 250", "all frames"):
            self.assertTrue(any(f.startswith(f"{where} R4 repeat opaque: r bias") for f in report["failures"]))

    def test_gbuffer_floor_is_per_frame_and_all_frames_are_always_gated(self):
        self.limit("min_frame_gate_pixels", 16)  # opaque has 16 pixels, trees 8
        _, color = v3t.gbuffer(albedo=200)
        (self.root / "vk" / "m" / "f250" / "main.albedo.raw").write_bytes(color.tobytes())
        _, report, _ = self.run_score(casters=False)
        failures = report["failures"]
        self.assertTrue(any(f.startswith("frame 250 G-buffer opaque") for f in failures))
        self.assertFalse(any(f.startswith("frame 250 G-buffer trees") for f in failures))
        for name in ("opaque", "trees"):
            self.assertTrue(any(f.startswith(f"all frames G-buffer {name}") for f in failures), name)

    def test_bad_pixels_and_bias_fail(self):
        for name in ("vk", "vk-b"):
            self.vk(name, shifted(encoded(), 4 / 255))  # under the pixel limit, over the bias limit
        code, report, _ = self.run_score(casters=False)
        self.assertEqual(code, 1)
        self.assertEqual(report["frames"]["250"]["vk"]["opaque"]["bad"], 0)
        self.assertTrue(any("bias" in f for f in report["failures"]))
        for name in ("vk", "vk-b"):
            self.vk(name, shifted(encoded(), 8 / 255))
        code, report, _ = self.run_score(casters=False)
        self.assertEqual(report["frames"]["250"]["vk"]["opaque"]["bad_ratio"], 1.0)

    def test_r4_repeat_stops_the_vulkan_score(self):
        self.r4("r4-b", shifted(encoded(), 8 / 255))
        for extra in ((), ("--r4-only",)):
            code, report, _ = self.run_score(*extra)
            self.assertEqual((code, report["vulkan_scored"]), (1, False))
            self.assertNotIn("vk", report["frames"]["250"])

    def test_repeat_caster_and_gbuffer_checks(self):
        self.vk("vk-b", encoded(0.51))
        self.vk("offview", encoded())  # nothing removed
        code, report, _ = self.run_score()
        self.assertEqual(code, 1)
        self.assertEqual(report["frames"]["250"]["vk_repeat_differs"], ["main.scene.raw"])
        self.assertTrue(any("removed caster" in f for f in report["failures"]))
        position, color = v3t.gbuffer(albedo=200)
        (self.root / "vk" / "m" / "f250" / "main.albedo.raw").write_bytes(color.tobytes())
        code, report, _ = self.run_score(casters=False)
        self.assertTrue(any("G-buffer" in f for f in report["failures"]))

    def test_inputs_are_refused(self):
        log(self.root / "vk", "9,9")
        code, _, err = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("wind", err)
        log(self.root / "vk")
        (self.root / "vk" / "l" / "f250" / "main.vp").write_bytes(np.zeros(16, "<f4").tobytes())
        code, _, err = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("view-projection", err)

    def test_local_lit_class(self):
        code, report, err = self.run_score("--local-lit")
        frame = report["frames"]["250"]
        check = frame["local_lit_check"]
        self.assertGreater(check["pixels"], 0, err)
        self.assertLess(check["planted_pixels"], check["pixels"])
        self.assertEqual(frame["vk"]["local_lit"]["pixels"], check["pixels"])
        self.assertIn("local_lit_shadowed", frame["vk"])
        self.assertEqual((code, report["failures"]), (0, []))



    def test_tonemap_gate_is_r4_alone_and_catches_plants(self):
        code, report, _ = self.run_score("--r4-only")
        check = report["frames"]["250"]["tonemap"]
        self.assertEqual(check["match"], 1.0)
        self.assertLess(check["planted_exposure"], 0.999)
        self.assertLess(check["planted_skipped"], 0.999)
        (self.root / "r4-a" / "dump" / "scale.raw").write_bytes(np.array([SCALE * 1.5], "<f4").tobytes())
        code, report, _ = self.run_score()
        self.assertEqual((code, report["vulkan_scored"]), (1, False))
        self.assertTrue(any("tone map" in f for f in report["failures"]))

    def test_each_control_takes_only_its_switches(self):
        for name, found in (("r4-b", v3t.VK), ("vk-b", {**v3t.VK, "OGSR_VK_DROP_CASTER": "0:offview"}),
                            ("offview", v3t.VK), ("offview", {**v3t.VK, "OGSR_VK_DROP_CASTER": "1:tree=1"}),
                            ("cutout", {**v3t.VK, "OGSR_VK_DROP_CASTER": "0:offview"})):
            path = self.root / name / "game.log"
            kept = path.read_text()
            v3t.switches(self.root / name, found)
            path.write_text(path.read_text() + "".join(x for x in kept.splitlines(True) if "Test switch" not in x))
            code, _, err = self.run_score()
            self.assertEqual(code, 2, f"{name} {found}")
            self.assertIn("OGSR_VK_", err)
            path.write_text(kept)
        self.assertEqual(self.run_score()[0], 0)

    def test_late_bone_calc_on_a_scored_frame_is_refused(self):
        for name in ("r4-a", "vk"):
            path = self.root / name / "game.log"
            kept = path.read_text()
            path.write_text(kept + "x N7LATEBONES play=250 dev=1 model=a pass=vk_skin\n")
            code, _, err = self.run_score()
            self.assertEqual(code, 2, name)
            self.assertIn(f"{name}: invalid run", err)
            path.write_text(kept)
        self.assertEqual(self.run_score()[0], 0)

    def test_unsupported_grading_is_refused(self):
        log_path = self.root / "r4-a" / "game.log"
        log_path.write_text(log_path.read_text().replace("aces=1", "aces=0"))
        code, _, err = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("ssfx_use_aces", err)



    def post(self, run, plane):
        (self.root / run / "dump" / "scene_color.raw").write_bytes(np.asarray(plane, "<f2").tobytes())

    def test_a_sunless_run_that_differs_only_in_exposure_leaves_unlit_unchanged(self):
        # Same light before the tone map on every pixel; the sunless run's exposure brightens its result.
        self.r4("sunless", encoded(), ltx="S")
        self.post("sunless", toned(shifted(encoded(), 8 / 255)))
        _, report, _ = self.run_score("--r4-only")
        sizes = report["frames"]["250"]["class_pixels"]
        self.assertEqual((sizes["pre_tonemap"]["unlit"], sizes["pre_tonemap"]["opaque"]), (20, 0))
        self.assertEqual(sizes["post_tonemap"]["unlit"], 0)

    def test_local_lit_uses_the_plane_before_the_tone_map(self):
        bright = encoded(4.0)  # decoded as linear light this hides every lamp
        for run in ("r4-a", "r4-b"):
            self.post(run, bright)
        _, report, _ = self.run_score("--local-lit", "--r4-only")
        sizes = report["frames"]["250"]["class_pixels"]
        self.assertEqual(sizes["post_tonemap"]["local_lit"], 0)
        self.assertGreater(sizes["pre_tonemap"]["local_lit"], 0)
        self.assertEqual(report["frames"]["250"]["local_lit_check"]["pixels"], sizes["pre_tonemap"]["local_lit"])


if __name__ == "__main__":
    unittest.main()
