#!/usr/bin/env python3
"""V6 frame scouting: class sizes of candidate frames from R4 captures alone, and the four frames the
rule picks. Needs no signed limits and no Vulkan run.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C

    census_r4.py --viewpoint day --r4-a RUN --sunless RUN --nograss RUN [--noemissive RUN]
                 [--limits v6_r4_limits.json] [--out census.json]

The R4 runs must be that run set: separate folders, no failed.txt, each role's own control switch, one exe,
replay, save, placement script and matrices, and a sunless ltx that differs only in its sun scale. The
report records each log's SHA-256.

The candidate plays ("candidates") and the plays that must be among the four ("must_plays": the recoil
play of shots, a play with an NPC in day) are read from the view's limits entry, committed before
scouting. --noemissive is required for a view that lists self_lit.

Not measurable from R4: trees, local_lit, water (their pixels stay in the other classes). Those
minimums are first checked by score_v5.py --r4-only, after signing.

Selection, F1 < F2 < F3 < F4 among the candidates, every must play included: F1+F2 reach the view's
measurable class minimums and F3+F4 hold at least twice MIN_FAULT of the fault's class. Of the sets
that do, the one with the largest smallest ratio (size / need) is taken; ties go to the earliest plays.
Exit: 0 four frames chosen, 1 no set reaches every need, 2 bad input.
"""
import argparse
import hashlib
import itertools
import json
import sys
from pathlib import Path

import numpy as np

import score_v5 as s
from score_v3_r4 import Bad, need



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
    must = view.get("must_plays", [])
    need(args.viewpoint != "shots" or must, "limits: shots must name its recoil play in must_plays")
    need("self_lit" not in view["min_class_pixels"] or args.noemissive, "this view lists self_lit: give --noemissive")
    runs = {"r4-a": args.r4_a, "sunless": args.sunless, "nograss": args.nograss}
    if args.noemissive:
        runs["noemissive"] = args.noemissive
        if "self_lit" not in view["min_class_pixels"]:  # scouting: measured before any view gates it
            view = {**view, "min_class_pixels": {**view["min_class_pixels"], "self_lit": 0}}
    seen = {}
    for name, run in runs.items():
        need(seen.setdefault(run.resolve(), name) == name, f"{name}: the same folder as {seen[run.resolve()]}")
        need(not (run / "failed.txt").exists(), f"{name}: the run has failed.txt")
        s.check_exit(run, name)
        s.check_one_per_role(name, run)
        s.check_r4_command(name, run)
    base = s.v3.hashes(args.r4_a)
    for name, run in runs.items():
        got = s.v3.hashes(run)
        for key in ("exe", "imr", "sav", "script") + (() if name == "sunless" else ("ltx",)):
            need(got.get(key) == base.get(key), f"{name}: {key} differs from r4-a")
    s.check_sunless(args.r4_a, args.sunless)
    records = {name: s.manifest(run) for name, run in runs.items()}
    measurable = {n for n in view["min_class_pixels"] if n not in s.NOT_IN_CENSUS}
    frames = sorted(set(view.get("candidates", [])))
    need(len(frames) >= 4, f"scout at least 4 candidate frames, got {len(frames)}")
    need(min(frames) >= limits["first_frame"], f"frames before {limits['first_frame']}: exposure has not settled")
    need(set(must) <= set(frames), "every must play must be a candidate")
    other = argparse.Namespace(vk=None)
    sizes = {}
    for frame in frames:
        shape = s.r4_depth(args.r4_a, records["r4-a"], frame).shape
        matrix = np.array(records["r4-a"][(frame, "gbuffer", "depth")]["view_projection"], np.float32)
        for name in runs:
            s.v3.check_matrix(matrix, np.array(records[name][(frame, "gbuffer", "depth")]["view_projection"],
                                               np.float32), f"{name} frame {frame}")
        classes = s.classes_of(other, view, limits, frame, runs, records, shape)[0]
        sizes[frame] = {n: int(np.count_nonzero(m)) for n, m in classes.items()}
    wanted = {n: v for n, v in view["min_class_pixels"].items() if n in measurable and v}
    kinds = [f["class"] for f in view["faults"].values() if f.get("class")]
    kind = kinds[0] if kinds and kinds[0] not in s.NOT_IN_CENSUS else None
    chosen, ratio = select(sizes, wanted, kind, must)
    return {"viewpoint": args.viewpoint, "candidates": sizes, "must": must,
            "needs": {n: v for n, v in view["min_class_pixels"].items() if n not in s.NOT_IN_CENSUS},
            "fault_class": kinds[0] if kinds else None,
            "not_measured": sorted(set(view["min_class_pixels"]) - measurable),
            "sources": {name: hashlib.sha256((run / "game.log").read_bytes()).hexdigest()
                        for name, run in runs.items()},
            "chosen": chosen, "smallest_ratio": ratio, "fault_from": chosen[2] if chosen else None}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--viewpoint", required=True)
    p.add_argument("--r4-a", type=Path, required=True)
    p.add_argument("--sunless", type=Path, required=True)
    p.add_argument("--nograss", type=Path, required=True)
    p.add_argument("--noemissive", type=Path)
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
