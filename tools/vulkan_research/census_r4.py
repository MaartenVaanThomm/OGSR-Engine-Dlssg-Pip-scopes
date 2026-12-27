#!/usr/bin/env python3
"""V6 frame scouting: class sizes of candidate frames from R4 captures alone, and the four frames the
rule picks. Needs no signed limits and no Vulkan run.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C

    census_r4.py --viewpoint day --r4-a RUN [--sunless RUN] [--nograss RUN] [--noemissive RUN] --frames 900,950,1000,1100
                 [--must 1000] [--level level.geom --draw-logs LOG ...] [--limits v6_r4_limits.json]
                 [--out census.json]

Not measurable from R4: trees, local_lit (their pixels stay in opaque, unlit or grass). A missing
--sunless, --nograss or --noemissive also leaves unlit, grass or self_lit out. Those minimums are first checked by
score_v5.py --r4-only, after signing.

Selection, F1 < F2 < F3 < F4 among the candidates, every --must frame included: F1+F2 reach the view's
measurable class minimums and F3+F4 hold at least twice MIN_FAULT of the fault's class. Of the sets
that do, the one with the largest smallest ratio (size / need) is taken; ties go to the earliest plays.
Exit: 0 four frames chosen, 1 no set reaches every need, 2 bad input.
"""
import argparse
import itertools
import json
import sys
from pathlib import Path

import numpy as np

import score_v5 as s
from score_v3_r4 import Bad, need

VULKAN_ONLY = ("trees", "local_lit")


def select(sizes, wanted, fault_kind, must=()):
    """sizes: {frame: {class: pixels}}. Returns (four frames or None, smallest ratio of the best set)."""
    best, ratio = None, -1.0
    for four in itertools.combinations(sorted(sizes), 4):  # ascending, so the first of equals is earliest
        if not set(must) <= set(four):
            continue
        got = [sum(sizes[f].get(n, 0) for f in four[:2]) / v for n, v in wanted.items()]
        if fault_kind:
            got.append(sum(sizes[f].get(fault_kind, 0) for f in four[2:]) / (2 * s.MIN_FAULT))
        low = min(got, default=1.0)
        if low > ratio:
            best, ratio = list(four), low
    return (best, ratio) if ratio >= 1 else (None, ratio)


def census(args, limits):
    view = limits["viewpoints"][args.viewpoint]
    runs = {"r4-a": args.r4_a}
    if args.sunless:
        runs["sunless"] = args.sunless
    if args.nograss:
        runs["nograss"] = args.nograss
    if args.noemissive:
        runs["noemissive"] = args.noemissive
        if "self_lit" not in view["min_class_pixels"]:  # scouting: measured before any view gates it
            view = {**view, "min_class_pixels": {**view["min_class_pixels"], "self_lit": 0}}
    records = {name: s.manifest(run) for name, run in runs.items()}
    measurable = {n for n in view["min_class_pixels"] if n not in VULKAN_ONLY
                  and not (n == "self_lit" and not args.noemissive)
                  and not (n == "unlit" and not args.sunless) and not (n == "grass" and not args.nograss)}
    frames = sorted({int(f) for f in args.frames.split(",")})
    need(len(frames) >= 4, f"scout at least 4 candidate frames, got {len(frames)}")
    need(min(frames) >= limits["first_frame"], f"frames before {limits['first_frame']}: exposure has not settled")
    need(set(args.must) <= set(frames), "every --must frame must be a candidate")
    other = argparse.Namespace(vk=None, level=args.level, draw_logs=args.draw_logs)
    sizes = {}
    for frame in frames:
        shape = s.r4_depth(args.r4_a, records["r4-a"], frame).shape
        classes = s.classes_of(other, view, limits, frame, runs, records, shape)[0]
        sizes[frame] = {n: int(np.count_nonzero(m)) for n, m in classes.items()}
    wanted = {n: v for n, v in view["min_class_pixels"].items() if n in measurable and v}
    kinds = [f["class"] for f in view["faults"].values() if f.get("class")]
    chosen, ratio = select(sizes, wanted, kinds[0] if kinds else None, args.must)
    return {"viewpoint": args.viewpoint, "candidates": sizes, "must": args.must, "needs": wanted,
            "fault_class": kinds[0] if kinds else None,
            "not_measured": sorted(set(view["min_class_pixels"]) - measurable),
            "chosen": chosen, "smallest_ratio": ratio, "fault_from": chosen[2] if chosen else None}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--viewpoint", required=True)
    p.add_argument("--r4-a", type=Path, required=True)
    p.add_argument("--sunless", type=Path)
    p.add_argument("--nograss", type=Path)
    p.add_argument("--noemissive", type=Path)
    p.add_argument("--frames", required=True)
    p.add_argument("--must", type=int, action="append", default=[])
    p.add_argument("--level")
    p.add_argument("--draw-logs", nargs="+")
    p.add_argument("--limits", type=Path, default=Path(__file__).with_name("v6_r4_limits.json"))
    p.add_argument("--out", type=Path)
    args = p.parse_args(argv)
    try:
        report = census(args, json.loads(args.limits.read_text()))
    except (Bad, OSError, ValueError, KeyError, IndexError, TypeError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=1)
    if args.out:
        args.out.write_text(text)
    print(text)
    return 0 if report["chosen"] else 1


if __name__ == "__main__":
    sys.exit(main())
