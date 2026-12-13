#!/usr/bin/env python3
"""Synthetic positive and negative tests for tools/renderer_research/level_live/level_live.py."""

from __future__ import annotations

import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import level_live  # noqa: E402

UINT32_MAX = 0xFFFFFFFF


def f32_to_hex(val: float) -> str:
    return f"{struct.unpack('<I', struct.pack('<f', val))[0]:08x}"


def mat_to_hex_words(mat: np.ndarray) -> list[str]:
    return [f32_to_hex(float(x)) for x in mat.astype(np.float32).ravel()]


def vp_for(play: int) -> np.ndarray:
    mat = np.eye(4, dtype=np.float32)
    mat[0, 3] = float(play) * 0.5
    mat[1, 3] = float(play) * -0.25
    mat[2, 3] = 1.0 + float(play) * 0.01
    return mat


def make_draws(count: int) -> list[tuple[int, ...]]:
    return [
        (i, 100 + i, 10 + (i % 7), 0, 0, 32, 10 * i, 50, 3 * i, 30) for i in range(count)
    ]


def view_line(dev: int, play: int, view: str, sector: int, gen: int, w: int, h: int,
              draws: list[tuple[int, ...]], vp: np.ndarray, digest: str | None = None) -> str:
    if digest is None:
        digest = level_live.fnv1a64_words(draws)
    vp_str = " ".join(mat_to_hex_words(vp))
    return (
        f"LEVELIVE view {dev} {play} {view} {sector} {gen} {w} {h} {len(draws)} {digest} {vp_str}"
    )


def present_line(dev: int, play: int, main: list[tuple[int, ...]] | None,
                 pip: list[tuple[int, ...]] | None, main_digest: str | None = None,
                 pip_digest: str | None = None) -> str:
    md = main_digest if main_digest is not None else (
        level_live.fnv1a64_words(main) if main is not None else "-")
    pd = pip_digest if pip_digest is not None else (
        level_live.fnv1a64_words(pip) if pip is not None else "-")
    mc = len(main) if main is not None else 0
    pc = len(pip) if pip is not None else 0
    return f"LEVELIVE present {dev} {play} {mc} {md} {pc} {pd} import=0"


def write_sample(dump_root: Path, play: int, view: str, w: int, h: int,
                 draws: list[tuple[int, ...]], corrupt_depth: bool = False,
                 corrupt_pixels: bool = False) -> None:
    d = dump_root / f"f{play}"
    d.mkdir(parents=True, exist_ok=True)
    issued = "".join(" ".join(str(v) for v in row) + "\n" for row in draws)
    (d / f"{view}.issued").write_bytes(issued.encode("ascii"))
    id_arr = np.zeros((h, w), dtype="<u4")
    color_arr = np.zeros((h, w), dtype="<u4")
    depth_arr = np.ones((h, w), dtype="<f4")
    if draws:
        id_arr[0, 0] = draws[0][1] + 1
        color_arr[0, 0] = (draws[0][2] | 0xFF000000)
        depth_arr[0, 0] = np.float32(0.5)
    if corrupt_depth and draws:
        depth_arr[0, 0] = np.float32(np.nan)
    if corrupt_pixels:
        color_arr[0, 0] = np.uint32(0xFF000001)
    (d / f"{view}.id.raw").write_bytes(id_arr.tobytes())
    (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
    (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())


def build_fixture(root: Path, name: str = "native", frames=(0, 1, 2), with_pip: bool = True,
                  w: int = 4, h: int = 4, gen: int = 7) -> tuple[Path, Path]:
    """Build a synthetic native log + dump root. Returns (log_path, dump_root)."""
    log_path = root / f"{name}.log"
    dump_root = root / f"{name}_dump"
    dump_root.mkdir(parents=True, exist_ok=True)
    lines: list[str] = []
    dev = 100
    for play in range(0, max(frames) + 1):
        main_draws = make_draws(2 + (play % 2))
        pip_draws = make_draws(1) if with_pip else None
        vp_main = vp_for(play)
        vp_pip = vp_for(play + 1000)
        if play in frames:
            write_sample(dump_root, play, "main", w, h, main_draws)
            if with_pip:
                write_sample(dump_root, play, "pip", w, h, pip_draws or [])
        if with_pip and pip_draws is not None:
            lines.append(view_line(dev, play, "pip", -1, gen, w, h, pip_draws, vp_pip))
        lines.append(view_line(dev, play, "main", 5, gen, w, h, main_draws, vp_main))
        lines.append(present_line(dev, play, main_draws, pip_draws))
        dev += 1
    log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return log_path, dump_root


def build_control(root: Path, native_log: Path, native_dump: Path, name: str = "control",
                  frames=(0, 1, 2), mutate: str | None = None) -> tuple[Path, Path]:
    """Copy the native fixture as the R4 control, optionally mutating it."""
    log_path = root / f"{name}.log"
    dump_root = root / f"{name}_dump"
    text = native_log.read_text(encoding="utf-8")
    if mutate == "pixel":
        for play in frames:
            write_sample(dump_root, play, "main", 4, 4, make_draws(2 + (play % 2)),
                         corrupt_pixels=True)
            write_sample(dump_root, play, "pip", 4, 4, make_draws(1))
    else:
        import shutil
        if dump_root.exists():
            shutil.rmtree(dump_root)
        shutil.copytree(native_dump, dump_root)
    if mutate == "digest":
        text = text.replace(
            level_live.fnv1a64_words(make_draws(2)), "0000000000000000", 1)
    log_path.write_text(text, encoding="utf-8")
    return log_path, dump_root


class LevelLiveTests(unittest.TestCase):
    def run_cli(self, *argv: str) -> int:
        return level_live.main(list(argv))

    def test_positive_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0, 1, 2))
            olog, odump = build_control(root, log, dump)
            out = root / "report.json"
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--other-log", str(olog), "--other-dump", str(odump),
                              "--frames", "0,1,2", "--last", "2", "--output", str(out))
            self.assertEqual(rc, 0, out.read_text() if out.exists() else "")
            report = json.loads(out.read_text())
            self.assertTrue(report["ok"])

    def test_swapped_ordering_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0, 1))
            lines = log.read_text().splitlines()
            # Swap pip and main within the first frame (lines 0 and 1).
            lines[0], lines[1] = lines[1], lines[0]
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,1")
            self.assertEqual(rc, 1)

    def test_dropped_present_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0, 1))
            lines = [l for l in log.read_text().splitlines() if not l.startswith("LEVELIVE present 101")]
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,1")
            self.assertEqual(rc, 1)

    def test_mismatched_digest_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0, 1))
            good = level_live.fnv1a64_words(make_draws(2))
            lines = log.read_text().replace(good, "ffffffffffffffff", 1)
            log.write_text(lines)
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,1")
            self.assertEqual(rc, 1)

    def test_stale_camera_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0, 1, 2))
            same = " ".join(mat_to_hex_words(vp_for(0)))
            lines = []
            for line in log.read_text().splitlines():
                if " main " in line and line.startswith("LEVELIVE view"):
                    parts = line.split()
                    parts[11:27] = same.split()
                    line = " ".join(parts)
                lines.append(line)
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,1,2")
            self.assertEqual(rc, 1)

    def test_invalid_depth_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0,))
            write_sample(dump, 0, "main", 4, 4, make_draws(2), corrupt_depth=True)
            write_sample(dump, 0, "pip", 4, 4, make_draws(1))
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_wrong_shared_pixels_fail_in_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0, 1))
            olog, odump = build_control(root, log, dump, mutate="pixel")
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--other-log", str(olog), "--other-dump", str(odump),
                              "--frames", "0,1")
            self.assertEqual(rc, 1)

    def test_gapless_main_and_edge_uint32max(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0, 2))
            lines = log.read_text().splitlines()
            # Remove the play=1 main row and its present (dev 101) to create a gap.
            kept = [l for l in lines if " 101 " not in l]
            log.write_text("\n".join(kept) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,2", "--last", "2")
            self.assertEqual(rc, 1)
            # Edge UINT32_MAX rows are allowed.
            log2, dump2 = build_fixture(root, "edge", frames=(0,))
            text = log2.read_text()
            lead = (view_line(99, UINT32_MAX, "main", -1, 7, 4, 4, [], vp_for(0)) + "\n"
                    + present_line(99, UINT32_MAX, [], None))
            trail = (view_line(101, UINT32_MAX, "main", -1, 7, 4, 4, [], vp_for(0)) + "\n"
                     + present_line(101, UINT32_MAX, [], None))
            log2.write_text(lead + "\n" + text + "\n" + trail + "\n")
            rc = self.run_cli("--log", str(log2), "--dump", str(dump2), "--frames", "0")
            self.assertEqual(rc, 0)

    def test_levelive_error_and_import_fail(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0,))
            log.write_text(log.read_text() + "LEVELIVE error boom\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)
            log2, dump2 = build_fixture(root, "native2", frames=(0,))
            log2.write_text(log2.read_text().replace("import=0", "import=1", 1))
            rc = self.run_cli("--log", str(log2), "--dump", str(dump2), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_prefixed_lines_accepted(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_fixture(root, "native", frames=(0,))
            lines = [
                f"[13.12.2026 10:00:00.123] [thread] {l}" if l.startswith("LEVELIVE") else l
                for l in log.read_text().splitlines()
            ]
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 0)


if __name__ == "__main__":
    unittest.main()
