#!/usr/bin/env python3
"""Synthetic tests for attachment_compare.py. Author: Claude Sonnet 5.5

Run: py -3.11 -B -m unittest discover -s tools/renderer_research/attachments -p "test_*.py"
(NumPy must be importable.) No private assets: every dump is generated here.
"""
import copy
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import attachment_compare as ac  # noqa: E402

W, H = 4, 3
FRAMES = [5, 9]


def rng_bytes(fmt, seed):
    r = np.random.default_rng(seed)
    n = W * H
    bpp = ac.FORMATS[fmt][0]
    if fmt in ("r16g16b16a16_float", "r16g16_float", "r16_float"):
        c = ac.FORMATS[fmt][1]
        return r.random((n, c)).astype("<f2").tobytes()
    if fmt in ("r32_float", "r32g32b32a32_float"):
        return r.random((n, ac.FORMATS[fmt][1])).astype("<f4").tobytes()
    if fmt == "r11g11b10_float":
        # exponent field kept below 31 so every value is finite
        v = (r.integers(0, 30, n) << 6 | r.integers(0, 64, n)) | ((r.integers(0, 30, n) << 6 | r.integers(0, 64, n)) << 11) \
            | ((r.integers(0, 30, n) << 5 | r.integers(0, 32, n)) << 22)
        return v.astype("<u4").tobytes()
    if fmt == "d32_float_s8x24_uint":
        a = np.zeros((n, 2), dtype="<u4")
        a[:, 0] = r.random(n).astype("<f4").view("<u4")
        a[:, 1] = r.integers(0, 256, n) | (r.integers(0, 1 << 24, n) << 8)
        return a.tobytes()
    return r.integers(0, 256, n * bpp, dtype=np.uint8).tobytes()


TARGETS = [
    ("main", "gbuffer", "color", "r8g8b8a8_unorm"),
    ("main", "gbuffer", "depth", "d24_unorm_s8_uint"),
    ("main", "gbuffer", "position", "r16g16b16a16_float"),
    ("main", "pre_aa", "velocity", "r16g16_float"),
    ("main", "post_aa", "aa_output", "r11g11b10_float"),
    ("main", "post_aa", "depth32", "d32_float_s8x24_uint"),
    ("main", "post_aa", "ten", "r10g10b10a2_unorm"),
    ("pip", "pip_out", "scope_color", "r8g8b8a8_unorm_srgb"),
]
NA = ("pip", "gbuffer", "velocity")


def taa(mode="taa", phase=3.0):
    return {"aa_mode": mode, "jitter_valid": True, "jitter_px": [0.25, -0.25], "jitter_ndc": [0.01, -0.02], "jitter_phase": phase}


def write_dump(d, seed=1, mutate=None):
    """Write a schema-1 dump dir. `mutate(items, lines)` may edit records/raw before they are written."""
    d = Path(d)
    d.mkdir(parents=True)
    lines = [{"kind": "run", "schema": 1, "tool": "r4_attachment_dump", "byte_budget": 1 << 30, "frames": FRAMES}]
    files = {}
    for f in FRAMES:
        seq = {"main": 0, "pip": 0}
        for view, stage, role, fmt in TARGETS:
            raw = rng_bytes(fmt, seed * 100 + f * 10 + len(role))
            bpp, comps, bits, numeric = ac.FORMATS[fmt]
            name = f"f{f}_{view}_{seq[view]:02d}_{stage}_{role}.raw"
            rec = {"kind": "dump", "play_frame": f, "device_frame": 1000 + f + seed, "view": view, "seq": seq[view],
                   "stage": stage, "role": role, "width": W, "height": H, "format": fmt, "bytes_per_pixel": bpp,
                   "components": comps, "component_bits": bits, "numeric": numeric, "array_slice0": False,
                   "byte_size": len(raw), "file": name, "fnv1a64": f"{ac.fnv1a64(raw):016x}", "taa": taa(),
                   "history_reset_pending": 0, "render_size": [W, H], "display_size": [W * 2, H * 2]}
            seq[view] += 1
            files[name] = raw
            lines.append(rec)
        lines.append({"kind": "error", "play_frame": f, "view": "pip", "stage": "gbuffer", "role": "velocity",
                      "reason": "velocity_unbound_pip", "detail": ""})
    if mutate:
        mutate(lines, files)
    for n, raw in files.items():
        (d / n).write_bytes(raw)
    with open(d / "manifest.jsonl", "w", encoding="utf-8", newline="\n") as m:
        for r in lines:
            m.write((r if isinstance(r, str) else json.dumps(r)) + "\n")


def expectation():
    t = [{"view": v, "stage": s, "role": r, "format": fm} for v, s, r, fm in TARGETS]
    t.append({"view": NA[0], "stage": NA[1], "role": NA[2], "not_applicable": "velocity_unbound_pip"})
    return {"frames": list(FRAMES), "targets": t}


FORMAT_GROUPS = {
    "r8g8b8a8_unorm": ["color"],
    "d24_unorm_s8_uint": ["depth", "stencil"],
    "r16g16b16a16_float": ["color"],
    "r16g16_float": ["color"],
    "r11g11b10_float": ["color"],
    "d32_float_s8x24_uint": ["depth", "stencil"],
    "r10g10b10a2_unorm": ["color"],
    "r8g8b8a8_unorm_srgb": ["color"],
}


def full_tolerances(bound=0.0):
    """Complete full-gate tolerances for expectation(): every applicable target/group, all four metrics."""
    return {f"{v}/{s}/{r}": {"groups": {g: {m: bound for m in ac.FULL_GATE_METRICS}
                                        for g in FORMAT_GROUPS[fm]}}
            for v, s, r, fm in TARGETS}


def find(lines, f, role, view=None):
    return next(r for r in lines if isinstance(r, dict) and r.get("kind") != "error" and r.get("play_frame") == f
                and r.get("role") == role and (view is None or r.get("view") == view))


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def run_pair(self, mut_a=None, mut_b=None, seed_b=1, expect=None, **kw):
        for n in ("a", "b"):
            shutil.rmtree(self.root / n, ignore_errors=True)
        write_dump(self.root / "a", 1, mut_a)
        write_dump(self.root / "b", seed_b, mut_b)
        ex = ac.load_expectation(self._expect_file(expect or expectation()))
        return ac.compare(self.root / "a", self.root / "b", ex, **kw)

    def _expect_file(self, ex):
        p = self.root / "expect.json"
        p.write_text(json.dumps(ex))
        return p

    def codes(self, rep):
        return {f["code"] for f in rep["failures"]}


class Identity(Base):
    def test_fnv_vector(self):
        self.assertEqual(ac.fnv1a64(b"a"), 0xAF63DC4C8601EC8C)

    def test_identity_all_formats(self):
        rep = self.run_pair()
        self.assertEqual(rep["failures"], [])
        self.assertEqual(rep["status"], "measured")
        self.assertFalse(rep["parity_claimed"])
        self.assertEqual(rep["mode"], "diagnostic_measurement")
        self.assertEqual(len(rep["targets"]), len(TARGETS) * len(FRAMES))
        for t in rep["targets"]:
            self.assertTrue(t["raw_identical"], t["target"])
            for g in t["groups"].values():
                self.assertEqual(g["all"]["max_abs"], 0.0)
                self.assertEqual(g["all"]["mae"], 0.0)
                self.assertEqual(g["all"]["p99"], 0.0)
                self.assertEqual(g["all"]["changed_pixel_ratio"], 0.0)
        self.assertEqual([n["status"] for n in rep["not_applicable"]], ["not_applicable"] * 2)
        self.assertTrue(all(n["confirmed_in_both"] for n in rep["not_applicable"]))
        d = next(t for t in rep["targets"] if t["target"] == "f5/main/gbuffer/depth")
        self.assertEqual(set(d["groups"]), {"depth", "stencil"})

    def test_known_difference_rgba8(self):
        def corrupt(lines, files):
            name = find(lines, 5, "color")["file"]
            b = bytearray(files[name])
            b[0] = (b[0] + 1) & 0xFF if b[0] < 255 else 254  # pixel 0, channel r, one code apart
            files[name] = bytes(b)
            rec = find(lines, 5, "color")
            rec["fnv1a64"] = f"{ac.fnv1a64(bytes(b)):016x}"
        rep = self.run_pair(mut_b=corrupt, seed_b=1)
        self.assertEqual(rep["failures"], [])
        t = next(t for t in rep["targets"] if t["target"] == "f5/main/gbuffer/color")
        a = t["groups"]["color"]["all"]
        self.assertFalse(t["raw_identical"])
        self.assertAlmostEqual(a["max_abs"], 1 / 255.0)
        self.assertAlmostEqual(a["max_abs_lsb"], 1.0)
        self.assertEqual(a["changed_pixels"], 1)
        self.assertAlmostEqual(a["changed_pixel_ratio"], 1 / (W * H))
        self.assertAlmostEqual(a["mae"], (1 / 255.0) / (W * H * 4))
        self.assertEqual(a["max_abs_at"], {"x": 0, "y": 0, "component": "r"})

    def test_depth_stencil_split_and_padding(self):
        def corrupt(lines, files):
            rec = find(lines, 5, "depth32")
            b = bytearray(files[rec["file"]])
            b[4] ^= 0x01                      # pixel 0 stencil bit
            b[7] ^= 0xFF                      # pixel 0 padding byte only
            b[13] ^= 0xFF                     # pixel 1 padding only
            files[rec["file"]] = bytes(b)
            rec["fnv1a64"] = f"{ac.fnv1a64(bytes(b)):016x}"
        rep = self.run_pair(mut_b=corrupt)
        self.assertEqual(rep["failures"], [])
        t = next(t for t in rep["targets"] if t["target"] == "f5/main/post_aa/depth32")
        self.assertEqual(t["groups"]["depth"]["all"]["max_abs"], 0.0)
        self.assertEqual(t["groups"]["stencil"]["all"]["max_abs"], 1.0)
        self.assertEqual(t["groups"]["stencil"]["all"]["changed_pixels"], 1)
        nn = t["non_numeric_channels"][0]
        self.assertEqual((nn["name"], nn["pixels_differing"], nn["excluded_from_metrics"]), ("padding_bits_8_31", 2, True))
        self.assertTrue(nn["rationale"])

    def test_jitter_phase_reported_not_failed(self):
        def phase(lines, files):
            for r in lines:
                if isinstance(r, dict) and r.get("kind") == "dump":
                    r["taa"]["jitter_phase"] = 4.0
                    r["taa"]["jitter_px"] = [0.5, 0.5]
        rep = self.run_pair(mut_b=phase)
        self.assertEqual(rep["status"], "measured")
        self.assertEqual(len(rep["jitter_phase_differs"]), len(TARGETS) * len(FRAMES))
        t = rep["targets"][0]["temporal"]
        self.assertEqual(t["jitter_phase"]["delta_b_minus_a"], 1.0)
        self.assertEqual(t["jitter_px"]["delta_b_minus_a"], [0.25, 0.75])
        self.assertTrue(any(w["code"] == "jitter_phase_differs" for w in rep["warnings"]))

    def test_require_same_phase(self):
        def phase(lines, files):
            find(lines, 5, "color")["taa"]["jitter_phase"] = 7.0
        rep = self.run_pair(mut_b=phase, require_same_phase=True)
        self.assertEqual(rep["status"], "invalid")
        self.assertIn("jitter_phase_differs", self.codes(rep))

    def test_gate_only_with_caller_bounds(self):
        def corrupt(lines, files):
            rec = find(lines, 5, "color")
            b = bytearray(files[rec["file"]])
            b[0] ^= 0x04
            files[rec["file"]] = bytes(b)
            rec["fnv1a64"] = f"{ac.fnv1a64(bytes(b)):016x}"
        tol = {"main/gbuffer/color": {"groups": {"color": {"max_abs": 1 / 255.0}}}}
        write_dump(self.root / "a", 1)
        write_dump(self.root / "b", 1, corrupt)
        ex = ac.load_expectation(self._expect_file(expectation()))
        rep = ac.compare(self.root / "a", self.root / "b", ex, tolerances=tol)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertFalse(rep["parity_claimed"])
        tol["main/gbuffer/color"]["groups"]["color"]["max_abs"] = 1.0
        rep = ac.compare(self.root / "a", self.root / "b", ex, tolerances=tol)
        self.assertEqual(rep["status"], "gate_passed")
        self.assertFalse(rep["parity_claimed"])


class FullGate(Base):
    def run_full(self, tol, mut_b=None, **kw):
        return self.run_pair(mut_b=mut_b, tolerances=tol, require_full_gate=True, **kw)

    def test_full_passes_identical_with_zero_bounds(self):
        tol = full_tolerances(0.0)
        tol["main/gbuffer/color"]["require_raw_identical"] = True
        rep = self.run_full(tol)
        self.assertEqual(rep["failures"], [])
        self.assertEqual(rep["status"], "gate_passed")
        self.assertEqual(rep["mode"], "full_gate_by_caller_tolerances")
        self.assertTrue(rep["inputs"]["require_full_gate"])
        self.assertTrue(rep["inputs"]["require_same_phase"])
        self.assertEqual(rep["inputs"]["change_threshold"], 0.0)
        for t in rep["targets"]:
            self.assertEqual(t["gate"]["status"], "evaluated")

    def test_full_requires_tolerances(self):
        rep = self.run_full(None)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertIn("full_gate_invalid", self.codes(rep))

    def test_full_rejects_missing_and_extra_target_keys(self):
        tol = full_tolerances()
        del tol["pip/pip_out/scope_color"]
        rep = self.run_full(tol)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertIn("full_gate_incomplete", self.codes(rep))

        for extra in ("main/bonus/color", "pip/gbuffer/velocity", "main/gbuffer"):
            tol = full_tolerances()
            tol[extra] = {"groups": {"color": {m: 1.0 for m in ac.FULL_GATE_METRICS}}}
            rep = self.run_full(tol)
            self.assertEqual(rep["status"], "gate_failed", extra)
            self.assertIn("full_gate_incomplete", self.codes(rep), extra)

    def test_full_rejects_missing_and_extra_groups(self):
        tol = full_tolerances()
        del tol["main/gbuffer/depth"]["groups"]["stencil"]
        rep = self.run_full(tol)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertIn("full_gate_incomplete", self.codes(rep))

        tol = full_tolerances()
        tol["main/gbuffer/color"]["groups"]["depth"] = {m: 1.0 for m in ac.FULL_GATE_METRICS}
        rep = self.run_full(tol)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertIn("full_gate_incomplete", self.codes(rep))

    def test_full_requires_all_four_metrics_even_for_exact_targets(self):
        tol = full_tolerances()
        tol["main/gbuffer/color"]["require_raw_identical"] = True
        del tol["main/gbuffer/color"]["groups"]["color"]["p99"]
        rep = self.run_full(tol)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertIn("full_gate_invalid", self.codes(rep))

    def test_full_rejects_empty_extra_and_nonfinite_bounds(self):
        def empty_bound(t):
            t["main/gbuffer/color"]["groups"]["color"] = {}

        def empty_groups(t):
            t["main/gbuffer/color"]["groups"] = {}

        def exact_only(t):
            t["main/gbuffer/color"] = {"require_raw_identical": True}

        def extra_metric(t):
            t["main/gbuffer/color"]["groups"]["color"]["rms"] = 1.0

        def extra_entry_key(t):
            t["main/gbuffer/color"]["surprise"] = True

        def inf_bound(t):
            t["main/gbuffer/color"]["groups"]["color"]["mae"] = float("inf")

        def nan_bound(t):
            t["main/gbuffer/color"]["groups"]["color"]["mae"] = float("nan")

        def negative_bound(t):
            t["main/gbuffer/color"]["groups"]["color"]["mae"] = -1.0

        def bool_bound(t):
            t["main/gbuffer/color"]["groups"]["color"]["mae"] = True

        for name, mutate in [("empty_bound", empty_bound), ("empty_groups", empty_groups),
                             ("exact_only", exact_only), ("extra_metric", extra_metric),
                             ("extra_entry_key", extra_entry_key), ("inf_bound", inf_bound),
                             ("nan_bound", nan_bound), ("negative_bound", negative_bound),
                             ("bool_bound", bool_bound)]:
            tol = full_tolerances()
            mutate(tol)
            rep = self.run_full(tol)
            self.assertEqual(rep["status"], "gate_failed", name)
            self.assertIn("full_gate_invalid", self.codes(rep), name)

    def test_full_requires_zero_change_threshold(self):
        rep = self.run_full(full_tolerances(), thr=0.5)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertIn("full_gate_invalid", self.codes(rep))

    def test_full_forces_same_phase(self):
        def phase(lines, files):
            find(lines, 5, "color")["taa"]["jitter_phase"] = 7.0
        rep = self.run_full(full_tolerances(), mut_b=phase)
        self.assertEqual(rep["status"], "invalid")
        self.assertIn("jitter_phase_differs", self.codes(rep))
        self.assertTrue(rep["inputs"]["require_same_phase"])

    def test_full_metric_exceeded_is_gate_failed_not_partial_pass(self):
        def corrupt(lines, files):
            rec = find(lines, 5, "color")
            b = bytearray(files[rec["file"]])
            b[0] ^= 0x04
            files[rec["file"]] = bytes(b)
            rec["fnv1a64"] = f"{ac.fnv1a64(bytes(b)):016x}"
        rep = self.run_full(full_tolerances(0.0), mut_b=corrupt)
        self.assertEqual(rep["status"], "gate_failed")
        self.assertIn("tolerance_exceeded", self.codes(rep))

    def test_partial_default_unchanged(self):
        # Without require_full_gate a single-target/single-metric tolerance still gates partially.
        tol = {"main/gbuffer/color": {"groups": {"color": {"max_abs": 1.0}}}}
        rep = self.run_pair(tolerances=tol)
        self.assertEqual(rep["status"], "gate_passed")
        self.assertFalse(rep["inputs"]["require_full_gate"])


class Negative(Base):
    def test_missing_record_a_and_b(self):
        def drop(lines, files):
            lines.remove(find(lines, 9, "position"))
        self.assertIn("missing_record", self.codes(self.run_pair(mut_b=drop)))
        self.assertIn("missing_record", self.codes(self.run_pair(mut_a=drop)))

    def test_extra_record(self):
        def add(lines, files):
            r = copy.deepcopy(find(lines, 5, "color"))
            r["role"] = "bonus"
            r["seq"] = 9
            r["file"] = "f5_main_09_gbuffer_bonus.raw"
            files[r["file"]] = files[find(lines, 5, "color")["file"]]
            lines.append(r)
        self.assertIn("extra_record", self.codes(self.run_pair(mut_b=add)))

    def test_extra_file(self):
        def add(lines, files):
            files["stray.raw"] = b"x"
        self.assertIn("extra_file", self.codes(self.run_pair(mut_b=add)))

    def test_duplicate(self):
        def dup(lines, files):
            lines.append(copy.deepcopy(find(lines, 5, "color")))
        self.assertIn("duplicate_record", self.codes(self.run_pair(mut_a=dup)))

    def test_wrong_format_vs_expectation_and_between_sides(self):
        ex = expectation()
        ex["targets"][0]["format"] = "r16_float"
        self.assertIn("wrong_format", self.codes(self.run_pair(expect=ex)))

        def swap(lines, files):
            r = find(lines, 5, "velocity")
            r.update({"format": "r16_float", "bytes_per_pixel": 2, "components": 1, "component_bits": "16", "byte_size": W * H * 2})
            raw = files[r["file"]][: W * H * 2]
            files[r["file"]] = raw
            r["fnv1a64"] = f"{ac.fnv1a64(raw):016x}"
        ex = expectation()
        for t in ex["targets"]:
            t.pop("format", None)
        self.assertIn("wrong_format", self.codes(self.run_pair(mut_b=swap, expect=ex)))

    def test_inconsistent_format_fields(self):
        def bad(lines, files):
            find(lines, 5, "color")["bytes_per_pixel"] = 8
        self.assertIn("dump_record_invalid", self.codes(self.run_pair(mut_b=bad)))

    def test_unexpected_error_record(self):
        def err(lines, files):
            lines.remove(find(lines, 5, "color"))
            lines.append({"kind": "error", "play_frame": 5, "view": "main", "stage": "gbuffer", "role": "color",
                          "reason": "byte_budget_exceeded", "detail": ""})
        c = self.codes(self.run_pair(mut_b=err))
        self.assertIn("unexpected_error", c)

    def test_other_pip_error_not_accepted_as_na(self):
        def err(lines, files):
            next(r for r in lines if r.get("kind") == "error" and r["play_frame"] == 5)["reason"] = "map"
        self.assertIn("unexpected_error", self.codes(self.run_pair(mut_b=err)))

    def test_na_missing_or_dumped(self):
        def drop(lines, files):
            lines.remove(next(r for r in lines if r.get("kind") == "error" and r["play_frame"] == 5))
        self.assertIn("missing_record", self.codes(self.run_pair(mut_b=drop)))

        def dump(lines, files):
            r = copy.deepcopy(find(lines, 5, "color"))
            r["view"], r["stage"], r["role"] = "pip", "gbuffer", "velocity"
            r["seq"] = 1
            r["file"] = "f5_pip_01_gbuffer_velocity.raw"
            files[r["file"]] = files[find(lines, 5, "color")["file"]]
            lines.append(r)
        # the error record already owns the key, so the dump is a duplicate; either code is a failure
        self.assertTrue({"duplicate_record", "not_applicable_has_dump"} & self.codes(self.run_pair(mut_b=dump)))

    def test_na_reason_must_be_the_specific_one(self):
        ex = expectation()
        ex["targets"][-1]["not_applicable"] = "map"
        with self.assertRaises(ac.ExpectError):
            ac.load_expectation(self._expect_file(ex))
        ex = expectation()
        ex["targets"][-1].update({"view": "main", "role": "velocity", "stage": "gbuffer"})
        with self.assertRaises(ac.ExpectError):
            ac.load_expectation(self._expect_file(ex))

    def test_truncated_file_and_manifest(self):
        def trunc(lines, files):
            n = find(lines, 5, "color")["file"]
            files[n] = files[n][:-1]
        self.assertIn("file_truncated", self.codes(self.run_pair(mut_b=trunc)))

        def cut(lines, files):
            lines[-1] = json.dumps(lines[-1])[:-10]
        c = self.codes(self.run_pair(mut_b=cut))
        self.assertIn("manifest_bad_json", c)

    def test_manifest_without_final_newline(self):
        write_dump(self.root / "a", 1)
        write_dump(self.root / "b", 1)
        p = self.root / "b" / "manifest.jsonl"
        p.write_bytes(p.read_bytes()[:-1])
        ex = ac.load_expectation(self._expect_file(expectation()))
        self.assertIn("manifest_truncated", self.codes(ac.compare(self.root / "a", self.root / "b", ex)))

    def test_fnv_corruption_detected_unless_skipped(self):
        def flip(lines, files):
            n = find(lines, 9, "color")["file"]
            b = bytearray(files[n])
            b[2] ^= 1
            files[n] = bytes(b)
        self.assertIn("fnv_mismatch", self.codes(self.run_pair(mut_b=flip)))
        rep = self.run_pair(mut_b=flip, check_fnv=False)
        self.assertEqual(rep["status"], "measured")
        self.assertFalse(rep["inputs"]["fnv_checked"])

    def test_nonfinite_float16(self):
        for bits in (0x7E00, 0x7C00, 0xFC00):  # NaN, +inf, -inf
            def nan(lines, files, bits=bits):
                r = find(lines, 5, "position")
                b = bytearray(files[r["file"]])
                b[0:2] = int(bits).to_bytes(2, "little")
                files[r["file"]] = bytes(b)
                r["fnv1a64"] = f"{ac.fnv1a64(bytes(b)):016x}"
            rep = self.run_pair(mut_b=nan)
            self.assertIn("nonfinite_float", self.codes(rep))
            t = next(t for t in rep["targets"] if t["target"] == "f5/main/gbuffer/position")
            self.assertIsNone(t["groups"])

    def test_nonfinite_r11g11b10_float32_depth(self):
        def inf11(lines, files):
            r = find(lines, 5, "aa_output")
            b = bytearray(files[r["file"]])
            b[0:4] = (31 << 6).to_bytes(4, "little")  # R exp 31, mantissa 0 -> inf
            files[r["file"]] = bytes(b)
            r["fnv1a64"] = f"{ac.fnv1a64(bytes(b)):016x}"
        self.assertIn("nonfinite_float", self.codes(self.run_pair(mut_b=inf11)))

        def nan32(lines, files):
            r = find(lines, 5, "depth32")
            b = bytearray(files[r["file"]])
            b[0:4] = (0x7FC00000).to_bytes(4, "little")
            files[r["file"]] = bytes(b)
            r["fnv1a64"] = f"{ac.fnv1a64(bytes(b)):016x}"
        self.assertIn("nonfinite_float", self.codes(self.run_pair(mut_b=nan32)))

    def test_nan_literal_and_duplicate_key_in_manifest(self):
        def lit(lines, files):
            lines.append('{"kind":"error","play_frame":NaN}')
        self.assertIn("manifest_bad_json", self.codes(self.run_pair(mut_b=lit)))

        def dupkey(lines, files):
            lines.append('{"kind":"dump","kind":"dump"}')
        self.assertIn("manifest_bad_json", self.codes(self.run_pair(mut_b=dupkey)))

    def test_nonfinite_jitter(self):
        def jit(lines, files):
            find(lines, 5, "color")["taa"]["jitter_phase"] = 1e999   # serialised as Infinity
        self.assertIn("manifest_bad_json", self.codes(self.run_pair(mut_b=jit)))

    def test_path_escape(self):
        for bad in ("../evil.raw", "C:/evil.raw", "sub/x.raw", "f5_main_00_gbuffer_color.raw/../../x"):
            def esc(lines, files, bad=bad):
                find(lines, 5, "color")["file"] = bad
            self.assertIn("dump_record_invalid", self.codes(self.run_pair(mut_b=esc)), bad)

    @unittest.skipUnless(hasattr(os, "symlink"), "no symlink")
    def test_symlink_raw_rejected(self):
        write_dump(self.root / "a", 1)
        write_dump(self.root / "b", 1)
        n = "f5_main_00_gbuffer_color.raw"
        target = self.root / "outside.raw"
        target.write_bytes((self.root / "b" / n).read_bytes())
        os.remove(self.root / "b" / n)
        try:
            os.symlink(target, self.root / "b" / n)
        except (OSError, NotImplementedError):
            self.skipTest("symlink not permitted")
        ex = ac.load_expectation(self._expect_file(expectation()))
        self.assertIn("path_outside_dir", self.codes(ac.compare(self.root / "a", self.root / "b", ex)))

    def test_incompatible_aa_reset_size(self):
        def aa(lines, files):
            find(lines, 5, "color")["taa"]["aa_mode"] = "dlss"
        self.assertIn("incompatible_aa", self.codes(self.run_pair(mut_b=aa)))

        def reset(lines, files):
            find(lines, 5, "color")["history_reset_pending"] = 1
        self.assertIn("incompatible_reset_state", self.codes(self.run_pair(mut_b=reset)))

        def size(lines, files):
            find(lines, 5, "color")["render_size"] = [W + 1, H]
        self.assertIn("incompatible_size", self.codes(self.run_pair(mut_b=size)))

        def unknown(lines, files):
            find(lines, 5, "color")["taa"]["aa_mode"] = "unknown"
        self.assertIn("dump_record_invalid", self.codes(self.run_pair(mut_b=unknown)))

    def test_frame_list_mismatch_and_missing_frames(self):
        def frames(lines, files):
            lines[0]["frames"] = [5]
        self.assertIn("frame_list_mismatch", self.codes(self.run_pair(mut_b=frames)))

        def drop_frame(lines, files):
            for r in [r for r in lines if isinstance(r, dict) and r.get("play_frame") == 9]:
                lines.remove(r)
        self.assertIn("missing_record", self.codes(self.run_pair(mut_b=drop_frame)))

    def test_extra_key_and_second_header(self):
        def key(lines, files):
            find(lines, 5, "color")["surprise"] = 1
        self.assertIn("dump_record_invalid", self.codes(self.run_pair(mut_b=key)))

        def hdr(lines, files):
            lines.insert(3, copy.deepcopy(lines[0]))
        self.assertIn("manifest_extra_header", self.codes(self.run_pair(mut_b=hdr)))

    def test_seq_mismatch(self):
        def seq(lines, files):
            r = find(lines, 5, "color")
            r["seq"] = 7
            files[r["file"].replace("_00_", "_07_")] = files.pop(r["file"])
            r["file"] = r["file"].replace("_00_", "_07_")
        self.assertIn("seq_mismatch", self.codes(self.run_pair(mut_b=seq)))

    def test_array_slice0_rejected_unless_allowed(self):
        def arr(lines, files):
            find(lines, 5, "color")["array_slice0"] = True
        self.assertIn("array_slice0", self.codes(self.run_pair(mut_a=arr, mut_b=arr)))
        ex = expectation()
        ex["targets"][0]["allow_array_slice0"] = True
        rep = self.run_pair(mut_a=arr, mut_b=arr, expect=ex)
        self.assertEqual(rep["failures"], [])

    def test_bad_expectation(self):
        ex = expectation()
        ex["targets"][0]["frames"] = [99]
        with self.assertRaises(ac.ExpectError):
            ac.load_expectation(self._expect_file(ex))
        ex = expectation()
        ex["targets"].append(copy.deepcopy(ex["targets"][0]))
        with self.assertRaises(ac.ExpectError):
            ac.load_expectation(self._expect_file(ex))

    def test_missing_dir(self):
        write_dump(self.root / "a", 1)
        ex = ac.load_expectation(self._expect_file(expectation()))
        self.assertIn("dir_missing", self.codes(ac.compare(self.root / "a", self.root / "nope", ex)))


class Cli(Base):
    def _run(self, *extra):
        return subprocess.run([sys.executable, "-B", str(Path(ac.__file__)), "--a", str(self.root / "a"), "--b", str(self.root / "b"),
                               "--expect", str(self.root / "expect.json"), *extra], capture_output=True, text=True)

    def test_exit_codes(self):
        write_dump(self.root / "a", 1)
        write_dump(self.root / "b", 1)
        self._expect_file(expectation())
        p = self._run()
        self.assertEqual(p.returncode, 0, p.stderr)
        rep = json.loads(p.stdout)
        self.assertEqual(rep["status"], "measured")
        self.assertFalse(rep["parity_claimed"])
        (self.root / "b" / "f5_main_00_gbuffer_color.raw").write_bytes(b"short")
        p = self._run()
        self.assertEqual(p.returncode, 1)
        self.assertEqual(json.loads(p.stdout)["status"], "invalid")
        bad = self.root / "expect.json"
        bad.write_text("{}")
        self.assertEqual(self._run().returncode, 2)

    def test_require_full_gate_cli(self):
        write_dump(self.root / "a", 1)
        write_dump(self.root / "b", 1)
        self._expect_file(expectation())
        full = self.root / "tol-full.json"
        full.write_text(json.dumps(full_tolerances(0.0)))
        p = self._run("--tolerances", str(full), "--require-full-gate")
        self.assertEqual(p.returncode, 0, p.stderr)
        rep = json.loads(p.stdout)
        self.assertEqual(rep["status"], "gate_passed")
        self.assertTrue(rep["inputs"]["require_full_gate"])

        partial = self.root / "tol-partial.json"
        partial.write_text(json.dumps({"main/gbuffer/color": {"groups": {"color": {"max_abs": 1.0}}}}))
        p = self._run("--tolerances", str(partial), "--require-full-gate")
        self.assertEqual(p.returncode, 1)
        self.assertEqual(json.loads(p.stdout)["status"], "gate_failed")

        p = self._run("--require-full-gate")
        self.assertEqual(p.returncode, 1)
        self.assertEqual(json.loads(p.stdout)["status"], "gate_failed")


if __name__ == "__main__":
    unittest.main()
