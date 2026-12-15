#!/usr/bin/env python3
"""Synthetic CPU tests for highlights.py. No private data, paths or dumps
are copied or named here; every fixture is generated in a temp directory.

Author: Flint 1.1 (OpenRouter; T3 Code)

Run with:
  py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_highlights.py"
"""
from __future__ import annotations

import copy
import json
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import highlights

STAGES = highlights.STAGES
VIEWS = highlights.VIEWS
W, H = 2, 1
PIX = W * H
PLAY = 250

FROZEN = {
    "size": [W, H],
    "witnesses": [
        {"play": PLAY, "view": "main", "x": 0, "y": 0, "channel": 0,
         "expected": [1.25, 1.25, 1.25, 1.25]},
        {"play": PLAY, "view": "pip", "x": 1, "y": 0, "channel": 0,
         "expected": [1.5, 1.5, 1.5, 1.5]},
    ],
}


def default_stage_pixels(clamp_pip=False):
    """{(view, stage): [pixel0, pixel1]} with half-representable floats."""
    main_pixel = (1.25, 1.25, 1.25, 1.25)
    pip_pixel = (1.0, 1.0, 1.0, 1.0) if clamp_pip else (1.5, 1.5, 1.5, 1.5)
    zeros = (0.0, 0.0, 0.0, 0.0)
    pixels = {}
    for view in VIEWS:
        for stage in STAGES:
            pixels[(view, stage)] = [main_pixel, zeros] if view == "main" else [zeros, pip_pixel]
    return pixels


def default_display_pixels():
    white = (255, 255, 255, 255)
    return {view: [white, white] for view in VIEWS}


def plane_bytes(fmt, pixel_values):
    data = bytearray()
    for pixel in pixel_values:
        data += struct.pack(fmt, *pixel)
    return bytes(data)


def build_dump(root, stage_pixels, display_pixels, plays=(PLAY,)):
    """Write the synthetic dump: f<play>/<view>.<stage>.raw (RGBA16F) and
    f<play>/<view>.color.raw (RGBA8)."""
    for play in plays:
        frame = Path(root) / ("f" + str(play))
        frame.mkdir(parents=True, exist_ok=True)
        for view in VIEWS:
            for stage in STAGES:
                path = frame / f"{view}.{stage}.raw"
                path.write_bytes(plane_bytes("<4e", stage_pixels[(view, stage)]))
            path = frame / f"{view}.color.raw"
            path.write_bytes(plane_bytes("<4B", display_pixels[view]))


def run_cli(dump, witnesses, output=None):
    args = ["--dump", str(dump), "--witnesses", str(witnesses)]
    if output is not None:
        args += ["--output", str(output)]
    return highlights.main(args)


class HighlightsTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.base = Path(self._tmp.name)
        self.addCleanup(self._tmp.cleanup)
        self.dump = self.base / "dump"
        self.witnesses = self.base / "witnesses.json"
        self.output = self.base / "report.json"

    def write_witnesses(self, spec):
        self.witnesses.write_text(json.dumps(spec) + "\n", encoding="utf-8")

    def build_default_dump(self, stage_pixels=None, display_pixels=None, plays=(PLAY,)):
        if stage_pixels is None:
            stage_pixels = default_stage_pixels()
        if display_pixels is None:
            display_pixels = default_display_pixels()
        build_dump(self.dump, stage_pixels, display_pixels, plays)

    def test_valid_frozen_input(self):
        self.build_default_dump()
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 0)
        report = json.loads(self.output.read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "valid")
        self.assertEqual(report["failures"], [])
        self.assertEqual(report["witness_count"], 2)
        self.assertFalse(report["parity_claimed"])
        self.assertIn("Witness-only", report["note"])

    def test_same_coordinate_different_play_allowed(self):
        spec = {"size": [W, H], "witnesses": copy.deepcopy(FROZEN["witnesses"]) + [
            {"play": 251, "view": "main", "x": 0, "y": 0, "channel": 0,
             "expected": [1.25, 1.25, 1.25, 1.25]},
            {"play": 251, "view": "pip", "x": 1, "y": 0, "channel": 0,
             "expected": [1.5, 1.5, 1.5, 1.5]},
        ]}
        self.build_default_dump(plays=(PLAY, 251))
        self.write_witnesses(spec)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 0)

    def test_frozen_input_with_clamped_pip_stage(self):
        stage_pixels = default_stage_pixels(clamp_pip=True)
        self.build_default_dump(stage_pixels)
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 1)
        report = json.loads(self.output.read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "failed")
        codes = [f["code"] for f in report["failures"]]
        self.assertEqual(codes, ["stage_value_mismatch"] * len(STAGES))
        by_view = {o["view"]: o for o in report["observations"]}
        for stage in by_view["main"]["stages"]:
            self.assertTrue(stage["bits_match"])
            self.assertTrue(stage["above_one"])
        for stage in by_view["pip"]["stages"]:
            self.assertFalse(stage["bits_match"])
            self.assertFalse(stage["above_one"])
            self.assertEqual(stage["actual"], 1.0)
            self.assertEqual(stage["expected"], 1.5)
        for obs in report["observations"]:
            self.assertTrue(obs["display"]["ok"])

    def test_display_selected_component(self):
        display_pixels = default_display_pixels()
        display_pixels["main"][0] = (254, 255, 255, 255)
        self.build_default_dump(display_pixels=display_pixels)
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 1)
        report = json.loads(self.output.read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "failed")
        self.assertEqual([f["code"] for f in report["failures"]],
                         ["display_component_not_255"])

    def test_unselected_pixel_is_not_read(self):
        self.build_default_dump()
        path = self.dump / "f250" / "main.lit.raw"
        data = bytearray(path.read_bytes())
        data[8:16] = struct.pack("<4H", 0x7E00, 0x7E00, 0x7E00, 0x7E00)
        path.write_bytes(bytes(data))
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 0)

    def test_invalid_spec_mutations(self):
        base = {"size": [W, H], "witnesses": copy.deepcopy(FROZEN["witnesses"])}
        mutations = [
            ("duplicate coordinate/channel",
             lambda s: s["witnesses"].append(dict(s["witnesses"][0]))),
            ("missing pip view", lambda s: s.__setitem__("witnesses", s["witnesses"][:1])),
            ("x out of bounds", lambda s: s["witnesses"][0].__setitem__("x", 5)),
            ("y out of bounds", lambda s: s["witnesses"][0].__setitem__("y", 1)),
            ("invalid size", lambda s: s.__setitem__("size", [2])),
            ("expected not > 1", lambda s: s["witnesses"][0]["expected"].__setitem__(0, 1.0)),
            ("channel out of range", lambda s: s["witnesses"][0].__setitem__("channel", 3)),
            ("x not an int", lambda s: s["witnesses"][0].__setitem__("x", "0")),
            ("unknown witness key", lambda s: s["witnesses"][0].__setitem__("extra", 1)),
            ("non-finite expected", lambda s: s["witnesses"][0]["expected"].__setitem__(0, float("nan"))),
            ("expected below half precision", lambda s: s["witnesses"][0]["expected"].__setitem__(0, 1.00001)),
            ("expected out of half range", lambda s: s["witnesses"][0]["expected"].__setitem__(0, 10 ** 400)),
        ]
        for name, mutate in mutations:
            with self.subTest(name):
                spec = copy.deepcopy(base)
                mutate(spec)
                self.write_witnesses(spec)
                code = run_cli(self.dump, self.witnesses, self.output)
                self.assertEqual(code, 2)

    def test_nonfinite_json_literal_rejected(self):
        text = ('{"size":[2,1],"witnesses":[{"play":250,"view":"main","x":0,'
                '"y":0,"channel":0,"expected":[NaN,1.25,1.25,1.25]},'
                '{"play":250,"view":"pip","x":1,"y":0,"channel":0,'
                '"expected":[1.5,1.5,1.5,1.5]}]}')
        self.witnesses.write_text(text, encoding="utf-8")
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 2)

    def test_wrong_file_length_rejected(self):
        self.build_default_dump()
        path = self.dump / "f250" / "main.lit.raw"
        path.write_bytes(path.read_bytes()[:-1])
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 2)

    def test_missing_dump_file_rejected(self):
        self.build_default_dump()
        (self.dump / "f250" / "main.lit.raw").unlink()
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 2)

    def test_dump_file_replaced_by_directory_rejected(self):
        self.build_default_dump()
        path = self.dump / "f250" / "main.lit.raw"
        path.unlink()
        path.mkdir()
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, self.output)
        self.assertEqual(code, 2)

    def test_output_alias_rejected(self):
        self.write_witnesses(FROZEN)
        code = run_cli(self.dump, self.witnesses, output=self.witnesses)
        self.assertEqual(code, 2)

    def test_output_hardlink_alias_rejected(self):
        self.build_default_dump()
        self.write_witnesses(FROZEN)
        link = self.base / "report_link.json"
        os.link(self.witnesses, link)
        code = run_cli(self.dump, self.witnesses, output=link)
        self.assertEqual(code, 2)


if __name__ == "__main__":
    unittest.main()
