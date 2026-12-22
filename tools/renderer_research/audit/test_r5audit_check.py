#!/usr/bin/env python3
"""Minimal tests for r5audit_check.py. All logs here are SYNTHETIC fixtures.

Author - Muse Spark 1.3 (Muse Code harness, T3 Code) - 21 December 2026.

Run: py -3.11 -B -m unittest D:/N8M2Prep/checks/test_r5audit_check.py
(also runnable via discover from D:/N8M2Prep/checks).
"""

import json
import os
import subprocess
import sys
import tempfile
import unittest

CHECK = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                     "r5audit_check.py")
IDS = ("on12", "device11", "deferred", "quad", "shader", "level_vb",
       "ui_draw", "occq", "flush", "unwrap", "execute12", "present")

HYBRID_ROWS = {"on12": 1, "device11": 0, "deferred": 4, "quad": 2,
               "shader": 9, "level_vb": 7, "ui_draw": 277, "occq": 0,
               "flush": 3, "unwrap": 0, "execute12": 544, "present": 544}

# Ordinary-R4 shape mirrors the real instrumented R4 run: the present counter
# instruments r5::present only, so present=0 AND execute12=0 is correct here.
R4_ROWS = {"on12": 0, "device11": 1, "deferred": 9, "quad": 1,
           "shader": 235, "level_vb": 27, "ui_draw": 13268, "occq": 4258,
           "flush": 0, "unwrap": 0, "execute12": 0, "present": 0}

# Minimal realistic CDB text: debugger command/echo lines must NOT count as
# real hits; only the lone anchored marker line counts.
CDB_HYBRID = ('0:000> bu d3d11!D3D11On12CreateDevice '
              '".echo PREP_HYBRID_CREATE; k 18; g"\n'
              '0:000> bu d3d11!D3D11CreateDevice '
              '".echo PREP_11_CREATE; k 18; g"\n'
              'PREP_HYBRID_CREATE\n')
CDB_R4 = ('0:000> bu d3d11!D3D11On12CreateDevice '
          '".echo PREP_HYBRID_CREATE; k 18; g"\n'
          '0:000> bu d3d11!D3D11CreateDevice '
          '".echo PREP_11_CREATE; k 18; g"\n'
          'PREP_11_CREATE\n')


def synth(rows, mode="hybrid", end=True, stop=None, prefix=True,
          native_end=(544, 544), levelpath=(1, 0, 0, 516, 28),
          r5aa=(516, 0)):
    """Build a SYNTHETIC game.log. Clearly labeled: not a real game run."""
    L = []
    if prefix:
        p = "[21.12.26 22:45:00.000] [1] "
    else:
        p = ""
    L.append(p + "SYNTHETIC fixture, not a game log")
    if mode == "r4":
        L.append(p + "R5START active=renderer_r4 d3d11 vendor=10de "
                 "device=2204 size=2560x1440 feature=b100")
        if r5aa is not None:
            L.append(p + "R5AA taa=%d other=%d" % r5aa)
    else:
        L.append(p + "R5NATIVE active=renderer_r5_native api=d3d12 "
                 "mode=hybrid partial=1 d11on12=1 world=static "
                 "present=direct vendor=10de device=2204 size=2560x1440")
    L.append(p + "R5AUDIT begin v=1 mode=%s" % mode)
    for rid in IDS:
        if rid in rows:
            L.append(p + "R5AUDIT row %s %d" % (rid, rows[rid]))
    if stop:
        L.append(p + "R5AUDIT stop %s" % stop)
    if end:
        L.append(p + "R5AUDIT end rows=%d dropped=0" % len(rows))
    if mode == "r4":
        pass  # ordinary R4 has no LEVELPATH / R5NATIVE end lines
    else:
        if levelpath:
            L.append(p + "LEVELPATH disabled=%d unwrap=%d compose=%d "
                     "direct=%d blank=%d" % levelpath)
        if native_end:
            L.append(p + "R5NATIVE end presents=%d retired=%d" % native_end)
    return "\n".join(L) + "\n"


def run_checker(log_text, expect, route_sha="X", extra=None, renderer=None,
                cdb_text=None, sites_only=True):
    tmp = tempfile.mkdtemp(prefix="synth-audit-")
    log = os.path.join(tmp, "game.log")
    with open(log, "w", encoding="utf-8") as f:
        f.write(log_text)
    route = os.path.join(tmp, "r.route.csv")
    with open(route, "w", encoding="utf-8") as f:
        f.write("synthetic\n")
    import hashlib
    with open(route, "rb") as f:
        sha = hashlib.sha256(f.read()).hexdigest().upper()
    cmd = [sys.executable, "-B", CHECK, "--log", log, "--expect", expect,
           "--exit-code", "0", "--route", route,
           "--expect-route-sha", sha if route_sha == "X" else route_sha,
           "--no-startup", "--sites-only"]  # preparation logs are v=1
    if not sites_only:
        cmd.remove("--sites-only")
    if renderer:
        cmd += ["--renderer", renderer]
    if cdb_text is not None:
        cdb = os.path.join(tmp, "cdb.log")
        with open(cdb, "w", encoding="utf-8") as f:
            f.write(cdb_text)
        cmd += ["--cdb", cdb]
    if extra:
        cmd += extra
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    # last line is the one-line verdict summary
    return p.returncode, p.stdout.strip().splitlines()[-1], p.stdout


class AuditTest(unittest.TestCase):
    def test_good_hybrid_accepts(self):
        rc, summary, _ = run_checker(synth(HYBRID_ROWS), "hybrid")
        self.assertEqual(rc, 0)
        self.assertTrue(summary.startswith("ACCEPT"))

    def test_hybrid_as_native_rejected(self):
        rc, summary, _ = run_checker(synth(HYBRID_ROWS), "native")
        self.assertEqual(rc, 1)
        self.assertTrue(summary.startswith("REJECT"))

    def test_missing_row_never_zero(self):
        rows = dict(HYBRID_ROWS)
        del rows["occq"]
        rc, summary, out = run_checker(synth(rows), "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("missing-row", out)
        self.assertIn("occq", out)

    def test_removed_row_end_mismatch(self):
        rows = dict(HYBRID_ROWS)
        del rows["flush"]
        rc, summary, out = run_checker(synth(rows), "hybrid")
        self.assertEqual(rc, 1)  # rows=11 != 12 plus missing-row

    def test_duplicate_row_rejected(self):
        log = synth(HYBRID_ROWS).replace(
            "R5AUDIT end",
            "R5AUDIT row present 544\nR5AUDIT end", 1)
        # fix end count to 12 so only the duplicate fires... it still fails
        rc, summary, out = run_checker(log, "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("duplicate-row", out)

    def test_unknown_row_rejected(self):
        log = synth(HYBRID_ROWS).replace(
            "R5AUDIT end", "R5AUDIT row mystery_bg 3\nR5AUDIT end", 1)
        rc, summary, out = run_checker(log, "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("unknown-row", out)

    def test_dropped_count_rejected(self):
        log = synth(HYBRID_ROWS).replace("dropped=0", "dropped=2")
        rc, summary, out = run_checker(log, "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("end-dropped", out)

    def test_missing_shutdown_rejected(self):
        log = synth(HYBRID_ROWS, native_end=None)
        rc, summary, out = run_checker(log, "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("shutdown", out)

    def test_probe_rejected_as_acceptance(self):
        rc, summary, out = run_checker(synth(HYBRID_ROWS, mode="probe"),
                                       "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("probe-log", out)

    def test_stop_marker_rejected(self):
        rc, summary, out = run_checker(
            synth(HYBRID_ROWS, stop="execute12"), "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("stop-marker", out)

    def test_hybrid_rule_device11(self):
        rows = dict(HYBRID_ROWS)
        rows["device11"] = 1
        rc, summary, out = run_checker(synth(rows), "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("hybrid-rule", out)

    def test_route_mismatch_rejected(self):
        rc, summary, out = run_checker(synth(HYBRID_ROWS), "hybrid",
                                       route_sha="0" * 64)
        self.assertEqual(rc, 1)
        self.assertIn("route-sha", out)

    def test_r4_accepts_zeros_inferred_renderer(self):
        # no --renderer: --expect r4 infers the R4 shutdown gate
        rc, summary, out = run_checker(synth(R4_ROWS, mode="r4"), "r4")
        self.assertEqual(rc, 0, out)
        self.assertTrue(summary.startswith("ACCEPT"))

    def test_r4_accepts_explicit_renderer(self):
        rc, summary, out = run_checker(synth(R4_ROWS, mode="r4"), "r4",
                                       renderer="r4")
        self.assertEqual(rc, 0, out)
        self.assertTrue(summary.startswith("ACCEPT"))

    def test_r4_present_positive_rejected(self):
        rows = dict(R4_ROWS)
        rows["present"] = 5
        rc, summary, out = run_checker(synth(rows, mode="r4"), "r4")
        self.assertEqual(rc, 1)
        self.assertIn("r4-rule", out)

    def test_r4_execute_positive_rejected(self):
        rows = dict(R4_ROWS)
        rows["execute12"] = 7
        rc, summary, out = run_checker(synth(rows, mode="r4"), "r4")
        self.assertEqual(rc, 1)
        self.assertIn("r4-rule", out)

    def test_hybrid_present_end_mismatch_rejected(self):
        rows = dict(HYBRID_ROWS)
        rows["present"] = 540  # R5NATIVE end still says 544/544
        rc, summary, out = run_checker(synth(rows), "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("hybrid-rule", out)

    def test_renderer_conflict_r4_rejected(self):
        rc, summary, out = run_checker(synth(R4_ROWS, mode="r4"), "r4",
                                       renderer="hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("renderer-conflict", out)

    def test_renderer_conflict_hybrid_rejected(self):
        rc, summary, out = run_checker(synth(HYBRID_ROWS), "hybrid",
                                       renderer="r4")
        self.assertEqual(rc, 1)
        self.assertIn("renderer-conflict", out)

    def test_malformed_verb_rejected(self):
        log = synth(HYBRID_ROWS).replace(
            "R5AUDIT end", "R5AUDIT frobnicate 1\nR5AUDIT end", 1)
        rc, summary, out = run_checker(log, "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("malformed-audit", out)

    def test_malformed_row_shape_rejected(self):
        log = synth(HYBRID_ROWS).replace(
            "R5AUDIT end", "R5AUDIT row present abc\nR5AUDIT end", 1)
        rc, summary, out = run_checker(log, "hybrid")
        self.assertEqual(rc, 1)
        self.assertIn("malformed-audit", out)

    def test_cdb_hybrid_accepts(self):
        rc, summary, out = run_checker(synth(HYBRID_ROWS), "hybrid",
                                       cdb_text=CDB_HYBRID)
        self.assertEqual(rc, 0, out)
        self.assertTrue(summary.startswith("ACCEPT"))

    def test_cdb_hybrid_wrong_hit_rejected(self):
        rc, summary, out = run_checker(synth(HYBRID_ROWS), "hybrid",
                                       cdb_text=CDB_R4)
        self.assertEqual(rc, 1)
        self.assertIn("PREP_HYBRID_CREATE", out)

    def test_cdb_r4_accepts(self):
        rc, summary, out = run_checker(synth(R4_ROWS, mode="r4"), "r4",
                                       cdb_text=CDB_R4)
        self.assertEqual(rc, 0, out)
        self.assertTrue(summary.startswith("ACCEPT"))

    def test_cdb_r4_wrong_hit_rejected(self):
        rc, summary, out = run_checker(synth(R4_ROWS, mode="r4"), "r4",
                                       cdb_text=CDB_HYBRID)
        self.assertEqual(rc, 1)
        self.assertIn("PREP_11_CREATE", out)

    def test_cdb_av_always_fails(self):
        rc, summary, out = run_checker(
            synth(HYBRID_ROWS), "hybrid",
            cdb_text=CDB_HYBRID + "PREP_UNEXPECTED_AV\n")
        self.assertEqual(rc, 1)
        self.assertIn("PREP_UNEXPECTED_AV", out)

    def test_baseline_uninstrumented(self):
        log = ("[21.12.26 22:45:08.437] [1] R5START active=renderer_r4 d3d11 "
               "vendor=10de device=2204 size=2560x1440 feature=b100\n"
               "[21.12.26 22:45:18.431] [1] R5AA taa=516 other=0\n")
        rc, summary, out = run_checker(log, "baseline",
                                       extra=["--renderer", "r4"])
        self.assertEqual(rc, 0, out)
        self.assertIn("BASELINE-UNINSTRUMENTED-PASS", out)

    def test_baseline_missing_shutdown_fails(self):
        log = ("[21.12.26 22:45:08.437] [1] R5START active=renderer_r4 d3d11 "
               "vendor=10de device=2204 size=2560x1440 feature=b100\n")
        rc, summary, out = run_checker(log, "baseline",
                                       extra=["--renderer", "r4"])
        self.assertEqual(rc, 1)
        self.assertIn("BASELINE-FAIL", out)


if __name__ == "__main__":
    unittest.main()
