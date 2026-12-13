"""Cross-check native diagnostic submissions against actual R4 draws. GPT-6.3 Astra (Codex)."""
import argparse
from pathlib import Path
import json
import re
import sys
import numpy as np

from check_static_world import check_log, expected, require, sha
from check_world_planes import validate_capture, compare_reference, serialize_capture

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "renderer_research/level_projection"))
import level_projection as projection

POSES = {"outdoor": 50, "doorway": 1760, "indoor": 1900}


def shader_clip(xyz, matrix):
    """Model the float32 dot product in FXC YXZW order. Round after each multiply-add.

    Widen float32 inputs for one product and addition, then round the accumulator
    once. The result is a CPU prediction, not a requirement on driver contraction.
    """
    xyz = np.asarray(xyz, dtype=np.float32).astype(np.float64)
    matrix = np.asarray(matrix, dtype=np.float32).astype(np.float64)
    acc = np.zeros((len(xyz), 4), dtype=np.float32)
    for k in (1, 0, 2):
        acc[:] = xyz[:, k:k + 1] * matrix[k] + acc
    acc[:] = matrix[3] + acc
    require(np.isfinite(acc).all(), "nonfinite shader projection")
    return acc.astype(np.float64)


def shader_points(model, draws, matrix, ids, xs, ys, points):
    # Use the same positions and triangle order as the unmodified DX12 oracle.
    pieces = []
    for draw in draws:
        indices = model.index_buffers[draw.ib][draw.first_index:draw.first_index + draw.index_count]
        pieces.append(model.vertex_buffers[draw.vb].positions[draw.base_vertex + indices.astype(np.int64)])
    clip = shader_clip(np.vstack(pieces), matrix).reshape(-1, 3, 4)
    bins, global_ids = projection.bin_triangles(clip, 2560, 1440)
    # Condition exactly once, with the original float64 oracle. At those same
    # pixels require an actual foreground winner even if rounding moved the
    # gap or barycentric distance across the sampling threshold.
    for point in points:
        x, y = point["x"], point["y"]
        index = ys.index(y) * len(xs) + xs.index(x)
        candidates = np.asarray(bins[index] + global_ids.tolist(), dtype=np.int64)
        q = clip[candidates]
        dx = q[:, :, 0] - (2 * (x + .5) / 2560 - 1) * q[:, :, 3]
        dy = q[:, :, 1] - (1 - 2 * (y + .5) / 1440) * q[:, :, 3]
        weights = np.cross(dx, dy)
        denominator = weights.sum(axis=1)
        valid = denominator != 0
        bary = weights[valid] / denominator[valid, None]
        pos = (bary[:, :, None] * q[valid]).sum(axis=1)
        inside = (bary.min(axis=1) >= 0) & (pos[:, 2] > 0) & (pos[:, 2] < pos[:, 3])
        require(inside.any(), "shader projection lost foreground")
        depths = pos[inside, 2] / pos[inside, 3]
        winner = depths.argmin()
        require(ids[candidates[valid][inside][winner]] == point["id"], "shader projection changed winner")
        point["shader_depth"] = float(depths[winner])


def reference_points(model, rows, matrix):
    # Rows were independently resolved by check_static_world.expected for all
    # supported families. The original DX12 CLI filters to default/ only.
    draws = [projection.Draw(*row) for row in rows]
    clip, ids = projection.project_draws(model, draws, matrix)
    xs, ys = projection.grid_axes(2560, 1440)
    bins, global_ids = projection.bin_triangles(clip, 2560, 1440)
    points, skipped = projection.oracle_points(clip, ids, xs, ys, bins, global_ids, 2560, 1440)
    require(points and not skipped, "empty or nonfinite CPU reference")
    shader_points(model, draws, matrix, ids, xs, ys, points)
    return points


def check_depth(points, depth, *, offset=0.0):
    actual = np.asarray([depth[p["y"], p["x"]] for p in points], dtype=np.float64)
    ideal = np.abs(actual - [p["depth"] for p in points])
    predicted = np.abs(actual - (np.asarray([p["shader_depth"] for p in points]) + offset))
    require(len(points) and np.all(predicted <= projection.DEPTH_ATOL), "projection depth mismatch")
    return dict(max_shader_depth_error=float(predicted.max()), max_float64_depth_error=float(ideal.max()),
                float64_exceedances=int(np.count_nonzero(ideal > projection.DEPTH_ATOL)))


def check_pair(pose, vk_dir, r4_dir, rows, meta, points):
    probes = []
    results = {}
    for backend, directory in (("vk", vk_dir), ("r4", r4_dir)):
        log = directory / "game.log"
        text = log.read_text(encoding="utf-8", errors="replace")
        run = json.loads((directory / "run.json").read_bytes())
        require(run["exit"] == 0 and run["restored"] is True, backend + " did not complete")
        marker = f"pose={pose} play={POSES[pose]}"
        if backend == "vk":
            require("-vk_world" in run["args"].split() and text.count("R5VK world camera " + marker) == 1,
                    "wrong Vulkan camera")
            check_log(text, meta, 2560, 1440)
        else:
            require("-r4_world" in run["args"].split() and not run["dll"] and "R5VK world" not in text,
                    "wrong R4 mode")
            require("LEVELDRAW error" not in text and "FATAL ERROR" not in text and "! R4WORLD" not in text,
                    "R4 diagnostic error")
            hits = re.findall(r"R4WORLD (.*)", text)
            require(hits == [f"{marker} extent=2560x1440 draws={len(rows)} ok=1"], "wrong R4 reference")
        capture = validate_capture(directory / "world", 2560, 1440, backend)
        require(not capture.errors, str(capture.errors[:5]))
        require(capture.rows == rows, backend + " differs from the packed level")
        ids = np.frombuffer(capture.raw_bytes["id"], dtype="<u4").reshape((1440, 2560))
        depth = np.frombuffer(capture.raw_bytes["depth"], dtype="<f4").reshape((1440, 2560))
        require(all(int(ids[p["y"], p["x"]]) == p["id"] for p in points), backend + " projection ID mismatch")
        metrics = check_depth(points, depth)
        # Negative control. Adding W/4096 to clip Z translates normalized
        # depth by 1/4096 without changing the sample's X or Y.
        try:
            check_depth(points, depth, offset=1 / 4096)
        except ValueError as exc:
            if str(exc) != "projection depth mismatch":
                raise
        else:
            raise ValueError("wrong clip transform passed")
        probes.append(capture)
        summary = serialize_capture(capture)
        del summary["dir"], summary["issued"]["path"]
        results[backend] = dict(tag=directory.name, log_sha256=sha(log), capture=summary,
                                checked_points=len(points), rejected_clip_z_offset=1 / 4096, **metrics)
    comparison = compare_reference(*probes)
    return dict(pose=pose, play=POSES[pose], **results, comparison=comparison)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path)
    parser.add_argument("route", type=Path)
    parser.add_argument("--pair", nargs=3, action="append", required=True, metavar=("POSE", "VULKAN", "R4"))
    args = parser.parse_args()
    require([p for p, _, _ in args.pair] == list(POSES), "expected outdoor, doorway and indoor, in order")
    rows, _, meta = expected(args.raw)
    require(sha(args.route) == "6f60bd4bf6c055bf8f686ecbd99495f36e502f44eac3c54f1783c4c98b9df3e1", "wrong route")
    cameras = projection.load_route_cameras(args.route, list(POSES.values()))
    model = projection.load_level(args.raw)
    reports = [check_pair(pose, Path(vk), Path(r4), rows, meta,
                          reference_points(model, rows, cameras[POSES[pose]])) for pose, vk, r4 in args.pair]
    require(len({r["vk"]["capture"]["outputs"]["id"]["sha256"] for r in reports}) == 3, "repeated pose pixels")
    print(json.dumps(reports, indent=2, allow_nan=False))
    if any(r["comparison"]["errors"] for r in reports):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
