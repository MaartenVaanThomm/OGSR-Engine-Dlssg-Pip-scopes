#!/usr/bin/env python3
"""Numbers from the R4-only V5 scouting runs (Run-V5Scout.ps1). Reads no Vulkan file.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D

Per viewpoint and dumped frame: class sizes R4 data alone can give, the R4 repeat, on stock the
pixels that change at each stage with sun shafts or the lens flare off, the draw counts if the exe
logs them, and on the pond the water mask drawn over the picture. trees, opaque against trees and
local_lit need a Vulkan run and are not measured. Gates nothing.
"""
import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np

import score_v3_r4 as v3
import score_v4 as v4
import score_v5 as s

VIEWS = ("stock", "torch", "pond", "fire", "marks")


def changed(limits, a, b, geometry_a, geometry_b):
    return s.compare(a, geometry_a, b, geometry_b, limits)["bad"]


def geometry_of(run, records, frame):
    return s.plane(run, records, frame, "gbuffer", "position")[..., 2] != 0


def stages_of(records, frame):
    return [n for n, (stage, role, _) in s.STAGES.items() if (frame, stage, role) in records]


def volumetric(run, frame):
    """R4's volumetric light count of the frame, None where the exe does not log it."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    found = re.findall(rf"R4DUMP volumetric play={frame} lights=(\d+)", text)
    return max(map(int, found)) if found else None


EXTRA = ("faded_portals", "hud_sorted", "fluid_volumes")


def extra_counts(run, frame):
    """R4's 'extra' line of a dumped frame, None where the exe does not log it."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    found = re.findall(rf"R4DUMP extra play={frame} faded_portals=(\d+) hud_sorted=(\d+) fluid_volumes=(\d+)", text)
    if not found:
        return None
    out = {k: max(int(line[i]) for line in found) for i, k in enumerate(EXTRA)}
    hud = re.findall(rf"R4DUMP extra play={frame} [^\r\n]*\bhud_emissive=(\d+)", text)
    out["hud_emissive"] = max(map(int, hud)) if hud else None
    return out


def emissive_split(run, frame, extra):
    """(world, HUD) emissive entries. drawcounts holds their sum; the split needs hud_emissive,
    except where the sum is zero."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    found = re.findall(rf"R4DUMP drawcounts play={frame} [^\r\n]*\bemissive=(\d+)", text)
    total = max(map(int, found)) if found else None
    hud = (extra or {}).get("hud_emissive")
    if total == 0:
        return 0, 0
    return (None, None) if total is None or hud is None else (total - hud, hud)


def frame_counts(run, frame):
    """The log-only numbers of one frame."""
    extra = extra_counts(run, frame)
    world, hud = emissive_split(run, frame, extra)
    return {"extra": extra, "rain": rain(run, frame), "volumetric_lights": volumetric(run, frame),
            "world_emissive": world, "hud_emissive": hud}


def summary(frames):
    return {"extra_total": {k: sum((got["extra"] or {}).get(k) or 0 for got in frames.values())
                            for k in EXTRA + ("hud_emissive",)},  # over the dumped candidate frames
            "hud_emissive_frames": [f for f, got in frames.items() if got["hud_emissive"]],
            "hud_emissive_unknown": [f for f, got in frames.items() if got["hud_emissive"] is None],
            "volumetric_non_zero": [f for f, got in frames.items() if got["volumetric_lights"]],
            "flags": flags(frames)}


def counts_only(args):
    """Counts of r4-a alone: a later pass with an exe that logs more."""
    report = {}
    for view in args.viewpoints:
        run = args.root / f"{view}-r4-a"
        frames = sorted({f for f, stage, role in s.manifest(run) if stage == "gbuffer" and role == "depth"})
        v3.need(frames, f"{view}: r4-a dumped no frame")
        got = {str(f): frame_counts(run, f) for f in frames}
        report[view] = {"frames": got, **summary(got)}
    return report


def rain(run, frame):
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    found = re.findall(rf"R4DUMP display play={frame} rain=([^ \r\n]+)", text)
    return max(map(float, found)) if found else None


def flags(frames):
    """What the lead decides on before a replay or a rule changes."""
    out = []
    for frame, got in frames.items():
        for name, value in (("rain", got["rain"]), ("volumetric_lights", got["volumetric_lights"]),
                            ("faded_portals", (got["extra"] or {}).get("faded_portals"))):
            if value:
                out.append(f"play {frame}: {name}={value}")
    return out


def scout_frame(args, limits, view, frame, runs, records):
    a, rec = runs["r4-a"], records["r4-a"]
    depth = s.r4_depth(a, rec, frame)
    geometry = geometry_of(a, rec, frame)
    weapon = depth <= limits["weapon"]["max_depth"]
    stages = stages_of(rec, frame)
    ref = s.r4_planes(a, rec, frame, stages)
    classes = {"sky": ~geometry, "weapon": weapon}
    classes["grass"] = geometry & (depth != s.r4_depth(runs["nograss"], records["nograss"], frame)) & ~weapon
    sunless = s.plane(runs["sunless"], records["sunless"], frame, "pre_tonemap", "scene_color")
    unlit = geometry & (np.abs(ref["encoded"] - s.colour(sunless)).max(axis=-1) <= 1.0 / 256)
    classes["unlit"] = unlit & ~weapon & ~classes["grass"]
    classes["geometry_rest"] = geometry & ~(weapon | classes["grass"] | classes["unlit"])
    missing = []
    if "nomarks" in runs:
        without = s.plane(runs["nomarks"], records["nomarks"], frame, "pre_tonemap", "scene_color")
        classes["marks"] = s.effects_mask(s.colour(without), ref["encoded"], limits)
    if (frame, "pre_forward", "scene_color") in rec:
        before = s.colour(s.plane(a, rec, frame, "pre_forward", "scene_color"))
        classes["effects"] = s.effects_mask(before, ref["encoded"], limits)
        if view == "fire":
            x0, y0, x1, y1 = limits["viewpoints"]["fire"]["box"]
            classes["fire_effects"] = np.zeros(depth.shape, bool)
            classes["fire_effects"][y0:y1, x0:x1] = classes["effects"][y0:y1, x0:x1]
    else:
        missing.append("pre_forward/scene_color: no effects sizes")
    if "presented" in stages:
        classes["ui"] = s.ui_mask(s.plane(a, rec, frame, "post_pp", "base_color"),
                                  s.plane(a, rec, frame, "pre_present", "base_color"), limits)
    if view == "marks" and "ui" in classes:
        base = limits["viewpoints"]["marks"]["overlay_base_frame"]
        classes["new_overlay"] = classes["ui"] & ~s.ui_mask(s.plane(a, rec, base, "post_pp", "base_color"),
                                                            s.plane(a, rec, base, "pre_present", "base_color"), limits)
    if view == "pond":
        matrix = np.array(rec[(frame, "gbuffer", "depth")]["view_projection"], np.float32)
        classes["water"] = s.water_mask(args, depth)(matrix)
    out = {"pixels": {n: int(m.sum()) for n, m in classes.items()}, "r4_repeat": {}, "not_measured": missing}

    out.update(frame_counts(a, frame))
    if out["extra"] is None:
        missing.append("no 'R4DUMP extra' line")
    if out["hud_emissive"] is None:
        missing.append("no hud_emissive count: emissive is world and HUD together")
    if out["volumetric_lights"] is None:
        missing.append("no 'R4DUMP volumetric' line")
    b, rec_b = runs["r4-b"], records["r4-b"]
    repeat = s.r4_planes(b, rec_b, frame, stages)
    other = geometry_of(b, rec_b, frame)
    for stage in stages:
        bad = changed(limits, ref[stage], repeat[stage], geometry, other)
        out["r4_repeat"][stage] = {"frame": float(bad.mean()),
                                   **{n: float(bad[m].mean()) for n, m in classes.items() if m.any()}}
    out["exposure"] = {"r4_a": s.r4_exposure(a, rec, frame), "r4_b": s.r4_exposure(b, rec_b, frame)}
    for name in ("noshafts", "noflare"):
        if name in runs:
            got = s.r4_planes(runs[name], records[name], frame, stages)
            out[f"changed_by_{name}"] = {
                stage: int(changed(limits, ref[stage], got[stage], geometry, geometry).sum()) for stage in stages}
    if view == "marks" and args.images and "new_overlay" in classes:
        from PIL import Image

        picture = (np.clip(ref["presented"], 0, 1) * 255).astype(np.uint8)
        picture[classes["new_overlay"]] = (255, 0, 255)
        Image.fromarray(picture).save(args.root / f"marks-overlay-f{frame}.png")
    if view == "pond" and args.images:
        from PIL import Image

        picture = (np.clip(ref["presented" if "presented" in ref else "encoded"], 0, 1) * 255).astype(np.uint8)
        picture[classes["water"]] = (picture[classes["water"]] // 2) + np.array([0, 0, 127], np.uint8)
        Image.fromarray(picture).save(args.root / f"pond-water-f{frame}.png")
    return out


def scout(args):
    limits = json.loads(s.LIMITS.read_text())
    report = {}
    for view in args.viewpoints:
        names = ["r4-a", "r4-b", "sunless", "nograss"] + {"stock": ["noshafts", "noflare"], "marks": ["nomarks"]}.get(view, [])
        runs = {n: args.root / (f"{view}-{n}" if n.startswith("r4") else f"{view}-r4-{n}") for n in names}
        records = {n: s.manifest(r) for n, r in runs.items()}
        frames = sorted({f for f, stage, role in records["r4-a"] if stage == "gbuffer" and role == "depth"})
        v3.need(frames, f"{view}: r4-a dumped no frame")
        wind = v4.wind(runs["r4-a"])
        for name, run in runs.items():
            got = v4.wind(run)
            for frame in frames:
                v3.need(got.get(str(frame)) == wind.get(str(frame)), f"{view} {name}: wind of frame {frame} differs")
        entry = report[view] = {"frames": {}}
        for frame in frames:
            entry["frames"][str(frame)] = scout_frame(args, limits, view, frame, runs, records)
        entry.update(summary(entry["frames"]))
        entry["not_drawn"] = sorted({line.strip() for run in runs.values()
                                     for line in (run / "game.log").read_text(errors="replace").splitlines()
                                     if "NOT DRAWN" in line})
        try:
            entry["draw_counts"] = s.draw_counts(runs["r4-a"], "r4-a", frames)
        except v3.Bad as error:
            entry["draw_counts"] = str(error)
    return report


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("root", type=Path, help="holds <viewpoint>-r4-<run> folders")
    p.add_argument("--viewpoints", nargs="+", choices=VIEWS, default=list(VIEWS))
    p.add_argument("--level", help="level.geom, pond only")
    p.add_argument("--draw-logs", nargs="+", help="game logs with LEVELFORWARDDRAW rows, pond only")
    p.add_argument("--images", action="store_true", help="write pond-water-f<n>.png")
    p.add_argument("--counts-only", action="store_true", help="read the r4-a runs' logs alone")
    p.add_argument("--out", type=Path)
    args = p.parse_args(argv)
    try:
        report = counts_only(args) if args.counts_only else scout(args)
    except (v3.Bad, OSError, ValueError, KeyError, IndexError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=1)
    if args.out:
        args.out.write_text(text)
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
