"""Synthetic one-play fixtures for coverage.py. Author: Claude Sonnet 5.6."""
import copy
import json
import shutil
import struct
import tempfile
import unittest
from pathlib import Path

import coverage

MAPPING = json.loads(Path(__file__).with_name("map.json").read_text(encoding="utf-8"))
DIGEST = "d" * 16


def r4_log(scopes):
    lines = ["R4PASS begin play=5 dev=262"]
    for n, (name, kind, draws) in enumerate(scopes):
        lines.append(f"R4PASS evt {n} seq={2 * n + 1}-{2 * n + 2} view=main ctx=9 kind={kind} "
                     f"thr=1 depth=0 draws={draws} incl={draws} {name}")
    lines += ["R4PASS end play=5 dev=262", f"LEVELISSUE 262 main 2 {DIGEST} 0 {DIGEST} 2",
              f"LEVELTREEISSUE 262 main 1 3 {DIGEST} 0"]
    return "\n".join(lines)


SCOPES = [("SKY_RENDER", "imm", 1), ("dsgraph_render_static", "def", 4), ("DEFER_RAIN", "imm", 0)]
ZERO = ["DEFER_RAIN"]
ROWS = ["LEVELIVE view 262 5 main 2 1 2560 1440 2 " + DIGEST, "LEVELTREE 262 main 1 3 " + DIGEST + " 0",
        "LEVELFORWARD 262 5 main 1", "LEVELFORWARDDRAW 262 5 main 0",
        "LEVELTRANS 262 5 main 1 0", "LEVELTRANSDRAW 262 5 main 1 0",
        "LEVELPART 262 5 main 1", "LEVELPARTDRAW 262 5 main 1 0",
        "LEVELWMARK 262 5 main 1", "LEVELWMARKDRAW 262 5 main 0",
        "LEVELMEADOW 262 5 main 1 2", "LEVELLOCAL 262 5 main 1", "LEVELLOCALVOL 262 5 main 0",
        "LEVELFLARE 262 5 main draws=1 reason=draw", "LEVELFLAREDRAW 262 5 main issued=1",
        "LEVELCAS 262 5 main intensity=0.500 applied=1",
        "LEVELEQUIP 262 5 main 1", "LEVELHANDS 262 main 1 1 aa " + DIGEST, "LEVELRIGIDKEY 262 main 1 " + DIGEST,
        "LEVELSKIN 262 main 0 0 aa " + DIGEST]
# One immediate scope per count rule, with the draws the native rows above claim.
COUNTED = [("DEFER_PART0_SPLIT", "dsgraph_render_static", 2), ("dsgraph_render_graph", "dsgraph_render_static", 1),
           ("render_forward", "dsgraph_render_sorted", 2), ("DEFER_WALLMARKS", "dsgraph_render_wmarks", 1),
           ("DEFER_PART1_SPLIT", "dsgraph_render_lods", 1), ("DEFER_PART1_SPLIT", "DetailManager_Render", 2),
           ("DEFER_SELF_ILLUM", "dsgraph_render_emissive", 2), ("DEFER_COMBINE", "CAS", 1),
           ("DEFER_COMBINE", "RenderFlares", 1), ("DEFER_LIGHT", "POINT_LIGHTS_ACCUM", 2),
           ("DEFER_PART0_SPLIT", "dsgraph_render_dynamic", 1),
           ("DEFER_PART1_SPLIT", "dsgraph_render_hud", 2)]


def nested_log():
    lines, seq = ["R4PASS begin play=5 dev=262"], 1
    def event(name, kind, draws, start, end):
        lines.append(f"R4PASS evt 0 seq={start}-{end} view=main ctx=9 kind={kind} "
                     f"thr=1 depth=0 draws={draws} incl={draws} {name}")
    parents = {}
    for parent, child, draws in COUNTED:
        parents.setdefault(parent, []).append((child, draws))
    for parent, children in parents.items():
        start, end = seq, seq + 2 * len(children) + 1
        event(parent, "imm", 0, start, end)
        for i, (child, draws) in enumerate(children):
            event(child, "imm", draws, start + 1 + 2 * i, start + 2 + 2 * i)
        seq = end + 1
    for name, kind, draws in SCOPES:
        event(name, kind, draws, seq, seq + 1)
        seq += 2
    lines += ["R4PASS end play=5 dev=262", f"LEVELISSUE 262 main 2 {DIGEST} 0 {DIGEST} 2",
              f"LEVELTREEISSUE 262 main 1 3 {DIGEST} 0",
              f"LEVELRIGIDISSUE 262 main 1 {DIGEST}", f"LEVELSKINISSUE 262 main 0 {DIGEST}",
              f"LEVELHANDSISSUE 262 main 1 {DIGEST}"]
    return "\n".join(lines)


class CoverageTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        directory = self.root / "f5"
        directory.mkdir()
        (directory / "main.issued").write_text("0\n1\n")
        (directory / "main.sun0.issued").write_bytes(b"x")
        (directory / "main.emit").write_bytes(bytes(136))
        (directory / "main.sky.raw").write_bytes(b"\1")
        self.directory = directory
        self.mapping = copy.deepcopy(MAPPING)
        self.mapping["zero"] = ZERO
        self.r4 = nested_log()
        self.rows = list(ROWS)

    def errors(self):
        return coverage.check(self.mapping, self.r4, "\n".join(self.rows), self.root, (5,))[0]

    def assertFails(self, text):
        errors = self.errors()
        self.assertTrue(any(text in e for e in errors), errors)

    def without(self, prefix):
        self.rows = [r for r in self.rows if not r.startswith(prefix)]

    def test_complete_fixture_passes(self):
        self.assertEqual(self.errors(), [])

    def test_missing_static_draw(self):
        (self.directory / "main.issued").write_text("0\n")
        self.assertFails("p5 main: static_immediate: R4 2 native 1")

    def test_missing_emissive_draw(self):
        (self.directory / "main.emit").write_bytes(b"")
        self.assertFails("emissive_and_its_bloom_target")

    def test_missing_transparent_draw(self):
        self.without("LEVELTRANSDRAW")
        self.assertFails("LEVELTRANSDRAW has 0 rows")

    def test_missing_meadow_row(self):
        self.without("LEVELMEADOW")
        self.assertFails("detail_grass")

    def test_duplicated_draw(self):
        self.rows.append("LEVELPARTDRAW 262 5 main 1 1")
        self.assertFails("LEVELPARTDRAW has 2 rows")

    def test_pip_rows_do_not_satisfy_main(self):
        self.rows = [r.replace("LEVELWMARK 262 5 main", "LEVELWMARK 262 5 pip") for r in self.rows]
        self.assertFails("LEVELWMARK expected one row")

    def test_omitted_flare_draw(self):
        self.rows = [r.replace("issued=1", "issued=0") for r in self.rows]
        self.assertFails("flare captured draws=1 but issued 0")

    def test_absent_flare_and_cas_rows_fail_closed(self):
        self.without("LEVELFLARE")
        self.without("LEVELCAS")
        self.assertFails("LEVELFLARE expected one row")
        self.assertFails("LEVELCAS expected one row")

    def test_static_identity(self):
        self.rows[0] = self.rows[0].replace(DIGEST, "e" * 16)
        self.assertFails("static identity")

    def test_missing_hud_draw(self):
        self.rows = [r.replace("LEVELEQUIP 262 5 main 1", "LEVELEQUIP 262 5 main 0") for r in self.rows]
        self.assertFails("hud_hands_and_equipment: R4 2 native 1")

    def test_skin_identity(self):
        self.rows = [r.replace("LEVELSKIN 262 main 0 0 aa " + DIGEST, "LEVELSKIN 262 main 0 0 aa " + "e" * 16)
                     for r in self.rows]
        self.assertFails("skin identity")

    def pose_case(self, native_objects, control_objects):
        def receipt(objects):
            rows = [[n, obj, 1, 7, 0, 2, 1, 0, 0, 3, 3, 1, 1, 1, 1] + [0] * 32 + [0] * 24
                    for n, obj in enumerate(objects)]
            return b"".join(struct.pack(f"<{len(row)}I", *row) for row in rows)
        control = self.root / "control" / "f5"
        control.mkdir(parents=True)
        (control / "main.skin").write_bytes(receipt(control_objects))
        (self.directory / "main.skin").write_bytes(receipt(native_objects))
        row = f"LEVELSKIN 262 main {len(native_objects)} {len(native_objects)} aa " + "e" * 16
        self.rows = [row if r.startswith("LEVELSKIN") else r for r in self.rows]
        issue = f"LEVELSKINISSUE 262 main {len(control_objects)} {DIGEST}"
        r4 = self.r4.replace(f"LEVELSKINISSUE 262 main 0 {DIGEST}", issue)
        errors = coverage.check(self.mapping, r4, "\n".join(self.rows), self.root, (5,),
                                control_dump=self.root / "control")[0]
        return [e for e in errors if "skin" in e and "identity" in e or "control draws" in e]

    def test_pose_difference_with_all_draws_passes(self):
        self.assertEqual(self.pose_case([1, 2, 3], [1, 3]), [])

    def test_control_draw_missing_natively(self):
        self.assertIn("1 missing, objects [2]", self.pose_case([1, 3], [1, 2])[0])

    def test_control_draw_order(self):
        self.assertIn("not issued in order", self.pose_case([2, 1], [1, 2])[0])

    def test_known_unissued_is_exact(self):
        self.mapping["unissued"] = {"main": {"wallmarks": {"count": 1}}}
        self.assertFails("wallmarks: R4 1 native 1 known unissued 1")

    def test_pip_view_is_reconciled(self):
        self.r4 = self.r4.replace("R4PASS end", "R4PASS evt 0 seq=900-901 view=pip ctx=9 kind=imm thr=1 "
                                  "depth=0 draws=4 incl=4 dsgraph_render_static\nR4PASS end")
        self.assertFails("p5 pip:")

    def test_zero_count_scope_gaining_a_draw(self):
        self.r4 = self.r4.replace("draws=0 incl=0 DEFER_RAIN", "draws=3 incl=3 DEFER_RAIN")
        self.assertFails("zero-count scope DEFER_RAIN")

    def test_zero_count_scope_vanishing(self):
        self.r4 = self.r4.replace("DEFER_RAIN", "OTHER")
        self.assertFails("never appears")

    def test_unmapped_scope(self):
        self.mapping["passes"] = [p for p in self.mapping["passes"] if not p["r4"].startswith("SKY_RENDER")]
        self.assertFails("unmapped R4 scope SKY_RENDER")

    def test_blank_pass_output(self):
        (self.directory / "main.sky.raw").write_bytes(bytes(4))
        self.assertFails("blank main.sky.raw")

    def test_unknown_native_receipt(self):
        (self.directory / "main.newstream").write_bytes(b"x")
        self.assertFails("unknown native receipt")

    def test_history_fault_row_fails_a_complete_run(self):
        self.assertEqual(self.errors(), [])
        self.rows.append("R5HISTFAULT 262 5 pip_into_main_history")
        self.assertEqual(self.errors(), ["R5HISTFAULT: 1 rows, PiP was written into main history"])

    def test_missing_play(self):
        self.assertIn("p20: no R4 pass inventory block",
                      coverage.check(self.mapping, self.r4, "", self.root, (20,))[0])


if __name__ == "__main__":
    unittest.main()
