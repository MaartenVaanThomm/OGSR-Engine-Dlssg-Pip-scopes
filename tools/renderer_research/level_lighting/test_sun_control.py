#!/usr/bin/env python3
"""TEMP-only tests for the landed sun_control.py contract.

Author: Nemotron 3 Ultra Free and MAI Code 2
"""

import contextlib
import io
import json
import os
import struct
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import sun_control as sc

EDGES = (32, 24, 16)
CLEAR = 0xFFFFFF
TARGET = ("pip", 0)
MUTATIONS = {
    "static": ("issued", 1, "static:pip:0:1"),
    "tree": ("trees", 0, "tree:pip:0:0"),
    "model": ("models", 3, "model:pip:0:3"),
}


def _word_edit(data, index, value):
    result = bytearray(data)
    struct.pack_into("<I", result, index * 4, value)
    return bytes(result)


def _float_edit(data, offset, value):
    result = bytearray(data)
    struct.pack_into("<f", result, offset, value)
    return bytes(result)


def _static(ordinal, alternate=0, mode=1):
    stride = 12 if alternate else 32
    return struct.pack(
        "<16I",
        ordinal, 10, 3, 0, 0, stride, 50, 100, 0, 12, 0,
        alternate, mode, 0xFFFFFFFF, 0, 0,
    )


def _tree(ordinal, kind=1):
    header = struct.pack(
        "<18I",
        ordinal, 5, 507, 0, 0, 32, 100, 10, 0, 18, 0,
        0, 1, 0, 0, 0, kind, 1,
    )
    return header + struct.pack("<16f", *range(1, 17))


def _model(ordinal, skinned):
    bones = 1 if skinned else 0
    influences = 1 if skinned else 0
    header = struct.pack(
        "<17I",
        ordinal, 5 if skinned else 4, 10, 0, 0x12345678, 0x1ABCDEF0,
        struct.unpack("<I", struct.pack("<f", 0.5))[0],
        0, 24, 8, influences, 9, 0, 0, 0, 0, bones,
    )
    return header + struct.pack("<" + "f" * (48 + 12 * bones),
                                *([float(index) for index in range(48 + 12 * bones)]))


def _default_map(edge):
    raw = [CLEAR] * (edge * edge)
    raw[0] = 100
    raw[1] = 200
    return {
        "raw": raw,
        "issued": [_static(1, alternate=1), _static(2), _static(4)],
        "trees": [_tree(0, kind=3), _tree(5)],
        "models": [_model(3, True), _model(6, False)],
    }


def _deeper(raw):
    raw[0] = 300
    raw[1] = CLEAR


class SunControlTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.sequence = 0

    def tearDown(self):
        self.temp.cleanup()

    def _path(self, label):
        self.sequence += 1
        return self.root / f"{label}-{self.sequence}"

    def _write_root(self, label, mutate=None):
        root = self._path(label)
        frame = root / "f250"
        frame.mkdir(parents=True)
        for view in sc.VIEWS:
            for cascade in sc.CASCADES:
                key = (view, cascade)
                data = _default_map(EDGES[cascade])
                if mutate:
                    mutate(key, data)
                stem = f"{view}.sun{cascade}"
                (frame / f"{stem}.raw").write_bytes(
                    struct.pack(f"<{len(data['raw'])}I", *data["raw"]))
                for field in ("issued", "trees", "models"):
                    (frame / f"{stem}.{field}").write_bytes(b"".join(data[field]))
        return root

    def _run(self, baseline, candidate, expect=None, argv=None):
        output = self._path("report")
        output.parent.mkdir(parents=True, exist_ok=True)
        if argv is None:
            argv = [
                "--baseline", str(baseline), "--dump", str(candidate),
                "--output", str(output),
            ]
            if expect is not None:
                argv += ["--expect", expect]
        stdout = io.StringIO()
        stderr = io.StringIO()
        with mock.patch.object(sc, "EDGES", EDGES):
            with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
                code = sc.main(argv)
        report = json.loads(output.read_text(encoding="utf-8")) if output.exists() else None
        return code, report, stderr.getvalue()

    def _pair(self, mutate):
        return self._write_root("baseline"), self._write_root("candidate", mutate)

    def assert_code(self, report, code):
        self.assertIn(code, [failure["code"] for failure in report["failures"]])

    def test_valid_equality_and_report_shape(self):
        baseline, candidate = self._pair(None)
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual((code, report["status"], report["changed"]), (0, "unchanged", 0))
        self.assertEqual(report["failures"], [])
        self.assertEqual(len(report["maps"]), 6)
        self.assertEqual(report["tool"], "sun_control")
        for item in report["maps"]:
            self.assertEqual(
                set(item),
                {"view", "cascade", "changed", "nearer", "farther",
                 "shift_interior", "changed_clear", "baseline_nonclear",
                 "candidate_nonclear"},
            )

    def test_each_supported_omission_has_deeper_nonclear_depth(self):
        for kind, (field, ordinal, expect) in MUTATIONS.items():
            with self.subTest(kind=kind):
                def mutate(key, data, field=field, ordinal=ordinal):
                    if key == TARGET:
                        data[field] = [
                            record for record in data[field]
                            if struct.unpack_from("<I", record)[0] != ordinal
                        ]
                        _deeper(data["raw"])

                baseline, candidate = self._pair(mutate)
                code, report, _ = self._run(baseline, candidate, expect)
                self.assertEqual(code, 0)
                self.assertEqual(report["status"], "detected")
                item = report["maps"][0]
                self.assertEqual(report["changed"], item["changed"])
                self.assertGreater(item["farther"], 0)
                self.assertEqual(item["nearer"], 0)
                self.assertGreater(item["candidate_nonclear"], 0)
                self.assertGreater(item["changed_clear"], 0)
                self.assertEqual(report["failures"], [])

    def test_valid_matrix_with_ordinal_zero_tree_and_static_survivors(self):
        target_edge = EDGES[0]

        def base_mutate(key, data):
            if key == TARGET:
                y = 8
                data["raw"][y * target_edge + 1] = 100
                data["raw"][y * target_edge + 2] = 300
                data["raw"][y * target_edge + 17] = 50
                data["raw"][y * target_edge + 18] = 400

        def shift_mutate(key, data):
            base_mutate(key, data)
            if key == TARGET:
                y = 8
                data["raw"][y * target_edge + 1] = CLEAR
                data["raw"][y * target_edge + 2] = CLEAR
                data["raw"][y * target_edge + 17] = 100
                data["raw"][y * target_edge + 18] = 300

        baseline = self._write_root("baseline", base_mutate)
        candidate = self._write_root("candidate", shift_mutate)
        code, report, _ = self._run(baseline, candidate, "matrix:pip:0:0")
        self.assertEqual((code, report["status"]), (0, "detected"))
        self.assertGreater(report["maps"][0]["shift_interior"], 0)
        self.assertGreater(report["maps"][0]["nearer"], 0)
        self.assertGreater(report["maps"][0]["farther"], 0)
        self.assertEqual(report["failures"], [])

    def test_blind_depth_and_receipt_changes_are_rejected(self):
        def depth_only(key, data):
            if key == TARGET:
                data["raw"][0] = 101

        baseline, candidate = self._pair(depth_only)
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 1)
        self.assert_code(report, "depth_changed")

        def receipt_only(key, data):
            if key == TARGET:
                data["issued"][1] = _word_edit(data["issued"][1], 1, 11)

        baseline, candidate = self._pair(receipt_only)
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 1)
        self.assert_code(report, "receipt_changed")

    def test_omission_rejects_silent_nearer_foreign_and_changed_survivors(self):
        scenarios = (
            ("silent", "expected_depth_unchanged", lambda data: None),
            ("nearer", "omission_nearer",
             lambda data: data["raw"].__setitem__(0, 50)),
            ("survivor", "omission_survivor_changed",
             lambda data: data["issued"].__setitem__(
                 0, _word_edit(data["issued"][0], 1, 999))),
            ("foreign", "omission_record_set",
             lambda data: data["trees"].append(_tree(7))),
        )
        for name, expected_code, damage in scenarios:
            with self.subTest(name=name):
                def mutate(key, data):
                    if key == TARGET:
                        data["issued"].pop(0)
                        if name != "silent":
                            _deeper(data["raw"])
                        damage(data)

                baseline, candidate = self._pair(mutate)
                code, report, _ = self._run(baseline, candidate, "static:pip:0:1")
                self.assertEqual(code, 1)
                self.assert_code(report, expected_code)

    def test_static_survivor_order_is_exact(self):
        def mutate(key, data):
            if key == TARGET:
                data["issued"].pop(0)
                data["issued"].reverse()
                _deeper(data["raw"])

        baseline, candidate = self._pair(mutate)
        code, report, _ = self._run(baseline, candidate, "static:pip:0:1")
        self.assertEqual(code, 1)
        self.assert_code(report, "receipt_order")

    def test_omission_requires_exact_kind_and_record(self):
        baseline, candidate = self._pair(
            lambda key, data: (_deeper(data["raw"]) if key == TARGET else None))
        code, report, _ = self._run(baseline, candidate, "tree:pip:0:1")
        self.assertEqual(code, 1)
        self.assert_code(report, "expect_wrong_kind")
        self.assert_code(report, "omission_not_applied")

    def test_matrix_rejects_wrong_receipts_direction_and_shift(self):
        def wrong_receipt(key, data):
            if key == TARGET:
                data["trees"][0] = _word_edit(data["trees"][0], 1, 99)
                data["raw"][0] = 300
                data["raw"][1] = 50

        baseline, candidate = self._pair(wrong_receipt)
        code, report, _ = self._run(baseline, candidate, "matrix:pip:0:0")
        self.assertEqual(code, 1)
        self.assert_code(report, "receipt_changed")

        def wrong_shape(key, data):
            if key == TARGET:
                data["raw"][17] = 123

        baseline, candidate = self._pair(wrong_shape)
        code, report, _ = self._run(baseline, candidate, "matrix:pip:0:0")
        self.assertEqual(code, 1)
        self.assert_code(report, "matrix_missing_direction")
        self.assert_code(report, "matrix_shift_not_found")

    def test_unrelated_files_ignored_and_sun_set_must_be_exact(self):
        baseline = self._write_root("baseline")
        candidate = self._write_root("candidate")
        (candidate / "notes.txt").write_text("ignored", encoding="utf-8")
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 0)

        (candidate / "f250" / "main.sun9.raw").write_bytes(b"x")
        (candidate / "f250" / "pip.sun0.raw").unlink()
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 1)
        self.assert_code(report, "sun_file_set")

    def test_raw_validation_and_baseline_requirements(self):
        cases = (
            ("short", lambda raw: raw[:-4], "raw_length"),
            ("stencil", lambda raw: _word_edit(raw, 0, 0x01000064), "raw_stencil"),
        )
        baseline = self._write_root("baseline")
        for name, transform, expected in cases:
            with self.subTest(name=name):
                candidate = self._write_root("candidate")
                path = candidate / "f250" / "pip.sun0.raw"
                path.write_bytes(transform(path.read_bytes()))
                code, report, _ = self._run(baseline, candidate)
                self.assertEqual(code, 1)
                self.assert_code(report, expected)

        def all_clear(key, data):
            if key == TARGET:
                data["raw"][:] = [CLEAR] * len(data["raw"])

        baseline = self._write_root("baseline-clear", all_clear)
        candidate = self._write_root("candidate")
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 1)
        self.assert_code(report, "baseline_all_clear")

    def test_receipt_truncation_and_malformed_fields(self):
        cases = (
            ("issued", "issued_truncated"),
            ("trees", "trees_truncated"),
            ("models", "models_truncated"),
        )
        for field, expected in cases:
            with self.subTest(field=field):
                def mutate(key, data):
                    if key == TARGET:
                        data[field][-1] = data[field][-1][:-1]

                baseline, candidate = self._pair(mutate)
                code, report, _ = self._run(baseline, candidate)
                self.assertEqual(code, 1)
                self.assert_code(report, expected)

        malformed = (
            ("issued", 0, 12, 3, "issued_bad_kind"),
            ("issued", 0, 5, 31, "issued_bad_stride"),
            ("issued", 0, 9, 10, "issued_bad_counts"),
            ("trees", 0, 16, 9, "trees_bad_kind"),
            ("trees", 0, 5, 12, "trees_bad_layout"),
            ("trees", 0, 9, 10, "trees_bad_counts"),
            ("models", 0, 1, 9, "models_bad_type"),
            ("models", 0, 8, 10, "models_bad_counts"),
            ("models", 0, 10, 5, "models_bad_bones"),
        )
        for field, row, word, value, expected in malformed:
            with self.subTest(field=field, expected=expected):
                def mutate(key, data):
                    if key == TARGET:
                        data[field][row] = _word_edit(data[field][row], word, value)

                baseline, candidate = self._pair(mutate)
                code, report, _ = self._run(baseline, candidate)
                self.assertEqual(code, 1)
                self.assert_code(report, expected)

    def test_nonfinite_receipt_payloads_are_rejected(self):
        for field, offset, expected in (
                ("trees", 72, "trees_nonfinite"),
                ("models", 17 * 4, "models_nonfinite")):
            with self.subTest(field=field):
                def mutate(key, data):
                    if key == TARGET:
                        data[field][0] = _float_edit(
                            data[field][0], offset, float("nan"))

                baseline, candidate = self._pair(mutate)
                code, report, _ = self._run(baseline, candidate)
                self.assertEqual(code, 1)
                self.assert_code(report, expected)

    def test_duplicate_out_of_order_and_non_dense_ordinals_are_rejected(self):
        cases = (
            ("issued", "receipt_duplicate"),
            ("trees", "receipt_duplicate"),
            ("models", "receipt_duplicate"),
        )
        for field, expected in cases:
            with self.subTest(field=field):
                def mutate(key, data):
                    if key == TARGET:
                        first = data[field][0]
                        data[field][1] = _word_edit(data[field][1], 0,
                                                    struct.unpack_from("<I", first)[0])

                baseline, candidate = self._pair(mutate)
                code, report, _ = self._run(baseline, candidate)
                self.assertEqual(code, 1)
                self.assertTrue(
                    expected in [failure["code"] for failure in report["failures"]]
                    or "receipt_order" in [failure["code"] for failure in report["failures"]]
                )

        def non_dense(key, data):
            if key == TARGET:
                data["issued"][0] = _word_edit(data["issued"][0], 0, 8)

        baseline = self._write_root("baseline", non_dense)
        candidate = self._write_root("candidate")
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 1)
        self.assert_code(report, "receipt_non_dense")

    def test_control_cannot_change_another_map(self):
        def mutate(key, data):
            if key == TARGET:
                data["issued"].pop(0)
                _deeper(data["raw"])
            elif key == ("main", 1):
                data["raw"][0] = 101

        baseline, candidate = self._pair(mutate)
        code, report, _ = self._run(baseline, candidate, "static:pip:0:1")
        self.assertEqual(code, 1)
        self.assert_code(report, "unexpected_depth_change")

    def test_hardlink_aliases_are_rejected(self):
        baseline, candidate = self._pair(None)
        target = candidate / "f250" / "pip.sun0.raw"
        target.unlink()
        os.link(baseline / "f250" / "pip.sun0.raw", target)
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 1)
        self.assert_code(report, "cross_root_path_alias")

        baseline, candidate = self._pair(None)
        target = candidate / "f250" / "main.sun0.raw"
        target.unlink()
        os.link(candidate / "f250" / "pip.sun0.raw", target)
        code, report, _ = self._run(baseline, candidate)
        self.assertEqual(code, 1)
        self.assert_code(report, "path_alias")

    def test_usage_errors_and_very_long_ordinal(self):
        baseline, candidate = self._pair(None)
        invalid = (
            "static:pip:0",
            "tree:side:0:1",
            "model:pip:9:1",
            "matrix:pip:0:1",
            "static:pip:0:" + "9" * 4301,
        )
        for selector in invalid:
            with self.subTest(selector=selector[:40]):
                code, report, stderr = self._run(baseline, candidate, selector)
                self.assertEqual((code, report), (2, None))
                self.assertIn("--expect", stderr)

        argv = ["--dump", str(candidate), "--output", str(self._path("missing"))]
        code, _, stderr = self._run(None, None, argv=argv)
        self.assertEqual(code, 2)
        self.assertIn("--baseline", stderr)
        code, _, stderr = self._run(baseline, baseline)
        self.assertEqual(code, 2)
        self.assertIn("distinct", stderr)


if __name__ == "__main__":
    unittest.main()
