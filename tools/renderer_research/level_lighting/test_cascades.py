#!/usr/bin/env python3
"""Synthetic CPU tests for cascades.py. Every dump is generated into a unique
temp directory; the pinned R4 baseline manifest (if present) is only read.

Author: GLM 5.3 Flash (Z.AI)
"""

import json
import os
import struct
import sys
import tempfile
import unittest
import unittest.mock
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import cascades as ca
from gbuffer import fnv1a64

TINY_EDGES = {"sun0": 8, "sun1": 8, "sun2": 4}
FRAMES = (80, 250)
PIP = (250,)
SIZE = (2560, 1440)
DEVICE = 477
BASELINE = os.environ.get("R4_BASELINE_MANIFEST",
                          "E:/Build/native-N0-20261213/dump-n7ra/manifest.jsonl")

TAA_MAIN = {"aa_mode": "taa", "jitter_valid": True, "jitter_px": [0.1, -0.2],
            "jitter_ndc": [4e-05, -8e-05], "jitter_phase": 3.5}
TAA_PIP = {"aa_mode": "none", "jitter_valid": False, "jitter_px": [0, 0],
           "jitter_ndc": [0, 0], "jitter_phase": -1}


# ------------------------------------------------------------------ generators
def depth_plane_bytes(edge, seed=0, clear_mod=3, stencil_mod=5):
    out = bytearray()
    for i in range(edge * edge):
        code = 0xFFFFFF if i % clear_mod == 0 else 1000 + ((i * 37 + seed * 911) % (0xFFFFFE - 1000))
        st = 0 if i % stencil_mod == 0 else 1 + ((i + seed) % 3)
        out += struct.pack("<I", (st << 24) | code)
    return bytes(out)


def dump_rec(play, view, seq, stage, role, w, h, fmt, taa, fnv, device=DEVICE, hreset=0,
             slice0=False, render=SIZE, display=SIZE, file=None):
    bpp, comps, bits, numeric = ca.FORMATS[fmt]
    return {
        "kind": "dump", "play_frame": play, "device_frame": device, "view": view, "seq": seq,
        "stage": stage, "role": role, "width": w, "height": h, "format": fmt,
        "bytes_per_pixel": bpp, "components": comps, "component_bits": bits, "numeric": numeric,
        "array_slice0": slice0, "byte_size": w * h * bpp,
        "file": file or f"f{play}_{view}_{seq:02d}_{stage}_{role}.raw",
        "fnv1a64": fnv, "taa": taa, "history_reset_pending": hreset,
        "render_size": list(render), "display_size": list(display),
    }


def error_row(play, view="pip", stage="gbuffer", role="velocity",
              reason="velocity_unbound_pip", detail=""):
    return {"kind": "error", "play_frame": play, "view": view, "stage": stage,
            "role": role, "reason": reason, "detail": detail}


# Per view, dump rows share one increasing seq across all stages; the tolerated
# pip error row carries no seq and consumes none (verified on the R4 baseline).
MAIN_PLAN = [("gbuffer", "position", "r16g16b16a16_float"),
             ("gbuffer", "color", "r8g8b8a8_unorm"),
             ("gbuffer", "depth", "d24_unorm_s8_uint"),
             ("gbuffer", "velocity", "r16g16_float"),
             ("sun72", "sun0", ca.REQUIRED_FORMAT),
             ("sun72", "sun1", ca.REQUIRED_FORMAT),
             ("sun72", "sun2", ca.REQUIRED_FORMAT),
             ("pip_out", "scope_color", "r8g8b8a8_unorm")]
PIP_PLAN = MAIN_PLAN[:3] + MAIN_PLAN[4:]


def make_dump(plays=FRAMES, pip=PIP, edges=TINY_EDGES, header_frames=None):
    """Build (not write) a schema-1 dump: header + lines + sun72 raw file bytes.
    Error rows are emitted once per requested pip play, before its pip block."""
    header_frames = list(header_frames or plays)
    files = {}
    records = []
    blocks = {}
    for play in plays:
        for view in (("pip", "main") if play in pip else ("main",)):
            taa = TAA_PIP if view == "pip" else TAA_MAIN
            hreset = -1 if view == "pip" else 0
            lines = []
            seq = 0
            for stage, role, fmt in (PIP_PLAN if view == "pip" else MAIN_PLAN):
                w = h = edges[role] if stage == "sun72" else 64
                if stage == "sun72":
                    data = depth_plane_bytes(w, seed=play + len(role))
                    fnv = f"{fnv1a64(data):016x}"
                    files[f"f{play}_{view}_{seq:02d}_{stage}_{role}.raw"] = data
                else:
                    fnv = f"{fnv1a64(b''):016x}"  # files of other stages are never read
                records.append(dump_rec(play, view, seq, stage, role, w, h, fmt, taa, fnv,
                                        hreset=hreset))
                lines.append(records[-1])
                seq += 1
            blocks[(play, view)] = lines
    lines = [error_row(p) for p in pip]
    for play in plays:
        if play in pip:
            lines.extend(blocks[(play, "pip")])
        lines.extend(blocks[(play, "main")])
    header = {"kind": "run", "schema": 1, "tool": "r4_attachment_dump",
              "byte_budget": 3221225472, "frames": header_frames}
    return {"header": header, "lines": lines, "files": files, "records": records, "blocks": blocks}


def write_dump(root, spec, trailing_newline=True, with_header=True):
    root = Path(root)
    root.mkdir(parents=True, exist_ok=True)
    rows = ([spec["header"]] if with_header else []) + spec["lines"]
    text = "".join((r if isinstance(r, str) else json.dumps(r, separators=(",", ":"))) + "\n"
                   for r in rows)
    if not trailing_newline:
        text = text.rstrip("\n")
    (root / "manifest.jsonl").write_text(text, encoding="utf-8")
    for name, data in spec["files"].items():
        (root / name).write_bytes(data)
    return root


def codes(report):
    return [f["code"] for f in report["failures"]]


def analyze(root, frames=FRAMES, pip=PIP, edges=TINY_EDGES):
    return ca.analyze_dump(root, list(frames), list(pip), list(SIZE), edges=dict(edges))


def role_record(spec, play, view, role):
    return next(r for r in spec["records"]
                if r["stage"] == "sun72" and r["role"] == role
                and r["play_frame"] == play and r["view"] == view)


def rewrite_row(spec, rec, **patch):
    """Patch one record row in place (format/extent/geometry stay consistent
    unless the patch itself changes them)."""
    i = spec["lines"].index(rec)
    new = {**rec, **patch}
    bpp, comps, bits, numeric = ca.FORMATS[new["format"]]
    new["bytes_per_pixel"], new["components"] = bpp, comps
    new["component_bits"], new["numeric"] = bits, numeric
    new["byte_size"] = new["width"] * new["height"] * bpp
    new["file"] = f"f{new['play_frame']}_{new['view']}_{new['seq']:02d}_{new['stage']}_{new['role']}.raw"
    spec["lines"][i] = new
    return new


def reseed(rec, data, spec):
    """Replace the referenced sun72 raw file's bytes and fix the row's FNV."""
    spec["files"][rec["file"]] = data
    rec["fnv1a64"] = f"{fnv1a64(data):016x}"


# ------------------------------------------------------------------ test cases
class TestValid(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="cascades-test-"))

    def test_valid_dump(self):
        root = write_dump(self.tmp / "d", make_dump())
        rep = analyze(root)
        self.assertEqual(codes(rep), [])
        self.assertEqual(rep["status"], "valid")
        self.assertEqual(rep["tolerated_error_rows"], {"count": 1, "frames": [250]})
        self.assertEqual([v["target"] for v in rep["views"]],
                         ["f80/main", "f250/pip", "f250/main"])
        v = rep["views"][2]
        self.assertEqual(sorted(v["planes"]), ["sun0", "sun1", "sun2"])
        self.assertEqual(v["jitter"]["aa_mode"], "taa")
        p = v["planes"]["sun1"]
        edge = TINY_EDGES["sun1"]
        data = depth_plane_bytes(edge, seed=250 + 4)
        self.assertEqual(p["coverage"]["nonclear_pixels"], int((edge * edge * 2) / 3))
        self.assertEqual(p["stencil"]["nonzero_pixels"], int((edge * edge * 4) / 5))
        self.assertLessEqual(p["depth_code_nonclear"]["max"], 0xFFFFFE)
        arr = ca.decode_depth24(data)[0]
        self.assertEqual(p["hash"]["fnv1a64_depth24"], ca.depth24_hash(arr))

    def test_all_clear_map(self):
        spec = make_dump(plays=(80,), pip=())
        name = "f80_main_04_sun72_sun0.raw"
        rec = role_record(spec, 80, "main", "sun0")
        name = rec["file"]
        data = bytes(b"\xff\xff\xff\x00") * (TINY_EDGES["sun0"] ** 2)
        reseed(rec, data, spec)
        root = write_dump(self.tmp / "d", spec)
        rep = analyze(root, frames=(80,), pip=())
        self.assertEqual(codes(rep), [])
        p = rep["views"][0]["planes"]["sun0"]
        self.assertEqual(p["coverage"]["nonclear_pixels"], 0)
        self.assertIsNone(p["depth_code_nonclear"])

    def test_exit_paths(self):
        root = write_dump(self.tmp / "good", make_dump())
        out = str(self.tmp / "r.json")
        with unittest.mock.patch.object(ca, "SHADOW_EDGES", dict(TINY_EDGES)):
            self.assertEqual(ca.main(["--dump", str(root), "--frames", "80,250", "--pip", "250",
                                      "--size", "2560x1440", "--output", out]), 0)
            self.assertEqual(ca.main(["--dump", str(self.tmp / "nope")]), 1)


class TestManifestGrammar(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="cascades-test-"))

    def test_bad_json_blank_missing_header_footer_truncation(self):
        spec = make_dump()
        spec["lines"] = ["{oops"] + spec["lines"]
        rep = analyze(write_dump(self.tmp / "a", spec))
        self.assertIn("manifest_bad_json", codes(rep))
        spec = make_dump()
        spec["lines"] = [""] + spec["lines"]
        rep = analyze(write_dump(self.tmp / "b", spec))
        self.assertIn("manifest_blank_line", codes(rep))
        spec = make_dump()
        rep = analyze(write_dump(self.tmp / "c", spec, with_header=False))
        self.assertIn("manifest_no_header", codes(rep))
        spec = make_dump()
        spec["lines"].append(dict(spec["header"]))  # footer run row
        rep = analyze(write_dump(self.tmp / "d2", spec))
        self.assertIn("manifest_extra_header", codes(rep))
        rep = analyze(write_dump(self.tmp / "e", make_dump(), trailing_newline=False))
        self.assertIn("manifest_truncated", codes(rep))
        rep = analyze(write_dump(self.tmp / "f", make_dump(header_frames=[80])))
        self.assertIn("frame_list_mismatch", codes(rep))

    def test_duplicate_json_key_and_stale_name(self):
        spec = make_dump()
        i = next(i for i, r in enumerate(spec["lines"])
                 if isinstance(r, dict) and r["kind"] == "dump")
        row = json.dumps(spec["lines"][i], separators=(",", ":"))
        row = row.replace('"kind":"dump"', '"kind":"dump","view":"main"', 1)
        spec["lines"][i] = row  # raw text passes through write_dump unchanged
        rep = analyze(write_dump(self.tmp / "a", spec))
        self.assertIn("manifest_bad_json", codes(rep))
        spec = make_dump()
        stale = dict(role_record(spec, 80, "main", "sun0"))
        stale["file"] = stale["file"].replace("_04_", "_4_")  # stale zero padding
        spec["lines"].append(stale)
        rep = analyze(write_dump(self.tmp / "b", spec))
        self.assertIn("dump_record_invalid", codes(rep))

    def test_malformed_types_do_not_throw(self):
        # list-valued play_frame/view and aa_mode must fail grammar, not raise.
        spec = make_dump()
        rec = role_record(spec, 80, "main", "sun0")
        i = spec["lines"].index(rec)
        spec["lines"][i] = {**rec, "play_frame": [80], "view": ["main"]}
        spec["lines"].append(error_row(250, view=["pip"]))
        bad_taa = dict(role_record(spec, 250, "main", "sun1"))
        bad_taa["taa"] = {**TAA_MAIN, "aa_mode": ["taa"]}
        spec["lines"].append(bad_taa)
        rep = analyze(write_dump(self.tmp / "types", spec))
        self.assertIn("dump_record_invalid", codes(rep))
        self.assertIn("error_record_invalid", codes(rep))
        self.assertEqual(rep["status"], "invalid")

    def test_error_row_variants(self):
        variants = [
            ("reason", error_row(250, reason="other")),
            ("view", error_row(250, view="main")),
            ("detail", error_row(250, detail="x")),
            ("frame", error_row(80)),  # 80 is requested but not a pip play
            ("stage", error_row(250, stage="sun72")),
        ]
        for name, extra in variants:
            spec = make_dump()
            spec["lines"].append(extra)
            rep = analyze(write_dump(self.tmp / name, spec))
            self.assertIn("unexpected_error", codes(rep), name)
            self.assertEqual(rep["tolerated_error_rows"]["count"], 1, name)
        spec = make_dump()
        spec["lines"].append(error_row(250))
        rep = analyze(write_dump(self.tmp / "dup", spec))
        self.assertIn("duplicate_error_row", codes(rep))
        self.assertEqual(rep["tolerated_error_rows"]["count"], 1)
        spec = make_dump()
        spec["lines"] = [l for l in spec["lines"] if not (isinstance(l, dict) and l["kind"] == "error")]
        rep = analyze(write_dump(self.tmp / "noerr", spec))
        self.assertEqual(codes(rep), [])
        self.assertEqual(rep["tolerated_error_rows"], {"count": 0, "frames": []})


class TestSelectionAndViews(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="cascades-test-"))

    def test_missing_duplicate_and_order(self):
        spec = make_dump()
        spec["lines"] = [r for r in spec["lines"]
                         if not (isinstance(r, dict) and r.get("role") == "sun2"
                                 and r.get("stage") == "sun72")]
        rep = analyze(write_dump(self.tmp / "missing", spec))
        self.assertIn("missing_sun72_record", codes(rep))
        spec = make_dump()
        spec["lines"].append(dict(role_record(spec, 80, "main", "sun0")))
        rep = analyze(write_dump(self.tmp / "dup", spec))
        self.assertIn("duplicate_record", codes(rep))
        spec = make_dump()
        s0 = role_record(spec, 80, "main", "sun0")
        s1 = role_record(spec, 80, "main", "sun1")
        i0, i1 = spec["lines"].index(s0), spec["lines"].index(s1)
        spec["lines"][i0], spec["lines"][i1] = s1, s0
        rep = analyze(write_dump(self.tmp / "order", spec))
        self.assertIn("role_order_violation", codes(rep))

    def test_seq_regression_and_view_order(self):
        spec = make_dump()
        s1 = role_record(spec, 80, "main", "sun1")
        s2 = role_record(spec, 80, "main", "sun2")
        rewrite_row(spec, s2, seq=s1["seq"])
        rep = analyze(write_dump(self.tmp / "seq", spec))
        self.assertIn("seq_regression", codes(rep))
        spec = make_dump()
        b = spec["blocks"]
        lines = []
        for play in FRAMES:
            if play in PIP:
                lines.extend(b[(play, "main")])
                lines.extend(b[(play, "pip")])
            else:
                lines.extend(b[(play, "main")])
        spec["lines"] = lines
        rep = analyze(write_dump(self.tmp / "vorder", spec))
        self.assertIn("view_order_violation", codes(rep))

    def test_format_extent_slice(self):
        spec = make_dump()
        rewrite_row(spec, role_record(spec, 80, "main", "sun0"), format="r8g8b8a8_unorm")
        rep = analyze(write_dump(self.tmp / "fmt", spec))
        self.assertIn("wrong_format", codes(rep))
        spec = make_dump()
        rewrite_row(spec, role_record(spec, 80, "main", "sun1"), format="r8g8b8a8_unorm")
        rep = analyze(write_dump(self.tmp / "fmt1", spec))
        self.assertIn("wrong_format", codes(rep))
        spec = make_dump()
        rewrite_row(spec, role_record(spec, 80, "main", "sun2"), width=8, height=8)
        rep = analyze(write_dump(self.tmp / "ext", spec))
        self.assertIn("extent_mismatch", codes(rep))
        spec = make_dump()
        rewrite_row(spec, role_record(spec, 80, "main", "sun1"), array_slice0=True)
        rep = analyze(write_dump(self.tmp / "slice", spec))
        self.assertIn("array_slice0", codes(rep))

    def test_wrong_format_fails_closed_before_read(self):
        # Grammar-valid, same-BPP RGBA8 sun2: rejected on format, never read or
        # decoded (the raw file is absent, so any read would add file_missing).
        spec = make_dump()
        rec = role_record(spec, 80, "main", "sun2")
        rewrite_row(spec, rec, format="r8g8b8a8_unorm")
        del spec["files"][rec["file"]]
        root = write_dump(self.tmp / "rgba8", spec)
        rep = analyze(root)
        self.assertIn("wrong_format", codes(rep))
        self.assertNotIn("file_missing", codes(rep))
        self.assertNotIn("byte_size_mismatch", codes(rep))
        self.assertNotIn("sun2", rep["views"][0]["planes"])
        # control: a conforming row whose file is missing IS read and reported
        spec = make_dump()
        rec = role_record(spec, 80, "main", "sun2")
        del spec["files"][rec["file"]]
        rep = analyze(write_dump(self.tmp / "ctl", spec))
        self.assertIn("file_missing", codes(rep))

    def test_drift_within_view(self):
        spec = make_dump()
        rewrite_row(spec, role_record(spec, 250, "pip", "sun2"), device_frame=999)
        rep = analyze(write_dump(self.tmp / "dev", spec))
        self.assertIn("device_frame_mismatch", codes(rep))
        spec = make_dump()
        rewrite_row(spec, role_record(spec, 250, "pip", "sun2"),
                    taa={**TAA_PIP, "jitter_phase": 0.5})
        rep = analyze(write_dump(self.tmp / "jit", spec))
        self.assertIn("jitter_mismatch", codes(rep))
        spec = make_dump()
        rewrite_row(spec, role_record(spec, 80, "main", "sun1"), render_size=(2559, 1439))
        rep = analyze(write_dump(self.tmp / "size", spec))
        self.assertIn("size_mismatch", codes(rep))
        # other stages may refresh history_reset_pending: never compared
        spec = make_dump()
        rewrite_row(spec, spec["records"][0], history_reset_pending=1)
        rep = analyze(write_dump(self.tmp / "hr", spec))
        self.assertEqual(codes(rep), [])

    def test_unexpected_rows(self):
        spec = make_dump()
        extra = dump_rec(80, "pip", 0, "sun72", "sun0", 8, 8, ca.REQUIRED_FORMAT, TAA_PIP,
                         f"{fnv1a64(b''):016x}")
        spec["lines"].insert(0, extra)
        rep = analyze(write_dump(self.tmp / "xview", spec))
        self.assertIn("unexpected_sun72_record", codes(rep))
        spec = make_dump()
        spec["lines"].append(dump_rec(80, "main", 8, "sun72", "sun3", 8, 8, ca.REQUIRED_FORMAT,
                                      TAA_MAIN, f"{fnv1a64(b''):016x}"))
        rep = analyze(write_dump(self.tmp / "xrole", spec))
        self.assertIn("unexpected_sun72_role", codes(rep))


class TestPlaneIO(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="cascades-test-"))

    def test_fnv_mismatch_truncated_oversize(self):
        spec = make_dump()
        rec = role_record(spec, 80, "main", "sun1")
        rec["fnv1a64"] = "0000000000000000"
        rep = analyze(write_dump(self.tmp / "a", spec))
        self.assertIn("fnv_mismatch", codes(rep))
        spec = make_dump()
        p = write_dump(self.tmp / "b", spec)
        f = p / role_record(spec, 80, "main", "sun2")["file"]
        f.write_bytes(f.read_bytes()[:-4])
        rep = analyze(p)
        self.assertIn("file_truncated", codes(rep))
        spec = make_dump()
        p = write_dump(self.tmp / "c", spec)
        f = p / role_record(spec, 80, "main", "sun2")["file"]
        f.write_bytes(f.read_bytes() + b"\x00\x00\x00\x00")
        rep = analyze(p)
        self.assertIn("file_oversize", codes(rep))

    def test_not_regular_and_outside_dir(self):
        spec = make_dump()
        p = write_dump(self.tmp / "a", spec)
        f = p / role_record(spec, 80, "main", "sun0")["file"]
        f.unlink()
        f.mkdir()
        rep = analyze(p)
        self.assertIn("file_not_regular", codes(rep))
        rec = {"file": "../escape.raw", "byte_size": 3, "fnv1a64": "0" * 16}
        rep2 = ca.Report()
        out = ca.read_plane(p, rec, rep2, "t")
        self.assertIsNone(out)
        self.assertEqual(rep2.failures[0]["code"], "path_outside_dir")


class TestCompare(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="cascades-test-"))

    def test_identical_and_stencil_only(self):
        a = write_dump(self.tmp / "a", make_dump())
        b = write_dump(self.tmp / "b", make_dump())
        rep = ca.analyze_pair(a, b, list(FRAMES), list(PIP), list(SIZE), edges=dict(TINY_EDGES))
        self.assertEqual(codes(rep), [])
        t = rep["compare"]["totals"]
        self.assertEqual((t["coverage_xor_pixels"], t["differing_raw_depth"],
                          t["stencil_only_changes"]), (0, 0, 0))
        spec = make_dump()
        rec = role_record(spec, 80, "main", "sun0")
        data = bytearray(spec["files"][rec["file"]])
        word = struct.unpack_from("<I", data, 0)[0]
        struct.pack_into("<I", data, 0, word | 0x02000000)  # stencil 0 -> 2, depth low-24 equal
        reseed(rec, bytes(data), spec)
        b2 = write_dump(self.tmp / "c", spec)
        rep = ca.analyze_pair(a, b2, list(FRAMES), list(PIP), list(SIZE), edges=dict(TINY_EDGES))
        self.assertEqual(codes(rep), [])
        self.assertEqual(rep["status"], "valid")
        t = rep["compare"]["totals"]
        self.assertEqual(t["stencil_only_changes"], 1)
        self.assertEqual(t["differing_raw_depth"], 0)
        self.assertTrue(any(w["code"] == "stencil_only_changes" for w in rep["warnings"]))

    def test_depth_and_coverage_differences(self):
        a = write_dump(self.tmp / "a", make_dump())
        spec = make_dump()
        rec = role_record(spec, 80, "main", "sun1")
        data = bytearray(spec["files"][rec["file"]])
        word = struct.unpack_from("<I", data, 8)[0]
        struct.pack_into("<I", data, 8, (word & 0xFF000000) | ((word & 0xFFFFFF) ^ 0x00001000))
        reseed(rec, bytes(data), spec)
        b = write_dump(self.tmp / "b", spec)
        rep = ca.analyze_pair(a, b, list(FRAMES), list(PIP), list(SIZE), edges=dict(TINY_EDGES))
        self.assertIn("compare_difference", codes(rep))
        t = rep["compare"]["views"]["f80/main"]["totals"]
        self.assertEqual(t["differing_raw_depth"], 1)
        self.assertEqual(t["max_abs_delta"], 0x1000)
        # coverage difference: flip one nonclear pixel to clear
        spec = make_dump()
        rec = role_record(spec, 250, "main", "sun2")
        data = bytearray(spec["files"][rec["file"]])
        word = struct.unpack_from("<I", data, 4)[0]
        struct.pack_into("<I", data, 4, (word & 0xFF000000) | 0xFFFFFF)
        reseed(rec, bytes(data), spec)
        c = write_dump(self.tmp / "cc", spec)
        rep = ca.analyze_pair(a, c, list(FRAMES), list(PIP), list(SIZE), edges=dict(TINY_EDGES))
        t = rep["compare"]["views"]["f250/main"]["totals"]
        self.assertEqual(t["coverage_xor_pixels"], 1)
        self.assertIn("compare_difference", codes(rep))

    def test_missing_key_and_jitter_mismatch(self):
        a = write_dump(self.tmp / "a", make_dump())
        spec = make_dump()
        spec["lines"] = [r for r in spec["lines"]
                         if not (isinstance(r, dict) and r.get("role") == "sun2"
                                 and r.get("stage") == "sun72")]
        b = write_dump(self.tmp / "b", spec)
        rep = ca.analyze_pair(a, b, list(FRAMES), list(PIP), list(SIZE), edges=dict(TINY_EDGES))
        self.assertIn("compare_missing_key", codes(rep))
        spec = make_dump()
        for r in spec["records"]:
            if r["stage"] == "sun72" and r["play_frame"] == 80 and r["view"] == "main":
                r["taa"] = {**TAA_MAIN, "jitter_px": [0.2, -0.3]}
        b2 = write_dump(self.tmp / "bb", spec)
        rep = ca.analyze_pair(a, b2, list(FRAMES), list(PIP), list(SIZE), edges=dict(TINY_EDGES))
        self.assertIn("compare_jitter_mismatch", codes(rep))

    def test_pair_device_frame_mismatch(self):
        a = write_dump(self.tmp / "a", make_dump())
        spec = make_dump()
        for r in spec["records"]:
            if r["stage"] == "sun72" and r["play_frame"] == 80 and r["view"] == "main":
                r["device_frame"] = 999
        b = write_dump(self.tmp / "b", spec)
        rep = ca.analyze_pair(a, b, list(FRAMES), list(PIP), list(SIZE), edges=dict(TINY_EDGES))
        self.assertIn("compare_device_frame_mismatch", codes(rep))
        self.assertEqual(rep["status"], "invalid")


class TestCli(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="cascades-test-"))

    def test_usage_errors(self):
        self.assertEqual(ca.main(["--dump", "x", "--frames", "80,x"]), 2)
        self.assertEqual(ca.main(["--dump", "x", "--pip", "300"]), 2)
        self.assertEqual(ca.main(["--dump", "x", "--size", "100"]), 2)
        with self.assertRaises(SystemExit) as cm:
            ca.main([])  # --dump required
        self.assertEqual(cm.exception.code, 2)

    def test_pinned_edges_end_to_end(self):
        spec = make_dump(plays=(80,), pip=(), edges=ca.SHADOW_EDGES)
        root = write_dump(self.tmp / "d", spec)
        out = self.tmp / "report.json"
        rc = ca.main(["--dump", str(root), "--frames", "80", "--pip", "",
                      "--size", "2560x1440", "--output", str(out)])
        self.assertEqual(rc, 0)
        rep = json.loads(out.read_text(encoding="utf-8"))
        self.assertEqual(rep["status"], "valid")
        self.assertEqual(rep["inputs"]["shadow_edges"], {"sun0": 2048, "sun1": 2048, "sun2": 1024})
        p = rep["views"][0]["planes"]["sun2"]
        self.assertEqual(p["file"], "f80_main_06_sun72_sun2.raw")
        self.assertEqual(p["pixels"], 1024 * 1024)


class TestBaseline(unittest.TestCase):
    """Grammar checked directly against the pinned R4 baseline manifest (read-only)."""

    def test_baseline_grammar_and_error_rows(self):
        if not os.path.exists(BASELINE):
            self.skipTest("pinned baseline manifest not present")
        rep = ca.Report()
        loaded = ca.load_manifest(Path(BASELINE).parent, [80, 250, 251, 800, 1775], [250, 251], rep)
        self.assertIsNotNone(loaded)
        self.assertEqual(rep.failures, [], [f["detail"] for f in rep.failures])
        dumps, errors = loaded
        self.assertEqual(len(errors), 2)
        for e in errors:
            self.assertEqual({k: e[k] for k in ca.ERROR_KEYS}, error_row(e["play_frame"]))
        self.assertFalse(any(r["stage"] == "sun72" for r in dumps))
        dev, taa = defaultdict(set), defaultdict(set)
        for r in dumps:
            dev[(r["play_frame"], r["view"])].add(r["device_frame"])
            taa[(r["play_frame"], r["view"])].add(json.dumps(r["taa"], sort_keys=True))
            self.assertEqual(r["render_size"], [2560, 1440])
            self.assertEqual(r["display_size"], [2560, 1440])
        self.assertTrue(all(len(v) == 1 for v in dev.values()))
        self.assertTrue(all(len(v) == 1 for v in taa.values()))


if __name__ == "__main__":
    unittest.main()
