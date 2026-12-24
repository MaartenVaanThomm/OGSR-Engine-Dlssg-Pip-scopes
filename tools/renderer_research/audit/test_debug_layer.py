#!/usr/bin/env python3
"""Tests for debug_layer_check.py (2H debug-layer gate). All logs are
SYNTHETIC fixtures in the exact R5NINFO/R5INFO shapes the engine emits.

Author - GLM 5.3 Flash (worker Z, T3 Code) - 22 December 2026.

Run: py -3 -B -m unittest discover -s tools/renderer_research/audit -p "test_*.py"
"""

import os
import subprocess
import sys
import tempfile
import unittest

CHECK = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                     "debug_layer_check.py")

NATIVE_OK = [
    "[22.12.26 20:00:01.000] [100] R5NATIVE active=renderer_r5_native api=d3d12 mode=native",
    "[22.12.26 20:00:02.000] [100] R5NATIVE debug=1 errors=0 warnings=0",
    "[22.12.26 20:00:02.000] [100] R5NATIVE end presents=544 retired=544",
    "[22.12.26 20:00:02.000] [100] R5NATIVE teardown complete=1 refs=0 errors=0 warnings=0",
]
COMPAT_OK = [
    "[22.12.26 20:00:02.000] [100] R5DEBUG enabled=1 errors=0 warnings=0",
    "[22.12.26 20:00:02.000] [100] R5END retired=544",
]


def run_checker(lines, extra=None):
    tmp = tempfile.mkdtemp(prefix="dbg-layer-")
    log = os.path.join(tmp, "game.log")
    with open(log, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    cmd = [sys.executable, "-B", CHECK, "--log", log]
    if extra:
        cmd += extra
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout, tmp


def judge_with_cdb(cdb_lines, explicit):
    tmp = tempfile.mkdtemp(prefix="dbg-layer-cdb-")
    log = os.path.join(tmp, "game.log")
    cdb = os.path.join(tmp, "debugger.log" if explicit else "cdb.log")
    for path, lines in ((log, NATIVE_OK), (cdb, cdb_lines)):
        with open(path, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
    cmd = [sys.executable, "-B", CHECK, "--log", log]
    if explicit:
        cmd += ["--cdb", cdb]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout


class TeardownGate(unittest.TestCase):
    live = ("D3D12 WARNING: Live Producer at 0x0000000000000001, Refcount: 1. "
            "[ STATE_CREATION WARNING #0: UNKNOWN]")

    def test_clean_cdb_accepts(self):
        rc, out = judge_with_cdb(["R5EXT exit=0", "R5TAIL d3d11=0 d3d12=0"], False)
        self.assertEqual(rc, 0, out)

    def test_cdb_warning_rejected_sibling_and_explicit(self):
        for explicit in (False, True):
            rc, out = judge_with_cdb(["R5EXT exit=0", self.live], explicit)
            self.assertEqual(rc, 1, out)
            self.assertIn("cdb", out)

    def test_glued_dxgi_error_rejected(self):
        rc, out = judge_with_cdb(["R5AUDIT late count=0DXGI ERROR: something"], False)
        self.assertEqual(rc, 1, out)

    def test_missing_teardown_rejected(self):
        rc, out, _ = run_checker(NATIVE_OK[:-1])
        self.assertEqual(rc, 1, out)
        self.assertIn("teardown", out)

    def test_live_teardown_rejected(self):
        rc, out, _ = run_checker(NATIVE_OK[:-1] + [
            "R5NATIVE teardown complete=1 refs=1 errors=0 warnings=2"])
        self.assertEqual(rc, 1, out)

    def test_compat_summary_cannot_serve_a_native_claim(self):
        rc, out, _ = run_checker([NATIVE_OK[0]] + COMPAT_OK)
        self.assertEqual(rc, 1, out)
        self.assertIn("mode=native", out)


INJECTED = [
    NATIVE_OK[0],
    "R5NINFO severity=2 id=9001 R5DEBUGINJECT injected negative-control warning",
    "R5NATIVE error=diagnostics hr=0x80004005 errors=0 warnings=1 discarded=0",
    NATIVE_OK[3],
]


class ReviewFindings(unittest.TestCase):
    def rejected(self, extra_lines, want):
        rc, out, _ = run_checker(NATIVE_OK + extra_lines)
        self.assertEqual(rc, 1, out)
        self.assertIn(want, out)

    def test_later_clean_teardown_does_not_hide_a_live_one(self):
        rc, out, _ = run_checker(NATIVE_OK[:-1] + [
            "R5NATIVE teardown complete=1 refs=1 errors=0 warnings=0", NATIVE_OK[-1]])
        self.assertEqual(rc, 1, out)
        self.assertIn("2 teardown lines", out)

    def test_later_clean_summary_does_not_hide_errors(self):
        rc, out, _ = run_checker(
            ["R5NATIVE debug=1 errors=3 warnings=0"] + NATIVE_OK)
        self.assertEqual(rc, 1, out)
        self.assertIn("2 debug summary lines", out)

    def test_teardown_message_rejected(self):
        self.rejected(["R5NINFO teardown severity=1 id=55 live object"],
                      "1 teardown messages")

    def test_negative_real_shape_behaves(self):
        rc, out, _ = run_checker(INJECTED, extra=["--negative", "--inject", "9001"])
        self.assertEqual(rc, 0, out)
        self.assertIn("NEGATIVE-OK (no CDB log: exit-time live objects not checked)", out)

    def test_negative_with_a_real_error_fails(self):
        for bad in ("R5NINFO teardown severity=1 id=55 live object",
                    "R5NINFO severity=1 id=4189 hazard",
                    "R5NINFO severity=2 id=820 other warning"):
            rc, out, _ = run_checker(INJECTED + [bad],
                                     extra=["--negative", "--inject", "9001"])
            self.assertEqual(rc, 1, bad + out)
            self.assertIn("NEGATIVE-FAIL", out)

    def test_accept_without_cdb_says_so(self):
        rc, out, _ = run_checker(NATIVE_OK)
        self.assertEqual(rc, 0, out)
        self.assertIn("ACCEPT (no CDB log: exit-time live objects not checked)", out)
        rc, out = judge_with_cdb(["R5EXT exit=0"], False)
        self.assertEqual(rc, 0, out)
        self.assertNotIn("no CDB log", out)


class NativeGate(unittest.TestCase):
    def test_clean_native_accepts(self):
        rc, out, _ = run_checker(NATIVE_OK)
        self.assertEqual(rc, 0, out)
        self.assertIn("ACCEPT", out)

    def test_clean_compat_accepts(self):
        rc, out, _ = run_checker(COMPAT_OK)
        self.assertEqual(rc, 0, out)
        self.assertIn("ACCEPT", out)

    def test_no_summary_rejected(self):
        rc, out, _ = run_checker(NATIVE_OK[:1] + NATIVE_OK[2:])
        self.assertEqual(rc, 1)
        self.assertIn("log was not retained", out)

    def test_debug_disabled_rejected(self):
        rc, out, _ = run_checker(
            ["R5NATIVE debug=0 errors=0 warnings=0",
             "R5NATIVE end presents=544 retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn("not active", out)

    def test_error_rejected(self):
        rc, out, _ = run_checker(
            ["R5NINFO severity=1 id=4189 resource state hazard",
             "R5NATIVE debug=1 errors=1 warnings=0",
             "R5NATIVE end presents=544 retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn("ERROR id=4189", out)

    def test_warning_rejected_without_suppression(self):
        rc, out, _ = run_checker(
            ["R5NINFO severity=2 id=820 stale descriptor heap",
             "R5NATIVE debug=1 errors=0 warnings=1",
             "R5NATIVE end presents=544 retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn("WARNING id=820", out)

    def test_any_warning_fails_even_declared(self):
        # the brief forbids suppression: there is no --suppress option
        rc, out, _ = run_checker(
            ["R5NINFO severity=2 id=820 stale descriptor heap",
             "R5NATIVE debug=1 errors=0 warnings=1",
             "R5NATIVE end presents=544 retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn("WARNING id=820", out)

    def test_lying_summary_rejected(self):
        rc, out, _ = run_checker(
            ["R5NINFO severity=2 id=820 stale descriptor heap",
             "R5NATIVE debug=1 errors=0 warnings=0",
             "R5NATIVE end presents=544 retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn("summary warnings=0, log has 1", out)

    def test_discarded_rejected(self):
        rc, out, _ = run_checker(
            ["R5NATIVE error=diagnostics hr=0x887a0000 errors=0 warnings=0 "
             "discarded=12",
             "R5NATIVE end presents=544 retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn("discarded", out)

    def test_diagnostics_failure_rejected(self):
        rc, out, _ = run_checker(
            ["R5NATIVE error=diagnostics hr=0x887a0000 errors=0 warnings=0 "
             "discarded=0",
             "R5NATIVE end presents=544 retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn("FAILED hr=0x887a0000", out)

    def test_grouping_by_id_and_prefix(self):
        rc, out, _ = run_checker(
            ["R5NINFO severity=2 id=820 a",
             "R5NINFO severity=2 id=820 b",
             "R5INFO severity=2 id=820 c",
             "R5NATIVE debug=1 errors=0 warnings=2",
             "R5DEBUG enabled=1 errors=0 warnings=1",
             "R5NATIVE end presents=544 retired=544",
             "R5END retired=544"])
        self.assertEqual(rc, 1)
        self.assertIn('"id": 820', out)
        self.assertIn('"prefix": "R5NINFO"', out)
        self.assertIn('"prefix": "R5INFO"', out)
        self.assertIn('"count": 2', out)

    def test_retain_copies_log_with_hash(self):
        tmp = tempfile.mkdtemp(prefix="dbg-ev-")
        rc, out, _ = run_checker(NATIVE_OK,
                                 extra=["--retain", os.path.join(tmp, "ev")])
        self.assertEqual(rc, 0, out)
        kept = os.path.join(tmp, "ev", "debug-layer", "game.log")
        self.assertTrue(os.path.isfile(kept))
        with open(kept + ".sha256", "r", encoding="utf-8") as f:
            self.assertIn("game.log", f.read())

    def test_injected_negative_behaves(self):
        rc, out, _ = run_checker(
            ["R5NINFO severity=2 id=9001 injected warning",
             "R5NATIVE debug=1 errors=0 warnings=1",
             "R5NATIVE end presents=544 retired=544",
             NATIVE_OK[3]],
            extra=["--negative", "--inject", "9001"])
        self.assertEqual(rc, 0, out)
        self.assertIn("NEGATIVE-OK", out)
        self.assertIn("injected WARNING id=9001 detected", out)

    def test_negative_without_injection_fails(self):
        rc, out, _ = run_checker(NATIVE_OK,
                                 extra=["--negative", "--inject", "9001"])
        self.assertEqual(rc, 1)
        self.assertIn("not detected", out)

    def test_negative_that_passes_gate_fails(self):
        # the injected warning is missing AND the gate passes: detection broken
        rc, out, _ = run_checker(NATIVE_OK,
                                 extra=["--negative", "--inject", "9001"])
        self.assertIn("not detected", out)

    def test_negative_retain_failure_rejected(self):
        tmp = tempfile.mkdtemp(prefix="dbg-ev2-")
        blocker = os.path.join(tmp, "blocker")
        with open(blocker, "w", encoding="utf-8") as f:
            f.write("not a directory\n")
        rc, out, _ = run_checker(
            ["R5NINFO severity=2 id=9001 injected",
             "R5NATIVE debug=1 errors=0 warnings=1",
             "R5NATIVE end presents=544 retired=544"],
            extra=["--negative", "--inject", "9001",
                   "--retain", os.path.join(blocker, "ev")])
        self.assertEqual(rc, 1, out)
        self.assertIn("NEGATIVE-FAIL", out)


if __name__ == "__main__":
    unittest.main()
