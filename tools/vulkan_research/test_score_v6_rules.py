"""The V6 rules of the lead's review (M03 to M09, S05 to S07), census_r4.py and v6_freeze.py, on the
synthetic runs of test_score_v5. Each refusal fails without its rule.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C
Seal hardening: GPT-6.3 Astra (Codex)
"""
import contextlib
import hashlib
import io
import json
import shutil
import unittest
from unittest.mock import patch
from pathlib import Path

import numpy as np

import census_r4
import check_run
import highlight_check as hc
import score_v5 as s
import test_score_v5 as base
import v6_freeze
import v6_seal
from test_score_v6 import Fixture

FOUR = [800, 1000, 1200, 1769]
AK = "wpn\\wpn_ak74"
HUD = "parts=st:act\\act_arm,st:wpn\\wpn_ak74"
R4 = ("r4-a", "r4-b", "sunless", "nograss", "noemissive")


OK_CONTROL = {"noemissive": "failed", "r4_b": "passed"}
RECORD_RUNS = ("r4-a", "r4-b", "sunless", "nograss", "vk")
KEYS = (*s.VIEWS, "day val")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def seal(run, launcher, after_the_fact=False):
    """Seals a run folder as it is now, as the launcher does."""
    (run / v6_seal.NAME).unlink(missing_ok=True)
    flag = "-r4_attach_dump_frames" if (run / "dump").exists() else "-level_live_frames"
    (run / "args.txt").write_text(flag + " " + ",".join(map(str, FOUR)))
    failed = run / "failed.txt"  # the launcher seals no such run; here the failed.txt rule is what is tested
    reason = failed.read_bytes() if failed.exists() else None
    failed.unlink(missing_ok=True)
    v6_seal.write(run, None if after_the_fact else launcher)
    if reason is not None:
        failed.write_bytes(reason)


def fill_capture(run, r4):
    """Supply the auxiliary planes absent from the V5 fixture and build small blind-only runs."""
    (run / "run.ltx").touch()
    (run / "exit.txt").touch()
    if r4:
        path = run / "dump" / "manifest.jsonl"
        path.parent.mkdir(exist_ok=True)
        rows = [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []
        keys = {(r["play_frame"], r["stage"], r["role"]) for r in rows}
        for f in FOUR:
            for stage, roles in v6_seal.R4.items():
                for role in roles:
                    if (f, stage, role) not in keys:
                        name = f"f{f}_{stage}_{role}.raw"
                        (path.parent / name).touch()
                        rows.append(dict(kind="dump", view="main", play_frame=f, stage=stage, role=role, file=name))
        path.write_text("".join(json.dumps(r) + "\n" for r in rows))
    else:
        for f in FOUR:
            for folder, names in v6_seal.VK.items():
                path = run / folder / f"f{f}"
                path.mkdir(parents=True, exist_ok=True)
                for name in names:
                    (path / f"main.{name}").touch()


def stub(root, key, name, launcher):
    """A run of a view that is not scored here: all a record reader looks at."""
    run = root / "rec" / key.replace(" ", "-") / name
    if (run / v6_seal.NAME).exists():
        return run
    run.mkdir(parents=True, exist_ok=True)
    fill_capture(run, name in R4)
    (run / "game.log").write_text(f"{key} {name}\n")
    (run / "hashes.json").write_text("[]")
    seal(run, launcher)
    return run


def entry(run):
    return {"path": str(run), "log_sha256": sha(run / "game.log"), "seal_sha256": sha(run / v6_seal.NAME)}


class Rules(Fixture):
    fault = "blend_linear"

    def setUp(self):
        super().setUp()
        for name in ("MIN_FAULT", "MIN_SELF_LIT"):
            self.addCleanup(setattr, s, name, getattr(s, name))
            setattr(s, name, 1)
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
                     f"x R5VK collect fault pass play={frame} name={self.fault} switched={3 * on}")
        for name in R4:
            self.edit(name, "[a.exe ", f"[a.exe -r4_reference_pose -r4_attach_dump_frames 800 "
                                       f"-r4_attach_dump_dir {self.root / name / 'dump'} ")
        for name in ("vk", "vk-b", "shared"):
            self.edit(name, "OGSR_VK_WORLD_CAPTURE=c", f"OGSR_VK_WORLD_CAPTURE={self.root / name / 'm'}")
        for name in (*R4, "vk", "vk-b", "shared"):
            fill_capture(self.root / name, name in R4)
            tag = "R4DUMP" if name in R4 else "R5VK"
            self.add(name, *(f"x {tag} hudparts play={f} {HUD}" for f in FOUR), f"x run {name}", "x N7PLACE applied",
                     "x N7PLACE at update=100 x=0 y=0 z=0 health=1.000 time=13:05 weather=default item=wpn_ak74",
                     *(f"x N7ENV update=100 time=13:05 weather=default desc={d} wind_velocity=400.000 "
                       f"wind_direction=1.0000 shafts=0.15000" for d in (0, 1)))
            if tag == "R5VK":
                path = self.root / name / "game.log"
                path.write_text(path.read_text().replace("R4DUMP wind play=", "R5VK collect wind play="))
        path = self.root / "sunless" / "hashes.json"
        path.write_text(path.read_text().replace('"Hash": "ltx"', '"Hash": "sunlessltx"'))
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
        table = {str(f): {"raw": {k: 0 if k == "glass" else 3 for k in s.KINDS},
                          "empty": dict.fromkeys(s.KINDS, 0)} for f in FOUR}
        self.launcher = self.root / "Run-V6.ps1"
        self.launcher.write_text("launcher")
        limits["launcher_sha256"] = {self.launcher.name: sha(self.launcher)}
        view.update(time="13:05", sunless_ltx_sha256="sunlessltx", candidates=FOUR, must_plays=[800],
                    census_file="census.json", r4_empty_entries=table, val_r4_empty_entries=table)
        limits["sav_sha256"] = "sav"
        others = {v: {"frames": FOUR, "min_class_pixels": {}} for v in s.VIEWS if v != "day"}
        for key in ("night", "sun", "shots"):
            others[key].update(control=True, shared_fault=True, faults=view["faults"])
        limits.update(viewpoints={"day": view, **others}, fault={"min_good_to_bad": 1, "min_good_to_bad_per_bad_to_good": 20},
                      release_exe_sha256="exe", test_module_sha256=base.TEST, scorer_sha256=s.digest(),
                      weapon_texture=AK, val_weapon_texture="wpn\\wpn_val")
        s.LIMITS.write_text(json.dumps(limits))
        self.record_census()

    # helpers

    def record_census(self, **change):
        """The census the limits record: its choice, and the minimums it was run with."""
        limits = json.loads(s.LIMITS.read_text())
        view = limits["viewpoints"]["day"]
        needs = {k: v for k, v in view["min_class_pixels"].items() if k not in s.NOT_IN_CENSUS}
        report = {"viewpoint": "day", "chosen": view["frames"],
                  "candidates": {str(f): dict.fromkeys([*needs, *(x["class"] for x in view["faults"].values()
                                                                  if x.get("class"))], 10**6) for f in FOUR},
                  "must": view["must_plays"],
                  "needs": needs, "fault_from": view["fault_from"], **change}
        data = json.dumps(report).encode()
        (self.root / "census.json").write_bytes(data)
        view["census_sha256"] = hashlib.sha256(data).hexdigest()
        s.LIMITS.write_text(json.dumps(limits))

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
        if view and {"min_class_pixels", "faults"} & set(view):
            self.record_census()

    def seal_all(self):
        self.normalise("day")
        for name in (*R4, "vk", "vk-b", "shared"):
            if (self.root / name).is_dir():
                seal(self.root / name, self.launcher)

    def blind_record(self, scored="day", **change):
        """The record v6_freeze.py blind writes, of the runs as they will be scored: real ones for the
        scored key, stubs for the others."""
        self.seal_all()
        runs = {key: {n: entry(self.root / n if key == scored else stub(self.root, key, n, self.launcher))
                      for n in RECORD_RUNS + (("noemissive",) if key == "lamp" else ())} for key in KEYS}
        record = {"limits_sha256": sha(s.LIMITS), "scorer_sha256": s.digest(),
                  "frames": {key: FOUR for key in KEYS}, "runs": runs, **change}
        (self.root / "blind.json").write_text(json.dumps(record))
        return str(self.root / "blind.json")

    def score(self, *extra, blind=None):
        run = str(self.root / "shared")
        extra = ("--blind", blind or self.blind_record(), *extra)
        return self.run_score("--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"), "--control", run, "--fault", f"{self.fault}={run}", *extra,
                              faults=(), control=False, viewpoint="day")

    def val(self, *extra):
        extra = ("--blind", self.blind_record("day val"), *extra)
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
                             ({"imr_sha256": "x"}, "imr is not"), ({"script_sha256": ""}, "script_sha256 is not pinned"),
                             ({"sunless_ltx_sha256": "x"}, "sunless: ltx is not")):
            with self.subTest(change):
                old = s.LIMITS.read_text()
                self.limits(change)
                self.refused(word)
                s.LIMITS.write_text(old)
        for change, word in (({"release_exe_sha256": "x"}, "not the frozen exe"),
                             ({"sav_sha256": "x"}, "sav is not"),
                             ({"reused_r4_exe_sha256": "x"}, "allows no reused_r4_exe_sha256"),
                             ({"validation_off": ["vk-b"]}, "allows no validation_off"),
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
        line = f"x R4DUMP hudparts play=1000 {HUD}\n"
        head = "x R4DUMP hudparts play=1000 "
        for new, word in (("", "has 0"), (line + head + "junk\n", "has 2"), (head + "st=3 pm=0\n", "is not 'parts="),
                          (head + "parts=st:act\\act_arm\n", "no st HUD part of"),
                          (head + f"parts=pm:{AK},st:act\\act_arm\n", "no st HUD part of"),
                          (head + f"parts=st:{AK}\n", "other HUD parts than r4-a")):
            with self.subTest(word=word, new=new), self.restored("r4-b"):
                self.edit("r4-b", line, new)
                self.refused(word)

    def pm(self, parts="parts=st:act\\act_arm,pm:wpn\\wpn_val"):
        for name in (*R4, "vk", "vk-b"):
            path = self.root / name / "game.log"
            path.write_text(path.read_text().replace(HUD, parts))

    def test_pm_comparison_has_its_own_verdict(self):
        for name in (*R4, "vk", "vk-b"):  # the placement line names the Val; the meshes do not yet
            self.edit(name, "item=wpn_ak74", "item=wpn_val")
        self.refused("no pm HUD part of wpn\\wpn_val", self.val)
        kept = {name: (self.root / name / "game.log").read_text() for name in (*R4, "vk", "vk-b")}
        self.pm("parts=st:wpn\\wpn_val,pm:act\\act_arm")  # the Val on an ST mesh with PM hands
        self.refused("no pm HUD part", self.val)
        for name, text in kept.items():
            (self.root / name / "game.log").write_text(text)
        self.pm()
        report = self.passes(self.val)
        self.assertEqual(report["status"], "comparison passed, no control or fault run")
        self.assertEqual(report["not_run"], ["blend_linear", "control"])
        self.assertTrue(report["val"])
        self.refused("takes no control or fault", lambda: self.val("--control", str(self.root / "shared")))
        self.limits({"min_class_pixels": {"opaque": 1, "self_lit": 4 * base.N + 1}})
        report = self.failed("over F1 and F2", self.val)
        self.assertTrue(any("over F3 and F4" in f for f in report["failures"]), report["failures"])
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
        for f in FOUR:
            self.edit("shared", f"play={f} name=blend_linear", f"play={f} name=no_particles")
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
        s.MIN_FAULT = 17  # the class must hold 2 x 17 = 34 pixels, F3 and F4 hold 32
        self.failed("over the fault frames, need 34")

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
        line = "x R5VK collect fault pass play=1200 name=blend_linear switched=3\n"
        for new in ("", line.replace("switched=3", "switched=0"), line + line):
            with self.subTest(new), self.restored("shared"):
                self.edit("shared", line, new)
                self.refused("blend_linear pass")

    # M09

    def test_a_fault_counts_nothing_before_it_starts(self):
        self.edit("shared", "play=800 name=blend_linear switched=0", "play=800 name=blend_linear switched=1")
        self.refused("blend_linear pass")

    def test_a_classed_fault_logs_its_draws_too(self):
        self.classed((slice(48, 50), slice(0, 8)))
        self.edit("shared", "play=1200 name=no_particles switched=3", "play=1200 name=no_particles switched=0")
        self.refused("no_particles pass")

    def test_earlier_stages_are_compared_as_bytes(self):
        limits = {"blend_linear": {"stage": "toned", "class": None, "min_pixels": None}}
        self.limits({"faults": limits})
        self.change("shared", "main.display.toned.raw", slice(48, 56), frames=FOUR[2:])
        self.change("shared", "main.scene.encoded.raw", slice(48, 50), 0.5, FOUR[2:])
        self.passes()
        path = self.root / "shared" / "m" / "f1200" / "main.scene.encoded.raw"
        data = np.frombuffer(path.read_bytes(), "<f2").reshape(base.N, base.N, 4).copy()
        data[0, 0, 3] = 0.25  # alpha only: the colour is the same
        path.write_bytes(data.tobytes())
        self.failed("already changes encoded")

    def test_a_validation_line_fails_with_clean_counts(self):
        self.add("vk", "x R5VK game validation warning: something else")
        self.refused("validation message")

    def test_the_role_names_the_renderer(self):
        path = self.root / "r4-b" / "game.log"
        path.write_text((self.root / "vk" / "game.log").read_text() + "x another run\n")
        self.refused("r4-b: its command line says renderer vk, want r4")

    def test_a_copied_log_is_no_repeat(self):
        shutil.copy2(self.root / "r4-a" / "game.log", self.root / "r4-b" / "game.log")
        self.refused("byte for byte another run's")

    def test_a_refusal_leaves_no_old_report(self):
        out = self.root / "report.json"
        out.write_text("{}")
        (self.root / "r4-b" / "failed.txt").write_text("x")
        self.refused("failed.txt", lambda: self.score("--out", str(out)))
        self.assertFalse(out.exists())

    def test_the_blind_check_checks_the_vulkan_dll(self):
        self.limits(release_module_sha256="x")
        self.refused("not the frozen release DLL", lambda: self.score("--r4-only"))

    def test_lens_and_draw_counts_in_every_run(self):
        self.edit("sunless", "lens play=800 hud_lens=0", "lens play=800 hud_lens=1")
        self.failed("lens entries of sunless")
        with self.restored("nograss"):
            self.edit("nograss", "drawcounts play=800 forward=3", "drawcounts play=800 forward=2")
            self.failed("draw counts of nograss")
        self.edit("nograss", "drawcounts play=800 forward=3", "drawcounts play=800 forward=3 forward=3")
        self.refused("name a kind twice")

    def test_a_kind_may_be_fewer_only_where_written_down(self):
        self.edit("noemissive", "emissive=3", "emissive=0")
        self.passes()
        self.edit("noemissive", "particles=3", "particles=0")
        self.failed("draw counts of noemissive")

    def test_a_fault_may_remove_its_own_kind_on_its_frames(self):
        self.classed((slice(48, 50), slice(0, 8)))
        counts = "drawcounts play=1200 forward=3 wallmarks=3 emissive=3 particles="
        self.edit("shared", counts + "3", counts + "0")
        self.passes()
        counts = counts.replace("1200", "800")
        self.edit("shared", counts + "3", counts + "0")
        self.failed("draw counts of fault-no_particles")

    def test_wind_and_presentations_under_the_runs_own_tag(self):
        for run, line, word in (("r4-b", "x R5VK collect wind play=800 v=1,2", "has 'R5VK collect wind' lines"),
                                ("vk", "x R4DUMP wind play=800 v=1,2", "has 'R4DUMP wind' lines"),
                                ("r4-b", "x R5VK world presented dev=1", "Vulkan presentations")):
            with self.subTest(run=run, line=line), self.restored(run):
                self.add(run, line)
                self.refused(word)

    def test_one_weather_field_each(self):
        with self.assertRaisesRegex(check_run.Refused, "logged twice"):
            check_run.check_dry("x R4DUMP display play=5 rain=1 rain=0 wetness=0 thunderbolt=0", [5])

    def test_placement_time_and_weather_match_the_view(self):
        for old, new, word in (("time=13:05", "time=12:00", "placed at 12:00"),
                               ("weather=default", "weather=rainy", "weather rainy"),
                               ("N7PLACE at update=100 ", "N7PLACE at update=101 ", "want one")):
            with self.subTest(new=new), self.restored("vk"):
                self.edit("vk", old, new)
                self.refused(word)
        self.edit("vk", "time=13:05", "time=13:07")
        self.passes()

    def test_one_command_line_of_the_right_renderer(self):
        with self.restored("vk"):
            self.add("vk", "x CommandLine: [a.exe -nodlssg]")
            self.refused("one CommandLine line")


    # B1

    def test_the_full_score_needs_the_blind_record(self):
        run = str(self.root / "shared")
        bare = lambda: self.run_score("--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"),
                                      "--control", run, "--fault", f"{self.fault}={run}", faults=(), control=False,
                                      viewpoint="day")
        self.seal_all()
        self.refused("only with --blind", bare)
        for change, word in (({"limits_sha256": "x"}, "another limits file"), ({"scorer_sha256": "x"}, "another scorer")):
            path = self.blind_record(**change)
            self.refused(word, lambda: self.score(blind=path))
        path = self.blind_record()
        self.add("vk", "x a later run")  # a primary run replaced under the same pins
        self.normalise("day")  # as run_score will leave it
        seal(self.root / "vk", self.launcher)
        self.refused("vk is not the run", lambda: self.score(blind=path))

    # B4

    def test_sunless_is_another_input(self):
        hashes = self.root / "sunless" / "hashes.json"
        old = hashes.read_text(), s.LIMITS.read_text(), (self.root / "sunless" / "run.ltx").read_text()
        hashes.write_text(old[0].replace('"Hash": "sunlessltx"', '"Hash": "ltx"'))
        self.limits({"sunless_ltx_sha256": "ltx"})
        (self.root / "sunless" / "run.ltx").write_text("a 1\nr2_sun_lumscale 1\n")
        self.refused("sunless ltx pin is the baseline")
        hashes.write_text(old[0])
        s.LIMITS.write_text(old[1])
        self.refused("want 0")
        (self.root / "sunless" / "run.ltx").write_text(old[2])
        (self.root / "r4-a" / "run.ltx").write_text("a 1\nr2_sun_lumscale 0\n")
        self.refused("want above 0")

    def test_captures_and_dumps_stay_in_their_run(self):
        with self.restored("vk"):
            self.edit("vk", str(self.root / "vk" / "m"), str(self.root / "vk-b" / "m"))
            self.refused("OGSR_VK_WORLD_CAPTURE is not inside")
        self.edit("r4-b", str(self.root / "r4-b" / "dump"), str(self.root / "r4-a" / "dump"))
        self.refused("r4-b: its dump folder is not inside")

    def test_one_hash_per_input(self):
        path = self.root / "r4-b" / "hashes.json"
        entries = json.loads(path.read_text())
        path.write_text(json.dumps(entries + [{"Path": "y.ltx", "Hash": "ltx"}]))
        self.refused("names one input twice")

    # B5

    def test_exact_switches_and_the_r4_modes(self):
        with self.restored("vk"):
            self.edit("vk", "-renderer_r5_vk ", "-renderer_r5_vk_suffix ")
            self.refused("says renderer r4, want vk")
        for switch in ("-r4_reference_pose", "-r4_attach_dump_dir"):
            with self.subTest(switch), self.restored("r4-b"):
                self.edit("r4-b", switch + " ", switch + "_x ")
                self.refused(f"{switch} is not on")

    def test_presentations_are_counted_once(self):
        self.normalise("day")
        line = "x R5VK world presented generation=1 serial=0\n"
        self.edit("vk", "x R5VK world presented generation=1 serial=1\n", line)
        check = lambda: s.check_vk_rows({"vk": self.root / "vk"}, {"vk": "vk"}, FOUR)
        with self.assertRaisesRegex(Exception, "already presented"):
            check()
        self.edit("vk", line, "x R5VK world presented\n")
        with self.assertRaisesRegex(Exception, "names no generation"):
            check()

    def test_every_section_is_written(self):
        for old, new in (("sun=1 written=1", "sun=1 written=0"), ("written=1 lights=1", "written=1 lights=0")):
            with self.subTest(new), self.restored("vk"):
                self.edit("vk", old, new)
                self.refused("did not write every captured section")

    def test_one_fault_pass_row_whatever_its_name(self):
        self.add("shared", "x R5VK collect fault pass play=1200 name=no_water switched=0")
        self.refused("blend_linear pass")

    def test_placement_shows_the_weapon_and_the_shafts(self):
        for old, new, word in (("item=wpn_ak74", "item=none", "placed holding none"),
                               ("shafts=0.15000", "shafts=0.05000", "shafts=0.15"),
                               ("desc=1 ", "desc=0 ", "shafts=0.15")):
            with self.subTest(new), self.restored("vk"):
                self.edit("vk", old, new)
                self.refused(word)

    # B2

    def test_census_refuses_a_wrong_run_set(self):
        def refused(word, *extra):
            code, message = self.census(*extra)
            self.assertEqual(code, 2, message)
            self.assertIn(word, message)

        report = self.census()[1]
        self.assertEqual(report["sources"]["r4-a"],
                         hashlib.sha256((self.root / "r4-a" / "game.log").read_bytes()).hexdigest())
        refused("same folder as r4-a", "--nograss", str(self.root / "r4-a"))
        refused("same folder as sunless", "--noemissive", str(self.root / "sunless"))
        (self.root / "sunless" / "failed.txt").write_text("x")
        refused("failed.txt")
        (self.root / "sunless" / "failed.txt").unlink()
        with self.restored("nograss"):
            self.edit("nograss", " -r4_no_grass ", " ")
            refused("-r4_no_grass is not on")
        for key in ("exe", "imr", "sav"):
            with self.subTest(key), self.restored("nograss", "hashes.json"):
                path = self.root / "nograss" / "hashes.json"
                path.write_text(path.read_text().replace(f'"Hash": "{key}"', '"Hash": "other"'))
                refused(f"nograss: {key} differs")
        with self.restored("sunless", "run.ltx"):
            (self.root / "sunless" / "run.ltx").write_text("a 2\nr2_sun_lumscale 0\n")
            refused("more than r2_sun_lumscale")
        path = self.root / "nograss" / "dump" / "manifest.jsonl"
        path.write_text(path.read_text().replace("1.0, 0.0", "1.0, 0.5"))
        refused("nograss frame 800")

    # self_lit

    def test_the_frames_are_the_census_choice(self):
        for change, word in (({"chosen": [800, 1000, 1200, 1300]}, "census chosen frames"),
                             ({"candidates": {"800": {}}}, "census candidates"),
                             ({"must": [900]}, "census must plays"), ({"needs": {}}, "census minimums")):
            with self.subTest(word):
                self.record_census(**change)
                self.refused(word)
        self.record_census()
        (self.root / "census.json").write_bytes(b"{}")
        self.refused("not the recorded census")
        self.record_census()
        self.limits({"fault_from": 1100})
        self.refused("third census frame")

    def test_empty_entries_are_measured_and_never_borrowed(self):
        self.limits({"r4_empty_entries": None})
        self.refused("not filled")
        limits = json.loads(s.LIMITS.read_text())
        del limits["viewpoints"]["day"]["r4_empty_entries"]
        s.LIMITS.write_text(json.dumps(limits))
        self.refused("r4_empty_entries is missing")

    def test_the_self_lit_minimum_has_a_floor(self):
        s.MIN_SELF_LIT = 2000
        self.refused("below 2000")

    def test_a_missing_emissive_term_fails_the_class(self):
        off = self.root / "noemissive" / "dump"
        for name in ("vk", "vk-b"):
            for frame in FOUR:  # Vulkan draws R4's picture without the emissive passes
                shutil.copy2(off / f"f{frame}_pre_tonemap_scene_color.raw",
                             self.root / name / "m" / f"f{frame}" / "main.scene.encoded.raw")
        self.failed("Vulkan encoded self_lit: bad 1.00000")

    def test_a_wrong_emissive_colour_fails_the_class(self):
        for name in ("vk", "vk-b"):
            self.change(name, "main.scene.encoded.raw", (slice(52, 54), slice(None), 1), 0.9, FOUR)
        self.failed("encoded self_lit")

    def test_self_lit_is_gated_at_any_size(self):
        self.limits(min_frame_gate_pixels=100000)
        for name in ("vk", "vk-b"):  # 8 of one frame's 128 pixels; 8 of 512 pooled is under 2%
            self.change(name, "main.scene.encoded.raw", (slice(52, 53), slice(0, 8)), frames=FOUR[:1])
        report = self.failed("frame 800 Vulkan encoded self_lit")
        self.assertFalse(any("all frames" in f for f in report["failures"]), report["failures"])

    def test_self_lit_is_required(self):
        self.limits({"min_class_pixels": {"opaque": 1}})
        self.refused("no view gates self_lit")

    def test_no_emissive_is_on_its_run_alone(self):
        with self.restored("vk"):
            self.edit("vk", " -vk_validation]", " -vk_validation -r4_no_emissive ]")
            self.refused("vk: -r4_no_emissive is on")
        self.edit("noemissive", " -r4_no_emissive ", "")
        self.refused("noemissive: -r4_no_emissive is not on")

    def test_self_lit_negative_control(self):
        report = self.passes()
        self.assertEqual(report["self_lit_control"], {str(f): OK_CONTROL for f in FOUR})
        # An R4 without its emissive passes that differs in nothing leaves the class empty: the control
        # "passes", and the score fails.
        for frame in FOUR:
            name = f"f{frame}_pre_tonemap_scene_color.raw"
            shutil.copyfile(self.root / "r4-a" / "dump" / name, self.root / "noemissive" / "dump" / name)
        report = self.failed("self_lit negative control")
        self.assertEqual(report["self_lit_control"][str(FOUR[0])]["noemissive"], "passed")

    def test_a_run_left_out_is_never_a_pass(self):
        run = str(self.root / "shared")
        def bare():
            return self.run_score("--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"), "--blind",
                                  self.blind_record(), faults=(), control=False, viewpoint="day")
        original = s.LIMITS.read_text()
        fault = {self.fault: {"stage": "encoded", "class": None, "min_pixels": None}}
        for entry in ({},  # as signed for the five other views: control, one fault, shared
                      {"control": False, "shared_fault": False},  # the fault is still listed
                      {"faults": {}, "shared_fault": False}):  # the control is still listed
            with self.subTest(entry):
                s.LIMITS.write_text(original)
                self.limits({"faults": fault, **entry})
                code, report = bare()
                self.assertNotEqual((code, report["status"]), (0, "gate_passed"), report)
                self.assertEqual(report["status"], "incomplete")

    def test_a_view_without_control_or_fault_passes_whole(self):
        self.limits({"faults": {}, "control": False, "shared_fault": False})
        report = self.passes(lambda: self.run_score(
            "--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"), "--blind", self.blind_record(),
            faults=(), control=False, viewpoint="day"))
        self.assertEqual((report["status"], report["not_run"]), ("gate_passed", []))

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
        s.water_mask = lambda args, depth, play=None: lambda matrix: mask
        self.fault = "no_water"
        self.edit("shared", "OGSR_VK_V5_FAULT=blend_linear", "OGSR_VK_V5_FAULT=no_water")
        for f in FOUR:
            self.edit("shared", f"play={f} name=blend_linear", f"play={f} name=no_water")
        self.limits({"faults": {"no_water": {"stage": "encoded", "class": "water", "min_pixels": None}},
                     "min_class_pixels": {"opaque": 1, "self_lit": 1, "water": 1}, "level_sha256": "x"})
        self.change("shared", "main.scene.encoded.raw", slice(48, 50), 0.5, FOUR[2:])
        self.change("shared", "main.scene.encoded.raw", slice(20, 22), frames=FOUR[2:])
        report = self.passes()
        self.assertEqual(report["fault_sizes"], {"no_water": 256})  # 256 turned bad, far below half
        self.change("shared", "main.scene.encoded.raw", slice(21, 22), 0.5, FOUR[2:])
        self.failed("not detected")

    def test_water_draws_of_one_play_do_not_overwrite_each_other(self):
        row = lambda play, mesh: f"x LEVELFORWARDDRAW 5 {play} main 0 2 7 0 {mesh} 0 0 {mesh * 3} 3 {mesh * 3} 3"
        row = lambda play, mesh, i=None: (f"x LEVELFORWARDDRAW 5 {play} main {mesh % 2 if i is None else i} 2 7 0 "
                                          f"{mesh} 0 0 {mesh * 3} 3 {mesh * 3} 3")
        head = lambda play, n: f"x LEVELFORWARD 5 {play} main {n} 1 0"
        text = "\n".join([head(800, 2), head(900, 1), row(800, 0), row(800, 1), row(900, 2)])  # one visual, 3 meshes
        self.assertEqual(len(s.water_rows(text, 800)), 2)
        self.assertEqual(len(s.water_rows(text, 900)), 1)
        for bad, word in ((text.replace(head(800, 2), head(800, 3)), "do not match"),
                          (text + "\n" + row(800, 4, 1), "do not match"),
                          (text + "\n" + head(800, 2), "2 LEVELFORWARD lines")):
            with self.assertRaisesRegex(Exception, word):
                s.water_rows(bad, 800)

    def test_v6_water_comes_from_the_vk_log_alone(self):
        import argparse
        import sys
        sys.path.insert(0, str(Path(s.__file__).with_name("pond")))
        import water_geom as wg
        for name, fake in (("load_geom", lambda path: None), ("mesh", lambda level, *v: np.full((1, 3, 3), v[0]))):
            self.addCleanup(setattr, wg, name, getattr(wg, name))
            setattr(wg, name, fake)
        for name, fake in (("project", lambda tris, m: tris), ("raster", lambda tris, depth: (None, set(tris.flat)))):
            self.addCleanup(setattr, wg, name, getattr(wg, name))
            setattr(wg, name, fake)
        row = lambda mesh: (f"x LEVELFORWARD 5 800 main 1 1 0\n"
                            f"x LEVELFORWARDDRAW 5 800 main 0 2 7 0 {mesh} 0 0 0 3 0 3\n")
        self.add("vk", row(4).rstrip())
        stale = self.root / "old.log"
        stale.write_text(row(9))
        args = argparse.Namespace(vk=self.root / "vk", level=__file__, draw_logs=None, level_sha256=None)
        self.assertEqual(s.water_mask(args, None, 800)(np.zeros(16)), {4})
        args.draw_logs = [str(stale)]
        with self.assertRaisesRegex(Exception, "no --draw-logs"):
            s.water_mask(args, None, 800)

    # S05, S06

    def test_offset_tiles(self):
        rule = {"size": 16, "bad_share": 0.5}
        bad = np.zeros((40, 40), bool)
        bad[8:24, 8:24] = True  # straddles four grid tiles, a quarter of each
        self.assertEqual(s.bad_tiles(bad, rule), 0)
        self.assertEqual(s.extra_bad_tiles(bad, rule), 1)
        edge = np.zeros((41, 41), bool)
        edge[32:, 0:16] = True  # 144 of 256 in the edge tile only; the last stride tile holds 128, not more
        self.assertEqual(s.bad_tiles(edge, rule), 0)
        self.assertEqual(s.extra_bad_tiles(edge, rule), 1)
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
                ("r4-b", "x R4DUMP wind play=800 v=1,2", "wind' lines"),
                ("shared", "x R5VK collect fault play=800 state=off", "once")):
            with self.subTest(word=word, run=run), self.restored(run):
                self.add(run, line)
                self.refused(word)

    # M01

    def census(self, *extra, drop=()):
        out, err = io.StringIO(), io.StringIO()
        for name in R4:
            seal(self.root / name, self.launcher, after_the_fact=True)
        args = ["--viewpoint", "day", "--limits", str(s.LIMITS)]
        for flag, name in (("--r4-a", "r4-a"), ("--sunless", "sunless"), ("--nograss", "nograss"),
                           ("--noemissive", "noemissive")):
            if flag not in drop:
                args += [flag, str(self.root / name)]
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                code = census_r4.main(args + list(extra))
            except SystemExit as stop:
                code = stop.code
        return code, json.loads(out.getvalue()) if out.getvalue() else err.getvalue()

    def test_census_needs_no_approval_and_no_vulkan(self):
        self.limits({"must_plays": [1000]}, status="draft", approver="")
        for name in ("vk", "vk-b", "shared"):
            shutil.rmtree(self.root / name)
        code, report = self.census()
        self.assertEqual(code, 0, report)
        self.assertEqual(report["chosen"], FOUR)
        self.assertEqual(report["must"], [1000])
        self.assertEqual(report["fault_from"], 1200)
        self.assertEqual(report["not_measured"], [])
        self.assertEqual(report["candidates"]["800"]["self_lit"], 2 * base.N)
        self.assertEqual(report["candidates"]["800"]["trees"], 0)

    def test_census_refuses_what_it_cannot_measure(self):
        for drop, word in (("--sunless", "--sunless"), ("--nograss", "--nograss"),
                           ("--noemissive", "give --noemissive")):
            code, message = self.census(drop=(drop,))
            self.assertEqual((code, word in message), (2, True), message)
        self.limits({"candidates": [800, 1000, 1200]})
        self.assertIn("at least 4", self.census()[1])
        self.limits({"candidates": [700, 1000, 1200, 1769]})
        self.assertIn("exposure", self.census()[1])
        self.limits({"candidates": FOUR, "must_plays": [900]})
        self.assertIn("must play", self.census()[1])
        self.limits({"must_plays": []})
        self.assertIn("must_plays", self.census()[1])
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"]["shots"] = limits["viewpoints"]["day"]
        s.LIMITS.write_text(json.dumps(limits))
        self.assertIn("recoil play", self.census("--viewpoint", "shots")[1])

    def test_selection_rule(self):
        sizes = {f: {"sky": n} for f, n in zip((800, 900, 1000, 1100, 1200), (10, 10, 50, 10, 10))}
        self.assertEqual(census_r4.select(sizes, {"sky": 20}, None)[0], [800, 1000, 1100, 1200])
        self.assertEqual(census_r4.select(sizes, {"sky": 100}, None)[0], None)
        self.assertEqual(census_r4.select(sizes, {"sky": 20}, None, must=(900,))[0], [900, 1000, 1100, 1200])

    # M02, M03, S4

    def test_freeze_checks_the_switches_and_names(self):
        paths = {n: self.root / n for n in ("exe", "release", "test")}
        paths["exe"].write_bytes(b"x")
        paths["release"].write_bytes(b"y")
        good = b"OGSR_VK_V5_FAULT_FROM blend_linear no_shafts no_water no_particles"
        paths["test"].write_bytes(good)
        got = v6_freeze.pins(**paths, launchers=[paths["exe"]])
        self.assertEqual(got["scorer_sha256"], s.digest())
        self.assertEqual(got["launcher_sha256"], {"exe": hashlib.sha256(b"x").hexdigest()})
        for release in (b"OGSR_VK_V5_FAULT", b"..no_water.."):
            paths["release"].write_bytes(release)
            with self.assertRaisesRegex(ValueError, "release DLL holds"):
                v6_freeze.pins(**paths)
        paths["release"].write_bytes(b"y")
        for test, word in ((b"OGSR_VK_V5_FAULT", "shared-fault is not in"),
                           (good.replace(b"no_shafts", b""), "lacks the signed faults")):
            paths["test"].write_bytes(test)
            with self.assertRaisesRegex(ValueError, word):
                v6_freeze.pins(**paths)

    def record_reports(self, full=True):
        """Six reports over real, sealed folders, as the scorer writes them, and their lamp highlight."""
        out = []
        for key in KEYS:
            view, val = key.split()[0], key == "day val"
            names = RECORD_RUNS + (("noemissive",) if view == "lamp" else ())
            out.append({
                "viewpoint": view, "val": val, "vulkan_scored": full, "failures": [], "not_run": [],
                "status": v6_freeze.VAL_PASSED if val and full else "gate_passed",
                "limits_file": {"sha256": sha(s.LIMITS)}, "scorer_sha256": s.digest(),
                "runs": {n: entry(stub(self.root, key, n, self.launcher)) for n in names},
                "not_covered": ["glass", "water"] if view != "sun" else ["glass"],
                "frames": {str(f): {} for f in FOUR}, "file_sha256": f"sha of {key}",
                "self_lit_control": {str(f): dict(OK_CONTROL) for f in FOUR} if view == "lamp" else {}})
            if full:
                runs = out[-1]["runs"]
                runs["vk-b"] = entry(stub(self.root, key, "vk-b", self.launcher))
                if not val and view != "lamp":
                    shared = entry(stub(self.root, key, "shared", self.launcher))
                    runs["control"] = runs["fault-blend_linear"] = shared
        lamp = next(r for r in out if r["viewpoint"] == "lamp")
        side, names = ("vulkan", ("r4-a", "r4-b", "vk")) if full else ("repeat", ("r4-a", "r4-b"))
        part = {"status": "passed", "control_clamped": {"status": "failed"}}
        highlight = {"side": side, "status": "passed", "limits_sha256": sha(s.LIMITS),
                     "report_sha256": lamp["file_sha256"], "frames": FOUR, "r4_repeat": part,
                     "runs": {n: lamp["runs"][n]["path"] for n in names},
                     "logs": {n: lamp["runs"][n]["log_sha256"] for n in names}, **({"vk": part} if full else {})}
        return out, highlight

    def blinded(self):
        """A blind record on disk and the full reports scored with it."""
        reports, repeat = self.record_reports(full=False)
        record = v6_freeze.blind(reports, repeat, s.LIMITS)
        path = self.root / "blind.json"
        path.write_text(json.dumps(record))
        full, highlight = self.record_reports()
        for report in full:
            report["blind_sha256"] = sha(path)
        return record, path, full, highlight

    def test_the_blind_record_wants_everything(self):
        blind, repeat = self.record_reports(full=False)
        record = v6_freeze.blind(blind, repeat, s.LIMITS)
        self.assertEqual(sorted(record["runs"]), sorted(KEYS))
        lamp = s.VIEWS.index("lamp")

        def changed(i, **change):
            return [*blind[:i], {**blind[i], **change}, *blind[i + 1:]]
        twice = {**blind[0]["runs"], "r4-b": blind[0]["runs"]["r4-a"]}
        for bad, word in ((blind[1:], "want one report"),
                          (changed(5, viewpoint="night"), "want one report"),
                          ([{**r, "runs": {}} for r in blind], "want the runs"),  # empty run maps
                          (changed(lamp, runs={n: v for n, v in blind[lamp]["runs"].items() if n != "noemissive"}),
                           "want the runs"),
                          (changed(0, frames={"800": {}}), "the limits sign"),
                          (changed(0, runs=twice), "given twice"),
                          (changed(0, status="gate_failed"), "not a passed blind"),
                          (changed(0, scorer_sha256="c"), "2 limits files"),
                          ([{**r, "scorer_sha256": "c"} for r in blind], "another scorer"),
                          ([{**r, "limits_file": {"sha256": "z"}} for r in blind], "another limits file")):
            with self.subTest(word), self.assertRaisesRegex(Exception, word):
                v6_freeze.blind(bad, repeat, s.LIMITS)
        for control in (None, {}, {"800": OK_CONTROL},
                        {**blind[lamp]["self_lit_control"], "800": {**OK_CONTROL, "noemissive": "passed"}}):
            with self.assertRaisesRegex(ValueError, "negative control"):
                v6_freeze.blind(changed(lamp, self_lit_control=control), repeat, s.LIMITS)
        for name, word in (("game.log", "game.log"), ("seal.json", "seal.json")):
            path = Path(blind[1]["runs"]["vk"]["path"]) / name
            old = path.read_bytes()
            path.write_bytes(old + b" ")
            with self.assertRaisesRegex(Exception, f"not the run it was written from .{word}"):
                v6_freeze.blind(blind, repeat, s.LIMITS)
            path.write_bytes(old)

    def test_the_highlight_is_of_this_report_and_its_parts(self):
        blind, repeat = self.record_reports(full=False)
        v6_freeze.blind(blind, repeat, s.LIMITS)
        lamp = s.VIEWS.index("lamp")
        rerun = [*blind[:lamp], {**blind[lamp], "file_sha256": "a rerun into the same folders"}, *blind[lamp + 1:]]
        with self.assertRaisesRegex(ValueError, "--side repeat"):
            v6_freeze.blind(rerun, repeat, s.LIMITS)
        clamp_passed = {"status": "passed", "control_clamped": {"status": "passed"}}
        for change in ({"status": "failed"}, {"limits_sha256": "z"}, {"frames": [800]}, {"logs": {}},
                       {"runs": {}}, {"r4_repeat": clamp_passed},
                       {"r4_repeat": {"status": "failed", "control_clamped": {"status": "failed"}}}):
            with self.subTest(change), self.assertRaisesRegex(ValueError, "--side repeat"):
                v6_freeze.blind(blind, {**repeat, **change}, s.LIMITS)

    def test_the_summary_wants_six_full_passes_under_one_record(self):
        record, path, good, full = self.blinded()
        got = v6_freeze.summary(good, full, path, s.LIMITS)
        self.assertEqual((got["zero_in_all_views"], got["blind_sha256"]), (["glass"], sha(path)))

        def changed(i, **change):
            return [*good[:i], {**good[i], **change}, *good[i + 1:]]
        for bad, word in ((good[:5], "one --val report"), (good[1:], "want one report"),
                          (changed(5, vulkan_scored=False), "not a full pass"),
                          (changed(3, status="incomplete"), "not a full pass"),
                          (changed(3, not_run=["control"]), "not run"),
                          (changed(3, scorer_sha256="c"), "2 limits files or scorers"),
                          ([{**r, "scorer_sha256": "c"} for r in good], "current limits file and scorer"),
                          (changed(3, blind_sha256="another record"), "not scored with this blind record"),
                          (changed(3, runs={**good[3]["runs"], "vk": {"log_sha256": "x", "seal_sha256": "x"}}),
                           "not the run of the blind record")):
            with self.subTest(word), self.assertRaisesRegex(ValueError, word):
                v6_freeze.summary(bad, full, path, s.LIMITS)
        with self.assertRaisesRegex(ValueError, "--side vulkan"):
            v6_freeze.summary(good, {**full, "vk": {"status": "passed", "control_clamped": {"status": "passed"}}},
                              path, s.LIMITS)
        path.write_text(json.dumps({**record, "runs": {}}))
        with self.assertRaisesRegex(Exception, "want"):
            v6_freeze.summary(good, full, path, s.LIMITS)

    # B9

    def lamp_report(self, sealed=True, **change):
        for n in ("r4-a", "r4-b", "vk"):
            if sealed:
                seal(self.root / n, self.launcher)
        runs = {n: entry(self.root / n) for n in ("r4-a", "r4-b", "vk")}
        return {"viewpoint": "lamp", "val": False, "status": "gate_passed", "vulkan_scored": True,
                "limits_file": {"sha256": "L"}, "runs": runs, **change}

    def pinned(self):
        return {"launcher_sha256": {self.launcher.name: sha(self.launcher)}}

    def test_highlight_takes_a_validated_lamp_report(self):
        limits = self.pinned()
        self.assertEqual(set(hc.lamp_runs(self.lamp_report(), limits, "L")), {"r4-a", "r4-b", "vk"})
        self.assertEqual(set(hc.lamp_runs(self.lamp_report(vulkan_scored=False), limits, "L")), {"r4-a", "r4-b"})
        twice = self.lamp_report()
        twice["runs"]["r4-b"] = twice["runs"]["r4-a"]
        for report, word in ((self.lamp_report(viewpoint="day"), "not of the lamp view"),
                             (self.lamp_report(status="gate_failed"), "is gate_failed"),
                             (self.lamp_report(limits_file={"sha256": "other"}), "another limits file"),
                             (twice, "given twice")):
            with self.assertRaisesRegex(Exception, word):
                hc.lamp_runs(report, limits, "L")
        stale = self.lamp_report()
        self.add("r4-b", "x later")
        with self.assertRaisesRegex(Exception, "not as sealed"):
            hc.lamp_runs(stale, limits, "L")
        with self.assertRaisesRegex(Exception, "seal.json is not the one"):
            seal(self.root / "r4-b", self.launcher)
            hc.lamp_runs(stale, limits, "L")

    def test_highlight_passes_the_repeat_before_it_reads_vulkan(self):
        limits = {"status": "approved", "approver": "x", "bad_pixel": {"rgb_255": 6},
                  "viewpoints": {"lamp": {"frames": [800]}}, **self.pinned()}
        path, report = self.root / "h.json", self.root / "sun.json"
        path.write_text(json.dumps(limits))
        digest = sha(path)
        report.write_text(json.dumps(self.lamp_report(limits_file={"sha256": digest})))
        read, repeat = [], {"status": "passed"}
        self.addCleanup(setattr, hc, "load", hc.load)
        self.addCleanup(setattr, hc, "check", hc.check)
        hc.load = lambda r4, other, frame, vulkan: read.append(Path(other).name)
        hc.check = lambda frames, limits: dict(repeat)

        def main(side="vulkan", *extra):
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                return hc.main(["--side", side, "--report", str(report), "--limits", str(path), *extra])
        self.assertEqual((main("repeat"), read), (2, []))  # the full report is no repeat check
        out = self.root / "highlight.json"
        self.assertEqual((main("vulkan", "--out", str(out)), read), (0, ["r4-b", "vk"]))
        got = json.loads(out.read_text())
        self.assertEqual((got["report_sha256"], sorted(got["logs"])), (sha(report), ["r4-a", "r4-b", "vk"]))
        read.clear()
        full = report.read_text()
        report.write_text(json.dumps(self.lamp_report(limits_file={"sha256": digest}, vulkan_scored=False)))
        self.assertEqual((main(), read), (2, []))  # the blind report twice is no Vulkan check
        self.assertEqual((main("repeat"), read), (0, ["r4-b"]))
        read.clear()
        report.write_text(full)
        repeat["status"] = "failed"
        self.assertEqual((main(), read), (1, ["r4-b"]))

    # Step 4 review: the seal

    def test_another_view_keeps_the_embargo_closed(self):
        path = Path(self.blind_record())
        night = Path(json.loads(path.read_text())["runs"]["night"]["vk"]["path"])
        (night / "failed.txt").touch()
        self.refused("not as sealed", lambda: self.score(blind=str(path)))
        with self.assertRaisesRegex(s.Bad, "not as sealed"):
            v6_freeze.check(path, s.LIMITS)

    def test_summary_requires_live_full_runs(self):
        _, path, reports, highlight = self.blinded()
        runs = reports[1]["runs"]

        def summary():
            return v6_freeze.summary(reports, highlight, path, s.LIMITS)

        repeat = runs.pop("vk-b")
        with self.assertRaisesRegex(ValueError, "expected roles"):
            summary()
        runs["vk-b"] = repeat
        folder = Path(repeat["path"])
        moved = folder.rename(folder.with_suffix(".old"))
        with self.assertRaisesRegex(s.Bad, "no seal"):
            summary()
        moved.rename(folder)
        shared = Path(runs["control"]["path"])
        (shared / "game.log").write_text("replacement")
        seal(shared, self.launcher)
        with self.assertRaisesRegex(ValueError, "differs from the full report"):
            summary()

    def test_sealing_and_verifying_require_complete_frames(self):
        for name, file in (("shared", "m/f1200/main.display.output.raw"), ("shared", "m/f1200/main.accum.raw"),
                           ("vk-b", "l/f800/main.vp"), ("r4-a", "dump/f800_gbuffer_velocity.raw")):
            run = self.root / name
            seal(run, self.launcher)
            path = run / file
            path.unlink()
            # Simulate an old seal written over the incomplete inventory.
            old = run / v6_seal.NAME
            data = json.loads(old.read_text())
            del data["files"][file]
            old.write_text(json.dumps(data))
            with self.subTest(file), self.assertRaisesRegex(s.Bad, "missing required"):
                v6_seal.verify(run)
            with self.assertRaisesRegex(s.Bad, "missing required"):
                seal(run, self.launcher)
            path.touch()

    def test_scan_errors_propagate(self):
        with patch("os.scandir", side_effect=PermissionError("unreadable")), self.assertRaises(PermissionError):
            v6_seal.inventory(self.root / "shared")

    def test_manifest_aliases_are_rejected_at_parse_time(self):
        run = self.root / "r4-a"
        path = run / "dump" / "manifest.jsonl"
        rows = path.read_text()
        for alias in ("./f800_gbuffer_depth.raw", "F800_GBUFFER_DEPTH.raw"):
            path.write_text(rows.replace("f800_gbuffer_position.raw", alias))
            with self.assertRaisesRegex(s.Bad, "bare name|two dumps"):
                s.manifest(run)

    def test_a_dump_replaced_after_the_blind_check(self):
        blind = self.blind_record()
        self.passes(lambda: self.score(blind=blind))
        path = self.root / "r4-a" / "dump" / "f800_pre_aa_scene_color.raw"
        path.write_bytes(bytes(len(path.read_bytes())))  # the log is untouched
        self.refused("not as sealed", lambda: self.score(blind=blind))
        seal(self.root / "r4-a", self.launcher)  # a new seal is not the one the record names
        self.refused("r4-a is not the run", lambda: self.score(blind=blind))

    def test_a_run_is_what_was_sealed(self):
        run = self.root / "vk"
        seal(run, self.launcher)
        limits = self.pinned()
        v6_seal.verify(run, limits)
        v6_seal.verify(run, launcher=self.launcher)
        (run / "new.txt").write_text("x")
        with self.assertRaisesRegex(Exception, "not as sealed"):
            v6_seal.verify(run, limits)
        (run / "new.txt").unlink()
        (run / "m" / "f800" / "main.id.raw").unlink()
        with self.assertRaisesRegex(Exception, "not as sealed"):
            v6_seal.verify(run, limits)
        (run / "m" / "f800" / "main.id.raw").touch()
        seal(run, self.launcher)
        self.launcher.write_text("edited")
        with self.assertRaisesRegex(Exception, "today's"):
            v6_seal.verify(run, launcher=self.launcher)
        with self.assertRaisesRegex(Exception, "pinned"):
            v6_seal.verify(run, self.pinned())
        with self.assertRaisesRegex(Exception, "already sealed"):
            v6_seal.write(run, self.launcher)
        seal(run, self.launcher, after_the_fact=True)
        v6_seal.verify(run, after_the_fact=True)
        with self.assertRaisesRegex(Exception, "census only"):
            v6_seal.verify(run, limits)

    def test_the_scorer_takes_no_seal_made_after_the_fact(self):
        blind = self.blind_record()
        seal(self.root / "r4-b", self.launcher, after_the_fact=True)
        self.refused("census only", lambda: self.score(blind=blind))

    def test_planes_are_read_from_the_runs_own_folder(self):
        path = self.root / "r4-b" / "dump" / "manifest.jsonl"
        rows = path.read_text()
        other = f"../../r4-a/dump/f800_pre_aa_scene_color.raw"
        path.write_text(rows.replace('"f800_pre_aa_scene_color.raw"', f'"{other}"'))
        with self.assertRaisesRegex(s.Bad, "outside its own dump folder"):
            s.manifest(path.parents[1])
        path.write_text(rows.replace('"f800_pre_aa_scene_color.raw"', '"f800_post_pp_base_color.raw"'))
        with self.assertRaisesRegex(s.Bad, "two dumps name the file"):
            s.manifest(path.parents[1])
        path.write_text(rows)
        self.edit("vk", f"OGSR_VK_WORLD_CAPTURE={self.root / 'vk' / 'm'}",
                  f"OGSR_VK_WORLD_CAPTURE={self.root / 'vk' / 'other'}")
        self.refused("its own m folder")

    # D

    def test_the_census_needs_the_script_hash(self):
        for name in R4:
            path = self.root / name / "hashes.json"
            path.write_text(json.dumps([e for e in json.loads(path.read_text()) if not e["Path"].endswith("script")]))
        self.assertIn("names no script", self.census()[1])

    def test_the_scorer_recomputes_the_census_choice(self):
        needs = {"opaque": 1, "self_lit": 1}
        sizes = {str(f): dict.fromkeys(needs, 10) for f in (800, 900, 1000, 1200, 1769)}
        sizes["900"] = dict.fromkeys(needs, 1000)
        self.limits({"candidates": [800, 900, 1000, 1200, 1769]})
        self.record_census(candidates=sizes)
        self.refused("its counts give the frames")
        self.limits({"candidates": FOUR})
        self.record_census(fault_from=1000)
        self.refused("fault_from")
        self.limits({"must_plays": []})
        self.record_census()
        self.refused("names no must play")

    # E

    def test_self_lit_holds_on_each_half(self):
        self.limits({"min_class_pixels": {"opaque": 1, "self_lit": 3 * base.N}})  # 2 * N on each frame
        self.passes()
        self.limits({"min_class_pixels": {"opaque": 1, "self_lit": 5 * base.N}})
        self.failed("self_lit pixels over F3 and F4")

    def test_a_fault_shows_on_each_of_its_frames(self):
        self.change("shared", "main.scene.encoded.raw", slice(48, 50), value=0.5, frames=FOUR[3:])
        self.failed("not detected on each of its frames")

    # F

    def test_one_fault_and_one_control(self):
        run = str(self.root / "shared")
        self.refused("names one fault twice", lambda: self.score("--fault", f"{self.fault}={run}"))
        with self.assertRaises(SystemExit):
            self.score("--control", run)

    def test_fault_state_rows_are_counted_by_tag(self):
        for line in ("x R5VK collect fault play=800 switched", "x R5VK collect fault play=800 state=off state=on"):
            with self.restored("shared"):
                self.add("shared", line)
                self.refused("must log the fault")

    def test_a_forbidden_key_is_refused_however_empty(self):
        for key in ("reused_r4_exe_sha256", "validation_off"):
            old = s.LIMITS.read_text()
            self.limits(**{key: ""})
            self.refused(f"allows no {key}")
            s.LIMITS.write_text(old)

    def test_the_sunless_ltx_is_compared_line_by_line(self):
        (self.root / "sunless" / "run.ltx").write_text("r2_sun_lumscale 0\na 1\n")
        self.refused("line by line")

    def test_the_old_output_goes_first(self):
        out = self.root / "old.json"
        for main, argv in ((s.main, ["--limits", str(self.root / "none.json"), "--out", str(out)]),
                           (s.main, ["--out", str(out)]),
                           (census_r4.main, ["--out", str(out)]),
                           (hc.main, ["--out", str(out)]),
                           (v6_freeze.main, ["blind", "--out", str(out)])):
            out.write_text("yesterday")
            with contextlib.redirect_stderr(io.StringIO()), contextlib.suppress(SystemExit):
                main(argv)
            self.assertFalse(out.exists(), argv)

if __name__ == "__main__":
    unittest.main()
