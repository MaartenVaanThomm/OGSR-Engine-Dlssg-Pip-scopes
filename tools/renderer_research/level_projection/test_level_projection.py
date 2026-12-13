#!/usr/bin/env python3
"""Synthetic positive and negative tests for tools/renderer_research/level_projection/.

Builds a tiny self-contained level (level + level.geom), a one-row route CSV and a
synthetic f<play> dump in a temp directory, then exercises the validator end to end.
No private paths or assets are used.
"""

from __future__ import annotations

import csv
import itertools
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import level_projection as lp  # noqa: E402

WIDTH = 160
HEIGHT = 160
PLAY = 5
MATERIAL_DEFAULT = 1  # 'default/test'
MATERIAL_OTHER = 2  # 'other/x'

VIEW = np.eye(4, dtype=np.float32)
NEAR, FAR = 1.0, 100.0
SCALE = np.float32(5.0)
A = np.float32(FAR / (FAR - NEAR))
B = np.float32(-NEAR * FAR / (FAR - NEAR))
# Row-vector layout (matching the route CSV / engine memory order): the oracle
# computes [x, y, z, 1] @ V @ P, so P here is the transposed DX projection.
PROJ = np.array(
    [[SCALE, 0, 0, 0], [0, SCALE, 0, 0], [0, 0, A, 1], [0, 0, B, 0]], dtype=np.float32
)
VP64 = VIEW.astype(np.float64) @ PROJ.astype(np.float64)
PROBE = np.array([0.0, 0.0, 10.0, 1.0]) @ VP64
EXPECTED_DEPTH = float(PROBE[2] / PROBE[3])  # constant over the z=10 plane

TRIANGLE = [(-6.0, -6.0, 10.0), (6.0, -6.0, 10.0), (0.0, 6.0, 10.0)]

# Cancellation regression camera: a -6000 view translation composed against the
# projection depth row (A ~ 1.01) cancels to a small depth offset whose final
# float32 add rounds ~ULP(6000) away from the float64 result. The only
# differing element of the composed matrix is [3][2], the depth translation
# term; for a triangle sitting 1.001 units from the camera that ~3.5e-4 offset
# lands directly in the compared depth and exceeds DEPTH_ATOL — the exact
# false-failure mode that float64 V @ P produced on real pilot captures.
CANCEL_TZ = np.float32(-6000.0)
CANCEL_VIEW = np.array(
    [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, CANCEL_TZ, 1]], dtype=np.float32
)
CANCEL_SCALE = np.float32(0.5)  # keeps the wide triangle covering the grid pixels
CANCEL_PROJ = np.array(
    [[CANCEL_SCALE, 0, 0, 0], [0, CANCEL_SCALE, 0, 0], [0, 0, A, 1], [0, 0, B, 0]],
    dtype=np.float32,
)
CANCEL_PLAY = 6
CANCEL_Z = float(np.float32(-float(CANCEL_TZ) + 1.001))  # 1.001 view-space depth
CANCEL_TRIANGLE = [(x, y, CANCEL_Z) for x, y, _ in TRIANGLE]

STRIDE = 16  # float3 position at offset 0 + float4 at offset 12

GOOD_RECEIPT = f"0 0 {MATERIAL_DEFAULT} 0 0 {STRIDE} 0 3 0 3\n"


def container(chunks: list[tuple[int, bytes]]) -> bytes:
    return b"".join(struct.pack("<II", cid, len(data)) + data for cid, data in chunks)


def visual_entry(type_byte: int, material: int, geom: tuple[int, ...] = (0, 0, 3, 0, 0, 3)) -> bytes:
    return container([
        (1, bytes([3, type_byte]) + struct.pack("<H", material)),
        (21, struct.pack("<6I", *geom)),
        (22, struct.pack("<I", 0)),  # inert extra chunk, present on real entries too
    ])


def build_level(level_dir: Path, triangle: list[tuple[float, float, float]] = TRIANGLE) -> Path:
    level_dir.mkdir(parents=True)
    shaders = struct.pack("<I", 3) + b"\0" + b"default/test\0" + b"other/x\0"
    visuals = container([
        (0, visual_entry(0, MATERIAL_DEFAULT)),
        (1, visual_entry(7, MATERIAL_DEFAULT)),  # tree-like visual, type != 0
        (2, visual_entry(0, MATERIAL_OTHER)),  # non-default shader
        (3, visual_entry(0, MATERIAL_DEFAULT, geom=(0, 0, 3, 0, 1, 3))),  # corrupt source range
    ])
    (level_dir / "level").write_bytes(container([(2, shaders), (3, visuals)]))

    decl = (
        struct.pack("<BBHBBBB", 0, 0, 0, 2, 0, 0, 0)  # stream 0, offset 0, float3 (12)
        + struct.pack("<BBHBBBB", 0, 0, 12, 4, 0, 0, 0)  # stream 0, offset 12, color (4) -> stride 16
        + struct.pack("<BBHBBBB", 255, 0, 0, 0, 0, 0, 0)  # END
    )
    verts = b"".join(struct.pack("<3f", *p) + struct.pack("<f", 0.0) for p in triangle)
    vb = struct.pack("<I", 1) + decl + struct.pack("<I", 3) + verts
    ib = struct.pack("<I", 1) + struct.pack("<I", 3) + struct.pack("<3H", 0, 1, 2)
    (level_dir / "level.geom").write_bytes(container([(9, vb), (10, ib), (11, struct.pack("<I", 0))]))
    return level_dir


def _fmt(value: float) -> str:
    return f"{np.float32(value):.9g}"  # 9 significant digits round-trip float32


def build_route(path: Path, plays: list[int], view: np.ndarray = VIEW,
                proj: np.ndarray = PROJ) -> Path:
    header = ["route_idx", "replay_frame", "play_frame"] + [f"view{i}" for i in range(16)] + [f"proj{i}" for i in range(16)]
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.writer(handle)
        writer.writerow(header)
        for idx, play in enumerate(plays):
            row = [idx, idx, play]
            row += [_fmt(v) for v in view.ravel()]
            row += [_fmt(v) for v in proj.ravel()]
            writer.writerow(row)
    return path


def write_sample(dump: Path, play: int, issued: str, ids: np.ndarray, depths: np.ndarray) -> None:
    folder = dump / f"f{play}"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "main.issued").write_bytes(issued.encode("ascii"))
    ids.astype("<u4", copy=False).tofile(folder / "main.id.raw")
    depths.astype("<f4", copy=False).tofile(folder / "main.depth.raw")


def reject_constant(token: str) -> float:
    raise ValueError(f"non-finite JSON constant: {token}")


class LevelProjectionTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.level_dir = build_level(self.root / "level")
        self.route = build_route(self.root / "route.csv", [PLAY])
        self.dump = self.root / "dump"
        self.dump.mkdir()
        ids = np.full((HEIGHT, WIDTH), 1, dtype=np.uint32)  # visual 0 -> id 1
        depths = np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH), dtype=np.float32)
        write_sample(self.dump, PLAY, GOOD_RECEIPT, ids, depths)
        self._counter = itertools.count()

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def run_tool(self, *, dump: Path | None = None, route: Path | None = None,
                 level_dir: Path | None = None, frames: str = f"{PLAY}",
                 width: int = WIDTH, height: int = HEIGHT) -> tuple[int, dict]:
        report_path = self.root / f"report-{next(self._counter)}.json"
        code = lp.run([
            "--level-dir", str(level_dir or self.level_dir),
            "--route", str(route or self.route),
            "--dump", str(dump or self.dump),
            "--frames", frames,
            "--output", str(report_path),
            "--width", str(width),
            "--height", str(height),
        ])
        text = report_path.read_text(encoding="utf-8")
        report = json.loads(text, parse_constant=reject_constant)  # fails on NaN/Infinity
        return code, report

    # -- positive ----------------------------------------------------------

    def test_positive_sample_passes(self) -> None:
        code, report = self.run_tool()
        self.assertEqual(code, 0)
        self.assertTrue(report["ok"])
        sample = report["samples"][0]
        self.assertEqual(sample["issued_lines"], 1)
        self.assertEqual(sample["eligible"], 1)
        self.assertEqual(sample["rejected_count"], 0)
        self.assertEqual(sample["checked_points"], 4)
        self.assertEqual(sample["grid_points"], 4)
        self.assertEqual(sample["id_mismatch_count"], 0)
        self.assertEqual(sample["depth_mismatch_count"], 0)
        self.assertLessEqual(sample["max_abs_depth_error"], lp.DEPTH_ATOL)
        self.assertEqual(len(sample["example_rays"]), 4)
        ray = sample["example_rays"][0]
        self.assertEqual(ray["expected_id"], 1)
        self.assertEqual(ray["file_id"], 1)
        self.assertAlmostEqual(ray["expected_depth"], EXPECTED_DEPTH, places=7)
        self.assertGreaterEqual(ray["min_bary"], lp.MIN_WINNER_BARY)
        self.assertEqual(report["totals"]["id_mismatches"], 0)
        self.assertEqual(report["totals"]["depth_mismatches"], 0)

    def test_depth_error_within_atol_passes(self) -> None:
        depths = np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH), dtype=np.float32)
        depths[40, 40] = np.float32(depths[40, 40] + np.float32(5e-6))
        write_sample(self.dump, PLAY, GOOD_RECEIPT, np.full((HEIGHT, WIDTH), 1, np.uint32), depths)
        code, report = self.run_tool()
        self.assertEqual(code, 0)
        self.assertTrue(report["ok"])
        self.assertEqual(report["samples"][0]["depth_mismatch_count"], 0)

    # -- camera composition (engine float32 vs double) -----------------------

    def test_compose_view_proj_matches_engine_float32(self) -> None:
        # A benign identity view composes identically in either arithmetic.
        benign = lp.compose_view_proj(VIEW, PROJ)
        self.assertEqual(benign.dtype, np.float64)
        self.assertTrue(np.array_equal(benign, VP64))
        # The cancellation camera must compose bit-differently from float64.
        composed = lp.compose_view_proj(CANCEL_VIEW, CANCEL_PROJ)
        double = CANCEL_VIEW.astype(np.float64) @ CANCEL_PROJ.astype(np.float64)
        self.assertEqual(np.argwhere(composed != double).tolist(), [[3, 2]])
        self.assertGreater(abs(composed[3, 2] - double[3, 2]), 1e-4)
        # Route matrices stay float32 from parse to composition.
        header = [f"view{i}" for i in range(16)]
        row = [f"{np.float32(v):.9g}" for v in CANCEL_VIEW.ravel()]
        self.assertEqual(lp.parse_matrix(row, header, "view").dtype, np.float32)

    def test_float32_composition_passes_where_double_fails(self) -> None:
        # Dump depths hold the engine-exact float32 composed depth; a route
        # camera composed in float64 (BLAS V @ P) would push the expected depth
        # past DEPTH_ATOL and fail the sample — the n3-pilot4 false failure.
        vp32 = lp.compose_view_proj(CANCEL_VIEW, CANCEL_PROJ)
        vp64 = CANCEL_VIEW.astype(np.float64) @ CANCEL_PROJ.astype(np.float64)
        probe = np.array([0.0, 0.0, CANCEL_Z, 1.0])
        clip32 = probe @ vp32
        clip64 = probe @ vp64
        depth32 = float(clip32[2] / clip32[3])
        depth64 = float(clip64[2] / clip64[3])
        self.assertGreater(abs(depth32 - depth64), lp.DEPTH_ATOL * 10)
        dump = self.root / "dump-cancel"
        dump.mkdir()
        write_sample(dump, CANCEL_PLAY, GOOD_RECEIPT,
                     np.full((HEIGHT, WIDTH), 1, np.uint32),
                     np.full((HEIGHT, WIDTH), np.float32(depth32), dtype=np.float32))
        code, report = self.run_tool(
            level_dir=build_level(self.root / "level-cancel", triangle=CANCEL_TRIANGLE),
            route=build_route(self.root / "route-cancel.csv", [CANCEL_PLAY],
                              view=CANCEL_VIEW, proj=CANCEL_PROJ),
            dump=dump, frames=f"{CANCEL_PLAY}",
        )
        self.assertEqual(code, 0)
        self.assertTrue(report["ok"])
        sample = report["samples"][0]
        self.assertEqual(sample["checked_points"], 4)
        self.assertEqual(sample["depth_mismatch_count"], 0)
        self.assertLessEqual(sample["max_abs_depth_error"], lp.DEPTH_ATOL)
        self.assertGreater(abs(sample["example_rays"][0]["expected_depth"] - depth64), lp.DEPTH_ATOL)

    # -- pixel mismatches ---------------------------------------------------

    def test_id_mismatch_fails(self) -> None:
        ids = np.full((HEIGHT, WIDTH), 1, np.uint32)
        ids[40, 40] = 2
        write_sample(self.dump, PLAY, GOOD_RECEIPT, ids, np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertFalse(report["ok"])
        sample = report["samples"][0]
        self.assertEqual(sample["id_mismatch_count"], 1)
        self.assertIn("id_mismatch_count:1", sample["failures"])
        self.assertEqual(sample["id_mismatches"][0]["expected_id"], 1)
        self.assertEqual(sample["id_mismatches"][0]["file_id"], 2)

    def test_depth_error_beyond_atol_fails(self) -> None:
        depths = np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH), dtype=np.float32)
        depths[40, 40] = np.float32(depths[40, 40] + np.float32(2e-5))
        write_sample(self.dump, PLAY, GOOD_RECEIPT, np.full((HEIGHT, WIDTH), 1, np.uint32), depths)
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        sample = report["samples"][0]
        self.assertEqual(sample["depth_mismatch_count"], 1)
        self.assertIn("depth_mismatch_count:1", sample["failures"])
        self.assertGreater(sample["depth_mismatches"][0]["abs_error"], lp.DEPTH_ATOL)

    def test_non_finite_depth_fails(self) -> None:
        depths = np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH), dtype=np.float32)
        depths[40, 40] = np.float32("inf")
        write_sample(self.dump, PLAY, GOOD_RECEIPT, np.full((HEIGHT, WIDTH), 1, np.uint32), depths)
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("depth_mismatch_count:1", report["samples"][0]["failures"])

    # -- receipt structure (fail closed) ------------------------------------

    def test_non_dense_ordinal_fails(self) -> None:
        write_sample(self.dump, PLAY, f"0 0 {MATERIAL_DEFAULT} 0 0 {STRIDE} 0 3 0 3\n"
                                      f"2 0 {MATERIAL_DEFAULT} 0 0 {STRIDE} 0 3 0 3\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("non_dense_ordinal_line_2:got_2", report["samples"][0]["failures"])

    def test_malformed_receipt_fails(self) -> None:
        write_sample(self.dump, PLAY, f"0 0 {MATERIAL_DEFAULT} 0 0 {STRIDE} 0 3 0\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("malformed_receipt_line_1", report["samples"][0]["failures"])

    def test_crlf_receipt_fails(self) -> None:
        write_sample(self.dump, PLAY, GOOD_RECEIPT.replace("\n", "\r\n"),
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("crlf_in_receipt", report["samples"][0]["failures"])

    def test_missing_trailing_lf_fails(self) -> None:
        write_sample(self.dump, PLAY, GOOD_RECEIPT.rstrip("\n"),
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("missing_trailing_lf_receipt", report["samples"][0]["failures"])

    def test_empty_receipt_fails(self) -> None:
        write_sample(self.dump, PLAY, "", np.full((HEIGHT, WIDTH), 1, np.uint32),
                     np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("empty_receipt", report["samples"][0]["failures"])

    # -- resolution against level sources (fail closed) ---------------------

    def test_stride_mismatch_rejects(self) -> None:
        write_sample(self.dump, PLAY, f"0 0 {MATERIAL_DEFAULT} 0 0 32 0 3 0 3\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        sample = report["samples"][0]
        self.assertEqual(sample["rejected_count"], 1)
        self.assertTrue(sample["rejected"][0]["reason"].startswith("stride_mismatch:source_16"))
        self.assertIn("no_eligible_draws", sample["failures"])

    def test_shader_not_default_rejects(self) -> None:
        write_sample(self.dump, PLAY, f"0 2 {MATERIAL_OTHER} 0 0 {STRIDE} 0 3 0 3\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        reason = report["samples"][0]["rejected"][0]["reason"]
        self.assertTrue(reason.startswith("shader_not_default:"))

    def test_type_not_zero_rejects(self) -> None:
        write_sample(self.dump, PLAY, f"0 1 {MATERIAL_DEFAULT} 0 0 {STRIDE} 0 3 0 3\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertEqual(report["samples"][0]["rejected"][0]["reason"], "type_not_zero:7")

    def test_visual_out_of_range_rejects(self) -> None:
        write_sample(self.dump, PLAY, f"0 9 {MATERIAL_DEFAULT} 0 0 {STRIDE} 0 3 0 3\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertEqual(report["samples"][0]["rejected"][0]["reason"], "visual_out_of_range:9")

    def test_geometry_field_mismatch_rejects(self) -> None:
        write_sample(self.dump, PLAY, f"0 0 {MATERIAL_DEFAULT} 0 0 {STRIDE} 1 3 0 3\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        reason = report["samples"][0]["rejected"][0]["reason"]
        self.assertTrue(reason.startswith("geometry_field_mismatch:"))

    def test_index_range_overflow_rejects(self) -> None:
        # Visual 3's own geometry chunk claims a range past the end of the index
        # buffer; a receipt matching that corrupt source must still be rejected.
        write_sample(self.dump, PLAY, f"0 3 {MATERIAL_DEFAULT} 0 0 {STRIDE} 0 3 1 3\n",
                     np.full((HEIGHT, WIDTH), 1, np.uint32), np.full((HEIGHT, WIDTH), np.float32(EXPECTED_DEPTH)))
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertTrue(report["samples"][0]["rejected"][0]["reason"].startswith("index_range_overflow:"))

    # -- files / route / frames (fail closed) --------------------------------

    def test_missing_sample_folder_fails_while_other_sample_ok(self) -> None:
        code, report = self.run_tool(frames=f"{PLAY},7")
        self.assertEqual(code, 1)
        self.assertFalse(report["ok"])
        self.assertTrue(report["samples"][0]["ok"])
        self.assertFalse(report["samples"][1]["ok"])
        self.assertIn("missing_file:main.issued", report["samples"][1]["failures"])
        self.assertEqual(report["totals"]["samples_ok"], 1)

    def test_missing_route_row_fails(self) -> None:
        code, report = self.run_tool(frames="7")
        self.assertEqual(code, 1)
        self.assertIn("route_row_missing:7", report["samples"][0]["failures"])

    def test_duplicate_route_rows_error(self) -> None:
        route = build_route(self.root / "route-dup.csv", [PLAY, PLAY])
        code, report = self.run_tool(route=route)
        self.assertEqual(code, 2)
        self.assertFalse(report["ok"])
        self.assertTrue(report["error"].startswith("route: play 5 matched 2 rows"))

    def test_raw_size_mismatch_fails(self) -> None:
        path = self.dump / f"f{PLAY}" / "main.id.raw"
        path.write_bytes(path.read_bytes()[:-4])
        code, report = self.run_tool()
        self.assertEqual(code, 1)
        self.assertTrue(any(f.startswith("raw_size_mismatch:main.id.raw") for f in report["samples"][0]["failures"]))

    def test_truncated_level_geom_errors(self) -> None:
        broken = self.root / "level-broken"
        build_level(broken)
        data = (broken / "level.geom").read_bytes()
        (broken / "level.geom").write_bytes(data[:-8])  # cut into the index data
        code, report = self.run_tool(level_dir=broken)
        self.assertEqual(code, 2)
        self.assertFalse(report["ok"])
        self.assertTrue(report["error"].startswith("level.geom:"))

    # -- oracle internals -----------------------------------------------------

    def test_binning_matches_full_scan(self) -> None:
        rng = np.random.default_rng(7)
        clip = rng.normal(scale=3.0, size=(300, 3, 4))
        clip[:6, :, 3] = 0.0  # degenerate w
        clip[6:12, 0, 3] *= -1.0  # mixed-sign w triangles
        tri_ids = rng.integers(1, 50, size=300)
        xs, ys = lp.grid_axes(WIDTH, HEIGHT)
        bins, global_ids = lp.bin_triangles(clip, WIDTH, HEIGHT)
        binned, skipped_binned = lp.oracle_points(clip, tri_ids, xs, ys, bins, global_ids, WIDTH, HEIGHT, use_bins=True)
        empty: list[list[int]] = [[] for _ in bins]
        full, skipped_full = lp.oracle_points(clip, tri_ids, xs, ys, empty, np.array([], dtype=np.int64),
                                              WIDTH, HEIGHT, use_bins=False)
        self.assertEqual(skipped_binned, skipped_full)
        self.assertEqual(binned, full)
        self.assertGreater(len(full), 0)

    def test_bad_frames_token_errors(self) -> None:
        code, report = self.run_tool(frames="250,,800")
        self.assertEqual(code, 2)
        self.assertTrue(report["error"].startswith("bad_frame_token"))


if __name__ == "__main__":
    unittest.main()
