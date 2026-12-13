#!/usr/bin/env python3
"""Synthetic positive and negative tests for tools/renderer_research/level_draw/level_draw.py."""

from __future__ import annotations

import json
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import level_draw  # noqa: E402


def f32_to_hex(val: float) -> str:
    return f"{struct.unpack('>I', struct.pack('>f', val))[0]:08x}"


def mat_to_hex_words(mat: np.ndarray) -> list[str]:
    return [f32_to_hex(float(x)) for x in mat.astype(np.float32).ravel()]


def build_synthetic_fixture(root: Path, name: str = "run") -> tuple[Path, Path]:
    log_path = root / f"{name}.log"
    dump_dir = root / f"{name}_dump"
    dump_dir.mkdir(parents=True, exist_ok=True)

    w, h = 4, 4
    dev_frame = 647
    play = 250

    eye = np.eye(4, dtype=np.float32)
    v_pip = np.array(
        [
            [1.0, 0.0, 0.0, 0.0],
            [0.0, 1.0, 0.0, 0.0],
            [0.0, 0.0, 1.0, 0.0],
            [1.0, 2.0, 3.0, 1.0],
        ],
        dtype=np.float32,
    )
    p_pip = np.array(
        [
            [1.5, 0.0, 0.0, 0.0],
            [0.0, 2.0, 0.0, 0.0],
            [0.0, 0.0, 1.01, 1.0],
            [0.0, 0.0, -0.1, 0.0],
        ],
        dtype=np.float32,
    )
    vp_pip = (v_pip.astype(np.float64) @ p_pip.astype(np.float64)).astype(np.float32)

    v_main = np.array(
        [
            [0.0, 0.0, 1.0, 0.0],
            [0.0, 1.0, 0.0, 0.0],
            [-1.0, 0.0, 0.0, 0.0],
            [4.0, 5.0, 6.0, 1.0],
        ],
        dtype=np.float32,
    )
    p_main = p_pip.copy()
    vp_main = (v_main.astype(np.float64) @ p_main.astype(np.float64)).astype(np.float32)

    # Dynamic scope has different matrices that must be ignored
    v_dyn = v_pip * 99.0

    # Draws:
    # pip: 2 static rows (ord 0 excluded by shader, ord 1 selected)
    # main: 3 static rows (ord 0 selected, ord 1 excluded by reason, ord 2 selected)
    pip_draws = [(1, 200, 10, 0, 0, 32, 10, 50, 0, 30)]
    main_draws = [
        (0, 300, 10, 0, 0, 32, 100, 80, 30, 60),
        (2, 302, 11, 0, 0, 32, 200, 40, 90, 24),
    ]

    lines = [
        f"[13.12.26 15:33:49.315] [100] R4DRAW begin {dev_frame}",
        f"[13.12.26 15:33:49.315] [100] R4DRAW scope pip static 2",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix W {' '.join(mat_to_hex_words(eye))}",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix V {' '.join(mat_to_hex_words(v_pip))}",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix P {' '.join(mat_to_hex_words(p_pip))}",
        f"[13.12.26 15:33:49.315] [100] R4DRAW scope pip dynamic 1",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix W {' '.join(mat_to_hex_words(v_dyn))}",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix V {' '.join(mat_to_hex_words(v_dyn))}",
        f"[13.12.26 15:33:49.315] [100] R4DRAW scope main static 3",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix W {' '.join(mat_to_hex_words(eye))}",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix V {' '.join(mat_to_hex_words(v_main))}",
        f"[13.12.26 15:33:49.315] [100] R4SNAP matrix P {' '.join(mat_to_hex_words(p_main))}",
        f"[13.12.26 15:33:49.315] [100] R4DRAW end {dev_frame} 6",
        f"[13.12.26 15:33:49.320] [100] LEVELINV begin draw {dev_frame} 500",
        "[13.12.26 15:33:49.320] [100] LEVELINV draw pip 0 1 ok 0 199 0 20 n 0 0 0 0 12 - - - - - ok",
        "[13.12.26 15:33:49.320] [100] LEVELINV draw pip 1 2 ok 0 200 0 10 n 0 0 10 0 30 - - - - - ok",
        "[13.12.26 15:33:49.320] [100] LEVELINV draw main 0 3 ok 0 300 0 10 n 0 0 100 30 60 - - - - - ok",
        "[13.12.26 15:33:49.320] [100] LEVELINV draw main 1 0 unsupported 0 301 0 10 n 0 0 180 0 12 - - - - - ok",
        "[13.12.26 15:33:49.320] [100] LEVELINV draw main 2 4 ok 0 302 0 11 n 0 0 200 90 24 - - - - - ok",
        "[13.12.26 15:33:49.320] [100] LEVELINV shader 10 default/wall",
        "[13.12.26 15:33:49.320] [100] LEVELINV shader 11 default/floor",
        "[13.12.26 15:33:49.320] [100] LEVELINV shader 20 effects/glass",
        "[13.12.26 15:33:49.320] [100] LEVELINV vb n 0 1000 32 s0:o0:f3:pos0;s0:o12:c4u8:nrm0",
        "[13.12.26 15:33:49.320] [100] LEVELINV ib n 0 1000",
        f"[13.12.26 15:33:49.320] [100] LEVELINV end draw {dev_frame} 5",
        f"[13.12.26 15:33:49.330] [100] LEVELDRAW begin pip {dev_frame} {play} {w} {h} 2 1",
        "[13.12.26 15:33:49.330] [100] LEVELDRAW_FILTER pip total=2 selected=1 reason=0 not_level=0 type=0 set=0 lod=0 pass=0 shader=1",
        f"[13.12.26 15:33:49.330] [100] LEVELDRAW vp pip {' '.join(mat_to_hex_words(vp_pip))}",
        *[f"[13.12.26 15:33:49.330] [100] LEVELDRAW draw pip {' '.join(str(x) for x in d)}" for d in pip_draws],
        "[13.12.26 15:33:49.330] [100] LEVELDRAW end pip 1",
        f"[13.12.26 15:33:49.335] [100] LEVELDRAW begin main {dev_frame} {play} {w} {h} 3 2",
        "[13.12.26 15:33:49.335] [100] LEVELDRAW_FILTER main total=3 selected=2 reason=1 not_level=0 type=0 set=0 lod=0 pass=0 shader=0",
        f"[13.12.26 15:33:49.335] [100] LEVELDRAW vp main {' '.join(mat_to_hex_words(vp_main))}",
        *[f"[13.12.26 15:33:49.335] [100] LEVELDRAW draw main {' '.join(str(x) for x in d)}" for d in main_draws],
        "[13.12.26 15:33:49.335] [100] LEVELDRAW end main 2",
    ]
    log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")

    for vname, draws in (("pip", pip_draws), ("main", main_draws)):
        id_arr = np.zeros((h, w), dtype="<u4")
        color_arr = np.zeros((h, w, 4), dtype=np.uint8)
        depth_arr = np.ones((h, w), dtype="<f4")

        # Foreground pixels using valid visual IDs (+1)
        id_arr[1, 1] = draws[0][1] + 1
        color_arr[1, 1] = [draws[0][2], 0, 0, 255]
        depth_arr[1, 1] = 0.25

        if len(draws) > 1:
            id_arr[2, 2] = draws[1][1] + 1
            color_arr[2, 2] = [draws[1][2], 0, 0, 255]
            depth_arr[2, 2] = 0.50

        (dump_dir / f"{vname}.id.raw").write_bytes(id_arr.tobytes())
        (dump_dir / f"{vname}.color.raw").write_bytes(color_arr.tobytes())
        (dump_dir / f"{vname}.depth.raw").write_bytes(depth_arr.tobytes())
        receipt_lines = [" ".join(str(x) for x in d) for d in draws]
        (dump_dir / f"{vname}.issued").write_bytes(("\n".join(receipt_lines) + "\n").encode("ascii"))

    return log_path, dump_dir


class TestLevelDraw(unittest.TestCase):
    def run_cli(self, args: list[str]) -> tuple[int, dict]:
        with tempfile.TemporaryDirectory() as tmp:
            out_json = Path(tmp) / "out.json"
            rc = level_draw.main([*args, "--output", str(out_json)])
            data = json.loads(out_json.read_text(encoding="utf-8"))
            return rc, data

    def test_single_positive(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertEqual(rc, 0, data["errors"])
            self.assertTrue(data["ok"])
            self.assertEqual(data["primary"]["diagnostic"]["pip"]["selected_count"], 1)
            self.assertEqual(data["primary"]["diagnostic"]["main"]["selected_count"], 2)

    def test_pair_positive(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            rc, data = self.run_cli(
                [
                    "--log", str(log_a),
                    "--dump", str(dump_a),
                    "--other-log", str(log_b),
                    "--other-dump", str(dump_b),
                    "--play", "250",
                ]
            )
            self.assertEqual(rc, 0, data["errors"])
            self.assertTrue(data["ok"])
            self.assertTrue(data["pair_comparison"]["vp_exact_bits_match"]["pip"])
            self.assertTrue(data["pair_comparison"]["images"]["main"]["depth"]["exact_bytes"])

    def test_leveldraw_fault_and_error_fail(self):
        for marker in ("LEVELDRAW_FAULT injected_test", "LEVELDRAW error r4diag_test"):
            with tempfile.TemporaryDirectory() as tmp:
                log_p, dump_p = build_synthetic_fixture(Path(tmp))
                txt = log_p.read_text(encoding="utf-8") + f"[13.12.26 15:33:49.340] [100] {marker}\n"
                log_p.write_text(txt, encoding="utf-8")
                rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
                self.assertNotEqual(rc, 0)
                self.assertFalse(data["ok"])

    def test_wrong_view_order_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            # Swap pip and main LEVELDRAW blocks
            idx = txt.index("[13.12.26 15:33:49.330] [100] LEVELDRAW begin pip")
            idx_main = txt.index("[13.12.26 15:33:49.335] [100] LEVELDRAW begin main")
            pip_blk = txt[idx:idx_main]
            main_blk = txt[idx_main:]
            log_p.write_text(txt[:idx] + main_blk + pip_blk, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("invalid_leveldraw_view_order" in e for e in data["errors"]))

    def test_vp_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            bad_word = f32_to_hex(1.5001)
            txt = txt.replace(f"LEVELDRAW vp pip {f32_to_hex(1.5)}", f"LEVELDRAW vp pip {bad_word}")
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("vp_matrix_mismatch_pip" in e for e in data["errors"]))

    def test_w_not_identity_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            txt = txt.replace("R4SNAP matrix W 3f800000", "R4SNAP matrix W 40000000", 1)
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("W_not_identity" in e for e in data["errors"]))

    def test_unbound_id_empty_fg_and_bad_depth_fail(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            # Unbound ID
            id_arr = np.frombuffer((dump_p / "pip.id.raw").read_bytes(), dtype="<u4").copy()
            id_arr[0] = 9999
            (dump_p / "pip.id.raw").write_bytes(id_arr.tobytes())
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("unbound_id_pip" in e for e in data["errors"]))

            # Empty foreground
            (dump_p / "pip.id.raw").write_bytes(np.zeros(16, dtype="<u4").tobytes())
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("empty_foreground:pip" in e for e in data["errors"]))

        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            d_arr = np.frombuffer((dump_p / "main.depth.raw").read_bytes(), dtype="<f4").copy()
            d_arr[0] = np.nan
            (dump_p / "main.depth.raw").write_bytes(d_arr.tobytes())
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("nonfinite_depth_main" in e for e in data["errors"]))

            d_arr[0] = 1.5
            (dump_p / "main.depth.raw").write_bytes(d_arr.tobytes())
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("out_of_range_depth_main" in e for e in data["errors"]))

    def test_extra_or_missing_dump_file_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            (dump_p / "extra.txt").write_text("oops", encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("extra_dump_files" in e for e in data["errors"]))

            (dump_p / "extra.txt").unlink()
            (dump_p / "main.issued").unlink()
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("missing_dump_files" in e for e in data["errors"]))

    def test_pair_reports_changed_pixels_even_with_failing_receipt(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")

            # Drop a receipt row in b
            (dump_b / "main.issued").write_bytes(b"0 300 10 0 0 32 100 80 30 60\n")

            # Modify 1 pixel in id, 1 in color, 1 in depth
            id_b = np.frombuffer((dump_b / "main.id.raw").read_bytes(), dtype="<u4").copy()
            id_b[0] = 301
            (dump_b / "main.id.raw").write_bytes(id_b.tobytes())

            col_b = np.frombuffer((dump_b / "main.color.raw").read_bytes(), dtype=np.uint8).reshape((-1, 4)).copy()
            col_b[3, 1] = 77
            (dump_b / "main.color.raw").write_bytes(col_b.tobytes())

            dep_b = np.frombuffer((dump_b / "main.depth.raw").read_bytes(), dtype="<f4").copy()
            dep_b[4] = 0.75
            (dump_b / "main.depth.raw").write_bytes(dep_b.tobytes())

            rc, data = self.run_cli(
                [
                    "--log", str(log_a),
                    "--dump", str(dump_a),
                    "--other-log", str(log_b),
                    "--other-dump", str(dump_b),
                    "--play", "250",
                ]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("receipt_mismatch_main" in e for e in data["errors"]))
            imgs = data["pair_comparison"]["images"]["main"]
            self.assertEqual(imgs["id"]["changed_pixels"], 1)
            self.assertEqual(imgs["color"]["changed_pixels"], 1)
            self.assertEqual(imgs["depth"]["changed_pixels"], 1)

    def test_vertex_count_oob_and_pair_mismatch_fail(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            # baseVertex=10, vertexCount=50 -> change vertexCount to 995 (> 1000)
            txt = txt.replace("LEVELDRAW draw pip 1 200 10 0 0 32 10 50 0 30", "LEVELDRAW draw pip 1 200 10 0 0 32 10 995 0 30")
            log_p.write_text(txt, encoding="utf-8")
            (dump_p / "pip.issued").write_bytes(b"1 200 10 0 0 32 10 995 0 30\n")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("leveldraw_vb_bounds_exceeded_pip" in e for e in data["errors"]))

        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            txt_b = log_b.read_text(encoding="utf-8").replace(
                "LEVELDRAW draw pip 1 200 10 0 0 32 10 50 0 30",
                "LEVELDRAW draw pip 1 200 10 0 0 32 10 51 0 30",
            )
            log_b.write_text(txt_b, encoding="utf-8")
            (dump_b / "pip.issued").write_bytes(b"1 200 10 0 0 32 10 51 0 30\n")
            rc, data = self.run_cli(
                [
                    "--log", str(log_a),
                    "--dump", str(dump_a),
                    "--other-log", str(log_b),
                    "--other-dump", str(dump_b),
                    "--play", "250",
                ]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("pair_draws_mismatch_pip" in e for e in data["errors"]))

    def test_filter_mismatch_and_multiple_r4snap_v_fail(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8").replace("shader=1", "shader=2")
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("filter_sum_mismatch_pip" in e for e in data["errors"]))

        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            extra_v = "[13.12.26 15:33:49.315] [100] R4SNAP matrix V " + " ".join(["3f800000"] * 16) + "\n"
            txt = txt.replace("[13.12.26 15:33:49.315] [100] R4DRAW scope pip dynamic 1\n", extra_v + "[13.12.26 15:33:49.315] [100] R4DRAW scope pip dynamic 1\n")
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("r4snap_pip_V_unique_count:2" in e for e in data["errors"]))

    def test_shared_wrong_material_color_and_bg_depth_fail_in_pair(self):
        # Matching wrong images in both runs must fail (formerly passed in pair mode).
        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            for dump_p in (dump_a, dump_b):
                col = np.frombuffer((dump_p / "pip.color.raw").read_bytes(), dtype=np.uint8).reshape((4, 4, 4)).copy()
                col[1, 1] = [99, 0, 0, 255]  # wrong material color (expected 10)
                (dump_p / "pip.color.raw").write_bytes(col.tobytes())
            rc, data = self.run_cli(
                ["--log", str(log_a), "--dump", str(dump_a), "--other-log", str(log_b), "--other-dump", str(dump_b), "--play", "250"]
            )
            self.assertNotEqual(rc, 0)
            self.assertFalse(data["ok"])
            self.assertTrue(any("fg_color_mismatch_pip" in e for e in data["errors"]))

        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            for dump_p in (dump_a, dump_b):
                col = np.frombuffer((dump_p / "pip.color.raw").read_bytes(), dtype=np.uint8).reshape((4, 4, 4)).copy()
                col[0, 0] = [1, 0, 0, 255]  # nonzero background color
                (dump_p / "pip.color.raw").write_bytes(col.tobytes())
            rc, data = self.run_cli(
                ["--log", str(log_a), "--dump", str(dump_a), "--other-log", str(log_b), "--other-dump", str(dump_b), "--play", "250"]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("nonzero_bg_color_pip" in e for e in data["errors"]))

        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            for dump_p in (dump_a, dump_b):
                dep = np.frombuffer((dump_p / "pip.depth.raw").read_bytes(), dtype="<f4").reshape((4, 4)).copy()
                dep[0, 0] = 0.5  # background id==0 with depth != 1.0
                dep[1, 1] = 1.0  # foreground id!=0 with depth == 1.0
                (dump_p / "pip.depth.raw").write_bytes(dep.tobytes())
            rc, data = self.run_cli(
                ["--log", str(log_a), "--dump", str(dump_a), "--other-log", str(log_b), "--other-dump", str(dump_b), "--play", "250"]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("bg_depth_not_one_pip" in e for e in data["errors"]))
            self.assertTrue(any("fg_depth_is_one_pip" in e for e in data["errors"]))

    def test_material_24bit_visual_overflow_and_conflicting_mapping_fail(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            txt = txt.replace("LEVELDRAW draw pip 1 200 10 ", "LEVELDRAW draw pip 1 200 16777216 ")
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("material_exceeds_24bits_pip" in e for e in data["errors"]))

        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            txt = txt.replace("LEVELDRAW draw pip 1 200 10 ", "LEVELDRAW draw pip 1 4294967295 10 ")
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("visual_id_overflow_pip" in e for e in data["errors"]))

        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8")
            # Make both main draws use visual=300 with different materials (10 vs 11)
            txt = txt.replace("LEVELDRAW draw main 2 302 11 ", "LEVELDRAW draw main 2 300 11 ")
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("conflicting_visual_material_main:300(10!=11)" in e for e in data["errors"]))

    def test_untrusted_huge_id_and_nonfinite_depth_valid_json(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            id_arr = np.frombuffer((dump_p / "pip.id.raw").read_bytes(), dtype="<u4").copy()
            id_arr[0] = 0xFFFFFFFF
            (dump_p / "pip.id.raw").write_bytes(id_arr.tobytes())

            dep_arr = np.frombuffer((dump_p / "main.depth.raw").read_bytes(), dtype="<f4").copy()
            dep_arr[0] = np.inf
            (dump_p / "main.depth.raw").write_bytes(dep_arr.tobytes())

            out_json = Path(tmp) / "out.json"
            rc = level_draw.main(["--log", str(log_p), "--dump", str(dump_p), "--play", "250", "--output", str(out_json)])
            self.assertNotEqual(rc, 0)

            def reject_const(tok: str):
                raise ValueError(f"Invalid JSON constant: {tok}")

            data = json.loads(out_json.read_text(encoding="utf-8"), parse_constant=reject_const)
            self.assertTrue(any("unbound_id_pip" in e for e in data["errors"]))
            self.assertTrue(any("nonfinite_depth_main" in e for e in data["errors"]))

    def test_pair_rejects_diff_dims_dev_frames_and_input_vp_bits(self):
        # Differing dimensions
        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            txt_b = log_b.read_text(encoding="utf-8").replace("LEVELDRAW begin pip 647 250 4 4 2 1", "LEVELDRAW begin pip 647 250 8 8 2 1")
            log_b.write_text(txt_b, encoding="utf-8")
            rc, data = self.run_cli(
                ["--log", str(log_a), "--dump", str(dump_a), "--other-log", str(log_b), "--other-dump", str(dump_b), "--play", "250"]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("pair_dimensions_mismatch_pip" in e for e in data["errors"]))

        # Differing device frames
        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            txt_b = log_b.read_text(encoding="utf-8").replace(" 647", " 648")
            log_b.write_text(txt_b, encoding="utf-8")
            rc, data = self.run_cli(
                ["--log", str(log_a), "--dump", str(dump_a), "--other-log", str(log_b), "--other-dump", str(dump_b), "--play", "250"]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("pair_dev_frame_mismatch:647!=648" in e for e in data["errors"]))

        # Mismatched input VP bits (R4SNAP matrix V differs in LSB, LEVELDRAW vp untouched)
        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            txt_b = log_b.read_text(encoding="utf-8").replace("R4SNAP matrix V 3f800000", "R4SNAP matrix V 3f800001", 1)
            log_b.write_text(txt_b, encoding="utf-8")
            rc, data = self.run_cli(
                ["--log", str(log_a), "--dump", str(dump_a), "--other-log", str(log_b), "--other-dump", str(dump_b), "--play", "250"]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("pair_r4snap_v_bits_mismatch_pip" in e for e in data["errors"]))

    def test_leveldraw_filter_required_order_reconcile_and_pair_agree(self):
        # Missing LEVELDRAW_FILTER
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            lines = [ln for ln in log_p.read_text(encoding="utf-8").splitlines() if "LEVELDRAW_FILTER pip" not in ln]
            log_p.write_text("\n".join(lines) + "\n", encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("missing_leveldraw_filter:pip" in e for e in data["errors"]))

        # LEVELDRAW_FILTER after LEVELDRAW vp
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            lines = log_p.read_text(encoding="utf-8").splitlines()
            idx_f = next(i for i, ln in enumerate(lines) if "LEVELDRAW_FILTER pip" in ln)
            idx_vp = next(i for i, ln in enumerate(lines) if "LEVELDRAW vp pip" in ln)
            lines[idx_f], lines[idx_vp] = lines[idx_vp], lines[idx_f]
            log_p.write_text("\n".join(lines) + "\n", encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("leveldraw_filter_after_vp_line_" in e for e in data["errors"]))

        # Category counts disagree with LEVELINV even when sum == total
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            txt = log_p.read_text(encoding="utf-8").replace(
                "LEVELDRAW_FILTER pip total=2 selected=1 reason=0 not_level=0 type=0 set=0 lod=0 pass=0 shader=1",
                "LEVELDRAW_FILTER pip total=2 selected=1 reason=1 not_level=0 type=0 set=0 lod=0 pass=0 shader=0",
            )
            log_p.write_text(txt, encoding="utf-8")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("filter_vs_levelinv_mismatch_pip_reason:1!=0" in e for e in data["errors"]))
            self.assertTrue(any("filter_vs_levelinv_mismatch_pip_shader:0!=1" in e for e in data["errors"]))

        # Pair must agree on filter stats
        with tempfile.TemporaryDirectory() as tmp:
            log_a, dump_a = build_synthetic_fixture(Path(tmp), "a")
            log_b, dump_b = build_synthetic_fixture(Path(tmp), "b")
            txt_b = log_b.read_text(encoding="utf-8")
            txt_b = txt_b.replace(
                "LEVELINV draw pip 0 1 ok 0 199 0 20 n 0 0 0 0 12 - - - - - ok",
                "LEVELINV draw pip 0 1 unsupported 0 199 0 20 n 0 0 0 0 12 - - - - - ok",
            ).replace(
                "LEVELDRAW_FILTER pip total=2 selected=1 reason=0 not_level=0 type=0 set=0 lod=0 pass=0 shader=1",
                "LEVELDRAW_FILTER pip total=2 selected=1 reason=1 not_level=0 type=0 set=0 lod=0 pass=0 shader=0",
            )
            log_b.write_text(txt_b, encoding="utf-8")
            rc, data = self.run_cli(
                ["--log", str(log_a), "--dump", str(dump_a), "--other-log", str(log_b), "--other-dump", str(dump_b), "--play", "250"]
            )
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("pair_filter_mismatch_pip" in e for e in data["errors"]))

    def test_symlinks_rejected_without_reading_and_raw_size_checked_before_read(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_p = Path(tmp)
            log_p, dump_p = build_synthetic_fixture(tmp_p)
            sym_log = tmp_p / "sym.log"
            try:
                os.symlink(tmp_p / "nonexistent.log", sym_log)
            except OSError as e:
                self.skipTest(f"symlink creation unavailable: {e}")

            rc, data = self.run_cli(["--log", str(sym_log), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("symlink_log:" in e for e in data["errors"]))

            # Symlink inside dump directory
            (dump_p / "pip.id.raw").unlink()
            os.symlink(tmp_p / "nonexistent.raw", dump_p / "pip.id.raw")
            rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("symlink_in_dump:pip.id.raw" in e for e in data["errors"]))

        # Wrong raw size must fail without calling read_bytes on that file
        with tempfile.TemporaryDirectory() as tmp:
            log_p, dump_p = build_synthetic_fixture(Path(tmp))
            bad_raw = dump_p / "pip.color.raw"
            bad_raw.write_bytes(b"\x00")
            orig_read_bytes = Path.read_bytes

            def guarded_read_bytes(self_path: Path) -> bytes:
                if self_path.name == "pip.color.raw":
                    raise AssertionError("read_bytes must not be called on wrong-sized raw file")
                return orig_read_bytes(self_path)

            with mock.patch.object(Path, "read_bytes", guarded_read_bytes):
                rc, data = self.run_cli(["--log", str(log_p), "--dump", str(dump_p), "--play", "250"])
            self.assertNotEqual(rc, 0)
            self.assertTrue(any("raw_size_mismatch_pip_color:1!=64" in e for e in data["errors"]))


if __name__ == "__main__":
    unittest.main()
