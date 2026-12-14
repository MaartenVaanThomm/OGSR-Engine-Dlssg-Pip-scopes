#!/usr/bin/env python3
"""Tests for sun_depth.py using synthetic TEMP fixtures only.

Author: Muse Spark 1.3 (Meta, T3 Code)

Every fixture is generated under the system temporary directory; nothing is
read from or written to the repository. The module-level DIMS table is
patched to tiny edges (no CLI override exists). Run with ``py -3.11 -B``::

    py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting \
        -p "test_sun_depth.py"
"""

import csv
import hashlib
import io
import json
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

import numpy as np

import sun_depth

TINY_DIMS = {0: 4, 1: 4, 2: 2}
WORDS = " ".join(["3f800000"] * 16)
CLEAR = 0xFFFFFF
PLAYS = (80, 250, 251, 800, 1775)
VIEWS = {80: ("main",), 250: ("pip", "main"), 251: ("pip", "main"),
         800: ("main",), 1775: ("main",)}


def depth_pixels(edge, mutations=()):
    pixels = np.full(edge * edge, CLEAR, dtype="<u4")
    pixels[0] = 100
    pixels[1] = 200
    pixels[2] = 300
    pixels[3] = 400
    for index, value in mutations:
        pixels[index] = value
    return pixels


def sun_line(play, view, casc, words=WORDS):
    return (f"12:00:01 ] LEVELSUN {play * 10} {play} {view} {casc} "
            f"7 0 0 0 0 {words}")


def build_world(root, log_mutate=None, native_mutate=None,
                ref_mutate=None, extra_files=(), drop_native=(),
                pins_order=None):
    """Create dump/, ref/, log and pins fixtures; return arg dict for main."""
    dump = root / "live"
    ref = root / "r4dump"
    dump.mkdir()
    ref.mkdir()
    planes = []
    log_lines = []
    order = pins_order or list(sun_depth.EXPECTED)
    for play, view, casc in order:
        edge = TINY_DIMS[casc]
        if ref_mutate and (play, view, casc) in ref_mutate:
            pixels = depth_pixels(edge, ref_mutate[(play, view, casc)])
        else:
            pixels = depth_pixels(edge)
        raw = ref / f"f{play}_{view}_07_sun72_sun{casc}.raw"
        raw.write_bytes(pixels.tobytes())
        planes.append({"play": play, "view": view, "cascade": casc,
                       "info": {"map": str(edge)},
                       "words": WORDS,
                       "rawSHA": hashlib.sha256(pixels.tobytes()).hexdigest()})
    for play, view, casc in sun_depth.EXPECTED:
        words = log_mutate.get((play, view, casc), WORDS) if log_mutate \
            else WORDS
        log_lines.append(sun_line(play, view, casc, words))
    log_path = root / "native_xray.log"
    log_path.write_text("\n".join(log_lines) + "\n", encoding="utf-8")
    for play, views in VIEWS.items():
        fdir = dump / f"f{play}"
        fdir.mkdir()
        for view in views:
            for casc in (0, 1, 2):
                edge = TINY_DIMS[casc]
                if (play, view, casc) in drop_native:
                    continue
                if native_mutate and (play, view, casc) in native_mutate:
                    pixels = depth_pixels(edge,
                                          native_mutate[(play, view, casc)])
                else:
                    pixels = depth_pixels(edge)
                (fdir / f"{view}.sun{casc}.raw").write_bytes(pixels.tobytes())
        for name, content in extra_files:
            if name.startswith(f"f{play}/"):
                (fdir / name[5:]).write_bytes(content)
    pins_path = root / "pins.json"
    pins_path.write_text(json.dumps({"shadowPlanes": planes}),
                         encoding="utf-8")
    route_path = root / "route.csv"
    with route_path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["play_frame", "dev_frame"])
        writer.writerows([[p, p * 10] for p in PLAYS])
    return {"dump": dump, "log": log_path, "route": route_path,
            "reference": ref, "pins": pins_path}


def run_main(args):
    out = args.pop("output")
    argv = ["--dump", str(args["dump"]), "--log", str(args["log"]),
            "--route", str(args["route"]), "--reference", str(args["reference"]),
            "--pins", str(args["pins"]), "--output", str(out)]
    with redirect_stdout(io.StringIO()):
        with mock.patch.dict(sun_depth.DIMS, TINY_DIMS, clear=True):
            code = sun_depth.main(argv)
    return code, json.loads(out.read_text(encoding="utf-8"))


class SunDepthTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def args(self, **over):
        world = build_world(self.root, **over)
        world["output"] = self.root / "report.json"
        return world

    def test_compared_identical(self):
        code, report = run_main(self.args())
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "compared")
        self.assertEqual(report["failures"], [])
        self.assertEqual(len(report["maps"]), 21)
        self.assertTrue(report["depth_equal"])
        self.assertEqual(report["sums"]["both"], 21 * 4)
        self.assertEqual(report["sums"]["exactDepth"], 21 * 4)
        self.assertEqual(report["sums"]["nativeOnly"], 0)
        self.assertEqual(report["sums"]["refOnly"], 0)
        first = report["maps"][0]
        self.assertEqual((first["play"], first["view"], first["cascade"]),
                         (80, "main", 0))
        self.assertEqual(len(first["nativeSHA"]), 64)

    def test_compared_with_differences(self):
        mutate = {(250, "pip", 0): [(0, 102), (1, 300), (2, CLEAR),
                                    (3, 397), (4, 500)]}
        code, report = run_main(self.args(native_mutate=mutate))
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "compared")
        self.assertFalse(report["depth_equal"])
        sums = report["sums"]
        self.assertEqual(
            (sums["nativeOnly"], sums["refOnly"], sums["both"],
             sums["exactDepth"], sums["within4"], sums["nearer"],
             sums["farther"], sums["maxSharedDelta"]),
            (1, 1, 83, 80, 82, 1, 2, 100))

    def test_matrix_mismatch(self):
        bad = " ".join(["3f800001"] + ["3f800000"] * 15)
        code, report = run_main(
            self.args(log_mutate={(800, "main", 1): bad}))
        self.assertEqual(code, 1)
        self.assertEqual(report["status"], "invalid")
        self.assertEqual(report["failures"][0]["code"], "matrix_mismatch")

    def test_missing_native(self):
        code, report = run_main(
            self.args(drop_native=[(251, "main", 2)]))
        self.assertEqual(code, 1)
        self.assertEqual(report["failures"][0]["code"], "native_set_mismatch")

    def test_extra_sun_raw(self):
        code, report = run_main(
            self.args(extra_files=[("f80/main.sun9.raw", b"\x00" * 64)]))
        self.assertEqual(code, 1)
        self.assertEqual(report["failures"][0]["code"], "native_set_mismatch")

    def test_reference_sha(self):
        world = build_world(self.root)
        raw = self.root / "r4dump" / "f80_main_07_sun72_sun0.raw"
        data = bytearray(raw.read_bytes())
        data[0] ^= 0xFF
        raw.write_bytes(bytes(data))
        world["output"] = self.root / "report.json"
        code, report = run_main(world)
        self.assertEqual(code, 1)
        self.assertEqual(report["failures"][0]["code"], "reference_sha")

    def test_dev_mismatch(self):
        world = build_world(self.root)
        lines = (self.root / "native_xray.log").read_text(
            encoding="utf-8").splitlines()
        lines[0] = lines[0].replace("LEVELSUN 800 ", "LEVELSUN 801 ", 1)
        (self.root / "native_xray.log").write_text("\n".join(lines) + "\n",
                                                   encoding="utf-8")
        world["output"] = self.root / "report.json"
        code, report = run_main(world)
        self.assertEqual(code, 1)
        self.assertEqual(report["failures"][0]["code"], "sun_dev_mismatch")

    def test_sequence(self):
        world = build_world(self.root)
        lines = (self.root / "native_xray.log").read_text(
            encoding="utf-8").splitlines()
        lines[0], lines[1] = lines[1], lines[0]
        (self.root / "native_xray.log").write_text("\n".join(lines) + "\n",
                                                   encoding="utf-8")
        world["output"] = self.root / "report.json"
        code, report = run_main(world)
        self.assertEqual(code, 1)
        self.assertEqual(report["failures"][0]["code"], "sun_sequence")

    def test_stencil_nonzero(self):
        world = build_world(self.root)
        raw = self.root / "live" / "f80" / "main.sun0.raw"
        pixels = np.frombuffer(raw.read_bytes(), dtype="<u4").copy()
        pixels[0] = 0x01000000 | 100
        raw.write_bytes(pixels.tobytes())
        world["output"] = self.root / "report.json"
        code, report = run_main(world)
        self.assertEqual(code, 1)
        codes = [f["code"] for f in report["failures"]]
        self.assertIn("stencil_nonzero", codes)

    def test_all_clear_native(self):
        world = build_world(self.root)
        raw = self.root / "live" / "f80" / "main.sun0.raw"
        raw.write_bytes(np.full(16, CLEAR, dtype="<u4").tobytes())
        world["output"] = self.root / "report.json"
        code, report = run_main(world)
        self.assertEqual(code, 1)
        codes = [f["code"] for f in report["failures"]]
        self.assertIn("native_all_clear", codes)

    def test_pins_order(self):
        order = list(sun_depth.EXPECTED)
        order[0], order[1] = order[1], order[0]
        code, report = run_main(self.args(pins_order=order))
        self.assertEqual(code, 1)
        self.assertEqual(report["failures"][0]["code"], "pins_order")

    def test_usage(self):
        with mock.patch.dict(sun_depth.DIMS, TINY_DIMS, clear=True):
            with self.assertRaises(SystemExit) as ctx:
                sun_depth.main([])
        self.assertEqual(ctx.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
