"""The V6 rules of the lead's review (M03 to M09, S05 to S07), census_r4.py and v6_freeze.py, on the
synthetic runs of test_score_v5. Each refusal fails without its rule.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C
"""
import contextlib
import io
import json
import shutil
import unittest
from pathlib import Path

import numpy as np

import census_r4
import check_run
import score_v5 as s
import test_score_v5 as base
import v6_freeze
from test_score_v6 import Fixture

FOUR = [800, 1000, 1200, 1769]
AK = "wpn\\wpn_ak74"
HUD = "st=3 pm=0 textures=act\\act_arm,wpn\\wpn_ak74"
R4 = ("r4-a", "r4-b", "sunless", "nograss", "noemissive")


class Rules(Fixture):
    fault = "blend_linear"

    def setUp(self):
        super().setUp()
        self.addCleanup(setattr, s, "MIN_FAULT", s.MIN_FAULT)
        s.MIN_FAULT = 1
        for name in R4:
            self.r4(name, FOUR)
            (self.root / name / "run.ltx").write_text(f"a 1\nr2_sun_lumscale {0 if name == 'sunless' else 1}\n")
        self.edit("nograss", " -nodlssg]", " -nodlssg -r4_no_grass ]")
        self.edit("noemissive", " -nodlssg]", " -nodlssg -r4_no_emissive ]")
        for frame in FOUR:  # without the emissive passes rows 52-53 are darker
            path = self.root / "noemissive" / "dump" / f"f{frame}_pre_tonemap_scene_color.raw"
            data = np.frombuffer(path.read_bytes(), "<f2").reshape(base.N, base.N, 4).copy()
            data[52:54, :, :3] = 0.1
            path.write_bytes(data.tobytes())
        for name in ("vk", "vk-b"):
            self.vk(name, frames=FOUR)
        self.vk("shared", {"OGSR_VK_V5_FAULT": self.fault, "OGSR_VK_V5_FAULT_FROM": "1200"}, base.TEST, FOUR)
        for frame, on in zip(FOUR, (0, 0, 1, 1)):
            self.add("shared", f"x R5VK collect fault play={frame} state={'on' if on else 'off'}",
                     f"x R5VK collect fault pass play={frame} name={self.fault} switched={on}")
        for name in (*R4, "vk", "vk-b", "shared"):
            tag = "R4DUMP" if name in R4 else "R5VK"
            self.add(name, *(f"x {tag} hudparts play={f} {HUD}" for f in FOUR))
        for name in ("vk", "vk-b", "shared"):
            for frame in FOUR:
                accum = np.zeros((base.N, base.N, 4), "<f2")
                accum[52:53, :, 3] = 1  # fewer than R4's: the class must not follow it
                base.put(self.root / name / "m" / f"f{frame}" / "main.accum.raw", accum)
        self.change("shared", "main.scene.encoded.raw", slice(48, 50), frames=FOUR[2:])
        limits = json.loads(s.LIMITS.read_text())
        limits.pop("reused_r4_exe_sha256")
        limits["max_bad_ratio"]["self_lit"] = 0.02
        view = limits["viewpoints"]["stock"]
        view.update(frames=FOUR, shared_fault=True, fault_from=1200, control=True,
                    min_class_pixels={"opaque": 1, "self_lit": 1},
                    faults={"blend_linear": {"stage": "encoded", "class": None, "min_pixels": None}},
                    script_sha256="script", ltx_sha256="ltx", imr_sha256="imr", val_script_sha256="script")
        limits.update(viewpoints={"day": view}, fault={"min_good_to_bad": 1, "min_good_to_bad_per_bad_to_good": 20},
                      release_exe_sha256="exe", test_module_sha256=base.TEST, scorer_sha256=s.digest(),
                      weapon_texture=AK, val_weapon_texture="wpn\\wpn_val")
        s.LIMITS.write_text(json.dumps(limits))

    # helpers

    def edit(self, run, old, new):
        path = self.root / run / "game.log"
        text = path.read_text()
        self.assertIn(old, text)
        path.write_text(text.replace(old, new, 1))

    def add(self, run, *lines):
        with (self.root / run / "game.log").open("a") as log:
            log.write("".join(line + "\n" for line in lines))

    def limits(self, view=None, **top):
        limits = json.loads(s.LIMITS.read_text())
        limits.update(top)
        limits["viewpoints"]["day"].update(view or {})
        s.LIMITS.write_text(json.dumps(limits))

    def score(self, *extra):
        run = str(self.root / "shared")
        return self.run_score("--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"), "--control", run, "--fault", f"{self.fault}={run}", *extra,
                              faults=(), control=False, viewpoint="day")

    def val(self, *extra):
        return self.run_score("--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"), "--val", *extra, faults=(), control=False, viewpoint="day")

    def passes(self, how=None):
        code, report = (how or self.score)()
        self.assertEqual(code, 0, report["failures"] if code == 1 else report)
        return report

    def refused(self, word, how=None):
        code, message = (how or self.score)()
        self.assertEqual(code, 2, message)
        self.assertIn(word, message)

    def failed(self, word, how=None):
        code, report = (how or self.score)()
        self.assertEqual(code, 1, report)
        self.assertTrue(any(word in f for f in report["failures"]), report["failures"])
        return report

    def restored(self, run, name="game.log"):
        path = self.root / run / name
        old = path.read_bytes()

        @contextlib.contextmanager
        def keep():
            try:
                yield
            finally:
                path.write_bytes(old)
        return keep()

    # M03

    def test_the_fixture_passes(self):
        report = self.passes()
        self.assertEqual(report["status"], "gate_passed")
        self.assertEqual(report["class_pixels"]["self_lit"], 4 * 2 * base.N)  # from R4, not the alpha
        self.assertEqual(report["vk_accum_alpha_pixels"], {str(f): base.N for f in FOUR})
        self.assertEqual(report["scorer_sha256"], s.digest())

    def test_pins(self):
        for change, word in (({"script_sha256": "x"}, "script is not the pinned"), ({"ltx_sha256": "x"}, "ltx is not"),
                             ({"imr_sha256": "x"}, "imr is not"), ({"script_sha256": ""}, "script_sha256 is not pinned")):
            with self.subTest(change):
                old = s.LIMITS.read_text()
                self.limits(change)
                self.refused(word)
                s.LIMITS.write_text(old)
        for change, word in (({"release_exe_sha256": "x"}, "not the frozen exe"),
                             ({"release_module_sha256": "x"}, "not the frozen release DLL"),
                             ({"test_module_sha256": "x"}, "not the pinned test DLL"),
                             ({"test_module_sha256": ""}, "test_module_sha256 is not pinned"),
                             ({"scorer_sha256": "x"}, "scorer is not the one")):
            with self.subTest(change):
                old = s.LIMITS.read_text()
                self.limits(**change)
                self.refused(word)
                s.LIMITS.write_text(old)

    def test_one_folder_is_not_a_repeat(self):
        args = lambda: self.run_score("--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"), "--r4-b", str(self.root / "r4-a"), "--r4-only", faults=(), control=False,
                                      viewpoint="day")
        self.refused("same folder as r4-a", args)
        self.refused("same folder as vk", lambda: self.score("--vk-b", str(self.root / "vk")))

    def test_a_failed_run_is_no_evidence(self):
        (self.root / "r4-b" / "failed.txt").write_text("x")
        self.refused("failed.txt")

    def test_sunless_differs_only_in_lumscale(self):
        (self.root / "sunless" / "run.ltx").write_text("a 2\nr2_sun_lumscale 0\n")
        self.refused("more than r2_sun_lumscale")

    def test_no_grass_is_on_nograss_alone(self):
        self.edit("r4-b", " -nodlssg]", " -nodlssg -r4_no_grass ]")
        self.refused("r4-b: -r4_no_grass is on")
        self.edit("r4-b", " -r4_no_grass ", "")
        self.edit("nograss", " -r4_no_grass ", "")
        self.refused("nograss: -r4_no_grass is not on")

    # M04

    def test_every_run_has_one_lens_line_per_frame(self):
        line = "lens play=800 hud_lens=0 distort_lens=0"
        for run, tag in (("sunless", "R4DUMP"), ("nograss", "R4DUMP"), ("shared", "R5VK"), ("vk-b", "R5VK")):
            with self.subTest(run), self.restored(run):
                self.add(run, f"x {tag} {line}")
                self.refused(f"{run if run != 'shared' else 'fault-blend_linear'}: frame 800 has 2")
            with self.subTest(run), self.restored(run):
                self.edit(run, f"x {tag} {line}\n", "")
                self.refused("has 0")

    # M05

    def test_the_hud_weapon_is_drawn_everywhere(self):
        line = f"hudparts play=1000 {HUD}"
        for new, word, fails in (("", "has 0", "R4DUMP"),
                                 (f"x R4DUMP hudparts play=1000 st=3 pm=0 textures=act\\act_arm\n", "no HUD part of", "R4DUMP"),
                                 (f"x R4DUMP hudparts play=1000 st=2 pm=0 textures={AK}\n", "r4-a", "R4DUMP")):
            with self.subTest(word), self.restored("r4-b"):
                self.edit("r4-b", f"x {fails} {line}\n", new)
                self.refused(word)

    def pm(self, pm=2):
        for name in (*R4, "vk", "vk-b"):
            path = self.root / name / "game.log"
            path.write_text(path.read_text().replace("pm=0", f"pm={pm}").replace("wpn\\wpn_ak74", "wpn\\wpn_val"))

    def test_pm_comparison_has_its_own_verdict(self):
        self.refused("no HUD part of wpn\\wpn_val", self.val)
        self.pm(0)
        self.refused("no progressive", self.val)
        for name in (*R4, "vk", "vk-b"):
            path = self.root / name / "game.log"
            path.write_text(path.read_text().replace("pm=0", "pm=2"))
        report = self.passes(self.val)
        self.assertEqual(report["status"], "comparison passed, no control or fault run")
        self.assertEqual(report["not_run"], ["blend_linear", "control"])
        self.refused("takes no control or fault", lambda: self.val("--control", str(self.root / "shared")))
        self.limits({"faults": {"no_particles": {"stage": "encoded", "class": "effects", "min_pixels": None}}})
        self.refused("must lack exactly", self.val)

    def test_val_is_day_only(self):
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"]["sun"] = limits["viewpoints"]["day"]
        s.LIMITS.write_text(json.dumps(limits))
        self.refused("--val is the PM comparison",
                     lambda: self.run_score("--limits", str(s.LIMITS), "--val", faults=(), control=False,
                                            viewpoint="sun"))

    # M08

    def classed(self, rows):
        self.fault = "no_particles"
        self.edit("shared", "OGSR_VK_V5_FAULT=blend_linear", "OGSR_VK_V5_FAULT=no_particles")
        self.limits({"faults": {"no_particles": {"stage": "encoded", "class": "effects", "min_pixels": None}}})
        self.change("shared", "main.scene.encoded.raw", slice(48, 50), 0.5, FOUR[2:])
        self.change("shared", "main.scene.encoded.raw", rows, frames=FOUR[2:])

    def test_a_classed_fault_counts_inside_its_class(self):
        self.classed((slice(48, 50), slice(0, 8)))
        report = self.passes()
        self.assertEqual(report["fault_sizes"], {"no_particles": 16})  # half of the 32 effects pixels
        self.assertEqual(report["faults"]["no_particles"]["good_to_bad"], 32)
        self.change("shared", "main.scene.encoded.raw", (slice(48, 50), slice(0, 8)), 0.5, FOUR[2:])
        self.change("shared", "main.scene.encoded.raw", slice(52, 56), frames=FOUR[2:])
        report = self.failed("not detected")
        self.assertEqual(report["faults"]["no_particles"]["outside_class"]["good_to_bad"], 2 * 4 * base.N)

    def test_a_fault_smaller_than_half_its_class_is_not_detected(self):
        self.classed((slice(48, 49), slice(0, 6)))  # 12 of the 16
        self.failed("not detected")

    def test_the_floor_holds(self):
        self.classed((slice(48, 50), slice(0, 8)))
        s.MIN_FAULT = 33
        self.failed("over the fault frames, need 33")

    def test_sizes_are_computed_and_positive(self):
        self.limits({"faults": {"no_particles": {"stage": "encoded", "class": "effects", "min_pixels": 5}}})
        self.fault = "no_particles"
        self.refused("min_pixels null")
        self.fault = "blend_linear"
        for size in (0, -5):
            self.limits({"faults": {"blend_linear": {"stage": "encoded", "class": None, "min_pixels": None}},
                         "min_class_pixels": {"opaque": size, "self_lit": 1}})
            self.refused("above 0")

    def test_a_classless_fault_shows_its_pass_switched(self):
        line = "x R5VK collect fault pass play=1200 name=blend_linear switched=1\n"
        for new in ("", line.replace("switched=1", "switched=0"), line + line):
            with self.subTest(new), self.restored("shared"):
                self.edit("shared", line, new)
                self.refused("blend_linear pass")

    # M09

    def test_a_validation_line_fails_with_clean_counts(self):
        self.add("vk", "x R5VK game validation warning: something else")
        self.refused("validation message")

    def test_one_command_line_of_the_right_renderer(self):
        with self.restored("vk"):
            self.add("vk", "x CommandLine: [a.exe -nodlssg]")
            self.refused("one CommandLine line")
        self.edit("r4-b", " -nodlssg]", " -renderer_r5_vk -vk_validation]")
        self.refused("r4-b:")

    # self_lit

    def test_self_lit_is_gated_and_required(self):
        self.change("vk", "main.scene.encoded.raw", slice(52, 54), frames=FOUR)
        self.change("vk-b", "main.scene.encoded.raw", slice(52, 54), frames=FOUR)
        self.failed("self_lit")
        self.limits({"min_class_pixels": {"opaque": 1}})
        self.refused("no view gates self_lit")

    def test_no_emissive_is_on_its_run_alone(self):
        with self.restored("vk"):
            self.edit("vk", " -vk_validation]", " -vk_validation -r4_no_emissive ]")
            self.refused("vk: -r4_no_emissive is on")
        self.edit("noemissive", " -r4_no_emissive ", "")
        self.refused("noemissive: -r4_no_emissive is not on")

    def test_self_lit_needs_its_run_and_only_there(self):
        run = str(self.root / "shared")
        self.refused("needs --noemissive", lambda: self.run_score(
            "--limits", str(s.LIMITS), "--control", run, "--fault", f"{self.fault}={run}",
            faults=(), control=False, viewpoint="day"))
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"]["sun"] = {**limits["viewpoints"]["day"], "min_class_pixels": {"opaque": 1}}
        s.LIMITS.write_text(json.dumps(limits))
        self.refused("does not gate self_lit", lambda: self.run_score(
            "--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"), faults=(), control=False,
            viewpoint="sun"))

    # M08 sizes per class

    def test_fault_size_rule(self):
        s.MIN_FAULT = 20000
        self.assertEqual(s.fault_size("effects", 414195), 207098)
        self.assertEqual(s.fault_size("water", 1680622), 84032)  # no_water turned 258699 bad in V5
        self.assertEqual(s.fault_size("water", 1000), 20000)
        with self.assertRaisesRegex(Exception, "no fault size"):
            s.fault_size("sky", 1)

    def test_water_fault_needs_five_percent(self):
        mask = np.zeros((base.N, base.N), bool)
        mask[16:56] = True  # 2560 pixels a frame, 5120 over F3 and F4: 256 must turn bad
        self.addCleanup(setattr, s, "water_mask", s.water_mask)
        s.water_mask = lambda args, depth: lambda matrix: mask
        self.fault = "no_water"
        self.edit("shared", "OGSR_VK_V5_FAULT=blend_linear", "OGSR_VK_V5_FAULT=no_water")
        self.limits({"faults": {"no_water": {"stage": "encoded", "class": "water", "min_pixels": None}},
                     "min_class_pixels": {"opaque": 1, "self_lit": 1, "water": 1}})
        self.change("shared", "main.scene.encoded.raw", slice(48, 50), 0.5, FOUR[2:])
        self.change("shared", "main.scene.encoded.raw", slice(20, 22), frames=FOUR[2:])
        report = self.passes()
        self.assertEqual(report["fault_sizes"], {"no_water": 256})  # 256 turned bad, far below half
        self.change("shared", "main.scene.encoded.raw", slice(21, 22), 0.5, FOUR[2:])
        self.failed("not detected")

    # S05, S06

    def test_offset_tiles(self):
        rule = {"size": 16, "bad_share": 0.5}
        bad = np.zeros((40, 40), bool)
        bad[8:24, 8:24] = True  # straddles four grid tiles, a quarter of each
        self.assertEqual(s.bad_tiles(bad, rule), 0)
        self.assertEqual(s.extra_bad_tiles(bad, rule), 1)
        edge = np.zeros((40, 40), bool)
        edge[24:, 0:16] = True  # the rows the grid drops
        self.assertEqual(s.bad_tiles(edge, rule), 0)
        self.assertGreaterEqual(s.extra_bad_tiles(edge, rule), 1)
        whole = np.zeros((40, 40), bool)
        whole[:16, :16] = True  # a grid tile is not counted twice
        self.assertEqual((s.bad_tiles(whole, rule), s.extra_bad_tiles(whole, rule)), (1, 0))

    def test_offset_tiles_gate_v6(self):
        for name in ("vk", "vk-b"):
            self.change(name, "main.scene.encoded.raw", (slice(24, 40), slice(24, 40)), frames=FOUR)
        self.failed("offset or edge tiles")

    def test_foliage_above_two_percent_is_reported(self):
        for name in ("vk", "vk-b"):
            self.change(name, "main.scene.encoded.raw", (slice(16, 17), slice(0, 40)), frames=FOUR)
        report = self.score()[1]
        self.assertTrue(any("encoded trees" in k for k in report["foliage_above_2pct"]), report)

    # S07

    def test_one_record_per_frame(self):
        for run, line, word in (
                ("vk", "x R5VK collect capture play=800 sun=1 dropped_sections=0x0", "want 1"),
                ("r4-b", "x R4DUMP display play=800 rain=0 wetness=0 thunderbolt=0", "want 1"),
                ("r4-b", "x R4DUMP wind play=800 v=1,2", "wind lines"),
                ("shared", "x R5VK collect fault play=800 state=off", "once")):
            with self.subTest(word=word, run=run), self.restored(run):
                self.add(run, line)
                self.refused(word)

    # M01

    def census(self, *extra):
        out, err = io.StringIO(), io.StringIO()
        args = ["--viewpoint", "day", "--limits", str(s.LIMITS)]
        for flag, name in (("--r4-a", "r4-a"), ("--sunless", "sunless"), ("--nograss", "nograss"), ("--noemissive", "noemissive")):
            args += [flag, str(self.root / name)]
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = census_r4.main(args + list(extra))
        return code, json.loads(out.getvalue()) if out.getvalue() else err.getvalue()

    def test_census_needs_no_approval_and_no_vulkan(self):
        self.limits(status="draft", approver="")
        for name in ("vk", "vk-b", "shared"):
            shutil.rmtree(self.root / name)
        code, report = self.census("--frames", "800,1000,1200,1769", "--must", "1000")
        self.assertEqual(code, 0, report)
        self.assertEqual(report["chosen"], FOUR)
        self.assertEqual(report["fault_from"], 1200)
        self.assertEqual(report["not_measured"], [])
        self.assertEqual(report["candidates"]["800"]["self_lit"], 2 * base.N)
        self.assertEqual(report["candidates"]["800"]["trees"], 0)

    def test_census_refuses_too_few_candidates(self):
        code, message = self.census("--frames", "800,1000,1200")
        self.assertEqual((code, "at least 4" in message), (2, True), message)
        code, message = self.census("--frames", "700,1000,1200,1769")
        self.assertIn("exposure", message)

    def test_selection_rule(self):
        sizes = {f: {"sky": n} for f, n in zip((800, 900, 1000, 1100, 1200), (10, 10, 50, 10, 10))}
        self.assertEqual(census_r4.select(sizes, {"sky": 20}, None)[0], [800, 1000, 1100, 1200])
        self.assertEqual(census_r4.select(sizes, {"sky": 100}, None)[0], None)
        self.assertEqual(census_r4.select(sizes, {"sky": 20}, None, must=(900,))[0], [900, 1000, 1100, 1200])

    # M02, M03

    def test_freeze_checks_the_switches(self):
        paths = {n: self.root / n for n in ("exe", "release", "test")}
        paths["exe"].write_bytes(b"x")
        paths["release"].write_bytes(b"y")
        paths["test"].write_bytes(b"..OGSR_VK_V5_FAULT_FROM..")
        got = v6_freeze.pins(**paths)
        self.assertEqual(got["scorer_sha256"], s.digest())
        paths["release"].write_bytes(b"OGSR_VK_V5_FAULT")
        with self.assertRaisesRegex(ValueError, "release DLL holds"):
            v6_freeze.pins(**paths)
        paths["release"].write_bytes(b"y")
        paths["test"].write_bytes(b"OGSR_VK_V5_FAULT")
        with self.assertRaisesRegex(ValueError, "shared-fault is not in"):
            v6_freeze.pins(**paths)

    def test_kinds_zero_in_all_views(self):
        reports = [{"viewpoint": v, "not_covered": ["glass", "water"] if v != "pond" else ["glass"]}
                   for v in v6_freeze.VIEWS]
        self.assertEqual(v6_freeze.not_covered(reports), ["glass"])
        with self.assertRaises(ValueError):
            v6_freeze.not_covered(reports[:4])


if __name__ == "__main__":
    unittest.main()
