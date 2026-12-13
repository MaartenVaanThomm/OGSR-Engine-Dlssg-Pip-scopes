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


def reference_points(model, rows, matrix):
    # Rows were independently resolved by check_static_world.expected for all
    # supported families. The original DX12 CLI filters to default/ only.
    draws = [projection.Draw(*row) for row in rows]
    clip, ids = projection.project_draws(model, draws, matrix)
    xs, ys = projection.grid_axes(2560, 1440)
    bins, global_ids = projection.bin_triangles(clip, 2560, 1440)
    points, skipped = projection.oracle_points(clip, ids, xs, ys, bins, global_ids, 2560, 1440)
    require(points and not skipped, "empty or nonfinite CPU reference")
    return points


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
        peak = max(abs(float(depth[p["y"], p["x"]]) - p["depth"]) for p in points)
        require(peak <= projection.DEPTH_ATOL, backend + " projection depth mismatch")
        probes.append(capture)
        summary = serialize_capture(capture)
        del summary["dir"], summary["issued"]["path"]
        results[backend] = dict(tag=directory.name, log_sha256=sha(log), capture=summary,
                                checked_points=len(points), max_depth_error=peak)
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
