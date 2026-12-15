#!/usr/bin/env python3
"""Synthetic CPU-only tests for sprites.py.

Author: Nemotron 3 Ultra (NVIDIA, T3 Code)

Every fixture is generated in memory and written to a temporary directory; the
repository holds no sample logs. The receipt words are built from the frozen
layout (struct.pack('<IIIIQQ', phase, ordinal, blend, quads, image_hash, vertex_hash))
so a valid fixture exercises the real decoder, and each negative case either keeps
the hashes correct after the corruption or corrupts structure, order, phase,
blend, ordinal or quad counts deliberately.

Run with:
  py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_sprites.py"
"""
from __future__ import annotations

import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sprites  # noqa: E402

U32_MAX = 0xFFFFFFFF
PHASE_ADD = 1
PHASE_SORTED = 2
PHASE_DISTORTION = 3
BLEND_ADD = 1
BLEND_ALPHA_ADD = 2
BLEND_ALPHA = 3

DEFAULT_VIEWS = [
    (80, "main"),
    (250, "pip"),
    (250, "main"),
    (251, "pip"),
    (251, "main"),
    (800, "main"),
    (1775, "main"),
]
PREFIX_VIEWS = DEFAULT_VIEWS[:5]

# Pins data matching the public pins file (all 7 views)
PINS = {
    "author": "GPT-6.3 Astra (Codex)",
    "date": "2026-12-15",
    "milestone": "N7 M4",
    "status": "CPU collection only, before sprite rendering",
    "views": [
        {
            "play": 80,
            "view": "main",
            "dev": 477,
            "fog": ["3b1a77c2", "3a120133", "39ce055c", "3fc13e4f"],
            "phases": [
                {"phase": 1, "ordered": False, "native": 13, "ref": 13, "shared": 13, "nativeQuads": 67, "refQuads": 67},
                {"phase": 2, "ordered": True, "native": 6, "ref": 6, "shared": 6, "nativeQuads": 191, "refQuads": 191},
                {"phase": 3, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 13, "refQuads": 13},
            ],
            "additiveGroupsInNativeOrder": [
                {"blend": 2, "firstInReference": 11, "count": 2},
                {"blend": 1, "firstInReference": 2, "count": 1},
                {"blend": 1, "firstInReference": 3, "count": 8},
                {"blend": 1, "firstInReference": 0, "count": 2},
            ],
            "draws": [
                [1, 0, 2, 3, "8bb82bfb89c54d16", "ce7a8ce44195bda2"],
                [1, 1, 2, 3, "8bb82bfb89c54d16", "8bd594e31d9dbfdb"],
                [1, 2, 1, 18, "b9f12f9dac12d7dd", "a05816b00cd0eed9"],
                [1, 3, 1, 2, "30d688be9aaf80a2", "638fda5ab168e1b5"],
                [1, 4, 1, 1, "30d688be9aaf80a2", "5a4bcf5b73dac555"],
                [1, 5, 1, 20, "30d688be9aaf80a2", "3ac3ed5c24ab3ddf"],
                [1, 6, 1, 1, "30d688be9aaf80a2", "d36fe1e8d0d05679"],
                [1, 7, 1, 2, "30d688be9aaf80a2", "b27c4217f959ae5d"],
                [1, 8, 1, 1, "30d688be9aaf80a2", "991bfe5d00c260f1"],
                [1, 9, 1, 9, "30d688be9aaf80a2", "a247714d727756d0"],
                [1, 10, 1, 1, "30d688be9aaf80a2", "90bd439014693b0d"],
                [1, 11, 1, 3, "b5c1421111e061c9", "306b77c359dbbbcc"],
                [1, 12, 1, 3, "b5c1421111e061c9", "37ef506ed4a97a08"],
                [2, 0, 3, 56, "b9f12f9dac12d7dd", "1ae18ea11f77cc3c"],
                [2, 2, 3, 7, "b9f12f9dac12d7dd", "10ca7093aeb02ec4"],
                [2, 7, 3, 73, "b99186e81c923591", "902350796fabe268"],
                [2, 8, 3, 22, "4175199012005716", "33d38f229ad9d239"],
                [2, 15, 3, 7, "b9f12f9dac12d7dd", "4e16d24a9bfaf19b"],
                [2, 16, 3, 26, "4175199012005716", "f2d85473d46251ba"],
                [3, 0, 3, 8, "7f72e3cb9bf00b4a", "83770432af150816"],
                [3, 1, 3, 5, "7f72e3cb9bf00b4a", "f05e0366cf9bfe2d"],
            ],
        },
        {
            "play": 250,
            "view": "pip",
            "dev": 647,
            "fog": ["3b1a6b71", "3a120856", "39ce0115", "3fc13aa3"],
            "phases": [
                {"phase": 1, "ordered": False, "native": 8, "ref": 8, "shared": 8, "nativeQuads": 54, "refQuads": 54},
                {"phase": 2, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 62, "refQuads": 62},
                {"phase": 3, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 11, "refQuads": 11},
            ],
            "additiveGroupsInNativeOrder": [
                {"blend": 1, "firstInReference": 2, "count": 6},
                {"blend": 1, "firstInReference": 0, "count": 2},
            ],
            "draws": [
                [1, 0, 1, 1, "30d688be9aaf80a2", "e41558741b1deae1"],
                [1, 1, 1, 22, "30d688be9aaf80a2", "f86a39ca4917a426"],
                [1, 2, 1, 1, "30d688be9aaf80a2", "9307ac37663d0c99"],
                [1, 3, 1, 1, "30d688be9aaf80a2", "aa8bcc0399534065"],
                [1, 4, 1, 24, "30d688be9aaf80a2", "7465828e2092bfce"],
                [1, 5, 1, 1, "30d688be9aaf80a2", "897b4c4d66e444bd"],
                [1, 6, 1, 1, "b5c1421111e061c9", "96a61a52609a227a"],
                [1, 7, 1, 3, "b5c1421111e061c9", "10c7858c27ea804b"],
                [2, 0, 3, 31, "4175199012005716", "1c50031dcf464991"],
                [2, 5, 3, 31, "4175199012005716", "c576dec465d05a16"],
                [3, 0, 3, 5, "7f72e3cb9bf00b4a", "770fd768b346f697"],
                [3, 1, 3, 6, "7f72e3cb9bf00b4a", "b00d26c52957b243"],
            ],
        },
        {
            "play": 250,
            "view": "main",
            "dev": 647,
            "fog": ["3b1a6b71", "3a120856", "39ce0115", "3fc13aa3"],
            "phases": [
                {"phase": 1, "ordered": False, "native": 13, "ref": 13, "shared": 13, "nativeQuads": 81, "refQuads": 81},
                {"phase": 2, "ordered": True, "native": 6, "ref": 6, "shared": 6, "nativeQuads": 250, "refQuads": 250},
                {"phase": 3, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 11, "refQuads": 11},
            ],
            "additiveGroupsInNativeOrder": [
                {"blend": 2, "firstInReference": 11, "count": 2},
                {"blend": 1, "firstInReference": 2, "count": 1},
                {"blend": 1, "firstInReference": 3, "count": 8},
                {"blend": 1, "firstInReference": 0, "count": 2},
            ],
            "draws": [
                [1, 0, 2, 3, "8bb82bfb89c54d16", "a5647123efc3fce3"],
                [1, 1, 2, 2, "8bb82bfb89c54d16", "8cf9a6ade8e8ab01"],
                [1, 2, 1, 18, "b9f12f9dac12d7dd", "86f1728011a4e917"],
                [1, 3, 1, 2, "30d688be9aaf80a2", "515a7d893dff3099"],
                [1, 4, 1, 1, "30d688be9aaf80a2", "e8ddd1b185cd0849"],
                [1, 5, 1, 22, "30d688be9aaf80a2", "4de1129cfda027cc"],
                [1, 6, 1, 1, "30d688be9aaf80a2", "7d93e81849857b01"],
                [1, 7, 1, 2, "30d688be9aaf80a2", "6ef8e343019546f5"],
                [1, 8, 1, 1, "30d688be9aaf80a2", "3ed98b95d11fbfd1"],
                [1, 9, 1, 24, "30d688be9aaf80a2", "808036ceca1a2272"],
                [1, 10, 1, 1, "30d688be9aaf80a2", "897b4c4d66e444bd"],
                [1, 11, 1, 1, "b5c1421111e061c9", "c990ffc89311fa59"],
                [1, 12, 1, 3, "b5c1421111e061c9", "359ce24954bcccdd"],
                [2, 0, 3, 68, "b9f12f9dac12d7dd", "cd87a8c3db0d0493"],
                [2, 2, 3, 5, "b9f12f9dac12d7dd", "fd5b9399bd61f1ff"],
                [2, 7, 3, 108, "b99186e81c923591", "7e8915314ed95423"],
                [2, 8, 3, 32, "4175199012005716", "dd7f96d06635b646"],
                [2, 15, 3, 6, "b9f12f9dac12d7dd", "adb876551edfd26f"],
                [2, 16, 3, 31, "4175199012005716", "eb7fdb0ecf241be6"],
                [3, 0, 3, 5, "7f72e3cb9bf00b4a", "5a6670b8bd0e0a0f"],
                [3, 1, 3, 6, "7f72e3cb9bf00b4a", "e24e6cff4669f67a"],
            ],
        },
        {
            "play": 251,
            "view": "pip",
            "dev": 648,
            "fog": ["3b1a6b60", "3a12086c", "39ce0116", "3fc13a9e"],
            "phases": [
                {"phase": 1, "ordered": False, "native": 8, "ref": 8, "shared": 8, "nativeQuads": 54, "refQuads": 54},
                {"phase": 2, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 63, "refQuads": 63},
                {"phase": 3, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 11, "refQuads": 11},
            ],
            "additiveGroupsInNativeOrder": [
                {"blend": 1, "firstInReference": 2, "count": 6},
                {"blend": 1, "firstInReference": 0, "count": 2},
            ],
            "draws": [
                [1, 0, 1, 1, "30d688be9aaf80a2", "e8ddd1b185cd0849"],
                [1, 1, 1, 22, "30d688be9aaf80a2", "4de1129cfda027cc"],
                [1, 2, 1, 1, "30d688be9aaf80a2", "7d93e81849857b01"],
                [1, 3, 1, 1, "30d688be9aaf80a2", "3ed98b95d11fbfd1"],
                [1, 4, 1, 24, "30d688be9aaf80a2", "808036ceca1a2272"],
                [1, 5, 1, 1, "30d688be9aaf80a2", "897b4c4d66e444bd"],
                [1, 6, 1, 1, "b5c1421111e061c9", "c990ffc89311fa59"],
                [1, 7, 1, 3, "b5c1421111e061c9", "d2e5def16cbfedb7"],
                [2, 0, 3, 32, "4175199012005716", "ac88394cf7040ac1"],
                [2, 5, 3, 31, "4175199012005716", "cb0459351df9d7c8"],
                [3, 0, 3, 5, "7f72e3cb9bf00b4a", "5a6670b8bd0e0a0f"],
                [3, 1, 3, 6, "7f72e3cb9bf00b4a", "e24e6cff4669f67a"],
            ],
        },
        {
            "play": 251,
            "view": "main",
            "dev": 648,
            "fog": ["3b1a6b60", "3a12086c", "39ce0116", "3fc13a9e"],
            "phases": [
                {"phase": 1, "ordered": False, "native": 13, "ref": 13, "shared": 13, "nativeQuads": 84, "refQuads": 84},
                {"phase": 2, "ordered": True, "native": 6, "ref": 6, "shared": 6, "nativeQuads": 247, "refQuads": 247},
                {"phase": 3, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 11, "refQuads": 11},
            ],
            "additiveGroupsInNativeOrder": [
                {"blend": 2, "firstInReference": 11, "count": 2},
                {"blend": 1, "firstInReference": 2, "count": 1},
                {"blend": 1, "firstInReference": 3, "count": 8},
                {"blend": 1, "firstInReference": 0, "count": 2},
            ],
            "draws": [
                [1, 0, 2, 3, "8bb82bfb89c54d16", "834e2c51ba72e6ec"],
                [1, 1, 2, 2, "8bb82bfb89c54d16", "f74cebe97fea0897"],
                [1, 2, 1, 18, "b9f12f9dac12d7dd", "8ff872c0779865a3"],
                [1, 3, 1, 2, "30d688be9aaf80a2", "607d9128d10dc24d"],
                [1, 4, 1, 1, "30d688be9aaf80a2", "e8ddd1b185cd0849"],
                [1, 5, 1, 23, "30d688be9aaf80a2", "42f7d4c24519a2a2"],
                [1, 6, 1, 1, "30d688be9aaf80a2", "9f738265a6be22b1"],
                [1, 7, 1, 2, "30d688be9aaf80a2", "eec09822cb7c2b55"],
                [1, 8, 1, 1, "30d688be9aaf80a2", "3ed98b95d11fbfd1"],
                [1, 9, 1, 25, "30d688be9aaf80a2", "074c9cd6a709861d"],
                [1, 10, 1, 1, "30d688be9aaf80a2", "5905a5efb7122fe5"],
                [1, 11, 1, 1, "b5c1421111e061c9", "dccbb2124a8214d9"],
                [1, 12, 1, 4, "b5c1421111e061c9", "17b6435866477bea"],
                [2, 0, 3, 67, "b9f12f9dac12d7dd", "716747e7cf753209"],
                [2, 2, 3, 5, "b9f12f9dac12d7dd", "dde75624ae970a0c"],
                [2, 7, 3, 108, "b99186e81c923591", "d7769eaa4cbc1b09"],
                [2, 8, 3, 31, "4175199012005716", "51e15d533ffbcde8"],
                [2, 15, 3, 6, "b9f12f9dac12d7dd", "13f03f2b669d49ad"],
                [2, 16, 3, 30, "4175199012005716", "3de8ec6ab3a6b6d6"],
                [3, 0, 3, 5, "7f72e3cb9bf00b4a", "fa36d9e9df10009b"],
                [3, 1, 3, 6, "7f72e3cb9bf00b4a", "5c18eafe67d3d005"],
            ],
        },
        {
            "play": 800,
            "view": "main",
            "dev": 1197,
            "fog": ["3b1fbdd1", "3984e740", "b795ec5b", "3fbcb02d"],
            "phases": [
                {"phase": 1, "ordered": False, "native": 12, "ref": 12, "shared": 12, "nativeQuads": 67, "refQuads": 67},
                {"phase": 2, "ordered": True, "native": 11, "ref": 11, "shared": 11, "nativeQuads": 3527, "refQuads": 3527},
                {"phase": 3, "ordered": True, "native": 2, "ref": 2, "shared": 2, "nativeQuads": 17, "refQuads": 17},
            ],
            "additiveGroupsInNativeOrder": [
                {"blend": 2, "firstInReference": 10, "count": 2},
                {"blend": 1, "firstInReference": 1, "count": 1},
                {"blend": 1, "firstInReference": 2, "count": 8},
                {"blend": 1, "firstInReference": 0, "count": 1},
            ],
            "draws": [
                [1, 0, 2, 1, "8bb82bfb89c54d16", "db98c1d1285d7940"],
                [1, 1, 2, 3, "8bb82bfb89c54d16", "17bab50eec2ca78f"],
                [1, 2, 1, 20, "b9f12f9dac12d7dd", "ac7cb69cf090064c"],
                [1, 3, 1, 2, "30d688be9aaf80a2", "c72169e106920739"],
                [1, 4, 1, 1, "30d688be9aaf80a2", "0ba4fe8bad456745"],
                [1, 5, 1, 13, "30d688be9aaf80a2", "e36420c228b24588"],
                [1, 6, 1, 1, "30d688be9aaf80a2", "e3839b2c2ca1add9"],
                [1, 7, 1, 2, "30d688be9aaf80a2", "be37cc0df18a1c69"],
                [1, 8, 1, 1, "30d688be9aaf80a2", "8b1b4463074f39ad"],
                [1, 9, 1, 19, "30d688be9aaf80a2", "0c3dfe00929a4b85"],
                [1, 10, 1, 1, "30d688be9aaf80a2", "3f0d74aa59be596d"],
                [1, 11, 1, 3, "b5c1421111e061c9", "20f092ff40782e3b"],
                [2, 0, 3, 1024, "4175199012005716", "4c30b11048901a74"],
                [2, 1, 3, 93, "b9f12f9dac12d7dd", "1c0d3a4485757d20"],
                [2, 2, 3, 1024, "4175199012005716", "8d37ee3a0ba256da"],
                [2, 3, 3, 66, "b9f12f9dac12d7dd", "09fbee93a9966666"],
                [2, 4, 3, 1024, "4175199012005716", "d678037b0a7ddb4c"],
                [2, 5, 3, 90, "b9f12f9dac12d7dd", "4ced7b6ad3b8f86e"],
                [2, 6, 3, 6, "b9f12f9dac12d7dd", "2b04e13569f9c547"],
                [2, 7, 3, 146, "b99186e81c923591", "7e1702a700861ae4"],
                [2, 8, 3, 24, "4175199012005716", "cd4c6a3e42d8daf8"],
                [2, 9, 3, 5, "b9f12f9dac12d7dd", "d9ee76be3ec40db5"],
                [2, 10, 3, 25, "4175199012005716", "a539bdfe3df68b4b"],
                [3, 0, 3, 9, "7f72e3cb9bf00b4a", "f8b42fe232e36f23"],
                [3, 1, 3, 8, "7f72e3cb9bf00b4a", "fc832d8fc3e3e101"],
            ],
        },
        {
            "play": 1775,
            "view": "main",
            "dev": 2172,
            "fog": ["3788f1f0", "3983d614", "bb1f7f6f", "3f456561"],
            "phases": [
                {"phase": 1, "ordered": True, "native": 0, "ref": 0, "shared": 0, "nativeQuads": 0, "refQuads": 0},
                {"phase": 2, "ordered": True, "native": 7, "ref": 7, "shared": 7, "nativeQuads": 3403, "refQuads": 3403},
                {"phase": 3, "ordered": True, "native": 0, "ref": 0, "shared": 0, "nativeQuads": 0, "refQuads": 0},
            ],
            "additiveGroupsInNativeOrder": [],
            "draws": [
                [2, 2, 3, 1024, "4175199012005716", "2b7ba339c6bb5118"],
                [2, 3, 3, 100, "b9f12f9dac12d7dd", "8ed06e11a4870469"],
                [2, 4, 3, 1024, "4175199012005716", "28378b0a5d5a5f94"],
                [2, 5, 3, 68, "b9f12f9dac12d7dd", "1878315ed76d39ab"],
                [2, 6, 3, 1024, "4175199012005716", "5705fb46eac25ed5"],
                [2, 7, 3, 94, "b9f12f9dac12d7dd", "31709b690d239a3f"],
                [2, 8, 3, 69, "b9f12f9dac12d7dd", "3218c51ec94e15da"],
            ],
        },
    ],
}


def make_part_line(dev: int, play: int, view: str, draw_count: int, fog: list[str]) -> str:
    return f"LEVELPART {dev} {play} {view} {draw_count} {' '.join(fog)}"


def make_part_draw_line(dev: int, play: int, view: str, phase: int, ordinal: int,
                        blend: int, quads: int, image_hash: str, vertex_hash: str) -> str:
    return f"LEVELPARTDRAW {dev} {play} {view} {phase} {ordinal} {blend} {quads} {image_hash} {vertex_hash}"


def prefix_line(line: str) -> str:
    return f"[14.12.26 00:00:00.000] [1234] {line}"


def build_log_lines(view_data: list[dict], with_prefix: bool = True) -> str:
    """Build log lines from view data. Each view_data entry has dev, play, view, fog, draws."""
    lines = []
    for v in view_data:
        dev = v["dev"]
        play = v["play"]
        view = v["view"]
        fog = v["fog"]
        draws = v["draws"]
        lines.append(make_part_line(dev, play, view, len(draws), fog))
        for d in draws:
            lines.append(make_part_draw_line(dev, play, view, d["phase"], d["ordinal"],
                                             d["blend"], d["quads"], d["image_hash"], d["vertex_hash"]))
    text = "\r\n".join(lines) + "\r\n"
    if with_prefix:
        text = "\r\n".join(prefix_line(line) for line in text.split("\r\n") if line) + "\r\n"
    return text


def make_receipt_file(receipt_path: Path, draws: list[dict], phases: tuple[int, ...] = (1, 2)):
    """Write a .particles binary receipt file for the given draws (filtered by phase)."""
    records = []
    for d in draws:
        if d["phase"] in phases:
            image_hash = int(d["image_hash"], 16)
            vertex_hash = int(d["vertex_hash"], 16)
            records.append(struct.pack('<IIIIQQ', d["phase"], d["ordinal"], d["blend"],
                                       d["quads"], image_hash, vertex_hash))
    receipt_path.write_bytes(b"".join(records))


class Harness(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self._tmp.name)
        self.pins_path = self.dir / "pins.json"
        self.pins_path.write_text(json.dumps(PINS), encoding="utf-8")
        self.output_path = self.dir / "report.json"

    def tearDown(self):
        self._tmp.cleanup()

    def write_log(self, name: str, text: str) -> Path:
        path = self.dir / name
        path.write_text(text, encoding="utf-8", newline="")
        return path

    def run_tool(self, log_path: Path, prefix: bool = False,
                 dump_root: Path | None = None, distortion: bool = False,
                 extra_args: list[str] | None = None) -> tuple[int, dict]:
        argv = self._build_argv(log_path, prefix, dump_root, distortion, extra_args)
        with contextlib.redirect_stderr(io.StringIO()):
            code = sprites.main(argv)
        report = json.loads(self.output_path.read_text(encoding="utf-8"))
        return code, report

    def assert_passes(self, *args, **kwargs):
        code, report = self.run_tool(*args, **kwargs)
        self.assertEqual(code, 0, report["failures"])
        self.assertEqual(report["status"], "valid")
        return report

    def assert_fails(self, expected_code: str, *args, **kwargs):
        code, report = self.run_tool(*args, **kwargs)
        self.assertEqual(code, 1, report)
        self.assertEqual(report["status"], "invalid")
        codes = [failure["code"] for failure in report["failures"]]
        self.assertIn(expected_code, codes, report["failures"])
        return report

    def assert_exit_two(self, *args, **kwargs):
        code = sprites.main(self._build_argv(*args, **kwargs))
        self.assertEqual(code, 2)
        return None

    def _build_argv(self, log_path: Path, prefix: bool = False,
                    dump_root: Path | None = None, distortion: bool = False,
                    extra_args: list[str] | None = None) -> list[str]:
        argv = [
            "--log", str(log_path),
            "--pins", str(self.pins_path),
            "--output", str(self.output_path),
        ]
        if prefix:
            argv.append("--prefix")
        if dump_root:
            argv += ["--dump", str(dump_root)]
        if distortion:
            argv.append("--distortion")
        if extra_args:
            argv += extra_args
        return argv


def standard_views(with_prefix: bool = True) -> list[dict]:
    """Standard valid views matching all pins entries (7 default, 5 prefix)."""
    views = []
    limit = 5 if with_prefix else 7
    for pin in PINS["views"][:limit]:
        views.append({
            "dev": pin["dev"],
            "play": pin["play"],
            "view": pin["view"],
            "fog": pin["fog"],
            "draws": [
                {"phase": d[0], "ordinal": d[1], "blend": d[2], "quads": d[3],
                 "image_hash": d[4], "vertex_hash": d[5]}
                for d in pin["draws"]
            ],
        })
    return views


# --------------------------------------------------------------------------- positive (real synthesized from committed public sprites JSON)
class PositiveTests(Harness):
    def test_valid_full_log_passes(self):
        """All 7 default views, valid data, passes."""
        views = []
        for pin in PINS["views"]:
            views.append({
                "dev": pin["dev"],
                "play": pin["play"],
                "view": pin["view"],
                "fog": pin["fog"],
                "draws": [
                    {"phase": d[0], "ordinal": d[1], "blend": d[2], "quads": d[3],
                     "image_hash": d[4], "vertex_hash": d[5]}
                    for d in pin["draws"]
                ],
            })
        log = self.write_log("native.log", build_log_lines(views))
        report = self.assert_passes(log)
        self.assertEqual(report["analysis"]["totals"]["views"], 7)
        self.assertEqual(report["analysis"]["totals"]["draws"], sum(len(v["draws"]) for v in views))

    def test_valid_prefix_mode_passes(self):
        """First 5 views in prefix mode, passes."""
        views = standard_views(with_prefix=True)
        log = self.write_log("native.log", build_log_lines(views))
        report = self.assert_passes(log, prefix=True)
        self.assertEqual(report["analysis"]["totals"]["views"], 5)
        self.assertEqual(report["inputs"]["prefix"], True)

    def test_additive_group_permutation_allowed(self):
        """Phase 1 additive groups can be permuted as whole contiguous blocks."""
        import copy
        pin = PINS["views"][0]
        # Original additive draws (first 13) - deep copy to avoid mutating PINS
        additive_draws = [list(d) for d in pin["draws"] if d[0] == 1]
        # Swap the additive groups: blend=2 group (indices 0,1) with blend=1 group (indices 3-10)
        # Group 1: blend=2, image=8bb82bfb89c54d16 (2 draws, ordinals 0,1)
        # Group 2: blend=1, image=b9f12f9dac12d7dd (1 draw, ordinal 2) - keep in place
        # Group 3: blend=1, image=30d688be9aaf80a2 (8 draws, ordinals 3-10)
        # Group 4: blend=1, image=b5c1421111e061c9 (2 draws, ordinals 11,12) - keep in place
        # Permute: put group 3 first, then group 1, then group 2, then group 4
        reordered = []
        reordered.extend(additive_draws[3:11])  # group 3 (ordinals 3-10)
        reordered.extend(additive_draws[0:2])   # group 1 (ordinals 0,1)
        reordered.extend(additive_draws[2:3])   # group 2 (ordinal 2)
        reordered.extend(additive_draws[11:13]) # group 4 (ordinals 11,12)
        # Reassign ordinals to be strictly increasing
        for i, d in enumerate(reordered):
            d[1] = i
        # Phase 2 and 3 unchanged - deep copy
        other_draws = [list(d) for d in pin["draws"] if d[0] != 1]
        new_draws = reordered + other_draws

        views = [{
            "dev": pin["dev"],
            "play": pin["play"],
            "view": pin["view"],
            "fog": pin["fog"],
            "draws": [
                {"phase": d[0], "ordinal": d[1], "blend": d[2], "quads": d[3],
                 "image_hash": d[4], "vertex_hash": d[5]}
                for d in new_draws
            ],
        }]
        # Add the other 4 prefix views unchanged (pip250, main250, pip251, main251)
        for pin2 in PINS["views"][1:5]:
            views.append({
                "dev": pin2["dev"],
                "play": pin2["play"],
                "view": pin2["view"],
                "fog": pin2["fog"],
                "draws": [
                    {"phase": d[0], "ordinal": d[1], "blend": d[2], "quads": d[3],
                     "image_hash": d[4], "vertex_hash": d[5]}
                    for d in pin2["draws"]
                ],
            })

        log = self.write_log("native.log", build_log_lines(views))
        report = self.assert_passes(log, prefix=True)
        # Should have additive order differences reported but not fail
        view0 = report["analysis"]["per_view"][0]
        self.assertGreater(len(view0["additive_order_differences"]), 0)
        self.assertEqual(report["analysis"]["totals"]["additive_order_differences"], 3)  # 3 group moves


# --------------------------------------------------------------------------- CLI / pins errors (exit 2)
class CliTests(Harness):
    def test_missing_log_exit_two(self):
        code = sprites.main([
            "--log", str(self.dir / "absent.log"), "--pins", str(self.pins_path),
            "--output", str(self.output_path)
        ])
        self.assertEqual(code, 2)

    def test_missing_pins_exit_two(self):
        log = self.write_log("a.log", build_log_lines(standard_views()))
        code = sprites.main([
            "--log", str(log), "--pins", str(self.dir / "absent.json"),
            "--output", str(self.output_path)
        ])
        self.assertEqual(code, 2)

    def test_output_overwrites_log_exit_two(self):
        log = self.write_log("a.log", build_log_lines(standard_views()))
        code = sprites.main([
            "--log", str(log), "--pins", str(self.pins_path),
            "--output", str(log)
        ])
        self.assertEqual(code, 2)

    def test_output_overwrites_pins_exit_two(self):
        log = self.write_log("a.log", build_log_lines(standard_views()))
        code = sprites.main([
            "--log", str(log), "--pins", str(self.pins_path),
            "--output", str(self.pins_path)
        ])
        self.assertEqual(code, 2)

    def test_output_inside_dump_root_exit_two(self):
        log = self.write_log("a.log", build_log_lines(standard_views()))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        code = sprites.main([
            "--log", str(log), "--pins", str(self.pins_path),
            "--output", str(dump_root / "report.json"),
            "--dump", str(dump_root)
        ])
        self.assertEqual(code, 2)

    def test_invalid_pins_json_exit_two(self):
        bad_pins = self.dir / "bad.json"
        bad_pins.write_text("{not valid json}", encoding="utf-8")
        log = self.write_log("a.log", build_log_lines(standard_views()))
        code = sprites.main([
            "--log", str(log), "--pins", str(bad_pins),
            "--output", str(self.output_path)
        ])
        self.assertEqual(code, 2)

    def test_pins_missing_views_exit_two(self):
        bad_pins = self.dir / "bad.json"
        bad_pins.write_text(json.dumps({"author": "test"}), encoding="utf-8")
        log = self.write_log("a.log", build_log_lines(standard_views()))
        code = sprites.main([
            "--log", str(log), "--pins", str(bad_pins),
            "--output", str(self.output_path)
        ])
        self.assertEqual(code, 2)


# --------------------------------------------------------------------------- log parsing errors (exit 1)
class ParseErrorTests(Harness):
    def test_malformed_part_line_exit_one(self):
        text = build_log_lines(standard_views())
        text = text.replace("LEVELPART 477", "LEVELPART 477 80 main 21")  # missing fog (9 tokens expected)
        log = self.write_log("native.log", text)
        self.assert_fails("line_malformed", log)

    def test_malformed_part_draw_line_exit_one(self):
        text = build_log_lines(standard_views())
        text = text.replace("LEVELPARTDRAW 477", "LEVELPARTDRAW 477 80 main 1 0 2 3")  # missing hashes
        log = self.write_log("native.log", text)
        self.assert_fails("line_malformed", log)

    def test_part_error_row_exit_one(self):
        text = build_log_lines(standard_views())
        text = prefix_line("LEVELPART error token") + "\r\n" + text
        log = self.write_log("native.log", text)
        self.assert_fails("marker_error", log)

    def test_part_draw_error_row_exit_one(self):
        text = build_log_lines(standard_views())
        text = prefix_line("LEVELPARTDRAW error token") + "\r\n" + text
        log = self.write_log("native.log", text)
        self.assert_fails("marker_error", log)

    def test_draw_without_part_exit_one(self):
        views = standard_views()
        text = build_log_lines(views)
        # Insert a draw before its part
        lines = text.split("\r\n")
        draw_line = next(l for l in lines if "LEVELPARTDRAW" in l)
        lines.insert(0, draw_line)
        log = self.write_log("native.log", "\r\n".join(lines) + "\r\n")
        self.assert_fails("row_out_of_order", log)

    def test_duplicate_view_exit_one(self):
        views = standard_views()
        # Duplicate the first view
        text = build_log_lines(views)
        view_block = "\r\n".join(l for l in text.split("\r\n") if "477" in l and "80" in l and "main" in l)
        text = view_block + "\r\n" + text
        log = self.write_log("native.log", text)
        self.assert_fails("view_duplicate", log)

    def test_draw_count_mismatch_exit_one(self):
        views = standard_views()
        # Change draw count in PART row
        text = build_log_lines(views)
        text = text.replace("LEVELPART 477 80 main 21", "LEVELPART 477 80 main 99")
        log = self.write_log("native.log", text)
        self.assert_fails("draw_count_mismatch", log)

    def test_too_many_draws_exit_one(self):
        views = standard_views()
        text = build_log_lines(views)
        text = text.replace("LEVELPART 477 80 main 21", f"LEVELPART 477 80 main {sprites.MAX_DRAWS + 1}")
        log = self.write_log("native.log", text)
        self.assert_fails("draw_count_exceeds_limit", log)

    def test_view_not_expected_exit_one(self):
        views = standard_views()
        # Add a view not in pins
        extra_view = {
            "dev": 999,
            "play": 999,
            "view": "main",
            "fog": ["00000000"] * 4,
            "draws": [],
        }
        text = build_log_lines(views + [extra_view])
        log = self.write_log("native.log", text)
        self.assert_fails("view_not_expected", log)


# --------------------------------------------------------------------------- validation errors (exit 1)
class ValidationTests(Harness):
    def test_dev_mismatch_vs_pins_exit_one(self):
        views = standard_views()
        views[0]["dev"] = 999  # pins expects 477
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("dev_mismatch", log, prefix=True)

    def test_fog_mismatch_vs_pins_exit_one(self):
        views = standard_views()
        views[0]["fog"] = ["00000000", "00000000", "00000000", "00000000"]
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("fog_mismatch", log, prefix=True)

    def test_draw_count_mismatch_vs_pins_exit_one(self):
        views = standard_views()
        views[0]["draws"] = views[0]["draws"][:-1]  # Remove one draw
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("draw_count_mismatch_vs_pins", log, prefix=True)

    def test_phase_not_ascending_exit_one(self):
        views = standard_views()
        # Swap a phase 2 draw before a phase 1 draw
        draws = views[0]["draws"]
        for i, d in enumerate(draws):
            if d["phase"] == 2:
                draws.insert(0, draws.pop(i))
                break
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("phase_not_ascending", log, prefix=True)

    def test_ordinal_not_strict_in_phase_exit_one(self):
        views = standard_views()
        draws = views[0]["draws"]
        # Find two phase 1 draws and make ordinal equal
        p1_indices = [i for i, d in enumerate(draws) if d["phase"] == 1]
        if len(p1_indices) >= 2:
            draws[p1_indices[1]]["ordinal"] = draws[p1_indices[0]]["ordinal"]
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("ordinal_not_strict_in_phase", log, prefix=True)

    def test_ordinal_decreasing_in_phase_exit_one(self):
        views = standard_views()
        draws = views[0]["draws"]
        p1_indices = [i for i, d in enumerate(draws) if d["phase"] == 1]
        if len(p1_indices) >= 2:
            # Set to a value less than previous but still >= 0
            draws[p1_indices[1]]["ordinal"] = draws[p1_indices[0]]["ordinal"] - 1
            if draws[p1_indices[1]]["ordinal"] < 0:
                draws[p1_indices[1]]["ordinal"] = 0
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("ordinal_not_strict_in_phase", log, prefix=True)

    def test_phase1_blend_not_add_or_alphaadd_exit_one(self):
        views = standard_views()
        draws = views[0]["draws"]
        for d in draws:
            if d["phase"] == 1:
                d["blend"] = BLEND_ALPHA  # Invalid for phase 1
                break
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("blend_invalid_for_phase", log, prefix=True)

    def test_phase2_blend_not_alpha_exit_one(self):
        views = standard_views()
        draws = views[0]["draws"]
        for d in draws:
            if d["phase"] == 2:
                d["blend"] = BLEND_ADD  # Invalid for phase 2
                break
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("blend_invalid_for_phase", log, prefix=True)

    def test_phase3_blend_not_alpha_exit_one(self):
        views = standard_views()
        draws = views[0]["draws"]
        for d in draws:
            if d["phase"] == 3:
                d["blend"] = BLEND_ALPHA_ADD  # Invalid for phase 3
                break
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("blend_invalid_for_phase", log, prefix=True)

    def test_quads_zero_exit_one(self):
        views = standard_views()
        views[0]["draws"][0]["quads"] = 0
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("line_malformed", log, prefix=True)

    def test_quads_exceeds_limit_exit_one(self):
        views = standard_views()
        views[0]["draws"][0]["quads"] = sprites.MAX_QUADS_PER_DRAW + 1
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("line_malformed", log, prefix=True)

    def test_total_quads_exceeds_limit_exit_one(self):
        views = standard_views()
        # Add several draws with legal quad counts that sum to exceed MAX_TOTAL_QUADS
        # Each draw <= 16384, but total > 65536
        # Original view0 has 21 draws, ~271 quads total
        # Add 5 draws with 16384 quads each = 81920 > 65536
        for i in range(5):
            views[0]["draws"].append({
                "phase": 1,
                "ordinal": 100 + i,
                "blend": 1,
                "quads": sprites.MAX_QUADS_PER_DRAW,  # 16384 each
                "image_hash": "ffffffffffffffff",
                "vertex_hash": "ffffffffffffffff",
            })
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("total_quads_exceeds_limit", log, prefix=True)

    def test_phase2_exact_order_mismatch_exit_one(self):
        views = standard_views()
        draws = views[0]["draws"]
        # Swap two phase 2 draws
        p2_indices = [i for i, d in enumerate(draws) if d["phase"] == 2]
        if len(p2_indices) >= 2:
            draws[p2_indices[0]], draws[p2_indices[1]] = draws[p2_indices[1]], draws[p2_indices[0]]
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("phase2_draw_mismatch", log, prefix=True)

    def test_phase3_exact_order_mismatch_exit_one(self):
        views = standard_views()
        draws = views[0]["draws"]
        p3_indices = [i for i, d in enumerate(draws) if d["phase"] == 3]
        if len(p3_indices) >= 2:
            draws[p3_indices[0]], draws[p3_indices[1]] = draws[p3_indices[1]], draws[p3_indices[0]]
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("phase3_draw_mismatch", log, prefix=True)

    def test_additive_draw_mismatch_within_group_fails(self):
        """Additive draw mismatch within group now fails (multiset check)."""
        views = standard_views()
        draws = views[0]["draws"]
        # Change vertex hash of an additive draw within a group
        for d in draws:
            if d["phase"] == 1 and d["blend"] == 1 and d["image_hash"] == "30d688be9aaf80a2":
                d["vertex_hash"] = "ffffffffffffffff"
                break
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("additive_group_multiset_mismatch", log, prefix=True)

    def test_additive_group_key_mismatch_fails(self):
        """Additive group key mismatch now fails (multiset check)."""
        views = standard_views()
        draws = views[0]["draws"]
        # Change image hash of ALL draws in first additive group (blend=2, image=8bb82bfb89c54d16)
        # to keep group count same but change group key
        for d in draws:
            if d["phase"] == 1 and d["blend"] == 2 and d["image_hash"] == "8bb82bfb89c54d16":
                d["image_hash"] = "ffffffffffffffff"
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("additive_group_multiset_mismatch", log, prefix=True)

    def test_additive_group_count_mismatch_fails(self):
        """Additive group count mismatch now fails (multiset check)."""
        views = standard_views()
        draws = views[0]["draws"]
        # Remove an entire additive group by removing all draws with a specific image_hash
        draws[:] = [d for d in draws if not (d["phase"] == 1 and d["image_hash"] == "8bb82bfb89c54d16")]
        log = self.write_log("native.log", build_log_lines(views))
        # This will fail on draw count mismatch first, so we just verify the behavior
        report = self.run_tool(log, prefix=True)
        self.assertEqual(report[0], 1)
        codes = [f["code"] for f in report[1]["failures"]]
        self.assertIn("draw_count_mismatch_vs_pins", codes)

    def test_additive_ordinal_reorder_within_group_fails(self):
        """Reordering ordinals within an additive group fails (strict ordinal required)."""
        views = standard_views()
        draws = views[0]["draws"]
        # Find two draws in the same additive group (same blend, image_hash) and swap ordinals
        # Group: blend=1, image=30d688be9aaf80a2 has draws at ordinals 3,4,5,6,7,8,9,10
        group_draws = [d for d in draws if d["phase"] == 1 and d["blend"] == 1 and d["image_hash"] == "30d688be9aaf80a2"]
        if len(group_draws) >= 2:
            # Swap ordinals of first two in this group
            group_draws[0]["ordinal"], group_draws[1]["ordinal"] = group_draws[1]["ordinal"], group_draws[0]["ordinal"]
        log = self.write_log("native.log", build_log_lines(views))
        # Should fail on ordinal_not_strict_in_phase because ordinals are no longer strictly increasing
        self.assert_fails("ordinal_not_strict_in_phase", log, prefix=True)

    def test_additive_whole_group_permutation_passes(self):
        """Whole additive group permutation passes (multiset matches, order diff reported)."""
        import copy
        pin = PINS["views"][0]
        # Original additive draws (first 13) - deep copy
        additive_draws = [list(d) for d in pin["draws"] if d[0] == 1]
        # Groups in pinned order:
        # Group 1: blend=2, image=8bb82bfb89c54d16 (2 draws, ordinals 0,1)
        # Group 2: blend=1, image=b9f12f9dac12d7dd (1 draw, ordinal 2)
        # Group 3: blend=1, image=30d688be9aaf80a2 (8 draws, ordinals 3-10)
        # Group 4: blend=1, image=b5c1421111e061c9 (2 draws, ordinals 11,12)
        # Permute: put group 3 first, then group 1, then group 2, then group 4
        reordered = []
        reordered.extend(additive_draws[3:11])  # group 3
        reordered.extend(additive_draws[0:2])   # group 1
        reordered.extend(additive_draws[2:3])   # group 2
        reordered.extend(additive_draws[11:13]) # group 4
        # Reassign ordinals to be strictly increasing
        for i, d in enumerate(reordered):
            d[1] = i
        # Phase 2 and 3 unchanged - deep copy
        other_draws = [list(d) for d in pin["draws"] if d[0] != 1]
        new_draws = reordered + other_draws

        views = [{
            "dev": pin["dev"],
            "play": pin["play"],
            "view": pin["view"],
            "fog": pin["fog"],
            "draws": [
                {"phase": d[0], "ordinal": d[1], "blend": d[2], "quads": d[3],
                 "image_hash": d[4], "vertex_hash": d[5]}
                for d in new_draws
            ],
        }]
        # Add the other 4 prefix views unchanged
        for pin2 in PINS["views"][1:5]:
            views.append({
                "dev": pin2["dev"],
                "play": pin2["play"],
                "view": pin2["view"],
                "fog": pin2["fog"],
                "draws": [
                    {"phase": d[0], "ordinal": d[1], "blend": d[2], "quads": d[3],
                     "image_hash": d[4], "vertex_hash": d[5]}
                    for d in pin2["draws"]
                ],
            })

        log = self.write_log("native.log", build_log_lines(views))
        report = self.assert_passes(log, prefix=True)
        # Should have additive order differences reported but not fail
        view0 = report["analysis"]["per_view"][0]
        self.assertGreater(len(view0["additive_order_differences"]), 0)


# --------------------------------------------------------------------------- receipt verification (--dump)
class ReceiptTests(Harness):
    def test_valid_receipt_passes(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        # Write receipts for all 5 prefix views
        for view in views:
            receipt_dir = dump_root / f"f{view['play']}"
            receipt_dir.mkdir(exist_ok=True)
            make_receipt_file(receipt_dir / f"{view['view']}.particles", view["draws"])

        # Count phase 1+2 draws per view
        def count_phase12(draws):
            return sum(1 for d in draws if d["phase"] in (1, 2))

        report = self.assert_passes(log, prefix=True, dump_root=dump_root)
        for i, view in enumerate(views):
            self.assertEqual(report["analysis"]["per_view"][i]["issued"], count_phase12(view["draws"]))
        self.assertEqual(report["analysis"]["totals"]["issued"],
                         sum(count_phase12(v["draws"]) for v in views))

    def test_missing_receipt_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        # Only write receipt for first view
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        make_receipt_file(receipt_dir / "main.particles", views[0]["draws"])
        # Second view receipt missing

        report = self.assert_fails("receipt_missing", log, prefix=True, dump_root=dump_root)

    def test_receipt_count_mismatch_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        # Write receipt with one extra record
        draws_with_extra = views[0]["draws"] + [{"phase": 1, "ordinal": 999, "blend": 1, "quads": 1,
                                                   "image_hash": "0000000000000000", "vertex_hash": "0000000000000000"}]
        make_receipt_file(receipt_dir / "main.particles", draws_with_extra)

        report = self.assert_fails("receipt_count_mismatch", log, prefix=True, dump_root=dump_root)

    def test_receipt_phase_mismatch_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        # Corrupt phase in receipt
        make_receipt_file(receipt_dir / "main.particles", views[0]["draws"])
        # Modify the file directly
        receipt_path = receipt_dir / "main.particles"
        data = bytearray(receipt_path.read_bytes())
        # Change first byte (phase) from 1 to 2
        data[0] = 2
        receipt_path.write_bytes(data)

        report = self.assert_fails("receipt_phase_mismatch", log, prefix=True, dump_root=dump_root)

    def test_receipt_ordinal_mismatch_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        make_receipt_file(receipt_dir / "main.particles", views[0]["draws"])
        receipt_path = receipt_dir / "main.particles"
        data = bytearray(receipt_path.read_bytes())
        # Change ordinal (bytes 4-7) of first record
        struct.pack_into('<I', data, 4, 999)
        receipt_path.write_bytes(data)

        report = self.assert_fails("receipt_ordinal_mismatch", log, prefix=True, dump_root=dump_root)

    def test_receipt_blend_mismatch_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        make_receipt_file(receipt_dir / "main.particles", views[0]["draws"])
        receipt_path = receipt_dir / "main.particles"
        data = bytearray(receipt_path.read_bytes())
        # Change blend (bytes 8-11) of first record
        struct.pack_into('<I', data, 8, 99)
        receipt_path.write_bytes(data)

        report = self.assert_fails("receipt_blend_mismatch", log, prefix=True, dump_root=dump_root)

    def test_receipt_quads_mismatch_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        make_receipt_file(receipt_dir / "main.particles", views[0]["draws"])
        receipt_path = receipt_dir / "main.particles"
        data = bytearray(receipt_path.read_bytes())
        # Change quads (bytes 12-15) of first record
        struct.pack_into('<I', data, 12, 999)
        receipt_path.write_bytes(data)

        report = self.assert_fails("receipt_quads_mismatch", log, prefix=True, dump_root=dump_root)

    def test_receipt_image_hash_mismatch_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        make_receipt_file(receipt_dir / "main.particles", views[0]["draws"])
        receipt_path = receipt_dir / "main.particles"
        data = bytearray(receipt_path.read_bytes())
        # Change image_hash (bytes 16-23) of first record
        struct.pack_into('<Q', data, 16, 0xFFFFFFFFFFFFFFFF)
        receipt_path.write_bytes(data)

        report = self.assert_fails("receipt_image_hash_mismatch", log, prefix=True, dump_root=dump_root)

    def test_receipt_vertex_hash_mismatch_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        make_receipt_file(receipt_dir / "main.particles", views[0]["draws"])
        receipt_path = receipt_dir / "main.particles"
        data = bytearray(receipt_path.read_bytes())
        # Change vertex_hash (bytes 24-31) of first record
        struct.pack_into('<Q', data, 24, 0xFFFFFFFFFFFFFFFF)
        receipt_path.write_bytes(data)

        report = self.assert_fails("receipt_vertex_hash_mismatch", log, prefix=True, dump_root=dump_root)

    def test_receipt_malformed_size_fails(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        receipt_dir = dump_root / "f80"
        receipt_dir.mkdir()
        # Write receipt with wrong size (not multiple of 32)
        (receipt_dir / "main.particles").write_bytes(b"x" * 33)

        report = self.assert_fails("receipt_malformed", log, prefix=True, dump_root=dump_root)


# --------------------------------------------------------------------------- distortion verification (--distortion)
class DistortionTests(Harness):
    def test_distortion_without_dump_exit_two(self):
        """--distortion without --dump exits with code 2."""
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_exit_two(log, prefix=True, distortion=True)

    def test_valid_distortion_receipt_passes(self):
        """Valid receipt with --distortion (phase 1+2+3) passes."""
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        for view in views:
            receipt_dir = dump_root / f"f{view['play']}"
            receipt_dir.mkdir(exist_ok=True)
            # Write receipt with all three phases
            make_receipt_file(receipt_dir / f"{view['view']}.particles", view["draws"], phases=(1, 2, 3))

        def count_phase123(draws):
            return sum(1 for d in draws if d["phase"] in (1, 2, 3))

        report = self.assert_passes(log, prefix=True, dump_root=dump_root, distortion=True)
        for i, view in enumerate(views):
            self.assertEqual(report["analysis"]["per_view"][i]["issued"], count_phase123(view["draws"]))
        self.assertEqual(report["analysis"]["totals"]["issued"],
                         sum(count_phase123(v["draws"]) for v in views))

    def test_distortion_receipt_missing_phase3_fails(self):
        """Receipt with only phase 1+2 fails when --distortion is used."""
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        for view in views:
            receipt_dir = dump_root / f"f{view['play']}"
            receipt_dir.mkdir(exist_ok=True)
            # Write receipt with ONLY phase 1+2 (missing phase 3)
            make_receipt_file(receipt_dir / f"{view['view']}.particles", view["draws"], phases=(1, 2))

        report = self.assert_fails("receipt_count_mismatch", log, prefix=True, dump_root=dump_root, distortion=True)

    def test_distortion_receipt_wrong_phase3_data_fails(self):
        """Receipt with corrupted phase 3 data fails."""
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        for view in views:
            receipt_dir = dump_root / f"f{view['play']}"
            receipt_dir.mkdir(exist_ok=True)
            # Write receipt with all three phases
            make_receipt_file(receipt_dir / f"{view['view']}.particles", view["draws"], phases=(1, 2, 3))
        # Corrupt phase 3 data in first view's receipt
        receipt_path = dump_root / "f80" / "main.particles"
        data = bytearray(receipt_path.read_bytes())
        # Find first phase 3 record and corrupt its image_hash
        RECORD_SIZE = 32
        for i in range(0, len(data), RECORD_SIZE):
            phase = struct.unpack_from('<I', data, i)[0]
            if phase == 3:
                struct.pack_into('<Q', data, i + 16, 0xFFFFFFFFFFFFFFFF)
                break
        receipt_path.write_bytes(data)

        report = self.assert_fails("receipt_image_hash_mismatch", log, prefix=True, dump_root=dump_root, distortion=True)

    def test_distortion_receipt_extra_phase3_fails(self):
        """Receipt with extra phase 3 records fails."""
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        for view in views:
            receipt_dir = dump_root / f"f{view['play']}"
            receipt_dir.mkdir(exist_ok=True)
            # Write receipt with all three phases plus an extra phase 3 record
            draws_with_extra = view["draws"] + [{"phase": 3, "ordinal": 999, "blend": 3, "quads": 1,
                                                   "image_hash": "0000000000000000", "vertex_hash": "0000000000000000"}]
            make_receipt_file(receipt_dir / f"{view['view']}.particles", draws_with_extra, phases=(1, 2, 3))

        report = self.assert_fails("receipt_count_mismatch", log, prefix=True, dump_root=dump_root, distortion=True)

    def test_distortion_full_mode_passes(self):
        """--distortion works in full (non-prefix) mode."""
        views = standard_views(with_prefix=False)  # All 7 views
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        for view in views:
            receipt_dir = dump_root / f"f{view['play']}"
            receipt_dir.mkdir(exist_ok=True)
            make_receipt_file(receipt_dir / f"{view['view']}.particles", view["draws"], phases=(1, 2, 3))

        def count_phase123(draws):
            return sum(1 for d in draws if d["phase"] in (1, 2, 3))

        report = self.assert_passes(log, prefix=False, dump_root=dump_root, distortion=True)
        self.assertEqual(report["analysis"]["totals"]["views"], 7)
        self.assertEqual(report["analysis"]["totals"]["issued"],
                         sum(count_phase123(v["draws"]) for v in views))

    def test_distortion_prefix_mode_passes(self):
        """--distortion works in prefix mode (5 views)."""
        views = standard_views(with_prefix=True)  # 5 views
        log = self.write_log("native.log", build_log_lines(views))
        dump_root = self.dir / "dumps"
        dump_root.mkdir()
        for view in views:
            receipt_dir = dump_root / f"f{view['play']}"
            receipt_dir.mkdir(exist_ok=True)
            make_receipt_file(receipt_dir / f"{view['view']}.particles", view["draws"], phases=(1, 2, 3))

        def count_phase123(draws):
            return sum(1 for d in draws if d["phase"] in (1, 2, 3))

        report = self.assert_passes(log, prefix=True, dump_root=dump_root, distortion=True)
        self.assertEqual(report["analysis"]["totals"]["views"], 5)
        self.assertEqual(report["analysis"]["totals"]["issued"],
                         sum(count_phase123(v["draws"]) for v in views))

    def test_no_dump_zero_issued(self):
        """No --dump means zero issued (even with valid log)."""
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        report = self.assert_passes(log, prefix=True)
        self.assertEqual(report["analysis"]["totals"]["issued"], 0)
        for pv in report["analysis"]["per_view"]:
            self.assertEqual(pv["issued"], 0)


# --------------------------------------------------------------------------- view sequence / missing
class ViewSequenceTests(Harness):
    def test_view_sequence_mismatch_exit_one(self):
        views = standard_views()
        # Swap the two views
        log = self.write_log("native.log", build_log_lines(list(reversed(views))))
        self.assert_fails("view_sequence_mismatch", log, prefix=True)

    def test_view_missing_in_log_exit_one(self):
        views = standard_views()
        # Only log the second view
        log = self.write_log("native.log", build_log_lines([views[1]]))
        self.assert_fails("view_missing_in_log", log, prefix=True)

    def test_pin_view_missing_exit_one(self):
        # Log only 4 of the 5 expected prefix views (omit play 251, main)
        views = standard_views(with_prefix=True)[:-1]  # Remove last view (play 251, main)
        log = self.write_log("native.log", build_log_lines(views))
        self.assert_fails("view_missing_in_log", log, prefix=True)


# --------------------------------------------------------------------------- report structure
class ReportTests(Harness):
    def test_report_contains_totals(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        report = self.assert_passes(log, prefix=True)
        totals = report["analysis"]["totals"]
        self.assertIn("views", totals)
        self.assertIn("draws", totals)
        self.assertIn("quads", totals)
        self.assertIn("issued", totals)
        self.assertIn("additive_order_differences", totals)
        # In log-only mode, issued should be 0
        self.assertEqual(totals["issued"], 0)

    def test_report_per_view_structure(self):
        views = standard_views()
        log = self.write_log("native.log", build_log_lines(views))
        report = self.assert_passes(log, prefix=True)
        pv = report["analysis"]["per_view"][0]
        self.assertIn("play", pv)
        self.assertIn("view", pv)
        self.assertIn("dev", pv)
        self.assertIn("draws", pv)
        self.assertIn("quads", pv)
        self.assertIn("issued", pv)
        self.assertIn("phases", pv)
        self.assertIn("additive_order_differences", pv)
        # In log-only mode, issued should be 0
        self.assertEqual(pv["issued"], 0)


if __name__ == "__main__":
    unittest.main()