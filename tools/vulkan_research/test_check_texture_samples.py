#!/usr/bin/env python3
"""Positive and mutation tests for check_texture_samples.py.

Author: glm-5.3-flash (Z.AI GLM). CPU only, Python 3.11 standard library.
No GPU, game, WARP, benchmark or window-focus involvement; no test lock
required. Run:

    python -B test_check_texture_samples.py

The golden log is built from EXPECTED below: 48 independently hand-computed
float literals derived straight from the task spec (texel byte formula, tap
to texel mapping, sRGB decode curve), never taken from the checker module.
test_reference_formulas_match_frozen_literals re-derives every value from
the spec inline and compares bit-for-bit, so the frozen table and the
checker's own formulas are cross-checked from two independent derivations.
Mutation tests corrupt one aspect of the log at a time (partial, duplicated,
reordered, malformed, duplicate or second markers on a line, non-canonical
lod/tap fields, non-finite, unexpected, wrong mip, wrap, transfer,
alpha, tolerance boundaries) and assert the checker fails closed with the
expected error kind.

Scratch logs are written to a per-case tempfile.TemporaryDirectory() (the
platform default temp location) and removed after each case; nothing in
the checkout is touched.
"""

import json
import math
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import check_texture_samples as chk  # noqa: E402

CHECKER = HERE / "check_texture_samples.py"

TOL_DEFAULT = 0.00001
TOL_SRGB_RGB = 0.002


# --- independent reference derived straight from the spec ------------------

def ref_texel_bytes(lod, x, y):
    return (32 + 48 * lod + 16 * x,
            64 + 32 * lod + 16 * y,
            192 - 32 * lod - 8 * x,
            224 - 24 * lod - 8 * y)


def ref_tap_texel(lod, tap):
    w = 4 >> lod
    return (0, 0) if tap == 0 else (w - 1, w - 1)


def ref_srgb_decode(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def ref_expected(fmt, lod, tap):
    x, y = ref_tap_texel(lod, tap)
    r8, g8, b8, a8 = ref_texel_bytes(lod, x, y)
    lin = (r8 / 255.0, g8 / 255.0, b8 / 255.0, a8 / 255.0)
    if fmt == "rgba8":
        return lin
    return (ref_srgb_decode(lin[0]), ref_srgb_decode(lin[1]),
            ref_srgb_decode(lin[2]), lin[3])


ORDER = [(f, l, t) for f in ("rgba8", "srgb") for l in (0, 1, 2) for t in (0, 1)]

# Frozen hand-computed expected values; source texel bytes in the comments.
EXPECTED = {
    ("rgba8", 0, 0): (0.12549019607843137, 0.25098039215686274, 0.7529411764705882, 0.8784313725490196),  # 32,64,192,224
    ("rgba8", 0, 1): (0.3137254901960784, 0.4392156862745098, 0.6588235294117647, 0.7843137254901961),    # 80,112,168,200
    ("rgba8", 1, 0): (0.3137254901960784, 0.3764705882352941, 0.6274509803921569, 0.7843137254901961),    # 80,96,160,200
    ("rgba8", 1, 1): (0.3764705882352941, 0.4392156862745098, 0.596078431372549, 0.7529411764705882),     # 96,112,152,192
    ("rgba8", 2, 0): (0.5019607843137255, 0.5019607843137255, 0.5019607843137255, 0.6901960784313725),    # 128,128,128,176
    ("rgba8", 2, 1): (0.5019607843137255, 0.5019607843137255, 0.5019607843137255, 0.6901960784313725),    # 128,128,128,176
    ("srgb", 0, 0): (0.014443843596092545, 0.05126945837404324, 0.5271151257058131, 0.8784313725490196),  # 32,64,192,224
    ("srgb", 0, 1): (0.08021982031446832, 0.162029375639111, 0.39157247774972326, 0.7843137254901961),    # 80,112,168,200
    ("srgb", 1, 0): (0.08021982031446832, 0.11697066775851084, 0.35153259950043936, 0.7843137254901961),  # 80,96,160,200
    ("srgb", 1, 1): (0.11697066775851084, 0.162029375639111, 0.31398871337571754, 0.7529411764705882),    # 96,112,152,192
    ("srgb", 2, 0): (0.21586050011389926, 0.21586050011389926, 0.21586050011389926, 0.6901960784313725),  # 128,128,128,176
    ("srgb", 2, 1): (0.21586050011389926, 0.21586050011389926, 0.21586050011389926, 0.6901960784313725),  # 128,128,128,176
}


# --- golden log builders -----------------------------------------------------

def row_text(key, vals, style="dec"):
    fmt, lod, tap = key
    if style == "dec":
        nums = [repr(v) for v in vals]
    elif style == "sci":
        nums = [f"{v:.9e}" for v in vals]
    elif style == "fixed8":  # the engine marker prints 8 decimals
        nums = [f"{v:.8f}" for v in vals]
    else:
        raise ValueError(style)
    return (f"VKMIP fmt={fmt} lod={lod} tap={tap}"
            f" r={nums[0]} g={nums[1]} b={nums[2]} a={nums[3]}")


def golden_rows(style="dec"):
    return [row_text(k, EXPECTED[k], style) for k in ORDER]


def log_text(rows, prefix="", noise=False, crlf=False):
    lines = []
    if noise:
        lines.append("[engine] boot ok, staging textures")
        lines.append("")
    for i, r in enumerate(rows):
        line = prefix + r if prefix else r
        if noise and i == 3:
            line += "   "  # trailing whitespace noise
        lines.append(line)
        if noise and i == 5:
            lines.append("[engine] present frame 42")
    joiner = "\r\n" if crlf else "\n"
    return joiner.join(lines) + joiner


class CheckerCase(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)

    def write_log(self, name, text):
        path = self.tmp / name
        path.write_text(text, encoding="utf-8", newline="")
        return str(path)

    def run_check(self, path):
        return chk.check(path)

    @staticmethod
    def kinds(result):
        return sorted({e["kind"] for e in result["errors"]})

    def assert_pass(self, result):
        self.assertEqual(result["status"], "pass", msg=json.dumps(result, indent=2))
        self.assertEqual(result["exit_code"], 0)
        self.assertEqual(result["errors"], [])
        self.assertEqual(result["rows_found"], 12)

    def assert_fail_kinds(self, result, kinds):
        self.assertEqual(result["status"], "fail", msg=json.dumps(result, indent=2))
        self.assertEqual(result["exit_code"], 1)
        self.assertGreater(len(result["errors"]), 0)
        self.assertEqual(self.kinds(result), sorted(set(kinds)),
                         msg=json.dumps(result, indent=2))


# --- positive cases ----------------------------------------------------------

class Positive(CheckerCase):
    def test_reference_formulas_match_frozen_literals(self):
        for key in ORDER:
            self.assertEqual(ref_expected(*key), EXPECTED[key], msg=str(key))
        for fmt, lod, tap in ORDER:
            if fmt == "srgb":
                self.assertEqual(EXPECTED[(fmt, lod, tap)][3],
                                 EXPECTED[("rgba8", lod, tap)][3],
                                 msg="sRGB alpha must stay linear")

    def test_golden_decimal_passes(self):
        self.assert_pass(self.run_check(self.write_log("golden.log", log_text(golden_rows()))))

    def test_golden_timestamp_prefix_and_noise_passes(self):
        text = log_text(golden_rows(), prefix="2026-12-13T10:00:00.123Z [render tid=7] ", noise=True)
        self.assert_pass(self.run_check(self.write_log("noisy.log", text)))

    def test_golden_scientific_notation_passes(self):
        self.assert_pass(self.run_check(self.write_log("sci.log", log_text(golden_rows("sci")))))

    def test_golden_engine_marker_8dec_passes(self):
        self.assert_pass(self.run_check(self.write_log("fixed8.log", log_text(golden_rows("fixed8")))))

    def test_golden_crlf_passes(self):
        self.assert_pass(self.run_check(self.write_log("crlf.log", log_text(golden_rows(), crlf=True))))

    def test_check_result_shape(self):
        result = self.run_check(self.write_log("shape.log", log_text(golden_rows())))
        for key in ("byline", "status", "exit_code", "rows_expected", "rows_found", "tolerances", "errors"):
            self.assertIn(key, result)
        self.assertEqual(result["rows_expected"], 12)
        self.assertEqual(result["tolerances"], {"srgb_rgb": TOL_SRGB_RGB, "default": TOL_DEFAULT})

    def test_cli_pass_exit_code_0_json(self):
        log = self.write_log("cli_golden.log", log_text(golden_rows()))
        proc = subprocess.run([sys.executable, "-B", str(CHECKER), log],
                              capture_output=True, text=True, cwd=str(HERE), timeout=120)
        self.assertEqual(proc.returncode, 0, msg=proc.stdout + proc.stderr)
        payload = json.loads(proc.stdout)
        self.assertEqual(payload["status"], "pass")
        self.assertEqual(payload["exit_code"], 0)


# --- fail-closed structural cases -------------------------------------------

class StructuralMutations(CheckerCase):
    def test_missing_file_fails_closed(self):
        result = self.run_check(str(self.tmp / "does_not_exist.log"))
        self.assert_fail_kinds(result, ["io_error"])

    def test_non_utf8_log_fails_closed(self):
        path = self.tmp / "binary.log"
        path.write_bytes(b"VKMIP fmt=rgba8 lod=0 tap=0 r=\xff\xfe g=0.5 b=0.5 a=0.5\n")
        self.assert_fail_kinds(self.run_check(str(path)), ["malformed"])

    def test_empty_log_is_partial(self):
        result = self.run_check(self.write_log("empty.log", ""))
        self.assert_fail_kinds(result, ["partial"])
        self.assertEqual(result["rows_found"], 0)

    def test_missing_row_is_partial(self):
        rows = golden_rows()
        del rows[7]  # srgb lod=0 tap=1
        result = self.run_check(self.write_log("partial.log", log_text(rows)))
        self.assert_fail_kinds(result, ["partial"])
        self.assertEqual(result["rows_found"], 11)

    def test_duplicated_row_fails(self):
        rows = golden_rows()
        rows.insert(0, rows[0])  # 13 lines, first key twice
        result = self.run_check(self.write_log("dup.log", log_text(rows)))
        self.assert_fail_kinds(result, ["duplicated"])

    def test_reordered_rows_fail(self):
        rows = golden_rows()
        rows[0], rows[1] = rows[1], rows[0]  # tap=1 before tap=0
        result = self.run_check(self.write_log("reordered.log", log_text(rows)))
        self.assert_fail_kinds(result, ["reordered"])

    def test_malformed_missing_channel_fails(self):
        rows = golden_rows()
        rows[3] = "VKMIP fmt=rgba8 lod=1 tap=0 r=0.31372549 g=0.37647059 b=0.62745098"
        result = self.run_check(self.write_log("malformed.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_malformed_garbage_vkmip_line_fails(self):
        rows = golden_rows()
        rows.append("VKMIP garbage on the scanout")
        result = self.run_check(self.write_log("garbage.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed"])

    def test_nonfinite_nan_and_inf_fail(self):
        rows = golden_rows()
        k0, k1 = ORDER[0], ORDER[1]
        rows[0] = row_text(k0, EXPECTED[k0][:3] + (float("nan"),))   # a=nan
        rows[1] = row_text(k1, (float("inf"),) + EXPECTED[k1][1:])   # r=inf
        result = self.run_check(self.write_log("nonfinite.log", log_text(rows)))
        self.assert_fail_kinds(result, ["nonfinite", "partial"])

    def test_unexpected_extra_row_fails(self):
        rows = golden_rows()
        rows.append("VKMIP fmt=rgba8 lod=3 tap=0 r=0.5 g=0.5 b=0.5 a=0.5")
        result = self.run_check(self.write_log("extra.log", log_text(rows)))
        self.assert_fail_kinds(result, ["unexpected"])

    def test_duplicate_vkmip_marker_in_prefix_fails_closed(self):
        text = log_text(golden_rows(), prefix="emit VKMIP: ")
        result = self.run_check(self.write_log("prefixed.log", text))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_malformed_marker_before_valid_row_fails_closed(self):
        rows = golden_rows()
        rows[2] = "hdr VKMIP lost: " + rows[2]
        result = self.run_check(self.write_log("dupmarker.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_second_marker_on_same_line_fails_closed(self):
        rows = golden_rows()
        rows[2] = rows[2] + " " + rows[3]
        result = self.run_check(self.write_log("tworows.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_trailing_junk_after_row_fails_closed(self):
        rows = golden_rows()
        rows[2] = rows[2] + " trailing junk"
        result = self.run_check(self.write_log("junk.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_malformed_marker_reports_one_error_per_line(self):
        rows = golden_rows()
        rows[2] = "hdr VKMIP lost: " + rows[2]
        result = self.run_check(self.write_log("onemarker.log", log_text(rows)))
        malformed = [e for e in result["errors"] if e["kind"] == "malformed"]
        self.assertEqual(len(malformed), 1, msg=json.dumps(result, indent=2))


# --- fail-closed canonical field grammar -------------------------------------

class CanonicalFieldGrammar(CheckerCase):
    def test_leading_zero_lod_and_tap_fail_closed(self):
        rows = golden_rows()
        rows[2] = rows[2].replace("lod=1", "lod=01")
        rows[3] = rows[3].replace("tap=1", "tap=01")
        result = self.run_check(self.write_log("leadingzero.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_unicode_digits_in_lod_and_tap_fail_closed(self):
        rows = golden_rows()
        rows[2] = rows[2].replace("lod=1", "lod=\u0661")  # Arabic-Indic digit one
        rows[6] = rows[6].replace("tap=0", "tap=\u0660")  # Arabic-Indic digit zero
        result = self.run_check(self.write_log("unicode_digits.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_non_ascii_float_component_fails_closed(self):
        rows = golden_rows()
        rows[2] = rows[2].replace("r=0.", "r=\uff11.", 1)  # fullwidth digit one
        result = self.run_check(self.write_log("unicode_float.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_oversized_lod_token_fails_closed(self):
        rows = golden_rows()
        rows[2] = rows[2].replace("lod=1", "lod=" + "9" * 5000)
        result = self.run_check(self.write_log("huge_lod.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_oversized_tap_token_fails_closed(self):
        rows = golden_rows()
        rows[3] = rows[3].replace("tap=1", "tap=" + "0" * 5000)
        result = self.run_check(self.write_log("huge_tap.log", log_text(rows)))
        self.assert_fail_kinds(result, ["malformed", "partial"])

    def test_canonical_out_of_set_key_is_unexpected_not_malformed(self):
        rows = golden_rows()
        rows.append("VKMIP fmt=rgba8 lod=999 tap=0 r=0.5 g=0.5 b=0.5 a=0.5")
        result = self.run_check(self.write_log("bound.log", log_text(rows)))
        self.assert_fail_kinds(result, ["unexpected"])

    def test_in_bound_leading_free_key_is_unexpected_not_malformed(self):
        rows = golden_rows()
        rows[2] = rows[2].replace("lod=1", "lod=3")
        result = self.run_check(self.write_log("lod3.log", log_text(rows)))
        self.assert_fail_kinds(result, ["unexpected", "partial"])


# --- fail-closed value cases -------------------------------------------------

class ValueMutations(CheckerCase):
    def test_wrong_mip_rgb_only_fails(self):
        rows = golden_rows()
        key, donor = ORDER[2], EXPECTED[ORDER[5]][:3]  # rgba8 lod1 tap0 shows lod2 tap0 RGB
        rows[2] = row_text(key, donor + (EXPECTED[key][3],))
        self.assert_fail_kinds(self.run_check(self.write_log("wrongmip.log", log_text(rows))), ["wrong_mip"])

    def test_wrong_mip_full_row_flags_alpha_too(self):
        rows = golden_rows()
        rows[2] = row_text(ORDER[2], EXPECTED[ORDER[5]])  # alpha differs as well
        self.assert_fail_kinds(self.run_check(self.write_log("wrongmip2.log", log_text(rows))),
                               ["wrong_mip", "alpha"])

    def test_wrap_wrong_texel_fails(self):
        rows = golden_rows()
        key = ORDER[1]  # rgba8 lod0 tap1 must wrap to the last texel
        rows[1] = row_text(key, EXPECTED[ORDER[0]][:3] + (EXPECTED[key][3],))
        self.assert_fail_kinds(self.run_check(self.write_log("wrap.log", log_text(rows))), ["wrap"])

    def test_transfer_srgb_row_with_linear_rgb_fails(self):
        rows = golden_rows()
        key = ORDER[6]  # srgb lod0 tap0 with raw linear bytes: decode missing
        rows[6] = row_text(key, (32 / 255.0, 64 / 255.0, 192 / 255.0, EXPECTED[key][3]))
        self.assert_fail_kinds(self.run_check(self.write_log("transfer1.log", log_text(rows))), ["transfer"])

    def test_transfer_rgba8_row_with_decoded_rgb_fails(self):
        rows = golden_rows()
        key = ORDER[0]  # rgba8 lod0 tap0 with sRGB-decoded RGB: extra transfer
        decoded = tuple(ref_srgb_decode(v / 255.0) for v in (32, 64, 192))
        rows[0] = row_text(key, decoded + (EXPECTED[key][3],))
        self.assert_fail_kinds(self.run_check(self.write_log("transfer2.log", log_text(rows))), ["transfer"])

    def test_alpha_srgb_decoded_alpha_fails(self):
        rows = golden_rows()
        key = ORDER[6]  # srgb row: alpha was decoded too, but alpha stays linear
        rows[6] = row_text(key, EXPECTED[key][:3] + (ref_srgb_decode(224 / 255.0),))
        self.assert_fail_kinds(self.run_check(self.write_log("alpha1.log", log_text(rows))), ["alpha"])

    def test_alpha_offset_fails(self):
        rows = golden_rows()
        key = ORDER[10]  # rgba8 lod2 tap0, alpha nudged beyond tolerance
        rows[10] = row_text(key, EXPECTED[key][:3] + (EXPECTED[key][3] + 0.01,))
        self.assert_fail_kinds(self.run_check(self.write_log("alpha2.log", log_text(rows))), ["alpha"])

    def test_srgb_rgb_tolerance_boundaries(self):
        key = ORDER[6]
        inside = tuple(v + TOL_SRGB_RGB * 0.95 for v in EXPECTED[key][:3])
        rows = golden_rows()
        rows[6] = row_text(key, inside + (EXPECTED[key][3],))
        self.assert_pass(self.run_check(self.write_log("tol_in.log", log_text(rows))))

        outside = tuple(v + TOL_SRGB_RGB * 1.05 for v in EXPECTED[key][:3])
        rows = golden_rows()
        rows[6] = row_text(key, outside + (EXPECTED[key][3],))
        self.assert_fail_kinds(self.run_check(self.write_log("tol_out.log", log_text(rows))), ["value"])

        rows = golden_rows()
        alpha_out = EXPECTED[key][3] + TOL_DEFAULT * 1.1
        rows[6] = row_text(key, outside + (alpha_out,))
        self.assert_fail_kinds(self.run_check(self.write_log("tol_both.log", log_text(rows))),
                               ["value", "alpha"])

    def test_default_tolerance_boundaries(self):
        key = ORDER[2]
        rows = golden_rows()
        rows[2] = row_text(key, (EXPECTED[key][0], EXPECTED[key][1] + TOL_DEFAULT * 0.9,
                                 EXPECTED[key][2], EXPECTED[key][3]))
        self.assert_pass(self.run_check(self.write_log("dtol_in.log", log_text(rows))))

        rows = golden_rows()
        rows[2] = row_text(key, (EXPECTED[key][0], EXPECTED[key][1] + TOL_DEFAULT * 1.1,
                                 EXPECTED[key][2], EXPECTED[key][3]))
        self.assert_fail_kinds(self.run_check(self.write_log("dtol_out.log", log_text(rows))), ["value"])

        akey = ORDER[10]
        rows = golden_rows()
        rows[10] = row_text(akey, EXPECTED[akey][:3] + (EXPECTED[akey][3] + TOL_DEFAULT * 0.9,))
        self.assert_pass(self.run_check(self.write_log("dtol_alpha_in.log", log_text(rows))))

        rows = golden_rows()
        rows[10] = row_text(akey, EXPECTED[akey][:3] + (EXPECTED[akey][3] + TOL_DEFAULT * 1.1,))
        self.assert_fail_kinds(self.run_check(self.write_log("dtol_alpha_out.log", log_text(rows))), ["alpha"])


# --- CLI behaviour ------------------------------------------------------------

class Cli(CheckerCase):
    def run_cli(self, *args):
        return subprocess.run([sys.executable, "-B", str(CHECKER), *args],
                              capture_output=True, text=True, cwd=str(HERE), timeout=120)

    def test_cli_fail_exit_code_1_json(self):
        rows = golden_rows()
        del rows[7]
        log = self.write_log("cli_partial.log", log_text(rows))
        proc = self.run_cli(log)
        self.assertEqual(proc.returncode, 1, msg=proc.stdout + proc.stderr)
        payload = json.loads(proc.stdout)
        self.assertEqual(payload["status"], "fail")
        self.assertEqual(payload["exit_code"], 1)
        self.assertIn("partial", [e["kind"] for e in payload["errors"]])

    def test_cli_usage_exit_code_2(self):
        proc = self.run_cli()
        self.assertEqual(proc.returncode, 2)
        self.assertIn("usage", proc.stderr)
        self.assertEqual(proc.stdout, "")

    def test_cli_strict_json_rc1_on_oversized_token(self):
        rows = golden_rows()
        rows[2] = rows[2].replace("lod=1", "lod=" + "9" * 5000)
        log = self.write_log("cli_huge.log", log_text(rows))
        proc = self.run_cli(log)
        self.assertEqual(proc.returncode, 1, msg=proc.stdout + proc.stderr)
        payload = json.loads(proc.stdout)
        self.assertEqual(payload["status"], "fail")
        self.assertEqual(payload["exit_code"], 1)
        self.assertIn("malformed", [e["kind"] for e in payload["errors"]])
        self.assertEqual(proc.stderr, "")

    def test_cli_strict_json_rc1_on_duplicate_marker(self):
        log = self.write_log("cli_dupmarker.log", log_text(golden_rows(), prefix="emit VKMIP: "))
        proc = self.run_cli(log)
        self.assertEqual(proc.returncode, 1, msg=proc.stdout + proc.stderr)
        payload = json.loads(proc.stdout)
        self.assertEqual(payload["status"], "fail")
        self.assertEqual(payload["exit_code"], 1)
        self.assertIn("malformed", [e["kind"] for e in payload["errors"]])
        self.assertEqual(proc.stderr, "")


if __name__ == "__main__":
    unittest.main(verbosity=2)
