#!/usr/bin/env python3
"""Revision 9 proof: a short-replay R4 run against the full-length R4 run of the same frames.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

The R4 repeat limits of v5_r4_limits.json apply. Unlit, grass, trees, local_lit and water need other
runs, so they are not gated by name: exit 0 needs no bad pixel at all (then every class passes);
exit 3 means the computable classes pass but some pixel is bad; 1 a gate failed; 2 refused.
usage: compare_cut.py --viewpoint fire --full <dir> --short <dir>
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import numpy as np

import check_run
import score_v3_r4 as v3
import score_v4 as v4
import score_v5 as s
from score_v3_r4 import Bad, need

HERE = Path(__file__).parent
FULL = {"fire": HERE.parent / "renderer_research/level_action/cordon-hands.imr",
        "torch": HERE / "v5/torch-hold.imr", "shots": HERE / "v5/shots-v5.imr"}


def compare_runs(view_name, full, short, limits):
    view = limits["viewpoints"][view_name]
    stages, frames = view.get("stages", limits["stages"]), view["frames"]
    records = {run: s.manifest(run) for run in (full, short)}
    for run in (full, short):
        s.check_exit(run, run.name)
        s.check_drawn(run, run.name, frames)
    failures, bad_total = [], 0
    wind, other_wind = v4.wind(full), v4.wind(short)
    counts, other_counts = s.draw_counts(full, "r4-full", frames), s.draw_counts(short, "r4-short", frames)
    ratio, bias = limits["r4_repeat_max_bad_ratio"], limits["max_bias_255"]
    pooled = {}
    for frame in frames:
        need(str(frame) in wind and other_wind.get(str(frame)) == wind[str(frame)], f"frame {frame}: wind differs")
        matrix = [np.array(records[r][(frame, "gbuffer", "depth")]["view_projection"], np.float32) for r in (full, short)]
        v3.check_matrix(matrix[0], matrix[1], f"frame {frame}")
        if counts[frame] != other_counts[frame]:
            failures.append(f"frame {frame} draw counts differ: {counts[frame]} against {other_counts[frame]}")
        depth = s.r4_depth(full, records[full], frame)
        geometry = s.plane(full, records[full], frame, "gbuffer", "position")[..., 2] != 0
        again = s.plane(short, records[short], frame, "gbuffer", "position")[..., 2] != 0
        encoded = s.colour(s.plane(full, records[full], frame, "pre_tonemap", "scene_color"))
        classes = {"frame": np.ones(depth.shape, bool), "sky": ~geometry,
                   "weapon": depth <= limits["weapon"]["max_depth"],
                   "effects": s.effects_mask(s.colour(s.plane(full, records[full], frame, "pre_forward", "scene_color")),
                                             encoded, limits)}
        if "box" in view:
            x0, y0, x1, y1 = view["box"]
            classes["fire_effects"] = np.zeros(depth.shape, bool)
            classes["fire_effects"][y0:y1, x0:x1] = classes["effects"][y0:y1, x0:x1]
        classes["ui"] = s.ui_mask(s.plane(full, records[full], frame, "post_pp", "base_color"),
                                  s.plane(full, records[full], frame, "pre_present", "base_color"), limits)
        ref = s.r4_planes(full, records[full], frame, stages)
        got = s.r4_planes(short, records[short], frame, stages)
        for stage in stages:
            diff = s.compare(ref[stage], geometry, got[stage], again, limits)
            bad = int(diff["bad"].sum())
            bad_total += bad
            stats = s.gate_stage(failures, f"frame {frame} {stage}", diff, classes, limits,
                                 {n: ratio for n in classes}, bias, False)
            pooled.setdefault(stage, {})[frame] = {"cut": stats}
            print(f"frame {frame} {stage}: {bad} bad pixels")
        a = s.r4_exposure(full, records[full], frame)
        b = s.r4_exposure(short, records[short], frame)
        print(f"frame {frame} exposure {a} {b}")
        if not abs(b / a - 1) <= limits["exposure"]["r4_repeat_max_relative"]:
            failures.append(f"frame {frame} exposure {b} against {a}")
    for stage, parts in pooled.items():
        for name in next(iter(parts.values()))["cut"]:
            if name != "ui" or stage == "presented":
                got = v4.pooled(parts, "cut", name)
                if got["pixels"]:
                    v4.gate(failures, f"all frames {stage} {name}", got, ratio, bias)
    return failures, bad_total


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--viewpoint", required=True, choices=sorted(FULL))
    p.add_argument("--full", type=Path, required=True)
    p.add_argument("--short", type=Path, required=True)
    args = p.parse_args(argv)
    try:
        limits = json.loads(s.LIMITS.read_text())
        frames = limits["viewpoints"][args.viewpoint]["frames"]
        a, b = v3.hashes(args.full), v3.hashes(args.short)
        for key in ("exe", "ltx", "sav"):
            need(a[key] == b[key], f"{key} differs")
        for side, got, replay, count in (
                ("full", a, FULL[args.viewpoint], check_run.replay_frames(FULL[args.viewpoint])),
                ("short", b, HERE / f"v5/{args.viewpoint}-r9.imr", check_run.PLAY_FRAMES["v5"][args.viewpoint])):
            need(got["imr"].lower() == hashlib.sha256(replay.read_bytes()).hexdigest(), f"{side}: not {replay.name}")
            run = args.full if side == "full" else args.short
            check_run.check(run, count, frames)
        failures, bad = compare_runs(args.viewpoint, args.full, args.short, limits)
    except (Bad, check_run.Refused, OSError, ValueError, KeyError, IndexError, TypeError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    print("\n".join(failures))
    print(f"bad pixels in all stages and frames: {bad}")
    code = 1 if failures else 3 if bad else 0
    print(("PASS", "FAIL", "", "CLASSES UNCHECKED: lead decides")[code])
    return code


if __name__ == "__main__":
    sys.exit(main())
