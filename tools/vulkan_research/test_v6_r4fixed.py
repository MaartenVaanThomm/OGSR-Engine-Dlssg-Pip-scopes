"""The role r4-fixed: weapon pixels of the corrected frames against R4 with one corrected line, everything else
against R4 as shipped. On the synthetic runs of test_score_v6_rules, with its day view and its two fault
frames standing in for shots 995 and 1005, and the unimplemented guard replaced.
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
        self.guard = patch.object(s, "corrected_guard", lambda *args: None)
        self.guard.start()
        self.addCleanup(self.guard.stop)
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
        self.dump(FIXED, OPAQUE, 0.7, [frame])  # agrees with Vulkan; only the guard is off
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

    def test_the_guard_is_not_implemented(self):
        self.guard.stop()
        self.refused("guard is not implemented", self.fixed)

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
