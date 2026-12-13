"""Tests for pass_inventory.py (Muse Ember 1.1)."""
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE / "pass_inventory.py"
P = "[13.12.26 12:00:00.000] [1] "


def block(play=80, dev=477, evt_lines=None, ctxdraws=None, pass_end=None,
          layout_lines=None, unknown="main=0 pip=0 frame=0 total=0", layout_end=None):
    if evt_lines is None:
        evt_lines = [
            "R4PASS evt 0 seq=1-6 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=2 A",
            "R4PASS evt 1 seq=2-3 view=main ctx=9 kind=imm thr=1 depth=1 draws=2 incl=2 B",
            "R4PASS evt 2 seq=4-5 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C",
        ]
    if ctxdraws is None:
        ctxdraws = [
            "R4PASS ctxdraws view=main ctx=9 kind=imm total=2 unscoped=0",
            "R4PASS ctxdraws view=main ctx=0 kind=def total=1 unscoped=0",
        ]
    if pass_end is None:
        pass_end = (f"R4PASS end play={play} play_at_end={play} dev={dev} "
                    f"events={len(evt_lines)} dropped=0 open=0 bad_ctx=0")
    if layout_lines is None:
        layout_lines = [
            "R4LAYOUT layout 1 hash=00000001 nelem=1 nstream=1 sok=1 bad=0 main=3 pip=0 frame=0 "
            "total=3 strides=12 elems=s0.0.f3.pos0.v.0",
        ]
    if layout_end is None:
        layout_end = f"R4LAYOUT end play={play} dev={dev} layouts={len(layout_lines)} bad_ctx=0"
    lines = ([f"{P}R4PASS enabled frames=1", f"{P}R4PASS begin play={play} dev={dev}"]
             + [P + x for x in evt_lines + ctxdraws + [pass_end,
                f"R4LAYOUT begin play={play} dev={dev}"]]
             + [P + x for x in layout_lines + [f"R4LAYOUT unknown {unknown}", layout_end]])
    return "\n".join(lines) + "\n"


def run_tool(*texts, frames=None):
    with tempfile.TemporaryDirectory() as td:
        paths = []
        for i, text in enumerate(texts):
            path = Path(td) / f"log{i}.log"
            path.write_text(text, encoding="utf-8")
            paths.append(str(path))
        cmd = [sys.executable, "-B", str(TOOL), *paths]
        if frames:
            cmd += ["--frames", frames]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        return proc.returncode, json.loads(proc.stdout)


class ValidTests(unittest.TestCase):
    def test_single_valid_and_totals(self):
        code, report = run_tool(block(), frames="80")
        self.assertEqual(code, 0, report)
        totals = report["log"]["totals"]
        self.assertEqual((totals["frames"], totals["named_scopes"], totals["backend_draws"],
                          totals["unscoped_draws"], totals["declarations"]), (1, 3, 3, 0, 1))

    def test_self_pair_matches(self):
        code, report = run_tool(block(), block(), frames="80")
        self.assertEqual(code, 0, report)
        self.assertTrue(report["match"])

    def test_cross_context_interleaving_is_not_significant(self):
        # Same per-context sequences, different global seq interleaving.
        variant = block(evt_lines=[
            "R4PASS evt 0 seq=1-6 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=2 A",
            "R4PASS evt 1 seq=2-3 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C",
            "R4PASS evt 2 seq=4-5 view=main ctx=9 kind=imm thr=1 depth=1 draws=2 incl=2 B",
        ])
        code, report = run_tool(block(), variant, frames="80")
        self.assertEqual(code, 0, report)
        self.assertTrue(report["match"])

    def test_layout_first_seen_order_is_not_significant(self):
        two = [
            "R4LAYOUT layout 1 hash=00000001 nelem=1 nstream=1 sok=1 bad=0 main=2 pip=0 frame=0 total=2 strides=12 elems=s0.0.f3.pos0.v.0",
            "R4LAYOUT layout 2 hash=00000002 nelem=1 nstream=1 sok=1 bad=0 main=1 pip=0 frame=0 total=1 strides=16 elems=s0.0.f4.pos0.v.0",
        ]
        swapped = [two[1].replace("layout 2", "layout 1"), two[0].replace("layout 1", "layout 2")]
        code, report = run_tool(block(layout_lines=two), block(layout_lines=swapped), frames="80")
        self.assertEqual(code, 0, report)
        self.assertTrue(report["match"])


class NegativeTests(unittest.TestCase):
    def assert_invalid(self, text, needle=None, frames="80"):
        code, report = run_tool(text, frames=frames)
        self.assertNotEqual(code, 0, report)
        errors = " ".join(report["log"]["errors"])
        if needle:
            self.assertIn(needle, errors)
        return report

    def test_dropped_rejected(self):
        self.assert_invalid(block(pass_end="R4PASS end play=80 play_at_end=80 dev=477 events=3 dropped=1 open=0 bad_ctx=0"), "dropped")

    def test_open_scope_rejected(self):
        evts = ["R4PASS evt 0 seq=1-6 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=2 A",
                "R4PASS evt 1 seq=2-3 view=main ctx=9 kind=imm thr=1 depth=1 draws=2 incl=2 B",
                "R4PASS evt 2 seq=4-open view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C"]
        self.assert_invalid(block(evt_lines=evts,
                                  pass_end="R4PASS end play=80 play_at_end=80 dev=477 events=3 dropped=0 open=1 bad_ctx=0"), "open")

    def test_seq_gap_rejected(self):
        evts = ["R4PASS evt 0 seq=1-7 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=2 A",
                "R4PASS evt 1 seq=2-3 view=main ctx=9 kind=imm thr=1 depth=1 draws=2 incl=2 B",
                "R4PASS evt 2 seq=4-5 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C"]
        self.assert_invalid(block(evt_lines=evts), "continuous")

    def test_wrong_depth_rejected(self):
        evts = ["R4PASS evt 0 seq=1-6 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=2 A",
                "R4PASS evt 1 seq=2-3 view=main ctx=9 kind=imm thr=1 depth=0 draws=2 incl=2 B",
                "R4PASS evt 2 seq=4-5 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C"]
        self.assert_invalid(block(evt_lines=evts), "depth")

    def test_partial_overlap_rejected(self):
        evts = ["R4PASS evt 0 seq=1-4 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=2 A",
                "R4PASS evt 1 seq=2-5 view=main ctx=9 kind=imm thr=1 depth=1 draws=2 incl=2 B",
                "R4PASS evt 2 seq=3-6 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C"]
        self.assert_invalid(block(evt_lines=evts), "partially overlaps")

    def test_wrong_incl_rejected(self):
        evts = ["R4PASS evt 0 seq=1-6 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=9 A",
                "R4PASS evt 1 seq=2-3 view=main ctx=9 kind=imm thr=1 depth=1 draws=2 incl=2 B",
                "R4PASS evt 2 seq=4-5 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C"]
        self.assert_invalid(block(evt_lines=evts), "incl")

    def test_ctxdraws_mismatch_rejected(self):
        ctx = ["R4PASS ctxdraws view=main ctx=9 kind=imm total=5 unscoped=0",
               "R4PASS ctxdraws view=main ctx=0 kind=def total=1 unscoped=0"]
        self.assert_invalid(block(ctxdraws=ctx), "ctxdraws")

    def test_layout_reconciliation_rejected(self):
        lay = ["R4LAYOUT layout 1 hash=00000001 nelem=1 nstream=1 sok=1 bad=0 main=2 pip=0 frame=0 total=2 strides=12 elems=s0.0.f3.pos0.v.0"]
        self.assert_invalid(block(layout_lines=lay), "layout+unknown")

    def test_layout_total_field_rejected(self):
        lay = ["R4LAYOUT layout 1 hash=00000001 nelem=1 nstream=1 sok=1 bad=0 main=3 pip=0 frame=0 total=4 strides=12 elems=s0.0.f3.pos0.v.0"]
        self.assert_invalid(block(layout_lines=lay), "total")

    def test_unknown_elem_type_rejected(self):
        lay = ["R4LAYOUT layout 1 hash=00000001 nelem=1 nstream=1 sok=1 bad=0 main=3 pip=0 frame=0 total=3 strides=12 elems=s0.0.zz9.pos0.v.0"]
        self.assert_invalid(block(layout_lines=lay), "unknown elem type")

    def test_duplicate_layout_content_rejected(self):
        one = "R4LAYOUT layout {n} hash=00000001 nelem=1 nstream=1 sok=1 bad=0 main={c} pip=0 frame=0 total={c} strides=12 elems=s0.0.f3.pos0.v.0"
        lay = [one.format(n=1, c=2), one.format(n=2, c=1)]
        self.assert_invalid(block(layout_lines=lay), "duplicate layout")

    def test_unknown_record_rejected(self):
        self.assert_invalid(block() + P + "R4PASS frobnicate x=1\n", "unknown")

    def test_incomplete_begin_rejected(self):
        text = block().replace("R4PASS begin play=80 dev=477", "R4PASS begin play=80 dev=477 incomplete=1")
        self.assert_invalid(text, "incomplete=1")

    def test_missing_layout_block_rejected(self):
        text = "\n".join(P + x for x in [
            "R4PASS begin play=80 dev=477",
            "R4PASS evt 0 seq=1-2 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=0 A",
            "R4PASS end play=80 play_at_end=80 dev=477 events=1 dropped=0 open=0 bad_ctx=0",
        ]) + "\n"
        self.assert_invalid(text, "incomplete")

    def test_wrong_expected_frames_rejected(self):
        code, report = run_tool(block(), frames="81")
        self.assertNotEqual(code, 0)
        self.assertIn("expected frames", " ".join(report["log"]["errors"]))

    def test_pair_draw_count_mismatch_fails(self):
        evts = ["R4PASS evt 0 seq=1-6 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=3 A",
                "R4PASS evt 1 seq=2-3 view=main ctx=9 kind=imm thr=1 depth=1 draws=3 incl=3 B",
                "R4PASS evt 2 seq=4-5 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C"]
        ctx = ["R4PASS ctxdraws view=main ctx=9 kind=imm total=3 unscoped=0",
               "R4PASS ctxdraws view=main ctx=0 kind=def total=1 unscoped=0"]
        lay = ["R4LAYOUT layout 1 hash=00000001 nelem=1 nstream=1 sok=1 bad=0 main=4 pip=0 frame=0 total=4 strides=12 elems=s0.0.f3.pos0.v.0"]
        other = block(evt_lines=evts, ctxdraws=ctx, layout_lines=lay)
        code, report = run_tool(block(), other, frames="80")
        self.assertNotEqual(code, 0)
        self.assertFalse(report["match"])
        self.assertTrue(any(d["kind"] == "event_sequence" for d in report["differences"]))

    def test_pair_event_order_mismatch_fails(self):
        # A renamed scope in the same position must fail the pair comparison.
        evts = ["R4PASS evt 0 seq=1-6 view=main ctx=9 kind=imm thr=1 depth=0 draws=0 incl=2 A",
                "R4PASS evt 1 seq=2-3 view=main ctx=9 kind=imm thr=1 depth=1 draws=2 incl=2 B",
                "R4PASS evt 2 seq=4-5 view=main ctx=0 kind=def thr=2 depth=0 draws=1 incl=1 C"]
        renamed = [x.replace(" draws=2 incl=2 B", " draws=2 incl=2 Z") for x in evts]
        code, report = run_tool(block(evt_lines=evts), block(evt_lines=renamed), frames="80")
        self.assertNotEqual(code, 0)
        self.assertFalse(report["match"])


if __name__ == "__main__":
    unittest.main()
