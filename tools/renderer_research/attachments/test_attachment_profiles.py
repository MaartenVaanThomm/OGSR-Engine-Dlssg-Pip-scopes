#!/usr/bin/env python3
"""Synthetic profile and calibration tests. Author: mai-code-2.

Run: py -3.11 -B -m unittest discover -s tools/renderer_research/attachments -p "test_attachment_profiles.py"
NumPy and only synthetic in-memory-sized assets are used.
"""
from __future__ import annotations

import copy
import json
import shutil
import tempfile
import unittest
from pathlib import Path

import attachment_compare as ac
import calibrate_attachment_limits as cal

HERE = Path(__file__).resolve().parent
W, H = 2, 1


def load_expectation(name):
    return ac.load_expectation(HERE / name)


def write_side(path, expect, mutate=None):
    path = Path(path)
    path.mkdir(parents=True)
    lines = [{
        "kind": "run", "schema": 1, "tool": "r4_attachment_dump",
        "byte_budget": 1 << 20, "frames": list(expect["frames"]),
    }]
    files = {}
    for frame in expect["frames"]:
        seq = {"main": 0, "pip": 0}
        for target in expect["targets"]:
            if frame not in target["frames"]:
                continue
            view, stage, role = target["view"], target["stage"], target["role"]
            if target.get("not_applicable"):
                lines.append({
                    "kind": "error", "play_frame": frame, "view": view,
                    "stage": stage, "role": role,
                    "reason": target["not_applicable"], "detail": "",
                })
                continue
            fmt = target["format"]
            bpp, comps, bits, numeric = ac.FORMATS[fmt]
            raw = bytes(W * H * bpp)
            name = f"f{frame}_{view}_{seq[view]:02d}_{stage}_{role}.raw"
            seq[view] += 1
            files[name] = raw
            aa_mode = target.get("aa_mode", "none")
            jitter = aa_mode == "taa"
            native = target.get("native_resolution", True)
            resolution = target.get("resolution", [W, H])
            display = resolution if native else [resolution[0] * 2, resolution[1] * 2]
            lines.append({
                "kind": "dump", "play_frame": frame, "device_frame": 1000 + frame,
                "view": view, "seq": seq[view] - 1, "stage": stage, "role": role,
                "width": W, "height": H, "format": fmt,
                "bytes_per_pixel": bpp, "components": comps,
                "component_bits": bits, "numeric": numeric,
                "array_slice0": False, "byte_size": len(raw), "file": name,
                "fnv1a64": f"{ac.fnv1a64(raw):016x}",
                "taa": {
                    "aa_mode": aa_mode, "jitter_valid": jitter,
                    "jitter_px": [0.25, -0.25] if jitter else [0.0, 0.0],
                    "jitter_ndc": [0.01, -0.01] if jitter else [0.0, 0.0],
                    "jitter_phase": 3.0 if jitter else 0.0,
                },
                "history_reset_pending": 0, "render_size": resolution,
                "display_size": display,
            })
    if mutate:
        mutate(lines, files)
    for name, raw in files.items():
        (path / name).write_bytes(raw)
    with (path / "manifest.jsonl").open("w", encoding="utf-8", newline="\n") as manifest:
        for record in lines:
            manifest.write(json.dumps(record, allow_nan=False) + "\n")


def dump_record(lines, frame, view, stage, role):
    return next(
        record for record in lines
        if record.get("kind") == "dump"
        and (record["play_frame"], record["view"], record["stage"], record["role"])
        == (frame, view, stage, role)
    )


class Workspace(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def compare(self, expectation, mutate_a=None, mutate_b=None, **kwargs):
        for side in ("a", "b"):
            shutil.rmtree(self.root / side, ignore_errors=True)
        write_side(self.root / "a", expectation, mutate_a)
        write_side(self.root / "b", expectation, mutate_b)
        return ac.compare(
            self.root / "a", self.root / "b", expectation,
            require_same_phase=True, **kwargs,
        )


class Profiles(Workspace):
    def test_preview_exact_plane_set_is_positive(self):
        expect = load_expectation("cordon_preview.json")
        self.assertEqual(len(expect["targets"]), 11)
        self.assertFalse(any(t["view"] == "pip" for t in expect["targets"]))
        self.assertFalse(any(t["stage"] == "post_aa" for t in expect["targets"]))
        report = self.compare(expect)
        self.assertEqual(report["failures"], [])
        self.assertEqual(report["status"], "measured")

    def test_preview_rejects_missing_and_extra_planes(self):
        expect = load_expectation("cordon_preview.json")

        def remove_pre_aa(lines, files):
            record = dump_record(lines, 80, "main", "pre_aa", "scene_color")
            lines.remove(record)
            del files[record["file"]]

        missing = self.compare(expect, mutate_b=remove_pre_aa)
        self.assertIn("missing_record", {f["code"] for f in missing["failures"]})

        def add_pip(lines, files):
            record = copy.deepcopy(
                dump_record(lines, 80, "main", "gbuffer", "color"))
            record.update({
                "view": "pip", "stage": "pip_out", "role": "scope_color",
                "seq": 0, "file": "f80_pip_00_pip_out_scope_color.raw",
            })
            record["taa"].update({
                "aa_mode": "none", "jitter_valid": False,
                "jitter_px": [0.0, 0.0], "jitter_ndc": [0.0, 0.0],
                "jitter_phase": 0.0,
            })
            record["history_reset_pending"] = -1
            lines.append(record)
            files[record["file"]] = bytes(record["byte_size"])

        extra = self.compare(expect, mutate_b=add_pip)
        self.assertIn("extra_record", {f["code"] for f in extra["failures"]})

    def test_preview_rejects_wrong_aa_and_non_native_size(self):
        expect = load_expectation("cordon_preview.json")

        def wrong_profile(lines, files):
            record = dump_record(lines, 80, "main", "gbuffer", "color")
            record["taa"]["aa_mode"] = "taa"
            record["display_size"] = [W * 2, H * 2]

        report = self.compare(expect, mutate_b=wrong_profile)
        codes = {failure["code"] for failure in report["failures"]}
        self.assertIn("wrong_aa_mode", codes)
        self.assertIn("wrong_resolution", codes)

    def test_full_profile_preserves_taa_pip_plane_contract(self):
        expect = load_expectation("cordon.json")
        self.assertEqual(len(expect["targets"]), 19)
        self.assertTrue(any(t["view"] == "pip" for t in expect["targets"]))
        self.assertTrue(any(
            (t["stage"], t["role"]) == ("post_aa", "taa_history_out")
            for t in expect["targets"]))
        report = self.compare(expect)
        self.assertEqual(report["failures"], [])

    def test_full_rejects_frame_generation_bridge_error(self):
        expect = load_expectation("cordon.json")

        def bridge_active(lines, files):
            record = dump_record(lines, 80, "main", "pre_present", "base_color")
            lines.remove(record)
            del files[record["file"]]
            lines.append({
                "kind": "error", "play_frame": 80, "view": "main",
                "stage": "pre_present", "role": "base_color",
                "reason": "dlssg_bridge_base_rt", "detail": "",
            })

        report = self.compare(expect, mutate_b=bridge_active)
        codes = {failure["code"] for failure in report["failures"]}
        self.assertIn("unexpected_error", codes)


class Calibration(Workspace):
    def report(self, name, expectation, mutate_b=None):
        side_a = self.root / name / "a"
        side_b = self.root / name / "b"
        write_side(side_a, expectation)
        write_side(side_b, expectation, mutate_b)
        return ac.compare(
            side_a, side_b, expectation, check_fnv=True,
            require_same_phase=True, require_full_gate=False,
        )

    def test_limits_are_exact_calibration_maxima(self):
        expect = load_expectation("cordon_preview.json")

        def differ(lines, files):
            record = dump_record(lines, 80, "main", "gbuffer", "color")
            raw = bytearray(files[record["file"]])
            raw[0] = 1
            files[record["file"]] = bytes(raw)
            record["fnv1a64"] = f"{ac.fnv1a64(raw):016x}"

        reports = [self.report("zero", expect), self.report("one", expect, differ)]
        paths = []
        for index, report in enumerate(reports):
            path = self.root / f"cal-{index}.json"
            path.write_text(json.dumps(report), encoding="utf-8")
            paths.append(path)
        limits = cal.calibrate(HERE / "cordon_preview.json", paths)
        color = limits["main/gbuffer/color"]["groups"]["color"]
        self.assertEqual(color["max_abs"], 1 / 255)
        self.assertEqual(color["changed_pixel_ratio"], 0.5)
        self.assertEqual(set(color), set(ac.FULL_GATE_METRICS))
        self.assertEqual(len(limits), 11)

        gated = ac.compare(
            self.root / "one" / "a", self.root / "one" / "b", expect,
            tolerances=limits, check_fnv=True, require_full_gate=True,
        )
        self.assertEqual(gated["status"], "gate_passed")
        strict = copy.deepcopy(limits)
        strict["main/gbuffer/color"]["groups"]["color"]["max_abs"] = 0.0
        rejected = ac.compare(
            self.root / "one" / "a", self.root / "one" / "b", expect,
            tolerances=strict, check_fnv=True, require_full_gate=True,
        )
        self.assertEqual(rejected["status"], "gate_failed")
        self.assertIn("tolerance_exceeded", {f["code"] for f in rejected["failures"]})

    def test_full_profile_calibration_covers_every_measured_target(self):
        expect = load_expectation("cordon.json")
        report = self.report("full", expect)
        path = self.root / "full.json"
        path.write_text(json.dumps(report), encoding="utf-8")
        limits = cal.calibrate(HERE / "cordon.json", [path])
        self.assertEqual(len(limits), 18)
        self.assertNotIn("pip/gbuffer/velocity", limits)

    def test_calibration_rejects_incomplete_and_gated_reports(self):
        expect = load_expectation("cordon_preview.json")
        report = self.report("zero", expect)
        target = report["targets"][0]
        target["groups"]["color"]["all"].pop("p99")
        bad = self.root / "bad.json"
        bad.write_text(json.dumps(report), encoding="utf-8")
        with self.assertRaises(cal.CalibrationError):
            cal.calibrate(HERE / "cordon_preview.json", [bad])

        report = self.report("gated", expect)
        report["mode"] = "gated_by_caller_tolerances"
        report["status"] = "gate_passed"
        bad.write_text(json.dumps(report), encoding="utf-8")
        with self.assertRaises(cal.CalibrationError):
            cal.calibrate(HERE / "cordon_preview.json", [bad])


if __name__ == "__main__":
    unittest.main()
