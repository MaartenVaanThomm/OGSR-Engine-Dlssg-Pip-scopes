#!/usr/bin/env python3
"""Synthetic positive and negative tests for tools/vulkan_research/check_world_planes.py.

Python 3.11 + NumPy. CPU only, synthetic data, offline.
Author: glm-5.3-flash.

Fixture and assertion conventions follow
tools/renderer_research/level_draw/test_level_draw.py @ ad9dcf4b0.
All scratch writes stay under the worker root (N3C/_tmp), never in the checkout.
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any
from unittest import mock

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_world_planes  # noqa: E402

W, H = 4, 4
N3C_ROOT = Path(__file__).resolve().parents[2]
SCRATCH_ROOT = N3C_ROOT / "_tmp" / "check_world_planes-tests"

DEFAULT_ROWS: list[tuple[int, ...]] = [
    (0, 200, 10, 0, 0, 32, 10, 50, 0, 30),
    (1, 302, 11, 1, 2, 32, 200, 40, 90, 24),
]


def issued_bytes(rows: list[tuple[int, ...]]) -> bytes:
    return ("\n".join(" ".join(str(v) for v in row) for row in rows) + "\n").encode("ascii")


def build_capture(root: Path, name: str = "run", rows: list[tuple[int, ...]] | None = None) -> Path:
    rows = DEFAULT_ROWS if rows is None else rows
    capture = root / name
    capture.mkdir(parents=True)
    id_arr = np.zeros((H, W), dtype="<u4")
    color_arr = np.zeros((H, W), dtype="<u4")
    depth_arr = np.ones((H, W), dtype="<f4")
    for row in rows:
        ordinal, visual, material = row[0], row[1], row[2]
        y = x = min(ordinal + 1, H - 1)
        id_arr[y, x] = (visual + 1) & 0xFFFFFFFF
        color_arr[y, x] = (material | 0xFF000000) if material <= 0xFFFFFF else 0
        depth_arr[y, x] = 0.25 + 0.25 * (ordinal % 2)
    (capture / "main.id.raw").write_bytes(id_arr.tobytes())
    (capture / "main.color.raw").write_bytes(color_arr.tobytes())
    (capture / "main.depth.raw").write_bytes(depth_arr.tobytes())
    (capture / "main.issued").write_bytes(issued_bytes(rows))
    return capture


def rewrite_planes(capture: Path, id_arr: np.ndarray, color_arr: np.ndarray, depth_arr: np.ndarray) -> None:
    (capture / "main.id.raw").write_bytes(id_arr.tobytes())
    (capture / "main.color.raw").write_bytes(color_arr.tobytes())
    (capture / "main.depth.raw").write_bytes(depth_arr.tobytes())


def read_planes(capture: Path) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    id_arr = np.frombuffer((capture / "main.id.raw").read_bytes(), dtype="<u4").reshape((H, W)).copy()
    color_arr = np.frombuffer((capture / "main.color.raw").read_bytes(), dtype="<u4").reshape((H, W)).copy()
    depth_arr = np.frombuffer((capture / "main.depth.raw").read_bytes(), dtype="<f4").reshape((H, W)).copy()
    return id_arr, color_arr, depth_arr


class TestCheckWorldPlanes(unittest.TestCase):
    def setUp(self) -> None:
        SCRATCH_ROOT.mkdir(parents=True, exist_ok=True)
        tmp = tempfile.mkdtemp(prefix="case-", dir=str(SCRATCH_ROOT))
        self.addCleanup(shutil.rmtree, tmp, True)
        self.tmp = Path(tmp)

    def build(self, name: str = "run", rows: list[tuple[int, ...]] | None = None) -> Path:
        return build_capture(self.tmp, name, rows)

    def run_cli(self, args: list[Any]) -> tuple[int, dict[str, Any]]:
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            rc = check_world_planes.main([str(a) for a in args])
        return rc, json.loads(stdout.getvalue())

    def run_cli_rc(self, args: list[Any]) -> tuple[int, str]:
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            rc = check_world_planes.main([str(a) for a in args])
        return rc, stdout.getvalue()

    # ---- positive -------------------------------------------------------

    def test_positive(self):
        capture = self.build()
        rc, data = self.run_cli([capture, "--width", W, "--height", H])
        self.assertEqual(rc, 0, data["errors"])
        self.assertTrue(data["ok"])
        self.assertEqual(data["mode"], "single")
        primary = data["primary"]
        self.assertEqual(primary["issued_rows"], 2)
        self.assertEqual(primary["visible_id_count"], 2)
        self.assertEqual(primary["foreground_pixels"], 2)
        self.assertEqual(primary["background_pixels"], 14)
        self.assertAlmostEqual(primary["depth_min"], 0.25)
        self.assertAlmostEqual(primary["depth_max"], 1.0)
        self.assertEqual(set(primary["outputs"]), {"id", "color", "depth"})
        self.assertEqual(
            primary["issued"]["sha256"], hashlib.sha256((capture / "main.issued").read_bytes()).hexdigest()
        )
        for kind, fname in (("id", "main.id.raw"), ("color", "main.color.raw"), ("depth", "main.depth.raw")):
            self.assertEqual(
                primary["outputs"][kind]["sha256"], hashlib.sha256((capture / fname).read_bytes()).hexdigest()
            )

    def test_visual_zero_and_max_material_positive(self):
        rows = [(0, 0, 0xFFFFFF, 3, 4, 12, 0, 1, 0, 3)]
        capture = self.build("edge", rows=rows)
        rc, data = self.run_cli([capture, "--width", W, "--height", H])
        self.assertEqual(rc, 0, data["errors"])
        self.assertEqual(data["primary"]["visible_id_count"], 1)
        id_arr, color_arr, _depth = read_planes(capture)
        self.assertEqual(int(id_arr[1, 1]), 1)
        self.assertEqual(int(color_arr[1, 1]), 0xFFFFFF | 0xFF000000)

    def test_reference_equal_positive(self):
        capture = self.build("a")
        reference = self.build("b")
        rc, data = self.run_cli([capture, "--width", W, "--height", H, "--reference", reference])
        self.assertEqual(rc, 0, data["errors"])
        self.assertEqual(data["mode"], "reference")
        cmp = data["reference_comparison"]
        self.assertTrue(cmp["receipts_exact_match"])
        self.assertEqual(cmp["errors"], [])
        for kind in ("id", "color", "depth"):
            self.assertTrue(cmp["images"][kind]["exact_bytes"])
            self.assertEqual(cmp["images"][kind]["changed_pixels"], 0)

    # ---- issued receipt negatives ---------------------------------------

    def test_issued_row_semantics_fail(self):
        cases = [
            ("ordinal_not_contiguous",
             [(5, 200, 10, 0, 0, 32, 10, 50, 0, 30), DEFAULT_ROWS[1]],
             "ordinal_not_contiguous_main_line_1"),
            ("duplicate_visual",
             [DEFAULT_ROWS[0], (1, 200, 11, 1, 2, 32, 200, 40, 90, 24)],
             "duplicate_visual_main:200"),
            ("zero_vertex_count",
             [(0, 200, 10, 0, 0, 32, 10, 0, 0, 30)],
             "zero_vertex_count_main_ord_0"),
            ("zero_index_count",
             [(0, 200, 10, 0, 0, 32, 10, 50, 0, 0)],
             "zero_index_count_main_ord_0"),
            ("index_count_not_multiple_of_3",
             [(0, 200, 10, 0, 0, 32, 10, 50, 0, 31)],
             "index_count_not_multiple_of_3_main_ord_0:31"),
            ("stride_below_minimum",
             [(0, 200, 10, 0, 0, 11, 10, 50, 0, 30)],
             "stride_below_minimum_main_ord_0:11"),
            ("material_exceeds_24bits",
             [(0, 200, 0x1000000, 0, 0, 32, 10, 50, 0, 30)],
             "material_exceeds_24bits_main_ord_0:16777216"),
            ("visual_id_overflow",
             [(0, 4294967295, 10, 0, 0, 32, 10, 50, 0, 30)],
             "visual_id_overflow_main_ord_0:4294967295"),
        ]
        for name, rows, token in cases:
            with self.subTest(name):
                capture = self.build(name.replace("_", "-"), rows=rows)
                rc, data = self.run_cli([capture, "--width", W, "--height", H])
                self.assertNotEqual(rc, 0)
                self.assertTrue(any(token in e for e in data["errors"]), data["errors"])

    def test_issued_bytes_format_fail(self):
        good = issued_bytes(DEFAULT_ROWS)
        cases = [
            ("crlf", lambda b: b.replace(b"\n", b"\r\n"), "crlf_in_receipt"),
            ("missing_trailing_lf", lambda b: b.rstrip(b"\n"), "missing_trailing_lf_receipt"),
            ("empty", lambda b: b"", "empty_receipt"),
            ("non_ascii", lambda b: b"\xff" + b, "non_ascii_receipt"),
            ("blank_row", lambda b: b + b"\n", "blank_row_receipt_main_line_3"),
            ("nine_fields", lambda b: b.replace(b" 30\n", b"\n", 1), "malformed_receipt_main_line_1"),
            ("eleven_fields", lambda b: b.replace(b"0 200", b"9 0 200", 1), "malformed_receipt_main_line_1"),
            ("negative_token", lambda b: b.replace(b" 200 ", b" -1 ", 1), "non_uint_receipt_main_line_1"),
            ("uint_overflow", lambda b: b.replace(b" 200 ", b" 4294967296 ", 1),
             "receipt_uint_overflow_main_line_1:4294967296"),
        ]
        for name, mutator, token in cases:
            with self.subTest(name):
                capture = self.build("bytes-" + name.replace("_", "-"))
                (capture / "main.issued").write_bytes(mutator(good))
                rc, data = self.run_cli([capture, "--width", W, "--height", H])
                self.assertNotEqual(rc, 0)
                self.assertTrue(any(token in e for e in data["errors"]), data["errors"])

    # ---- plane pixel negatives ------------------------------------------

    def test_plane_pixel_negatives_fail(self):
        def set_id(value):
            return lambda i, c, d: i.__setitem__((0, 0), value)

        cases = [
            ("unbound_id", set_id(9999), "unbound_id_main"),
            ("hostile_id_max", set_id(0xFFFFFFFF), "unbound_id_main"),
            ("hostile_id_near_max", set_id(0xFFFFFFFE), "unbound_id_main"),
            ("empty_foreground", lambda i, c, d: i.__setitem__(slice(None), 0), "empty_foreground:main"),
            ("nonzero_bg_color", lambda i, c, d: c.__setitem__((0, 0), 1), "nonzero_bg_color_main:pixels=1"),
            ("fg_color_mismatch", lambda i, c, d: c.__setitem__((1, 1), 99 | 0xFF000000),
             "fg_color_mismatch_main:pixels=1"),
            ("bg_depth_not_one", lambda i, c, d: d.__setitem__((0, 0), 0.5), "bg_depth_not_one_main:pixels=1"),
            ("fg_depth_is_one", lambda i, c, d: d.__setitem__((1, 1), 1.0), "fg_depth_is_one_main:pixels=1"),
            ("depth_nan", lambda i, c, d: d.__setitem__((0, 0), np.nan), "nonfinite_depth_main:pixels=1"),
            ("depth_inf", lambda i, c, d: d.__setitem__((0, 0), np.inf), "nonfinite_depth_main:pixels=1"),
            ("depth_above_one", lambda i, c, d: d.__setitem__((0, 0), 1.5), "out_of_range_depth_main:pixels=1"),
            ("depth_below_zero", lambda i, c, d: d.__setitem__((0, 0), -0.5), "out_of_range_depth_main:pixels=1"),
        ]
        for name, mutator, token in cases:
            with self.subTest(name):
                capture = self.build(name.replace("_", "-"))
                id_arr, color_arr, depth_arr = read_planes(capture)
                mutator(id_arr, color_arr, depth_arr)
                rewrite_planes(capture, id_arr, color_arr, depth_arr)
                rc, data = self.run_cli([capture, "--width", W, "--height", H])
                self.assertNotEqual(rc, 0)
                self.assertTrue(any(token in e for e in data["errors"]), data["errors"])

    # ---- directory and dimension negatives ------------------------------

    def test_extra_missing_and_non_regular_entries_fail(self):
        capture = self.build("extra")
        (capture / "extra.txt").write_text("oops", encoding="utf-8")
        rc, data = self.run_cli([capture, "--width", W, "--height", H])
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("extra_dump_files:extra.txt" in e for e in data["errors"]), data["errors"])

        capture = self.build("missing")
        (capture / "main.depth.raw").unlink()
        rc, data = self.run_cli([capture, "--width", W, "--height", H])
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("missing_dump_files:main.depth.raw" in e for e in data["errors"]), data["errors"])

        capture = self.build("subdir")
        (capture / "sub").mkdir()
        rc, data = self.run_cli([capture, "--width", W, "--height", H])
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("non_regular_entry_in_dump:sub" in e for e in data["errors"]), data["errors"])

    def test_symlinks_rejected(self):
        capture = self.build("sym")
        (capture / "main.id.raw").unlink()
        try:
            os.symlink(self.tmp / "nonexistent.raw", capture / "main.id.raw")
        except OSError as e:
            self.skipTest(f"symlink creation unavailable: {e}")
        rc, data = self.run_cli([capture, "--width", W, "--height", H])
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("symlink_in_dump:main.id.raw" in e for e in data["errors"]), data["errors"])

        linked_dir = self.tmp / "sym-dir-link"
        try:
            os.symlink(capture, linked_dir)
        except OSError as e:
            self.skipTest(f"symlink creation unavailable: {e}")
        rc, data = self.run_cli([linked_dir, "--width", W, "--height", H])
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("invalid_capture_dir:" in e for e in data["errors"]), data["errors"])

    def test_raw_size_checked_before_read(self):
        capture = self.build("size")
        (capture / "main.color.raw").write_bytes(b"\x00")
        orig_read_bytes = Path.read_bytes

        def guarded_read_bytes(path: Path) -> bytes:
            if path.name == "main.color.raw":
                raise AssertionError("read_bytes must not be called on wrong-sized raw file")
            return orig_read_bytes(path)

        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout), mock.patch.object(Path, "read_bytes", guarded_read_bytes):
            rc = check_world_planes.main([str(capture), "--width", str(W), "--height", str(H)])
        data = json.loads(stdout.getvalue())
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("raw_size_mismatch_main_color:1!=64" in e for e in data["errors"]), data["errors"])

    def test_dimensions_and_usage(self):
        capture = self.build("dims")
        for kind in ("id", "color", "depth"):
            fname = capture / f"main.{kind}.raw"
            arr_dtype = "<f4" if kind == "depth" else "<u4"
            np.ones((8, 8), dtype=arr_dtype).tofile(fname)
        rc, data = self.run_cli([capture, "--width", 4, "--height", 4])
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("raw_size_mismatch_main_id:256!=64" in e for e in data["errors"]), data["errors"])

        capture = self.build("zero-dims")
        rc, stdout = self.run_cli_rc([capture, "--width", 0, "--height", 4])
        self.assertEqual(rc, 2)
        self.assertEqual(stdout, "")

        capture = self.build("huge-dims")
        rc, stdout = self.run_cli_rc([capture, "--width", check_world_planes.MAX_RENDER_DIM + 1, "--height", 1])
        self.assertEqual(rc, 2)
        self.assertEqual(stdout, "")

    # ---- strict JSON under hostile input --------------------------------

    def test_strict_json_on_hostile_input(self):
        capture = self.build("hostile")
        id_arr, color_arr, depth_arr = read_planes(capture)
        id_arr[0, 0] = 0xFFFFFFFF
        depth_arr[0, 0] = np.inf
        rewrite_planes(capture, id_arr, color_arr, depth_arr)

        rc, stdout = self.run_cli_rc([capture, "--width", W, "--height", H])
        self.assertNotEqual(rc, 0)

        def reject_const(tok: str):
            raise ValueError(f"Invalid JSON constant: {tok}")

        data = json.loads(stdout, parse_constant=reject_const)
        self.assertTrue(any("unbound_id_main" in e for e in data["errors"]), data["errors"])
        self.assertTrue(any("nonfinite_depth_main" in e for e in data["errors"]), data["errors"])
        self.assertIsNone(data["primary"]["depth_min"])

    # ---- reference comparison -------------------------------------------

    def test_reference_mismatch_reports_changed_pixels_with_failing_receipt(self):
        capture = self.build("a")
        reference = self.build("b", rows=[DEFAULT_ROWS[0]])
        id_arr, color_arr, depth_arr = read_planes(reference)
        id_arr[3, 3] = 305
        color_arr[3, 3] = 77 | 0xFF000000
        depth_arr[3, 3] = 0.75
        rewrite_planes(reference, id_arr, color_arr, depth_arr)

        rc, data = self.run_cli([capture, "--width", W, "--height", H, "--reference", reference])
        self.assertNotEqual(rc, 0)
        cmp = data["reference_comparison"]
        self.assertFalse(cmp["receipts_exact_match"])
        self.assertTrue(any("reference_receipt_mismatch_main" in e for e in data["errors"]), data["errors"])
        for kind in ("id", "color", "depth"):
            # pixel (2,2) is issued in the primary only, pixel (3,3) was mutated
            self.assertFalse(cmp["images"][kind]["exact_bytes"])
            self.assertEqual(cmp["images"][kind]["changed_pixels"], 2)
            self.assertTrue(
                any(f"reference_raw_mismatch_main_{kind}:changed_pixels=2" in e for e in data["errors"]),
                data["errors"],
            )

    def test_reference_own_errors_fail_the_run(self):
        capture = self.build("a")
        reference = self.build("b")
        id_arr, color_arr, depth_arr = read_planes(reference)
        id_arr[0, 0] = 0xFFFFFFFE  # hostile unbound id only in the reference
        rewrite_planes(reference, id_arr, color_arr, depth_arr)

        rc, data = self.run_cli([capture, "--width", W, "--height", H, "--reference", reference])
        self.assertNotEqual(rc, 0)
        self.assertTrue(any("unbound_id_main" in e for e in data["reference"]["errors"]))
        self.assertTrue(data["reference_comparison"]["receipts_exact_match"])


if __name__ == "__main__":
    unittest.main()
