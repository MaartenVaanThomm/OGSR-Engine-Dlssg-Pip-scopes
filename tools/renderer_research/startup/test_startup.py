#!/usr/bin/env python3
"""Tests for startup.py. Author: Muse Ember 1.1

Synthetic logs shaped like the real ones (prefix, singleton markers).
Run: py -3 -m unittest discover -s tools/renderer_research/startup -p "test_*.py"
"""

from __future__ import annotations

import io
import json
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

import startup


def log(*messages: str) -> list[str]:
    return [f"[13.12.26 13:42:24.918] [13036] {m}" for m in messages]


R4_OK = log(
    "R5START requested=renderer_r4",
    "R5START active=renderer_r4 d3d11 vendor=10de device=2204 size=2560x1440 feature=b100",
    "R5AA taa=1352 other=0",
)

COMPAT_OK = log(
    "R5START requested=renderer_r5",
    "R5START active=renderer_r5 d3d12 11on12 vendor=10de device=2204 size=2560x1440 feature=b100",
    "R5PRESENT first d3d12",
    "R5AA taa=1893 other=0",
    "R5DEBUG enabled=0 errors=0 warnings=0",
    "R5END retired=1921",
)

NATIVE_OK = log(
    "R5NATIVE requested=renderer_r5_native",
    "R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid partial=1 d11on12=1 world=r4 present=unwrap vendor=10de device=2204 size=2560x1440",
    "R5NATIVE services=load,resources,world,ui,imgui",
    "R5NATIVE first_present=1",
    "R5AA taa=9 other=0",
    "R5NATIVE debug=0 errors=0 warnings=0",
    "R5NATIVE end presents=10 retired=10",
)


def run(lines, mode, exit_code=0, debug=False):
    report = startup.validate(mode, lines, exit_code, debug, "synthetic.log")
    return report


def swap(lines, old, new):
    return [line.replace(old, new, 1) if old in line else line for line in lines]


def drop(lines, needle):
    return [line for line in lines if needle not in line]


class PassTests(unittest.TestCase):
    def test_r4_pass(self):
        report = run(R4_OK, "r4")
        self.assertEqual(report.errors, [])

    def test_compat_pass(self):
        report = run(COMPAT_OK, "compat")
        self.assertEqual(report.errors, [])
        self.assertEqual(report.debug_info, {"enabled": False, "errors": 0, "warnings": 0})

    def test_compat_warnings_pass_without_debug_flag(self):
        lines = swap(COMPAT_OK, "R5DEBUG enabled=0 errors=0 warnings=0",
                     "R5DEBUG enabled=1 errors=0 warnings=1")
        lines = lines[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=2 id=7 heads-up"] + lines[4:]
        report = run(lines, "compat")
        self.assertEqual(report.errors, [])
        self.assertEqual(report.debug_info["warnings"], 1)

    def test_raw_synthetic_markers_pass(self):
        raw = [line[line.index("] R5") + 2:] for line in R4_OK]
        self.assertEqual(run(raw, "r4").errors, [])

    def test_native_pass(self):
        report = run(NATIVE_OK, "native")
        self.assertEqual(report.errors, [])
        self.assertTrue(report.partial)
        self.assertFalse(report.to_dict()["native_world_claimed"])

    def test_native_without_optional_vendor_pass(self):
        lines = swap(NATIVE_OK, " present=unwrap vendor=10de device=2204 size=2560x1440",
                     " present=unwrap")
        self.assertEqual(run(lines, "native").errors, [])

    def test_native_shared_r5aa_required_in_fixture(self):
        # NATIVE_OK already carries the mandatory shared R5AA line.
        self.assertEqual(run(NATIVE_OK, "native").errors, [])


class FailTests(unittest.TestCase):
    def assertFails(self, lines, mode, needle, **kw):
        report = run(lines, mode, **kw)
        self.assertTrue(any(needle in e for e in report.errors),
                        f"expected {needle!r} in {report.errors}")

    def test_nonzero_exit_code(self):
        self.assertFails(R4_OK, "r4", "exit code", exit_code=3)

    def test_missing_requested(self):
        self.assertFails(drop(R4_OK, "requested="), "r4", "missing R5START requested")

    def test_requested_mismatch(self):
        lines = swap(R4_OK, "requested=renderer_r4", "requested=renderer_r5")
        self.assertFails(lines, "r4", "requested marker mismatch")

    def test_active_mismatch(self):
        lines = swap(COMPAT_OK, "active=renderer_r5 d3d12 11on12", "active=renderer_r4 d3d11")
        # fix the rest of the line back to a well-formed r4 active line
        lines = swap(lines, "vendor=10de", "vendor=10de")
        self.assertFails(lines, "compat", "active marker mismatch")

    def test_duplicate_active(self):
        lines = R4_OK[:2] + [R4_OK[1]] + R4_OK[2:]
        self.assertFails(lines, "r4", "duplicate active")

    def test_duplicate_requested(self):
        lines = [R4_OK[0]] + R4_OK
        self.assertFails(lines, "r4", "duplicate R5START requested")

    def test_r4_with_compat_markers_mixed(self):
        lines = R4_OK + ["[x] R5DEBUG enabled=0 errors=0 warnings=0"]
        self.assertFails(lines, "r4", "mixed mode")

    def test_r4_with_native_marker_mixed(self):
        lines = R4_OK + ["[x] R5NATIVE requested=renderer_r5_native"]
        self.assertFails(lines, "r4", "mixed mode")

    def test_compat_with_native_marker_mixed(self):
        lines = COMPAT_OK + ["[x] R5NATIVE end presents=9 retired=9"]
        self.assertFails(lines, "compat", "mixed mode")

    def test_native_with_r5start_mixed(self):
        lines = ["[x] R5START requested=renderer_r5"] + NATIVE_OK
        self.assertFails(lines, "native", "mixed mode")

    def test_native_with_r5present_mixed(self):
        lines = NATIVE_OK + ["[x] R5PRESENT first d3d12"]
        self.assertFails(lines, "native", "mixed mode")

    def test_yard_marker_rejected(self):
        lines = COMPAT_OK[:2] + ["[x] R5YARD active=1 frame=3"] + COMPAT_OK[2:]
        self.assertFails(lines, "compat", "yard marker")

    def test_fatal_text_rejected(self):
        lines = R4_OK + ["[x] FATAL: something broke"]
        self.assertFails(lines, "r4", "fatal error text")

    def test_compat_missing_first_present(self):
        self.assertFails(drop(COMPAT_OK, "R5PRESENT"), "compat", "missing R5PRESENT")

    def test_compat_missing_debug(self):
        self.assertFails(drop(COMPAT_OK, "R5DEBUG"), "compat", "missing R5DEBUG")

    def test_compat_missing_end(self):
        self.assertFails(drop(COMPAT_OK, "R5END"), "compat", "missing R5END")

    def test_compat_zero_retired(self):
        lines = swap(COMPAT_OK, "R5END retired=1921", "R5END retired=0")
        self.assertFails(lines, "compat", "not positive")

    def test_compat_errors_always_fail(self):
        lines = swap(COMPAT_OK, "R5DEBUG enabled=0 errors=0 warnings=0",
                     "R5DEBUG enabled=1 errors=2 warnings=0")
        self.assertFails(lines, "compat", "errors always fail")

    def test_compat_warnings_fail_with_debug_flag(self):
        lines = swap(COMPAT_OK, "R5DEBUG enabled=0 errors=0 warnings=0",
                     "R5DEBUG enabled=1 errors=0 warnings=4")
        self.assertFails(lines, "compat", "warnings fail", debug=True)

    def test_disabled_debug_fails_with_debug_flag(self):
        self.assertFails(COMPAT_OK, "compat", "enabled=0 with --debug", debug=True)

    # SDK 10.0.26100.0 D3D12_MESSAGE_SEVERITY: CORRUPTION=0 ERROR=1 WARNING=2
    # INFO=3 MESSAGE=4. R5INFO is emitted only for severity <= 2.
    def test_r5info_corruption_severity0_is_diagnostic_fault(self):
        lines = COMPAT_OK[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=0 id=1 boom"] + COMPAT_OK[4:]
        self.assertFails(lines, "compat", "diagnostic fault")

    def test_r5info_error_severity1_is_diagnostic_fault_even_if_summary_lies(self):
        # Summary says errors=0/warnings=0, actual line is severity=1 (ERROR).
        lines = COMPAT_OK[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=1 id=42 boom"] + COMPAT_OK[4:]
        self.assertFails(lines, "compat", "diagnostic fault")

    def test_r5info_warning_severity2_ok_without_debug_flag(self):
        lines = swap(COMPAT_OK, "R5DEBUG enabled=0 errors=0 warnings=0",
                     "R5DEBUG enabled=1 errors=0 warnings=1")
        lines = lines[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=2 id=7 heads-up"] + lines[4:]
        self.assertEqual(run(lines, "compat").errors, [])

    def test_r5info_unknown_severity3_rejected(self):
        lines = COMPAT_OK[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=3 id=1 note"] + COMPAT_OK[4:]
        self.assertFails(lines, "compat", "unknown R5INFO severity")

    def test_r5info_unknown_severity99_rejected(self):
        lines = COMPAT_OK[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=99 id=1 note"] + COMPAT_OK[4:]
        self.assertFails(lines, "compat", "unknown R5INFO severity")

    def test_r5info_warning_count_must_match_summary(self):
        # One actual WARNING line but summary lies warnings=0.
        lines = COMPAT_OK[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=2 id=7 heads-up"] + COMPAT_OK[4:]
        self.assertFails(lines, "compat", "does not match actual R5INFO warning count")

    def test_r5info_warning_count_overstated_summary_rejected(self):
        lines = swap(COMPAT_OK, "R5DEBUG enabled=0 errors=0 warnings=0",
                     "R5DEBUG enabled=1 errors=0 warnings=4")
        lines = lines[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=2 id=7 heads-up"] + lines[4:]
        self.assertFails(lines, "compat", "does not match actual R5INFO warning count")

    def test_r5info_warning_fails_with_debug_flag_even_if_summary_lies(self):
        lines = COMPAT_OK[:4] + ["[13.12.26 13:42:48.393] [13036] R5INFO severity=2 id=7 heads-up"] + COMPAT_OK[4:]
        # enabled=1 so only the actual-warning and reconciliation rules fire.
        lines = swap(lines, "R5DEBUG enabled=0", "R5DEBUG enabled=1")
        self.assertFails(lines, "compat", "warnings fail", debug=True)

    def test_native_warning_summary_without_r5info_rejected(self):
        lines = swap(NATIVE_OK, "R5NATIVE debug=0 errors=0 warnings=0",
                     "R5NATIVE debug=1 errors=0 warnings=2")
        self.assertFails(lines, "native", "does not match actual R5INFO warning count")

    def test_order_violation(self):
        lines = COMPAT_OK[:2] + COMPAT_OK[4:] + COMPAT_OK[2:4]
        self.assertFails(lines, "compat", "marker order")

    def test_malformed_r5aa(self):
        lines = swap(R4_OK, "R5AA taa=1352 other=0", "R5AA taa=many")
        self.assertFails(lines, "r4", "malformed R5AA")

    def test_r4_missing_r5aa_truncated_after_active(self):
        self.assertFails(drop(R4_OK, "R5AA"), "r4", "missing R5AA")

    def test_compat_missing_r5aa(self):
        self.assertFails(drop(COMPAT_OK, "R5AA"), "compat", "missing R5AA")

    def test_native_missing_r5aa(self):
        self.assertFails(drop(NATIVE_OK, "R5AA"), "native", "missing R5AA")

    def test_r5aa_taa_zero_rejected(self):
        lines = swap(R4_OK, "R5AA taa=1352 other=0", "R5AA taa=0 other=0")
        self.assertFails(lines, "r4", "taa=0 is not positive")

    def test_r5aa_other_nonzero_rejected(self):
        lines = swap(COMPAT_OK, "R5AA taa=1893 other=0", "R5AA taa=1893 other=3")
        self.assertFails(lines, "compat", "must be 0 for this TAA profile")

    def test_native_r5aa_other_nonzero_rejected(self):
        lines = swap(NATIVE_OK, "R5AA taa=9 other=0", "R5AA taa=9 other=1")
        self.assertFails(lines, "native", "must be 0 for this TAA profile")

    def test_r4_r5aa_before_active_misordered(self):
        lines = [R4_OK[0], R4_OK[2], R4_OK[1]]
        self.assertFails(lines, "r4", "marker order")

    def test_native_r5aa_after_debug_misordered(self):
        lines = NATIVE_OK[:4] + NATIVE_OK[5:] + [NATIVE_OK[4]]
        self.assertFails(lines, "native", "marker order")

    def test_embedded_marker_does_not_satisfy_missing_end(self):
        lines = drop(COMPAT_OK, "R5END") + [
            "[13.12.26 13:42:48.393] [13036] some text R5END retired=99"
        ]
        self.assertFails(lines, "compat", "missing R5END")

    def test_embedded_requested_does_not_satisfy(self):
        lines = drop(R4_OK, "requested=") + [
            "[13.12.26 13:42:24.918] [13036] note: R5START requested=renderer_r4"
        ]
        self.assertFails(lines, "r4", "missing R5START requested")

    def test_marker_inside_r5info_text_is_not_a_marker(self):
        lines = COMPAT_OK[:4] + [
            "[13.12.26 13:42:48.393] [13036] R5INFO severity=2 id=7 see R5END retired=99"
        ] + swap(COMPAT_OK, "R5DEBUG enabled=0 errors=0 warnings=0",
                 "R5DEBUG enabled=1 errors=0 warnings=1")[4:]
        self.assertEqual(run(lines, "compat").errors, [])

    def test_r4_debug_flag_inapplicable(self):
        self.assertFails(R4_OK, "r4", "not applicable", debug=True)

    def test_native_partial_zero_rejected(self):
        lines = swap(NATIVE_OK, "partial=1", "partial=0")
        self.assertFails(lines, "native", "active marker mismatch")

    def test_native_world_claim_rejected(self):
        lines = swap(NATIVE_OK, "world=r4", "world=native")
        self.assertFails(lines, "native", "native world")

    def test_native_missing_services(self):
        self.assertFails(drop(NATIVE_OK, "services="), "native", "missing R5NATIVE services")

    def test_native_services_mismatch(self):
        lines = swap(NATIVE_OK, "services=load,resources,world,ui,imgui", "services=load,world")
        self.assertFails(lines, "native", "services marker mismatch")

    def test_native_presents_not_retired(self):
        lines = swap(NATIVE_OK, "presents=10 retired=10", "presents=10 retired=9")
        self.assertFails(lines, "native", "!=")

    def test_native_presents_must_exceed_3(self):
        lines = swap(NATIVE_OK, "presents=10 retired=10", "presents=3 retired=3")
        self.assertFails(lines, "native", "not > 3")

    def test_native_missing_first_present(self):
        self.assertFails(drop(NATIVE_OK, "first_present="), "native", "missing R5NATIVE first_present")

    def test_native_errors_always_fail(self):
        lines = swap(NATIVE_OK, "debug=0 errors=0 warnings=0", "debug=1 errors=1 warnings=0")
        self.assertFails(lines, "native", "errors always fail")

    def test_native_warnings_fail_with_debug_flag(self):
        lines = swap(NATIVE_OK, "debug=0 errors=0 warnings=0", "debug=1 errors=0 warnings=2")
        self.assertFails(lines, "native", "warnings fail", debug=True)

    def test_native_unknown_subkey_rejected(self):
        lines = NATIVE_OK + ["[x] R5NATIVE world=native_level_done"]
        report = run(lines, "native")
        self.assertTrue(report.errors)

    def test_empty_log_fails(self):
        self.assertFails([], "compat", "missing R5START requested")


class CliTests(unittest.TestCase):
    def run_cli(self, lines, mode, extra=()):
        with tempfile.TemporaryDirectory() as tmp:
            log_path = Path(tmp) / "game.log"
            log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            out = io.StringIO()
            with redirect_stdout(out):
                code = startup.main(
                    ["--mode", mode, "--log", str(log_path), "--exit-code", "0", *extra]
                )
            return code, json.loads(out.getvalue())

    def test_cli_pass_exit0(self):
        code, data = self.run_cli(NATIVE_OK, "native")
        self.assertEqual(code, 0)
        self.assertEqual(data["status"], "pass")
        self.assertTrue(data["partial"])
        self.assertFalse(data["native_world_claimed"])

    def test_cli_fail_exit1(self):
        code, data = self.run_cli(drop(NATIVE_OK, "R5NATIVE end"), "native")
        self.assertEqual(code, 1)
        self.assertEqual(data["status"], "fail")

    def test_cli_missing_log_exit2(self):
        out = io.StringIO()
        with redirect_stdout(out):
            code = startup.main(
                ["--mode", "r4", "--log", "Z:/no/such/game.log", "--exit-code", "0"]
            )
        self.assertEqual(code, 2)
        self.assertEqual(json.loads(out.getvalue())["status"], "fail")

    def test_cli_output_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_path = Path(tmp) / "game.log"
            log_path.write_text("\n".join(R4_OK) + "\n", encoding="utf-8")
            out_path = Path(tmp) / "report.json"
            out = io.StringIO()
            with redirect_stdout(out):
                code = startup.main(
                    ["--mode", "r4", "--log", str(log_path), "--exit-code", "0",
                     "--output", str(out_path)]
                )
            self.assertEqual(code, 0)
            self.assertEqual(json.loads(out_path.read_text(encoding="utf-8"))["status"], "pass")


if __name__ == "__main__":
    unittest.main()
