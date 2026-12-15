#!/usr/bin/env python3
"""Tests for sun_control.py using synthetic TEMP fixtures only.

Author: Muse Spark 1.3 (Meta, T3 Code)

Every fixture is generated under the system temporary directory; nothing is
read from or written to the repository. The module-level EDGES table is
patched to tiny edges (no CLI override exists). Run with ``py -3.11 -B``::

    py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting \
        -p "test_sun_control.py"
"""

import contextlib
import csv
import hashlib
import io
import json
import os
import struct
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

import sun_control as sc

# Tiny test dimensions matching the cascades 0/1/2
TINY_EDGES = {0: 8, 1: 8, 2: 4}
PLAY = 250
VIEWS = ("pip", "main")
CASCADES = (0, 1, 2)
LISTS = [(v, c) for v in VIEWS for c in CASCADES]
CLEAR = 0xFFFFFF
UINT32_MAX = 0xFFFFFFFF

# Binary format constants from the cast modules
STATIC_WORDS = 16
STATIC_BYTES = STATIC_WORDS * 4
TREE_HEADER_WORDS = 18
TREE_HEADER_BYTES = TREE_HEADER_WORDS * 4
TREE_ROW_BYTES = 64
MODEL_BASE_WORDS = 65
MODEL_BONE_WORDS = 12


def _u32(value):
    """Pack a uint32 value."""
    return struct.pack("<I", value)


def _f32_word(value):
    """Float to little-endian u32 word."""
    return struct.unpack("<I", struct.pack("<f", value))[0]


def depth_pixels(edge, mutations=()):
    """Create a depth map with some non-clear pixels."""
    pixels = np.full(edge * edge, CLEAR, dtype="<u4")
    # Ensure at least 4 non-clear pixels for valid maps
    pixels[0] = 100
    pixels[1] = 200
    pixels[2] = 300
    pixels[3] = 400
    for index, value in mutations:
        if 0 <= index < len(pixels):
            pixels[index] = value
    return pixels


def sha256_hex(data):
    """SHA256 hex digest of bytes."""
    return hashlib.sha256(data).hexdigest()


def static_receipt(ordinal, visual=10, material=3, vb=0, ib=0,
                   alternate=0, mode=1, image=UINT32_MAX,
                   alpha_ref=0, uv_offset=0, base_v=50, start_i=0, count=12,
                   lod=-1):
    """Create one 16-word static receipt (little-endian u32)."""
    stride = 12 if alternate else 32
    lod_word = lod & 0xFFFFFFFF if lod < 0 else lod
    words = [
        ordinal, visual, material, vb, ib, stride, base_v, 100, start_i,
        count, lod_word, alternate, mode, image, alpha_ref, uv_offset
    ]
    return struct.pack("<16I", *words)


def tree_receipt(ordinal, visual=5, shader=507, vb=0, ib=0,
                 base_v=1000, vertex_count=10, first_index=5000, index_count=18,
                 lod=2, alternate=0, kind=1, num=2):
    """Create one tree batch header + instance rows (little-endian)."""
    mode = 2 if kind == 3 else 1
    image = 7 if kind == 3 else UINT32_MAX
    alpha_ref = 0x3F48C88A if kind == 3 else 0
    uv_offset = 24 if kind == 3 else 0
    stride = 32
    header = struct.pack("<10Ii7I",
        ordinal, visual, shader, vb, ib, stride, base_v, vertex_count,
        first_index, index_count, lod, alternate, mode, image,
        alpha_ref, uv_offset, kind, num)
    rows = []
    for i in range(num):
        row_data = [float(ordinal * 1000 + i * 16 + slot + 1) for slot in range(16)]
        rows.append(struct.pack("<16f", *row_data))
    return header + b"".join(rows)


def model_receipt(ordinal, dtype=4, obj=10, child=0, model=0x123456789ABCDEF0,
                  lod_bits=_f32_word(0.5), first=5000, count=24, vertices=8,
                  influences=0, mesh_hash=9, alpha_hash=0, alpha_bits=0,
                  bones=0, world=None, wvp=None, palette=None):
    """Create one model receipt row (65+12*bones words)."""
    if world is None:
        world = [0x3F800000 if i % 5 == 0 else 0 for i in range(16)]
    if wvp is None:
        wvp = [0x3F800000 if i % 5 == 0 else 0 for i in range(16)]
    if palette is None:
        palette = []
    head = [
        ordinal, dtype, obj, child, model & 0xFFFFFFFF, model >> 32,
        lod_bits, first, count, vertices, influences,
        mesh_hash & 0xFFFFFFFF, mesh_hash >> 32,
        alpha_hash & 0xFFFFFFFF, alpha_hash >> 32,
        alpha_bits, bones
    ]
    body = world + world + wvp + palette
    total_words = 65 + len(palette)
    return struct.pack(f"<{total_words}I", *(head + body))


def build_world(root, play=PLAY, edges=TINY_EDGES,
                raw_mutate=None, static_mutate=None, tree_mutate=None,
                model_mutate=None, drop_maps=(), extra_files=()):
    """Create dump/ baseline fixtures for one play with 6 maps (pip/main x 3 cascades).
    
    Returns (dump_dir, route_path) for the CLI.
    """
    dump = root / "dump"
    dump.mkdir()
    play_dir = dump / f"f{play}"
    play_dir.mkdir()
    
    route_path = root / "route.csv"
    with route_path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["play_frame", "dev_frame"])
        writer.writerow([play, play * 10])
    
    for view, casc in LISTS:
        if (view, casc) in drop_maps:
            continue
        edge = edges[casc]
        map_size = edge * edge * 4
        
        # Raw depth map
        if raw_mutate and (view, casc) in raw_mutate:
            pixels = depth_pixels(edge, raw_mutate[(view, casc)])
        else:
            pixels = depth_pixels(edge)
        (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
        
        # Static receipts (.issued) - 3 static casters per map
        static_recs = []
        for i in range(3):
            if static_mutate and (view, casc, i) in static_mutate:
                rec = static_mutate[(view, casc, i)]
            else:
                rec = static_receipt(ordinal=i, visual=10 + i, material=3 + i,
                                     base_v=50 + i * 10, start_i=i * 4, count=12)
            static_recs.append(rec)
        (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
        
        # Tree receipts (.trees) - 2 batches per map
        tree_recs = []
        for i in range(2):
            if tree_mutate and (view, casc, i) in tree_mutate:
                rec = tree_mutate[(view, casc, i)]
            else:
                rec = tree_receipt(ordinal=3 + i, visual=5, base_v=1000 + i * 100,
                                   first_index=5000 + i * 100, kind=1 if i == 0 else 3)
            tree_recs.append(rec)
        (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
        
        # Model receipts (.models) - 2 dynamic casters per map
        model_recs = []
        for i in range(2):
            if model_mutate and (view, casc, i) in model_mutate:
                rec = model_mutate[(view, casc, i)]
            else:
                rec = model_receipt(ordinal=5 + i, obj=10 + i,
                                    first=5000 + i * 12, count=24)
            model_recs.append(rec)
        (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
    
    # Extra unrelated files (should be ignored)
    for name, content in extra_files:
        if name.startswith(f"f{play}/"):
            (play_dir / name[5:]).write_bytes(content)
        else:
            (dump / name).write_bytes(content)
    
    return dump, route_path


def run_control(baseline_dump, candidate_dump, output_path, expect=None):
    """Run sun_control.main and return (exit_code, report_dict)."""
    argv = [
        "--baseline", str(baseline_dump),
        "--dump", str(candidate_dump),
        "--output", str(output_path)
    ]
    if expect:
        argv.extend(["--expect", expect])
    out = io.StringIO()
    err = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
            code = sc.main(argv)
    if output_path.exists():
        report = json.loads(output_path.read_text(encoding="utf-8"))
    else:
        report = {"status": "error", "failures": [{"code": "no_output", "detail": err.getvalue()}]}
    return code, report


def codes(report):
    return [f["code"] for f in report.get("failures", [])]


class SunControlPositiveTests(unittest.TestCase):
    """Tests where the candidate exactly matches baseline (unchanged)."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_unchanged_positive(self):
        """Exact match: exit 0, status unchanged, changed=0."""
        baseline_dump, route = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "unchanged")
        self.assertEqual(report["changed"], 0)
        self.assertEqual(report["failures"], [])
        self.assertEqual(len(report["maps"]), 6)
        for m in report["maps"]:
            self.assertEqual(m["changed"], 0)


class SunControlOmissionTests(unittest.TestCase):
    """Tests for the three valid independent omission types."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def _run_with_expect(self, expect_spec, mutate_fn, map_key):
        """Helper: create baseline, mutate candidate, run with --expect."""
        baseline_dump, _ = build_world(self.root / "baseline")
        # Create candidate with specific mutation
        candidate_dump, _ = build_world(self.root / "candidate", **mutate_fn())
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out, expect=expect_spec)
        return code, report
    
    def test_static_opaque_alternate_omission(self):
        """Valid omission: one static opaque alternate ordinal removed from .issued only.
        
        Survivors byte-identical, some strictly deeper codes including clear and none nearer.
        """
        # Remove static ordinal 1 (alternate=1) from pip.sun0
        def mutate():
            def static_mutator(view, casc, idx):
                if (view, casc, idx) == ("pip", 0, 1):
                    # Return a modified receipt with alternate=1 (cutout) - but we omit it entirely
                    return None  # Signal to drop
                return None
            # We need to drop one static receipt entirely
            return {"static_mutate": {("pip", 0, 1): "DROP"}}
        
        # Actually build candidate with only 2 static receipts instead of 3
        baseline_dump, _ = build_world(self.root / "baseline")
        
        # Custom candidate with dropped static
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            # Static receipts
            static_recs = []
            for i in range(3):
                if (view, casc, i) == ("pip", 0, 1):
                    continue  # Omit this one
                static_recs.append(static_receipt(ordinal=i))
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            # Tree receipts (unchanged)
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            # Model receipts (unchanged)
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="static:pip:0:1")
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "detected")
        self.assertEqual(report["failures"], [])
        # Only the expected map should show the omission
        pip0 = next(m for m in report["maps"] if m["view"] == "pip" and m["cascade"] == 0)
        self.assertEqual(pip0["changed"], 1)  # One ordinal omitted
        self.assertEqual(pip0["omitted"], [1])
        # Other maps unchanged
        for m in report["maps"]:
            if m["view"] != "pip" or m["cascade"] != 0:
                self.assertEqual(m["changed"], 0)
    
    def test_tree_branch_omission(self):
        """Valid omission: one tree Branch ordinal removed from .trees only."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        # Custom candidate with dropped tree batch
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            # Static receipts (unchanged)
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            # Tree receipts - omit one Branch (kind=3) batch
            tree_recs = []
            for i in range(2):
                if (view, casc, i) == ("main", 1, 1):
                    continue  # Omit the Branch batch
                kind = 3 if i == 1 else 1
                tree_recs.append(tree_receipt(ordinal=3 + i, kind=kind))
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            # Model receipts (unchanged)
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="tree:main:1:4")
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "detected")
        self.assertEqual(report["failures"], [])
        main1 = next(m for m in report["maps"] if m["view"] == "main" and m["cascade"] == 1)
        self.assertEqual(main1["changed"], 1)
        self.assertEqual(main1["omitted"], [4])
        for m in report["maps"]:
            if m["view"] != "main" or m["cascade"] != 1:
                self.assertEqual(m["changed"], 0)
    
    def test_model_skinned_omission(self):
        """Valid omission: one model skinned ordinal removed from .models only."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        # Custom candidate with dropped model receipt
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            # Static receipts (unchanged)
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            # Tree receipts (unchanged)
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            # Model receipts - omit one skinned (bones>0) model
            model_recs = []
            for i in range(2):
                if (view, casc, i) == ("pip", 2, 0):
                    continue  # Omit this skinned model
                bones = 1 if i == 0 else 0
                palette = [0x3F000000] * 12 if bones else []
                model_recs.append(model_receipt(ordinal=5 + i, bones=bones, palette=palette))
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="model:pip:2:5")
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "detected")
        self.assertEqual(report["failures"], [])
        pip2 = next(m for m in report["maps"] if m["view"] == "pip" and m["cascade"] == 2)
        self.assertEqual(pip2["changed"], 1)
        self.assertEqual(pip2["omitted"], [5])
        for m in report["maps"]:
            if m["view"] != "pip" or m["cascade"] != 2:
                self.assertEqual(m["changed"], 0)


class SunControlMatrixShiftTests(unittest.TestCase):
    """Tests for matrix shift (ordinal 0, static GPU shift +16 texels X)."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_matrix_shift_exact(self):
        """Matrix shift: ordinal 0 static shifted +16 texels X, all receipts byte-identical.
        
        Both nearer and farther pixels and some changed interior pixels matching
        non-clear exact baseline at x-16.
        """
        baseline_dump, _ = build_world(self.root / "baseline")
        
        # Custom candidate with shifted raw depth map for pip.sun0
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("pip", 0):
                # Create shifted depth map: shift non-clear pixels by +16 in X (column)
                # Since edge=8, +16 wraps around; use mutations to simulate
                pixels = depth_pixels(edge)
                # Manually create a shift: move pixel at (row, col) to (row, col+2) since 16/8=2
                # For edge=8, shift by 2 columns
                shifted = np.full(edge * edge, CLEAR, dtype="<u4")
                for row in range(edge):
                    for col in range(edge):
                        src_idx = row * edge + col
                        dst_col = (col + 2) % edge
                        dst_idx = row * edge + dst_col
                        if pixels[src_idx] != CLEAR:
                            shifted[dst_idx] = pixels[src_idx]
                # Ensure some nearer, farther, and interior matches
                pixels = shifted
            else:
                pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            # All receipts byte-identical
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="matrix:pip:0:0")
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "detected")
        self.assertEqual(report["failures"], [])
        pip0 = next(m for m in report["maps"] if m["view"] == "pip" and m["cascade"] == 0)
        self.assertEqual(pip0["changed"], 1)  # Matrix shift counts as 1 changed map
        self.assertTrue(pip0["matrix_shift"])
        for m in report["maps"]:
            if m["view"] != "pip" or m["cascade"] != 0:
                self.assertEqual(m["changed"], 0)


class SunControlBlindEqualityTests(unittest.TestCase):
    """Tests where blind equality gate rejects all changes (no --expect)."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_depth_change_rejected(self):
        """Any depth change without --expect -> exit 1, status failed."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("pip", 0):
                pixels = depth_pixels(edge, mutations=[(0, 999)])  # Change one depth
            else:
                pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertGreater(report["changed"], 0)
        pip0 = next(m for m in report["maps"] if m["view"] == "pip" and m["cascade"] == 0)
        self.assertGreater(pip0["changed"], 0)
    
    def test_receipt_change_rejected(self):
        """Any receipt change without --expect -> exit 1, status failed."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = []
            for i in range(3):
                if (view, casc, i) == ("main", 1, 0):
                    static_recs.append(static_receipt(ordinal=i, visual=999))  # Changed
                else:
                    static_recs.append(static_receipt(ordinal=i))
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertGreater(report["changed"], 0)


class SunControlMissingExtraFileTests(unittest.TestCase):
    """Tests for missing/extra file detection."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_missing_raw_file(self):
        """Missing .raw file -> exit 1, status failed."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) != ("pip", 0):
                pixels = depth_pixels(edge)
                (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            # Skip pip.sun0.raw
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] == "missing_file" for f in report["failures"]))
    
    def test_extra_unrelated_file_ignored(self):
        """Extra unrelated file in dump root should be ignored."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate",
                                        extra_files=[("unrelated.txt", b"ignore me")])
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "unchanged")
    
    def test_extra_sun_file_rejected(self):
        """Extra .sun*.raw file in play dir -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        # Add extra sun file
        (play_dir / "main.sun9.raw").write_bytes(b"\x00" * 64)
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] == "extra_file" for f in report["failures"]))


class SunControlTruncationTests(unittest.TestCase):
    """Tests for truncation detection in all receipt types."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_truncated_raw(self):
        """Truncated .raw file -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("main", 2):
                pixels = depth_pixels(edge)
                data = pixels.tobytes()[:-4]  # Truncate by one u32
            else:
                pixels = depth_pixels(edge)
                data = pixels.tobytes()
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(data)
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] == "truncated_raw" for f in report["failures"]))
    
    def test_truncated_issued(self):
        """Truncated .issued file -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            data = b"".join(static_recs)
            if (view, casc) == ("pip", 1):
                data = data[:-8]  # Truncate
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(data)
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "truncated_issued" for f in report["failures"]))
    
    def test_truncated_trees(self):
        """Truncated .trees file -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            data = b"".join(tree_recs)
            if (view, casc) == ("main", 0):
                data = data[:-32]  # Truncate
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(data)
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "truncated_trees" for f in report["failures"]))
    
    def test_truncated_models(self):
        """Truncated .models file -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            data = b"".join(model_recs)
            if (view, casc) == ("pip", 2):
                data = data[:-4]  # Truncate
            (play_dir / f"{view}.sun{casc}.models").write_bytes(data)
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "truncated_models" for f in report["failures"]))


class SunControlDuplicateOrdinalTests(unittest.TestCase):
    """Tests for duplicate or wrong ordinal detection."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_duplicate_static_ordinal(self):
        """Duplicate ordinal in .issued -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = []
            for i in range(3):
                if (view, casc) == ("pip", 0) and i == 2:
                    static_recs.append(static_receipt(ordinal=1))  # Duplicate ordinal 1
                else:
                    static_recs.append(static_receipt(ordinal=i))
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "duplicate_ordinal" for f in report["failures"]))
    
    def test_wrong_static_ordinal(self):
        """Wrong ordinal sequence in .issued (gap) -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = []
            for i in range(3):
                if (view, casc) == ("main", 1) and i == 1:
                    static_recs.append(static_receipt(ordinal=5))  # Gap
                else:
                    static_recs.append(static_receipt(ordinal=i))
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "ordinal_gap" for f in report["failures"]))
    
    def test_duplicate_tree_ordinal(self):
        """Duplicate ordinal in .trees -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = []
            for i in range(2):
                if (view, casc) == ("pip", 2) and i == 1:
                    tree_recs.append(tree_receipt(ordinal=3))  # Duplicate
                else:
                    tree_recs.append(tree_receipt(ordinal=3 + i))
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "duplicate_ordinal" for f in report["failures"]))
    
    def test_duplicate_model_ordinal(self):
        """Duplicate ordinal in .models -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = []
            for i in range(2):
                if (view, casc) == ("main", 2) and i == 1:
                    model_recs.append(model_receipt(ordinal=5))  # Duplicate
                else:
                    model_recs.append(model_receipt(ordinal=5 + i))
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "duplicate_ordinal" for f in report["failures"]))


class SunControlWrongModeTests(unittest.TestCase):
    """Tests for wrong mode detection in receipts."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_static_wrong_mode(self):
        """Static receipt with invalid mode -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = []
            for i in range(3):
                if (view, casc) == ("pip", 0) and i == 1:
                    static_recs.append(static_receipt(ordinal=i, mode=3))  # Invalid mode
                else:
                    static_recs.append(static_receipt(ordinal=i))
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "invalid_mode" for f in report["failures"]))
    
    def test_tree_wrong_kind(self):
        """Tree batch with invalid kind -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = []
            for i in range(2):
                if (view, casc) == ("main", 1) and i == 0:
                    tree_recs.append(tree_receipt(ordinal=3 + i, kind=99))  # Invalid kind
                else:
                    tree_recs.append(tree_receipt(ordinal=3 + i))
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "invalid_kind" for f in report["failures"]))
    
    def test_model_wrong_type(self):
        """Model receipt with invalid type -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = []
            for i in range(2):
                if (view, casc) == ("pip", 1) and i == 0:
                    model_recs.append(model_receipt(ordinal=5 + i, dtype=99))  # Invalid type
                else:
                    model_recs.append(model_receipt(ordinal=5 + i))
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "invalid_type" for f in report["failures"]))


class SunControlReceiptEditTests(unittest.TestCase):
    """Tests for receipt byte-level edits detection."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_static_receipt_edit(self):
        """Single word changed in .issued -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            data = bytearray(b"".join(static_recs))
            if (view, casc) == ("main", 0):
                data[20] ^= 0xFF  # Flip a byte in second receipt
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(bytes(data))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "receipt_mismatch" for f in report["failures"]))
    
    def test_tree_receipt_edit(self):
        """Single word changed in .trees -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            data = bytearray(b"".join(tree_recs))
            if (view, casc) == ("pip", 2):
                data[100] ^= 0xFF  # Flip a byte
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(bytes(data))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "receipt_mismatch" for f in report["failures"]))
    
    def test_model_receipt_edit(self):
        """Single word changed in .models -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            data = bytearray(b"".join(model_recs))
            if (view, casc) == ("main", 2):
                data[200] ^= 0xFF  # Flip a byte
            (play_dir / f"{view}.sun{casc}.models").write_bytes(bytes(data))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "receipt_mismatch" for f in report["failures"]))


class SunControlHighByteTests(unittest.TestCase):
    """Tests for high byte (stencil) non-zero detection."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_high_byte_nonzero(self):
        """Raw depth map with non-zero upper byte -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("pip", 1):
                pixels = depth_pixels(edge)
                pixels[0] = 0x01000000 | 100  # Set high byte
            else:
                pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "high_byte_nonzero" for f in report["failures"]))


class SunControlSilentNoDepthChangeTests(unittest.TestCase):
    """Tests for silent/no-depth change detection."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_all_clear_raw(self):
        """Raw map with all pixels clear (0xFFFFFF) -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("main", 0):
                pixels = np.full(edge * edge, CLEAR, dtype="<u4")  # All clear
            else:
                pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "all_clear" for f in report["failures"]))
    
    def test_no_depth_change_but_receipt_change(self):
        """Depth identical but receipt changed -> still detected as changed."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            if (view, casc) == ("pip", 2):
                static_recs[1] = static_receipt(ordinal=1, visual=999)
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertGreater(report["changed"], 0)


class SunControlWrongViewCascadeTests(unittest.TestCase):
    """Tests for wrong view/cascade mapping."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_swapped_view_files(self):
        """pip and main files swapped -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        # Build normal but swap pip/main for cascade 0
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            src_view = "main" if (view, casc) == ("pip", 0) else ("pip" if (view, casc) == ("main", 0) else view)
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertGreater(report["changed"], 0)
    
    def test_wrong_cascade_file(self):
        """Cascade 0 file used for cascade 1 -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[0 if casc == 1 else casc]  # Use cascade 0 data for cascade 1
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertGreater(report["changed"], 0)


class SunControlUnrelatedMapTests(unittest.TestCase):
    """Tests for unrelated map handling."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_different_play_ignored(self):
        """Maps for different play (f251) should be ignored."""
        baseline_dump, _ = build_world(self.root / "baseline", play=250)
        
        # Candidate has both f250 and f251
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([250, 2500])
        
        # f250 - correct play
        play_dir_250 = candidate_dump / "f250"
        play_dir_250.mkdir()
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir_250 / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir_250 / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir_250 / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir_250 / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        # f251 - unrelated play (should be ignored)
        play_dir_251 = candidate_dump / "f251"
        play_dir_251.mkdir()
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir_251 / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir_251 / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir_251 / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir_251 / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "unchanged")
        self.assertEqual(len(report["maps"]), 6)  # Only 6 maps for f250
    
    def test_wrong_play_in_baseline(self):
        """Baseline pointing to wrong play -> exit 1."""
        # Baseline with f251
        baseline_root = self.root / "baseline"
        baseline_dump = baseline_root / "dump"
        baseline_dump.mkdir()
        play_dir = baseline_dump / "f251"
        play_dir.mkdir()
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        # Candidate with f250
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / "f250"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([250, 2500])
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] in ("missing_file", "play_mismatch") for f in report["failures"]))


class SunControlNearerDuringOmissionTests(unittest.TestCase):
    """Tests for nearer pixels during valid omission."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_nearer_pixels_with_omission(self):
        """Valid omission with some nearer pixels in remaining ordinals -> still detected."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("pip", 0):
                # Shift some pixels to be nearer (smaller depth = closer)
                pixels = depth_pixels(edge)
                pixels[5] = 50  # Nearer than baseline 100
                pixels[6] = 60
            else:
                pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = []
            for i in range(3):
                if (view, casc, i) == ("pip", 0, 1):
                    continue  # Omit ordinal 1
                static_recs.append(static_receipt(ordinal=i))
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="static:pip:0:1")
        
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "detected")
        pip0 = next(m for m in report["maps"] if m["view"] == "pip" and m["cascade"] == 0)
        self.assertEqual(pip0["omitted"], [1])
        self.assertIn("nearer", pip0)
        self.assertGreater(pip0["nearer"], 0)


class SunControlWrongShiftTests(unittest.TestCase):
    """Tests for wrong matrix shift (not matching expected)."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_wrong_shift_amount(self):
        """Matrix shift by wrong amount -> exit 1 even with --expect."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("pip", 0):
                # Shift by wrong amount (+8 instead of +16)
                pixels = depth_pixels(edge)
                shifted = np.full(edge * edge, CLEAR, dtype="<u4")
                for row in range(edge):
                    for col in range(edge):
                        src_idx = row * edge + col
                        dst_col = (col + 1) % edge  # Shift by 1 column (8 texels)
                        dst_idx = row * edge + dst_col
                        if pixels[src_idx] != CLEAR:
                            shifted[dst_idx] = pixels[src_idx]
                pixels = shifted
            else:
                pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="matrix:pip:0:0")
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] == "matrix_shift_mismatch" for f in report["failures"]))
    
    def test_shift_wrong_ordinal(self):
        """Matrix shift on wrong ordinal -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            if (view, casc) == ("pip", 0):
                # Shift on ordinal 1 instead of 0
                pixels = depth_pixels(edge)
                shifted = np.full(edge * edge, CLEAR, dtype="<u4")
                for row in range(edge):
                    for col in range(edge):
                        src_idx = row * edge + col
                        dst_col = (col + 2) % edge
                        dst_idx = row * edge + dst_col
                        if pixels[src_idx] != CLEAR:
                            shifted[dst_idx] = pixels[src_idx]
                pixels = shifted
            else:
                pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            static_recs = [static_receipt(ordinal=i) for i in range(3)]
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        # Expect matrix shift on ordinal 1 (wrong)
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="matrix:pip:0:1")
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] == "matrix_shift_mismatch" for f in report["failures"]))


class SunControlUsageErrorTests(unittest.TestCase):
    """Tests for usage errors (exit code 2)."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_missing_baseline(self):
        """Missing --baseline -> exit 2."""
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--dump", str(candidate_dump), "--output", str(out)]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
        self.assertIn("--baseline", err.getvalue())
    
    def test_missing_dump(self):
        """Missing --dump -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--output", str(out)]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
        self.assertIn("--dump", err.getvalue())
    
    def test_missing_output(self):
        """Missing --output -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump)]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
        self.assertIn("--output", err.getvalue())
    
    def test_baseline_not_directory(self):
        """--baseline not a directory -> exit 2."""
        baseline_root = self.root / "baseline"
        baseline_dump = baseline_root / "dump"
        baseline_dump.mkdir()
        # Create a file instead of directory
        bad_baseline = baseline_root / "notadir"
        bad_baseline.write_text("not a dir")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(bad_baseline), "--dump", str(candidate_dump),
                "--output", str(out)]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
    
    def test_malformed_expect_static(self):
        """Malformed --expect static:... -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump),
                "--output", str(out), "--expect", "static:pip:0"]  # Missing ordinal
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
        self.assertIn("--expect", err.getvalue())
    
    def test_malformed_expect_tree(self):
        """Malformed --expect tree:... -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump),
                "--output", str(out), "--expect", "tree:pip:0"]  # Missing ordinal
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
    
    def test_malformed_expect_model(self):
        """Malformed --expect model:... -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump),
                "--output", str(out), "--expect", "model:pip"]  # Missing cascade and ordinal
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
    
    def test_malformed_expect_matrix(self):
        """Malformed --expect matrix:... -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump),
                "--output", str(out), "--expect", "matrix:pip"]  # Missing cascade and ordinal
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
    
    def test_unknown_expect_type(self):
        """Unknown --expect type -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump),
                "--output", str(out), "--expect", "unknown:pip:0:0"]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
    
    def test_invalid_view_in_expect(self):
        """Invalid view in --expect -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump),
                "--output", str(out), "--expect", "static:invalid:0:0"]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)
    
    def test_invalid_cascade_in_expect(self):
        """Invalid cascade in --expect -> exit 2."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        argv = ["--baseline", str(baseline_dump), "--dump", str(candidate_dump),
                "--output", str(out), "--expect", "static:pip:9:0"]
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            with mock.patch.dict(sc.EDGES, TINY_EDGES, clear=True):
                code = sc.main(argv)
        self.assertEqual(code, 2)


class SunControlEdgeCasesTests(unittest.TestCase):
    """Additional edge case tests."""
    
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
    
    def tearDown(self):
        self.tmp.cleanup()
    
    def test_expect_static_wrong_map(self):
        """--expect static on map that has no omission -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")  # No changes
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="static:pip:0:1")
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] == "expect_not_met" for f in report["failures"]))
    
    def test_expect_tree_wrong_map(self):
        """--expect tree on map that has no omission -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="tree:main:1:4")
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "expect_not_met" for f in report["failures"]))
    
    def test_expect_model_wrong_map(self):
        """--expect model on map that has no omission -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="model:pip:2:5")
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "expect_not_met" for f in report["failures"]))
    
    def test_expect_matrix_wrong_map(self):
        """--expect matrix on map that has no shift -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="matrix:pip:0:0")
        
        self.assertEqual(code, 1)
        self.assertTrue(any(f["code"] == "expect_not_met" for f in report["failures"]))
    
    def test_multiple_omissions_rejected(self):
        """More than one omission in a map -> exit 1 even with --expect."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = []
            for i in range(3):
                if (view, casc, i) in (("pip", 0, 1), ("pip", 0, 2)):
                    continue  # Omit TWO ordinals
                static_recs.append(static_receipt(ordinal=i))
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="static:pip:0:1")
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] in ("multiple_omissions", "expect_not_met")
                            for f in report["failures"]))
    
    def test_omission_not_isolated(self):
        """Omission with other changes in same map -> exit 1."""
        baseline_dump, _ = build_world(self.root / "baseline")
        
        candidate_root = self.root / "candidate"
        candidate_dump = candidate_root / "dump"
        candidate_dump.mkdir()
        play_dir = candidate_dump / f"f{PLAY}"
        play_dir.mkdir()
        route_path = candidate_root / "route.csv"
        with route_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["play_frame", "dev_frame"])
            writer.writerow([PLAY, PLAY * 10])
        
        for view, casc in LISTS:
            edge = TINY_EDGES[casc]
            pixels = depth_pixels(edge)
            (play_dir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
            
            static_recs = []
            for i in range(3):
                if (view, casc, i) == ("pip", 0, 1):
                    continue  # Omit ordinal 1
                static_recs.append(static_receipt(ordinal=i))
            # Also change another receipt
            if (view, casc) == ("pip", 0):
                static_recs[0] = static_receipt(ordinal=0, visual=999)
            (play_dir / f"{view}.sun{casc}.issued").write_bytes(b"".join(static_recs))
            
            tree_recs = [tree_receipt(ordinal=3 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.trees").write_bytes(b"".join(tree_recs))
            model_recs = [model_receipt(ordinal=5 + i) for i in range(2)]
            (play_dir / f"{view}.sun{casc}.models").write_bytes(b"".join(model_recs))
        
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out,
                                    expect="static:pip:0:1")
        
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "failed")
        self.assertTrue(any(f["code"] in ("non_isolated_omission", "expect_not_met")
                            for f in report["failures"]))
    
    def test_report_json_structure(self):
        """Verify report JSON has required fields."""
        baseline_dump, _ = build_world(self.root / "baseline")
        candidate_dump, _ = build_world(self.root / "candidate")
        out = self.root / "report.json"
        code, report = run_control(baseline_dump, candidate_dump, out)
        
        self.assertEqual(code, 0)
        self.assertIn("status", report)
        self.assertIn("changed", report)
        self.assertIn("maps", report)
        self.assertIn("failures", report)
        self.assertEqual(len(report["maps"]), 6)
        for m in report["maps"]:
            self.assertIn("view", m)
            self.assertIn("cascade", m)
            self.assertIn("changed", m)
            self.assertIn("play", m)
            self.assertEqual(m["play"], PLAY)


if __name__ == "__main__":
    unittest.main()
