"""Tests for batch_inventory.py (Muse Ember 1.1)."""
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE / "batch_inventory.py"
P = "[13.12.26 12:00:00.000] [1] "

TREES = [
    "TREEINV tree main 477 9 0 st 11 12 0 0 5 100 0 50 -1 0 0 0 0 3 aabbccdd tree_a",
    "TREEINV tree pip 477 9 1 pm 11 12 0 200 5 40 260 20 1 4 60 40 20 2 0123abcd tree_b",
    "TREEINV tree main 477 0 0 st 21 22 5 9 0 80 9 30 -1 0 0 0 0 0 unknown tree_c",
]
SORTS = [
    "R4SORTINV item sorted main 477 9 0 5 12 100.5 1.000 2.000 3.000 2 model_a",
    "R4SORTINV item sorted main 477 9 1 5 unknown 90 4.000 5.000 6.000 1 model_b",
    "R4SORTINV item hud_sorted main 477 9 0 9 7 0.5 0.000 0.000 0.000 1 hud_model",
]


def layout_lines(total=3, strides="32,80", play=80, dev=477):
    nstream = len(strides.split(",")) if strides != "?" else 1
    return [
        f"R4LAYOUT begin play={play} dev={dev}",
        f"R4LAYOUT layout 1 hash=00000001 nelem=1 nstream={nstream} sok=1 bad=0 "
        f"main={total} pip=0 frame=0 total={total} strides={strides} elems=s0.0.f3.pos0.v.0",
        "R4LAYOUT unknown main=0 pip=0 frame=0 total=0",
        f"R4LAYOUT end play={play} dev={dev} layouts=1 bad_ctx=0",
    ]


def block(trees=None, sorts=None, evts=None, ctxdraws=None, play=80, dev=477, layouts=None):
    trees = TREES if trees is None else trees
    sorts = SORTS if sorts is None else sorts
    if evts is None:
        evts = [
            "R4PASS evt 0 seq=1-2 view=main ctx=9 kind=imm thr=1 depth=0 draws=3 incl=3 dsgraph_render_sorted",
            "R4PASS evt 1 seq=3-4 view=main ctx=9 kind=imm thr=1 depth=0 draws=1 incl=1 dsgraph_render_hud_sorted",
            "R4PASS evt 2 seq=5-6 view=pip ctx=9 kind=imm thr=1 depth=0 draws=1 incl=1 scopeX",
            "R4PASS evt 3 seq=7-8 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 scopeY",
        ]
    if ctxdraws is None:
        ctxdraws = [
            "R4PASS ctxdraws view=main ctx=9 kind=imm total=5 unscoped=1",
            "R4PASS ctxdraws view=pip ctx=9 kind=imm total=1 unscoped=0",
            "R4PASS ctxdraws view=main ctx=0 kind=def total=1 unscoped=0",
        ]
    lines = ([f"{P}R4PASS enabled frames=1"] + [P + x for x in trees + sorts]
             + [P + f"R4PASS begin play={play} dev={dev}"]
             + [P + x for x in evts + ctxdraws]
             + [P + f"R4PASS end play={play} play_at_end={play} dev={dev} "
                    f"events={len(evts)} dropped=0 open=0 bad_ctx=0"])
    if layouts is not None:
        lines += [P + x for x in layouts]
    return "\n".join(lines) + "\n"


def strict_block(**kw):
    kw.setdefault("layouts", layout_lines())
    return block(**kw)


# Synthetic only: boundary fixture values, not a chosen tolerance profile.
TOL_WITHIN = {"max_abs_key": 2.0, "max_abs_translation_m": 0.25, "max_differing": 1}


def run_tool_raw(*texts, frames="80", tolerances=None):
    with tempfile.TemporaryDirectory() as td:
        paths = []
        for i, text in enumerate(texts):
            path = Path(td) / f"log{i}.log"
            path.write_text(text, encoding="utf-8")
            paths.append(str(path))
        cmd = [sys.executable, "-B", str(TOOL), *paths]
        if frames:
            cmd += ["--frames", frames]
        if tolerances is not None:
            tol_path = Path(td) / "tol.json"
            tol_path.write_text(tolerances if isinstance(tolerances, str)
                                else json.dumps(tolerances), encoding="utf-8")
            cmd += ["--sorted-tolerances", str(tol_path)]
        return subprocess.run(cmd, capture_output=True, text=True)


def run_tool(*texts, frames="80", tolerances=None):
    proc = run_tool_raw(*texts, frames=frames, tolerances=tolerances)
    return proc.returncode, json.loads(proc.stdout)


def mutated(lines, index, old, new):
    out = list(lines)
    assert old in out[index]
    out[index] = out[index].replace(old, new)
    return out


class ValidTests(unittest.TestCase):
    def test_single_valid_and_totals(self):
        code, report = run_tool(block())
        self.assertEqual(code, 0, report)
        totals = report["log"]["totals"]
        self.assertEqual((totals["frames"], totals["trees"], totals["tree_st"], totals["tree_pm"],
                          totals["tree_instances"], totals["sort_items"], totals["sort_draws"]),
                         (1, 3, 2, 1, 5, 3, 4))

    def test_self_pair_matches(self):
        code, report = run_tool(block(), block())
        self.assertEqual(code, 0, report)
        self.assertTrue(report["match"])
        cont = report["continuous"]["overall"]
        self.assertEqual((cont["compared"], cont["differing"]), (3, 0))
        self.assertEqual(cont["max_abs_key"], 0.0)

    def test_tree_ordinal_spans_views_on_one_ctx(self):
        # pip record keeps ord 1 between two main records on ctx 9: ordinals
        # are per (frame, ctx), not per view, so this stays valid.
        trees = [TREES[0], TREES[1],
                 "TREEINV tree main 477 9 2 st 11 12 0 0 5 100 0 50 -1 0 0 0 0 1 deadbeef tree_d"]
        code, report = run_tool(block(trees=trees))
        self.assertEqual(code, 0, report)

    def test_sort_ordinal_restart_is_a_new_traversal(self):
        sorts = SORTS + ["R4SORTINV item sorted main 477 9 0 5 13 50 7.000 8.000 9.000 0 model_c"]
        code, report = run_tool(block(sorts=sorts))
        self.assertEqual(code, 0, report)
        self.assertEqual(report["log"]["totals"]["sort_restarts"], 1)

    def test_continuous_drift_is_quantified_not_exact(self):
        other_sorts = mutated(SORTS, 0, "100.5 1.000", "102.5 1.250")
        code, report = run_tool(block(), block(sorts=other_sorts))
        self.assertEqual(code, 0, report)
        self.assertTrue(report["match"])
        cont = report["continuous"]["overall"]
        self.assertEqual((cont["compared"], cont["differing"]), (3, 1))
        self.assertEqual(cont["max_abs_key"], 2.0)
        self.assertEqual(cont["max_abs_x"], 0.25)
        group = report["continuous"]["by_group"]["play=80 ctx=9 view=main scope=sorted"]
        self.assertEqual(group["differing"], 1)


class NegativeTests(unittest.TestCase):
    def assert_invalid(self, text, needle=None):
        code, report = run_tool(text)
        self.assertNotEqual(code, 0, report)
        errors = " ".join(report["log"]["errors"])
        if needle:
            self.assertIn(needle, errors)
        return report

    def test_missing_tree_evidence(self):
        self.assert_invalid(block(trees=[]), "no TREEINV")

    def test_missing_sort_evidence(self):
        self.assert_invalid(block(sorts=[]), "no R4SORTINV")

    def test_unknown_frame_dev(self):
        self.assert_invalid(block(trees=mutated(TREES, 0, "477 9 0", "478 9 0")), "no R4PASS block")

    def test_tree_ord_gap(self):
        self.assert_invalid(block(trees=mutated(TREES, 2, "477 0 0", "477 0 1")), "tree ord")

    def test_tree_ord_per_view_mistake(self):
        # ord 0 again on ctx 9 in pip view: per-ctx ordinals must continue.
        self.assert_invalid(block(trees=mutated(TREES, 1, "pip 477 9 1", "pip 477 9 0")), "tree ord")

    def test_st_with_lod(self):
        self.assert_invalid(block(trees=mutated(TREES, 0, "50 -1 0", "50 0 0")), "st record")

    def test_pm_lod_out_of_range(self):
        self.assert_invalid(block(trees=mutated(TREES, 1, "20 1 4", "20 4 4")), "out of range")

    def test_pm_window_mismatch(self):
        self.assert_invalid(block(trees=mutated(TREES, 1, "60 40 20", "60 41 20")), "pm window")

    def test_pm_swoff_mismatch(self):
        self.assert_invalid(block(trees=mutated(TREES, 1, "20 1 4 60", "20 1 4 61")), "swoff")

    def test_digest_for_empty_batch(self):
        self.assert_invalid(block(trees=mutated(TREES, 2, "0 unknown", "0 abcdef01")), "empty batch")

    def test_missing_digest_for_batch(self):
        self.assert_invalid(block(trees=mutated(TREES, 0, "3 aabbccdd", "3 unknown")), "unknown digest")

    def test_bad_digest_form(self):
        self.assert_invalid(block(trees=mutated(TREES, 0, "aabbccdd", "aabbcc")), "bad tree digest")

    def test_nonfinite_sort_key(self):
        self.assert_invalid(block(sorts=mutated(SORTS, 0, "100.5", "inf")), "sort key")

    def test_sort_ord_gap(self):
        self.assert_invalid(block(sorts=mutated(SORTS, 1, "9 1 5", "9 3 5")), "sort ord")

    def test_sort_draws_exceed_pass_scope(self):
        self.assert_invalid(block(sorts=mutated(SORTS, 0, "3.000 2", "3.000 9")), "own draws")

    def test_tree_view_ctx_not_in_ctxdraws(self):
        self.assert_invalid(block(trees=mutated(TREES, 0, "main 477 9", "frame 477 9")), "ctxdraws")

    def test_tree_count_exceeds_ctxdraws(self):
        # Second pip tree on ctx 9 with the next ordinal: pip total is 1.
        trees = TREES + ["TREEINV tree pip 477 9 2 st 11 12 0 0 5 100 0 50 -1 0 0 0 0 1 deadbeef tree_e"]
        self.assert_invalid(block(trees=trees), "tree draws >")

    def test_malformed_tree_line(self):
        self.assert_invalid(block(trees=TREES + ["TREEINV tree main 477"]), "TREEINV tree needs")

    def test_unknown_subrecord(self):
        self.assert_invalid(block(trees=TREES + ["TREEINV frobnicate x"]), "unknown TREEINV")

    def test_wrong_expected_frames(self):
        code, report = run_tool(block(), frames="81")
        self.assertNotEqual(code, 0)
        self.assertIn("expected frames", " ".join(report["log"]["errors"]))

    def test_pair_tree_reorder_fails(self):
        swapped = [TREES[0].replace(" 0 st ", " 1 st "), TREES[1].replace(" 1 pm ", " 0 pm "), TREES[2]]
        # Reordered records with per-ctx ordinals rewritten to stay
        # single-log valid; exact sequence comparison must still fail.
        other = block(trees=[swapped[1], swapped[0], TREES[2]])
        code, report = run_tool(block(), other)
        self.assertNotEqual(code, 0)
        self.assertFalse(report["match"])
        self.assertTrue(any(d["kind"] == "tree_sequence" for d in report["differences"]))

    def test_pair_tree_digest_change_fails(self):
        other = block(trees=mutated(TREES, 0, "aabbccdd", "aabbccde"))
        code, report = run_tool(block(), other)
        self.assertNotEqual(code, 0)
        self.assertTrue(any(d["kind"] == "tree_sequence" for d in report["differences"]))

    def test_pair_sort_reorder_fails(self):
        one = SORTS[0].replace("9 0 5 12", "9 1 5 12")
        two = SORTS[1].replace("9 1 5", "9 0 5")
        other = block(sorts=[two, one, SORTS[2]])
        code, report = run_tool(block(), other)
        self.assertNotEqual(code, 0)
        self.assertTrue(any(d["kind"] == "sort_sequence" for d in report["differences"]))

    def test_pair_sort_draw_change_fails(self):
        one = SORTS[0].replace("3.000 2 model_a", "3.000 1 model_a")
        two = SORTS[1].replace("6.000 1 model_b", "6.000 2 model_b")
        other = block(sorts=[one, two, SORTS[2]])
        code, report = run_tool(block(), other)
        self.assertNotEqual(code, 0)
        self.assertTrue(any(d["kind"] == "sort_sequence" for d in report["differences"]))

    def test_pair_sort_identity_change_fails(self):
        other = block(sorts=mutated(SORTS, 0, "5 12", "5 13"))
        code, report = run_tool(block(), other)
        self.assertNotEqual(code, 0)
        self.assertTrue(any(d["kind"] == "sort_sequence" for d in report["differences"]))


class StrictTests(unittest.TestCase):
    def drift_pair(self):
        other_sorts = mutated(SORTS, 0, "100.5 1.000", "102.5 1.250")
        return strict_block(), strict_block(sorts=other_sorts)

    def assert_strict_invalid(self, report, code, needle=None):
        self.assertNotEqual(code, 0, report)
        self.assertFalse(report["valid"])
        if needle:
            blob = " ".join(report["first"]["errors"] + report["second"]["errors"])
            self.assertIn(needle, blob)

    def test_strict_within_tolerances_at_boundary(self):
        a, b = self.drift_pair()
        code, report = run_tool(a, b, tolerances=TOL_WITHIN)
        self.assertEqual(code, 0, report)
        self.assertTrue(report["sorted_strict"]["pass"])
        self.assertEqual(report["sorted_strict"]["differing"], 1)
        self.assertEqual(report["sorted_strict"]["max_abs_key"], "2.0")
        self.assertEqual(report["sorted_strict"]["max_abs_translation_m"], "0.250")
        self.assertEqual(report["first"]["frames"][0]["expected_trees_strides_32_80"], 3)

    def test_strict_identical_pair_zero_tolerances(self):
        tol = {"max_abs_key": 0, "max_abs_translation_m": 0, "max_differing": 0}
        code, report = run_tool(strict_block(), strict_block(), tolerances=tol)
        self.assertEqual(code, 0, report)

    def test_strict_key_excess_fails(self):
        a, b = self.drift_pair()
        tol = dict(TOL_WITHIN, max_abs_key=1.9)
        code, report = run_tool(a, b, tolerances=tol)
        self.assertNotEqual(code, 0, report)
        self.assertFalse(report["valid"])
        self.assertFalse(report["sorted_strict"]["pass"])
        self.assertTrue(report["match"])

    def test_strict_translation_excess_fails_per_axis(self):
        # y-only drift of 0.250 must fail a 0.24 per-axis translation cap.
        other_sorts = mutated(SORTS, 0, "2.000", "2.250")
        tol = dict(TOL_WITHIN, max_abs_translation_m=0.24)
        code, report = run_tool(strict_block(), strict_block(sorts=other_sorts), tolerances=tol)
        self.assertNotEqual(code, 0, report)
        self.assertFalse(report["sorted_strict"]["pass"])
        self.assertEqual(report["sorted_strict"]["max_abs_translation_m"], "0.250")

    def test_strict_differing_excess_fails(self):
        a, b = self.drift_pair()
        tol = dict(TOL_WITHIN, max_differing=0)
        code, report = run_tool(a, b, tolerances=tol)
        self.assertNotEqual(code, 0, report)
        self.assertFalse(report["sorted_strict"]["pass"])
        self.assertTrue(report["match"])

    def test_strict_exact_discrete_difference_fails(self):
        other = strict_block(sorts=mutated(SORTS, 0, "5 12", "5 13"))
        code, report = run_tool(strict_block(), other, tolerances=TOL_WITHIN)
        self.assertNotEqual(code, 0, report)
        self.assertFalse(report["match"])
        self.assertFalse(report["sorted_strict"]["pass"])

    def test_strict_partial_sort_coverage_fails(self):
        # Both logs lose one sorted draw identically: exact pair still
        # matches, and the default profile allows the partial sum, but the
        # strict summed draws (2) no longer equal the scope own draws (3).
        partial = strict_block(sorts=mutated(SORTS, 0, "3.000 2", "3.000 1"))
        code, report = run_tool(partial, partial, tolerances=TOL_WITHIN)
        self.assert_strict_invalid(report, code, "strict sort coverage")

    def test_strict_missing_hud_coverage_fails(self):
        sorts = SORTS[:2]  # hud_sorted scope own draws=1, no hud items
        code, report = run_tool(strict_block(sorts=sorts), strict_block(sorts=sorts),
                                tolerances=TOL_WITHIN)
        self.assert_strict_invalid(report, code, "strict sort coverage")

    def test_strict_restart_fails(self):
        sorts = SORTS + ["R4SORTINV item sorted main 477 9 0 5 13 50 7.000 8.000 9.000 0 model_c"]
        text = strict_block(sorts=sorts)
        code, report = run_tool(text, text, tolerances=TOL_WITHIN)
        self.assert_strict_invalid(report, code, "strict sort restart")

    def test_strict_missing_layout_fails(self):
        text = block()  # no R4LAYOUT block at all
        code, report = run_tool(text, text, tolerances=TOL_WITHIN)
        self.assert_strict_invalid(report, code, "missing complete R4LAYOUT")

    def test_strict_tree_count_mismatch_fails(self):
        text = strict_block(layouts=layout_lines(total=4))  # 3 trees, expects 4
        code, report = run_tool(text, text, tolerances=TOL_WITHIN)
        self.assert_strict_invalid(report, code, "strides=32,80 total 4")

    def test_strict_wrong_strides_fails(self):
        text = strict_block(layouts=layout_lines(total=3, strides="32"))
        code, report = run_tool(text, text, tolerances=TOL_WITHIN)
        self.assert_strict_invalid(report, code, "no R4LAYOUT entries with strides=32,80")

    def test_strict_malformed_layout_fails(self):
        bad = layout_lines()
        bad[1] = bad[1].replace("total=3", "total=9")
        text = strict_block(layouts=bad)
        code, report = run_tool(text, text, tolerances=TOL_WITHIN)
        self.assert_strict_invalid(report, code, "layout total 9")

    def test_strict_needs_pair(self):
        proc = run_tool_raw(strict_block(), tolerances=TOL_WITHIN)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("--sorted-tolerances", proc.stderr)

    def test_tolerance_file_rejects_bad_shapes(self):
        bad_files = [
            '{"max_abs_key": 1, "max_abs_translation_m": 1}',  # missing key
            '{"max_abs_key": 1, "max_abs_translation_m": 1, "max_differing": 1, "extra": 0}',
            '{"max_abs_key": 1, "max_abs_key": 2, "max_abs_translation_m": 1, "max_differing": 1}',
            '{"max_abs_key": -1, "max_abs_translation_m": 1, "max_differing": 1}',
            '{"max_abs_key": NaN, "max_abs_translation_m": 1, "max_differing": 1}',
            '{"max_abs_key": Infinity, "max_abs_translation_m": 1, "max_differing": 1}',
            '{"max_abs_key": true, "max_abs_translation_m": 1, "max_differing": 1}',
            '{"max_abs_key": 1, "max_abs_translation_m": 1, "max_differing": 1.0}',
            '{"max_abs_key": 1, "max_abs_translation_m": 1, "max_differing": -1}',
            '{"max_abs_key": 1, "max_abs_translation_m": 1, "max_differing": true}',
            '["max_abs_key"]',
            'not json',
        ]
        for raw in bad_files:
            with self.subTest(raw=raw):
                proc = run_tool_raw(strict_block(), strict_block(), tolerances=raw)
                self.assertNotEqual(proc.returncode, 0, proc.stdout)
                self.assertIn("--sorted-tolerances", proc.stderr)

    def test_tolerance_file_missing_fails(self):
        with tempfile.TemporaryDirectory() as td:
            a = Path(td) / "a.log"; b = Path(td) / "b.log"
            a.write_text(strict_block(), encoding="utf-8")
            b.write_text(strict_block(), encoding="utf-8")
            proc = subprocess.run([sys.executable, "-B", str(TOOL), str(a), str(b),
                                   "--sorted-tolerances", str(Path(td) / "nope.json")],
                                  capture_output=True, text=True)
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("--sorted-tolerances", proc.stderr)


if __name__ == "__main__":
    unittest.main()
