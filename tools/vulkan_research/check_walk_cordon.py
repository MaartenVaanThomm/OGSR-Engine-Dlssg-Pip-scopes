"""Verify N5 wall-push Cordon pairs (R4 vs Vulkan), strict main view.

Author: Gemini 4 Hydrogen Medium. CPU only.

Reuses unchanged tools/renderer_research/level_walk/level_walk.py for route
validation on both CSVs (plus the exact N4 doorway ray widths at play 1769),
and extends the N4 Cordon verification chain (check_live_cordon,
check_foliage_cordon, check_atmosphere_cordon, check_surface_cordon) to 2551
paired plays (0..2550), 10 leading flash frames (completed=2561), and 15
sampled captures (the 10 N4 samples plus 1972, 2050, 2125, 2299, 2500;
75 capture files total). Also verifies and reports occlusion visibility
turnover for visual 2064 (1900 -> 1972) and visual 2060 (1972 -> 2125 -> 2500).

Usage:

    python -B check_walk_cordon.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER
"""

from pathlib import Path
import argparse
import json
import math
import sys

import numpy as np

from check_static_world import ROOT, require
import check_live_cordon as live
import check_foliage_cordon as foliage
import check_atmosphere_cordon as atmo
from check_surface_cordon import check_binds, load_capture

sys.path.insert(0, str(ROOT / "tools/renderer_research/level_walk"))
import level_walk  # noqa: E402

WIDTH, HEIGHT = 2560, 1440
FRAME_COUNT = 2551
FLASH_FRAMES = 10
COMPLETED_FRAMES = FRAME_COUNT + FLASH_FRAMES
SAMPLES = live.SAMPLES + (1972, 2050, 2125, 2299, 2500)
DOORWAY_PLAY = 1769
EXPECTED_RAY_LEFT_1769 = 0.692611814
EXPECTED_RAY_RIGHT_1769 = 0.367385954


def n5_sector(play):
    """Expected N5 sector sequence: 15 -> 4 at play 1769 -> 3 at play 1972."""
    if play < 1769:
        return 15
    if play < 1972:
        return 4
    return 3


def check_walk_routes(r4, vk):
    """Validate both route CSVs with level_walk.py and exact N4 play 1769 widths."""
    csv_r4, = r4.glob("*.route.csv")
    csv_vk, = vk.glob("*.route.csv")
    rows_r4, bytes_r4 = level_walk.load_route(csv_r4)
    rows_vk, bytes_vk = level_walk.load_route(csv_vk)

    report_r4 = level_walk.validate(rows_r4, bytes_r4, bytes_vk)
    require(report_r4["ok"], f"r4 level_walk failed: {[c for c in report_r4['checks'] if not c['ok']]}")
    report_vk = level_walk.validate(rows_vk, bytes_vk, bytes_r4)
    require(report_vk["ok"], f"vk level_walk failed: {[c for c in report_vk['checks'] if not c['ok']]}")

    play_1769 = next(
        (r for r in rows_r4 if r.get("flash") != "1" and int(float(r["play_frame"])) == DOORWAY_PLAY),
        None,
    )
    require(play_1769 is not None, "missing play 1769 in route CSV")
    left = float(play_1769["ray_left"])
    right = float(play_1769["ray_right"])
    require(
        math.isfinite(left)
        and math.isfinite(right)
        and math.isclose(left, EXPECTED_RAY_LEFT_1769, rel_tol=0.0, abs_tol=1e-9)
        and math.isclose(right, EXPECTED_RAY_RIGHT_1769, rel_tol=0.0, abs_tol=1e-9),
        f"play 1769 doorway ray widths ({left}, {right}) != "
        f"({EXPECTED_RAY_LEFT_1769}, {EXPECTED_RAY_RIGHT_1769})",
    )
    return dict(
        r4=report_r4,
        vk=report_vk,
        doorway_1769=dict(ray_left=left, ray_right=right),
    )


def _visual_occlusion_state(folder, play, visual_id):
    """Return pixel count and issued presence for a 0-based visual_id at play."""
    run, id_arr, _ = load_capture(folder / "world" / f"f{play}", WIDTH, HEIGHT, foliage=True)
    pixels = int(np.count_nonzero(id_arr == (visual_id + 1)))
    issued = any(row[1] == visual_id for row in run.rows)
    return dict(pixels=pixels, issued=issued)


def check_occlusion_turnover(folder):
    """Verify and report occlusion visibility turnover for visuals 2064 and 2060."""
    v2064 = {p: _visual_occlusion_state(folder, p, 2064) for p in (1900, 1972)}
    require(v2064[1900]["pixels"] > 0 and v2064[1900]["issued"], "visual 2064 not visible at play 1900")
    require(v2064[1972]["pixels"] == 0 and not v2064[1972]["issued"], "visual 2064 not occluded at play 1972")

    v2060 = {p: _visual_occlusion_state(folder, p, 2060) for p in (1972, 2125, 2500)}
    require(v2060[1972]["pixels"] > 0 and v2060[1972]["issued"], "visual 2060 not visible at play 1972")
    require(v2060[2125]["pixels"] == 0 and not v2060[2125]["issued"], "visual 2060 not occluded at play 2125")
    require(v2060[2500]["pixels"] > 0 and v2060[2500]["issued"], "visual 2060 not visible again at play 2500")

    return {"2064": v2064, "2060": v2060}


def verify(raw, r4, vk):
    """Run full N5 wall-push Cordon verification on raw, r4, and vk."""
    require(len({p.resolve() for p in (r4, vk)}) == 2, "two distinct run folders required")
    walk = check_walk_routes(r4, vk)

    (reference, _, _, summary_r4) = live.read_run(
        r4, "r4",
        frame_count=FRAME_COUNT,
        completed_frames=COMPLETED_FRAMES,
        samples=SAMPLES,
        validate_route=False,
        sector_fn=n5_sector,
    )
    (stream, _, _, summary_vk) = live.read_run(
        vk, "vk",
        frame_count=FRAME_COUNT,
        completed_frames=COMPLETED_FRAMES,
        samples=SAMPLES,
        validate_route=False,
        sector_fn=n5_sector,
    )
    require(summary_r4["log_sha256"] != summary_vk["log_sha256"], "distinct runs required")
    live.agreement(reference, stream, frame_count=FRAME_COUNT)
    devs = [f["dev"] for f in reference]

    log_r4 = (r4 / "game.log").read_text(errors="replace")
    log_vk = (vk / "game.log").read_text(errors="replace")

    trees_r4 = foliage.tree_rows(log_r4, "r4", devs, frame_count=FRAME_COUNT)
    trees_vk = foliage.tree_rows(log_vk, "vk", devs, frame_count=FRAME_COUNT)
    require(trees_r4 == trees_vk, "LEVELTREE rows differ between R4 and Vulkan")
    foliage.check_tree_frames(trees_r4, reference, "r4", frame_count=FRAME_COUNT)
    foliage.check_tree_frames(trees_vk, stream, "vk", frame_count=FRAME_COUNT)

    binds_r4, _ = check_binds(raw, log_r4, "r4", foliage=True)
    binds_vk, kinds_vk = check_binds(raw, log_vk, "vk", foliage=True)
    require(binds_r4 == binds_vk, "LEVELMAT bind rows differ between R4 and Vulkan")
    kind_of_shader = {row["shader"]: row["kind"] for row in binds_vk}

    skies_r4 = atmo.sky_rows(log_r4, "r4", devs, frame_count=FRAME_COUNT)
    skies_vk = atmo.sky_rows(log_vk, "vk", devs, frame_count=FRAME_COUNT)
    require(skies_r4 == skies_vk, "LEVELSKY rows differ between R4 and Vulkan")
    vps_r4 = atmo.vp_rows(log_r4, "r4", devs, frame_count=FRAME_COUNT)
    vps_vk = atmo.vp_rows(log_vk, "vk", devs, frame_count=FRAME_COUNT)
    require(vps_r4 == vps_vk, "CORDONVP rows differ between R4 and Vulkan")
    for i, row in enumerate(vps_r4):
        atmo.vp_matrix(row, "r4", i)
    for i, row in enumerate(vps_vk):
        atmo.vp_matrix(row, "vk", i)
    for i, row in enumerate(skies_r4):
        atmo.sky_vals(row, "r4", i)
    for i, row in enumerate(skies_vk):
        atmo.sky_vals(row, "vk", i)

    samples, pm = foliage.check_samples(
        raw, [r4, vk], [reference, stream], trees_vk,
        kind_of_shader, atmosphere=True, samples=SAMPLES,
    )

    sky_samples = {}
    total = dict(checked=0, rim_excluded=0, max_rgb_delta=0, sky_pixels=0)
    environments = set()
    for i in SAMPLES:
        run, id_arr, _ = load_capture(r4 / "world" / f"f{i}", WIDTH, HEIGHT, foliage=True)
        probe = atmo.sky_probe(
            run.raw_bytes["color"], id_arr,
            atmo.vp_matrix(vps_r4[i], "r4", i), atmo.sky_vals(skies_r4[i], "r4", i),
            f"play {i}",
        )
        sky_samples[i] = probe
        environments.add(skies_r4[i]["words"])
        total["checked"] += probe["checked"]
        total["rim_excluded"] += probe["rim_excluded"]
        total["max_rgb_delta"] = max(total["max_rgb_delta"], probe["max_rgb_delta"])
        total["sky_pixels"] += probe["sky_pixels"]
    require(total["checked"] > 0, "no aggregate sky probes outside the rim")

    occlusion = check_occlusion_turnover(r4)

    return dict(
        runs={"r4": summary_r4, "vk": summary_vk},
        play_frames=len(reference),
        flash_frames=FLASH_FRAMES,
        completed_frames=COMPLETED_FRAMES,
        exact_ordered_frames=len(reference),
        capture_samples=len(SAMPLES),
        capture_files=len(SAMPLES) * 5,
        walk=walk,
        bind_rows=len(binds_vk),
        bind_kinds=kinds_vk,
        leveltree_rows=len(trees_vk),
        levelsky_rows=len(skies_vk),
        cordonvp_rows=len(vps_vk),
        sky_oracle=dict(per_sample=sky_samples, total=total, distinct_environments=len(environments)),
        occlusion_turnover=occlusion,
        samples=samples,
        **pm,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    args = parser.parse_args()
    print(json.dumps(verify(args.raw, args.r4, args.vk), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
