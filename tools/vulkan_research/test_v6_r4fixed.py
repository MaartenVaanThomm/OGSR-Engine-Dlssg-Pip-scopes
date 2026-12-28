"""The role r4-fixed: weapon pixels of the corrected frames against R4 with one corrected line, everything else
against R4 as shipped. On the synthetic runs of test_score_v6_rules, with its day view and its two fault
frames standing in for shots 995 and 1005. Guard: each of its bounds, on small runs of its own.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker E
"""
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import numpy as np

import check_run
import score_v5 as s
import test_score_v5 as base
import test_score_v6_rules as rules
import v6_freeze
import v6_seal

FIXED = "r4-fixed"
CORRECTED = rules.FOUR[2:]
WEAPON = np.s_[56:58]        # weapon rows of the planes that R4 as shipped darkens
THREE_PERCENT = np.s_[56, :16]  # 16 of 512 weapon pixels
OPAQUE = np.s_[52:54]
FLOAT_STAGES = ("pre_tonemap_scene_color", "pre_aa_scene_color", "post_combine2_display_color")
PINS = {"accum_base_sha256": "aa", "accum_base_fixed_sha256": "bb",
        "shadow_blob_sha256": {n: "aa" + n for n in check_run.SHADOW_SHADERS},
        "shadow_blob_fixed_sha256": {n: "bb" + n for n in check_run.SHADOW_SHADERS}}
HELPER_TEXT = "helper"


def shader_entries(fixed):
    mark = "_fixed" if fixed else ""
    out = [{"Path": "D:\\p\\gamedata\\shaders\\r3\\accum_base.ps", "Hash": PINS[f"accum_base{mark}_sha256"]}]
    return out + [{"Path": f"D:\\p\\cache\\{n}.ps\\main#r4blob.{n}", "Hash": h.upper()}
                  for n, h in PINS[f"shadow_blob{mark}_sha256"].items()]


def set_entries(run, fixed):
    path = run / "hashes.json"
    kept = [e for e in json.loads(path.read_text()) if "accum" not in e["Path"]]
    path.write_text(json.dumps(kept + shader_entries(fixed)))


class R4Fixed(rules.Rules):
    def setUp(self):
        super().setUp()
        for target, name, value in ((s, "CORRECTED_VIEW", "day"), (s, "CORRECTED_FRAMES", CORRECTED),
                                    (check_run, "R4_FIXED_VIEW", "day"), (rules, "seal", self.seal)):
            patcher = patch.object(target, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.helper = self.root / v6_seal.HELPER
        self.helper.write_text(HELPER_TEXT)
        self.r4(FIXED, rules.FOUR)
        (self.root / FIXED / "run.ltx").write_text("a 1\nr2_sun_lumscale 1\n")
        self.edit(FIXED, "[a.exe ", f"[a.exe -r4_reference_pose -r4_attach_dump_frames 800 "
                                     f"-r4_attach_dump_dir {self.root / FIXED / 'dump'} ")
        rules.fill_capture(self.root / FIXED, True)
        self.add(FIXED, *(f"x R4DUMP hudparts play={f} {rules.HUD}" for f in rules.FOUR), f"x run {FIXED}",
                 "x N7PLACE applied",
                 "x N7PLACE at update=100 x=0 y=0 z=0 health=1.000 time=13:05 weather=default item=wpn_ak74",
                 *(f"x N7ENV update=100 time=13:05 weather=default desc={d} wind_velocity=400.000 "
                   f"wind_direction=1.0000 shafts=0.15000" for d in (0, 1)))
        # R4 as shipped darkens these weapon pixels; the corrected run and Vulkan do not.
        for run in ("r4-a", "r4-b"):
            self.dump(run, WEAPON, 0.3)
        limits = json.loads(s.LIMITS.read_text())
        limits["r4_fixed"] = PINS
        limits["launcher_sha256"][v6_seal.HELPER] = rules.sha(self.helper)
        limits["viewpoints"]["day"]["corrected_weapon_frames"] = CORRECTED
        s.LIMITS.write_text(json.dumps(limits))

    def seal(self, run, launcher, after_the_fact=False):
        """As the launcher: shader and blob entries, the helper among the sealed ones."""
        path = run / "hashes.json"
        if "accum" not in path.read_text():
            set_entries(run, run.name == FIXED)
        write = v6_seal.write
        with patch.object(v6_seal, "write", lambda r, l=None, **_: write(r, l, helpers=[self.helper])):
            ORIGINAL_SEAL(run, launcher, after_the_fact)

    def dump(self, run, rows, value, frames=CORRECTED, stages=FLOAT_STAGES):
        for frame in frames:
            for stage in stages:
                path = self.root / run / "dump" / f"f{frame}_{stage}.raw"
                data = np.frombuffer(path.read_bytes(), "<f2").reshape(base.N, base.N, 4).copy()
                data[rows] = value
                path.write_bytes(data.tobytes())

    def vulkan(self, rows, value, frames=CORRECTED, file="main.scene.encoded.raw"):
        for run in ("vk", "vk-b", "shared"):
            self.change(run, file, rows, value, frames)

    def blind_record(self, scored="day", **change):
        path = Path(super().blind_record(scored, **change))
        if scored == "day" and "runs" not in change:
            self.seal(self.root / FIXED, self.launcher)
            record = json.loads(path.read_text())
            record["runs"]["day"][FIXED] = rules.entry(self.root / FIXED)
            path.write_text(json.dumps(record))
        return str(path)

    def fixed(self, *extra):
        return self.score("--r4-fixed", str(self.root / FIXED), *extra)

    def test_passes_and_states_the_score_as_shipped(self):
        report = self.passes(self.fixed)
        got = report["r4_as_shipped"]
        self.assertFalse(got["gates_the_run"])
        self.assertEqual(got["verdict"], "AS-SHIPPED FAIL")
        self.assertEqual(set(got["frames"]), {str(f) for f in CORRECTED})
        for frame in CORRECTED:
            row = got["frames"][str(frame)]["encoded"]
            self.assertEqual((row["verdict"], row["weapon_bad_ratio"]), ("AS-SHIPPED FAIL", 0.25))
        self.assertEqual(report["r4_with_one_corrected_line"]["frames"], CORRECTED)
        self.assertEqual(report["frames"][str(CORRECTED[0])]["vk"]["encoded"]["weapon"]["bad_ratio"], 0)

    def test_three_percent_on_the_weapon_still_fails(self):
        self.vulkan(THREE_PERCENT, 0.7)
        report = self.failed(f"frame {CORRECTED[0]} Vulkan encoded weapon", self.fixed)
        self.assertEqual(report["status"], "gate_failed")

    def test_outside_the_weapon_the_reference_stays_r4_as_shipped(self):
        frame = CORRECTED[0]
        self.vulkan(OPAQUE, 0.7, [frame])
        self.dump(FIXED, OPAQUE, 0.7, [frame])  # agrees with Vulkan, so only the guard or the composite stops it
        self.refused(f"frame {frame} guard", self.fixed)
        with patch.object(s, "corrected_guard", lambda *args: None):
            self.failed(f"frame {frame} Vulkan encoded opaque", self.fixed)

    def test_the_fault_must_be_found_against_both(self):
        # The planted fault only on the pixels R4 as shipped darkens: found against the corrected line only.
        self.change("shared", "main.scene.encoded.raw", np.s_[48:50], 0.5, CORRECTED)
        self.change("shared", "main.scene.encoded.raw", WEAPON, 0.7, CORRECTED)
        report = self.failed("fault blend_linear not detected against R4 as shipped", self.fixed)
        got = report["faults"]["blend_linear"]
        self.assertGreater(got["good_to_bad"], 0)
        self.assertEqual(got["against_r4_as_shipped"]["good_to_bad"], 0)
        self.assertFalse([f for f in report["failures"] if "against R4 with one corrected line" in f])

    def test_weapon_masks_must_be_equal(self):
        path = self.root / FIXED / "dump" / f"f{CORRECTED[0]}_gbuffer_depth.raw"
        data = np.frombuffer(path.read_bytes(), "<u4").reshape(base.N, base.N).copy()
        data[56, 0] = 0xFFFFFF // 2
        path.write_bytes(data.tobytes())
        self.refused("weapon mask of r4-fixed differs", self.fixed)

    def test_the_run_is_required_and_only_where_signed(self):
        self.refused("needs --r4-fixed", self.score)
        limits = json.loads(s.LIMITS.read_text())
        for frames in ([CORRECTED[0]], rules.FOUR):
            limits["viewpoints"]["day"]["corrected_weapon_frames"] = frames
            s.LIMITS.write_text(json.dumps(limits))
            self.refused("corrected_weapon_frames may only be", self.fixed)
        limits["viewpoints"]["day"].pop("corrected_weapon_frames")
        limits["viewpoints"]["night"]["corrected_weapon_frames"] = CORRECTED
        s.LIMITS.write_text(json.dumps(limits))
        self.refused("corrected_weapon_frames may only be", self.fixed)

    def test_no_key_no_run(self):
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"]["day"].pop("corrected_weapon_frames")
        s.LIMITS.write_text(json.dumps(limits))
        self.refused("correct no weapon frame", self.fixed)

    def test_the_blind_record_holds_the_run(self):
        def without():
            path = Path(self.blind_record())
            record = json.loads(path.read_text())
            record["runs"]["day"].pop(FIXED)
            path.write_text(json.dumps(record))
            return self.run_score("--limits", str(s.LIMITS), "--noemissive", str(self.root / "noemissive"),
                                  "--r4-fixed", str(self.root / FIXED), "--blind", str(path), "--control",
                                  str(self.root / "shared"), "--fault", f"{self.fault}={self.root / 'shared'}",
                                  faults=(), control=False, viewpoint="day")
        self.refused("blind record day: want the runs", without)

    def test_each_role_has_its_shader(self):
        for name, fixed, word in ((FIXED, False, "r4-fixed: /gamedata/shaders/r3/accum_base.ps is not the pinned"),
                                  ("r4-a", True, "is not the pinned shipped one"),
                                  ("vk", True, "is not the pinned shipped one")):
            with self.subTest(name):
                old = (self.root / name / "hashes.json").read_text()
                set_entries(self.root / name, fixed)
                self.refused(word, self.fixed)
                (self.root / name / "hashes.json").write_text(old)

    def test_the_helper_is_pinned(self):
        limits = json.loads(s.LIMITS.read_text())
        limits["launcher_sha256"][v6_seal.HELPER] = "0"
        s.LIMITS.write_text(json.dumps(limits))
        self.refused("not run with the pinned", self.fixed)


ORIGINAL_SEAL = rules.seal
for name in [n for n in dir(rules.Rules) if n.startswith("test_") and n not in vars(R4Fixed)]:
    setattr(R4Fixed, name, None)


class Guard(unittest.TestCase):
    """score_v5.corrected_guard: frame 995 is corrected (weapon free), frame 800 is not (guarded everywhere).
    Rows 0-1 of an 8x8 frame are the weapon; pixel AT is outside it."""
    N, AT, WEAPON_AT = 8, (5, 3), (0, 3)
    LIMITS = {"weapon": {"max_depth": 0.02}, "bad_pixel": {"rgb_255": 6},
              "exposure": {"r4_repeat_max_relative": 0.002}}

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.stages = list(s.STAGES)

    def planes(self):
        n = self.N
        depth = np.full((n, n), 0xFFFFFF // 2, "<u4")
        depth[:2] = 1000
        position = np.full((n, n, 4), 5, "<f2")
        out = {("gbuffer", "depth"): (depth, "d24_unorm_s8_uint"),
               ("gbuffer", "position"): (position, "r16g16b16a16_float"),
               ("pre_tonemap", "exposure"): (np.ones((1, 1), "<f4"), "r32_float")}
        for stage in self.stages:
            key = s.STAGES[stage][:2]
            eight = stage in ("output", "presented")
            out[key] = ((np.full((n, n, 4), 128, "u1"), "r8g8b8a8_unorm") if eight else
                        (np.zeros((n, n, 4), "<f2"), "r16g16b16a16_float"))
        return out

    def guard(self, frame, key=None, at=AT, value=None):
        """Writes r4-a and r4-fixed, equal but for one value of r4-fixed, and runs the guard."""
        runs, records = {}, {}
        for name in ("r4-a", FIXED):
            run = self.root / name
            (run / "dump").mkdir(parents=True, exist_ok=True)
            runs[name], records[name] = run, {}
            for (stage, role), (array, form) in self.planes().items():
                if name == FIXED and (stage, role) == key:
                    array[(0, 0) if role == "exposure" else at] = value
                file = f"{stage}_{role}.raw"
                base.put(run / "dump" / file, array)
                records[name][(frame, stage, role)] = {"file": file, "format": form, "width": array.shape[1],
                                                       "height": array.shape[0]}
        weapon = s.r4_depth(runs["r4-a"], records["r4-a"], frame) <= 0.02
        s.corrected_guard(runs, records, frame, self.stages, weapon, frame == 995, self.LIMITS)

    def refused(self, word, *args, **kwargs):
        with self.assertRaisesRegex(s.Bad, word):
            self.guard(*args, **kwargs)

    def stage(self, name):
        return s.STAGES[name][:2]

    def test_equal_runs_pass(self):
        self.guard(800)
        self.guard(995)

    def test_a_encoded_over_the_bound_at_a_corrected_frame(self):
        self.refused("pixels of encoded outside the bound", 995, self.stage("encoded"), value=0.51 / 255)
        self.guard(995, self.stage("encoded"), value=0.49 / 255)

    def test_b_encoded_not_exact_at_another_frame(self):
        self.refused("encoded are not exact", 800, self.stage("encoded"), value=0.01 / 255)
        self.refused("encoded are not exact", 800, self.stage("encoded"), at=self.WEAPON_AT, value=0.01 / 255)

    def test_c_late_stage_two_levels(self):
        for stage in ("output", "presented"):
            for frame in (800, 995):
                self.refused(f"pixels of {stage}", frame, self.stage(stage), value=130)
                self.guard(frame, self.stage(stage), value=129)  # one level
        for stage in ("toned", "combined"):
            self.refused(f"pixels of {stage}", 995, self.stage(stage), value=1.002 / 255)
            self.guard(995, self.stage(stage), value=0.999 / 255)

    def test_d_exposure(self):
        key = ("pre_tonemap", "exposure")
        for value in (1.0021, 0.9979):
            self.refused("exposure of r4-fixed", 800, key, value=value)
        for value in (1.0019, 0.9981):
            self.guard(800, key, value=value)

    def test_e_weapon_mask(self):
        self.refused("weapon mask of r4-fixed differs", 995, ("gbuffer", "depth"), value=1000)

    def test_f_depth(self):
        self.refused("gbuffer depth", 995, ("gbuffer", "depth"), value=0xFFFFFF // 2 + 1)

    def test_g_position(self):
        self.refused("gbuffer position", 995, ("gbuffer", "position"), value=5.01)

    def test_the_weapon_is_free_only_at_a_corrected_frame(self):
        for stage, value in (("encoded", 1.0), ("output", 200)):
            self.guard(995, self.stage(stage), at=self.WEAPON_AT, value=value)
            self.refused(f"pixels of {stage}|{stage} are not exact", 800, self.stage(stage), at=self.WEAPON_AT,
                         value=value)


class Shaders(unittest.TestCase):
    """check_run.py, as the launcher runs it on each run."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.run_dir = Path(tmp.name)
        self.limits = {"r4_fixed": PINS, "viewpoints": {"shots": {"corrected_weapon_frames": [995, 1005]},
                                                        "lamp": {}}}

    def entries(self, entries):
        (self.run_dir / "hashes.json").write_text(json.dumps(entries))

    def refused(self, word, view, role):
        with self.assertRaisesRegex(check_run.Refused, word):
            check_run.check_role(self.run_dir, self.limits, view, role)

    def test_fixed_and_shipped(self):
        self.entries(shader_entries(True))
        check_run.check_role(self.run_dir, self.limits, "shots", FIXED)
        self.refused("shipped", "shots", "r4-a")
        self.entries(shader_entries(False))
        check_run.check_role(self.run_dir, self.limits, "shots", "r4-a")
        self.refused("corrected", "shots", FIXED)

    def test_fixed_is_a_shots_role(self):
        self.entries(shader_entries(True))
        self.refused("exists only for shots", "lamp", FIXED)
        self.limits["viewpoints"]["lamp"]["corrected_weapon_frames"] = [995, 1005]
        self.refused("exists only for shots", "lamp", FIXED)

    def test_every_entry_once(self):
        for i in range(4):
            entries = shader_entries(False)
            entries.pop(i)
            self.entries(entries)
            self.refused("has 0 entries", "shots", "r4-a")
        self.entries(shader_entries(False) + shader_entries(False)[:1])
        self.refused("has 2 entries", "shots", "r4-a")

    def test_pins_must_exist_and_differ(self):
        self.entries(shader_entries(False))
        self.limits["r4_fixed"] = {**PINS, "shadow_blob_fixed_sha256": {}}
        self.refused("pins no corrected hash", "shots", "r4-a")
        self.limits["r4_fixed"] = {**PINS, "accum_base_fixed_sha256": "aa"}
        self.refused("equals the shipped one", "shots", "r4-a")


class Summary(unittest.TestCase):
    """v6_freeze.py summary: a missing score against R4 as shipped is an error."""
    LIMITS = {"stages": ["encoded"], "viewpoints": {"shots": {"corrected_weapon_frames": [995, 1005]}, "day": {}}}

    def report(self):
        row = {"encoded": {"verdict": "AS-SHIPPED FAIL", "weapon_bad_ratio": 0.0276}}
        return {"viewpoint": "shots", "r4_as_shipped": {"verdict": "AS-SHIPPED FAIL",
                                                        "frames": {"995": row, "1005": dict(row)}}}

    def test_stated_beside_the_result(self):
        got = v6_freeze.as_shipped([self.report(), {"viewpoint": "day"}], self.LIMITS)
        self.assertEqual(got["r4_as_shipped"]["shots"]["verdict"], "AS-SHIPPED FAIL")

    def test_missing_is_an_error(self):
        for change in (lambda r: r.pop("r4_as_shipped"), lambda r: r["r4_as_shipped"]["frames"].pop("995"),
                       lambda r: r["r4_as_shipped"]["frames"]["1005"].pop("encoded"),
                       lambda r: r["r4_as_shipped"].update(verdict=None)):
            report = self.report()
            change(report)
            with self.assertRaisesRegex(ValueError, "missing or incomplete"):
                v6_freeze.as_shipped([report], self.LIMITS)


if __name__ == "__main__":
    unittest.main()
