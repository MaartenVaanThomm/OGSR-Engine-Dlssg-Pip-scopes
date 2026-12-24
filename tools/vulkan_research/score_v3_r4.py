#!/usr/bin/env python3
"""Scores Vulkan V3 G-buffer captures against R4 attachment dumps, split by pixel class.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

A pixel is bad when albedo differs by more than albedo_tolerance on any channel, or view
depth (position.z) differs by more than depth_relative. Classes are exclusive, in this order:
  sky    no geometry in either capture
  trees  Vulkan object ID belongs to a tree batch (main.id.raw, main.issued, main.trees)
  grass  R4 view depth changes when grass is switched off (--grass-off)
  water  caller-supplied mask (--water-mask FRAME=FILE, one byte per pixel); not derivable
  shadow R4 pre_aa scene_color does not change with the sun at zero (--sunless): no direct sun
  opaque everything else
Without --limits the result is a measurement only. No threshold is built in.
Exit: 0 measured or passed, 1 failed or inconclusive, 2 bad input.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np

CLASSES = ("sky", "trees", "grass", "water", "shadow", "opaque")
PLANES = {"position": ("<f2", 4), "color": ("u1", 4), "scene_color": ("<f2", 4)}
STAGES = {"position": "gbuffer", "color": "gbuffer", "scene_color": "pre_aa"}
LIMIT_KEYS = ("albedo_tolerance", "depth_relative", "max_bad_ratio", "planted_min_increase", "min_class_pixels")


class Bad(Exception):
    pass


def need(ok, message):
    if not ok:
        raise Bad(message)


def read(path, dtype, shape):
    data = path.read_bytes()
    size = np.dtype(dtype).itemsize * int(np.prod(shape))
    need(len(data) == size, f"{path}: {len(data)} bytes, expected {size}")
    return np.frombuffer(data, dtype=dtype).reshape(shape)


def r4_frame(root, frame, roles):
    """Returns (width, height, {role: array}) for one play frame of the main view."""
    found = {}
    for line in (root / "manifest.jsonl").read_text().splitlines():
        rec = json.loads(line)
        role = rec.get("role")
        if (rec.get("kind") != "dump" or rec.get("play_frame") != frame or rec.get("view") != "main"
                or role not in roles or rec.get("stage") != STAGES[role]):
            continue
        need(role not in found, f"{root}: duplicate {role} for frame {frame}")
        found[role] = rec
    need(set(found) == set(roles), f"{root}: frame {frame} lacks {sorted(set(roles) - set(found))}")
    width, height = found[roles[0]]["width"], found[roles[0]]["height"]
    out = {}
    for role, rec in found.items():
        need((rec["width"], rec["height"]) == (width, height), f"{root}: plane sizes differ")
        dtype, channels = PLANES[role]
        out[role] = read(root / rec["file"], dtype, (height, width, channels)).astype(np.float32)
        if role == "color":
            out[role] /= 255.0
    return width, height, out


def tree_ids(folder):
    """Object-ID values (visual + 1) of the captured frame's tree draws."""
    visual = {}
    for line in (folder / "main.issued").read_text().split("\n"):
        if line:
            words = line.split()
            visual[int(words[0])] = int(words[1])
    path = folder / "main.trees"
    words = np.frombuffer(path.read_bytes(), dtype="<u4") if path.exists() else np.empty(0, "<u4")
    ids, at = set(), 0
    while at < len(words):
        need(at + 3 <= len(words), f"{path}: truncated header")
        ordinal, count = int(words[at]), int(words[at + 2])
        at += 3 + 16 * count
        need(at <= len(words) and ordinal in visual, f"{path}: bad batch {ordinal}")
        ids.add(visual[ordinal] + 1)
    return ids


def vk_frame(root, frame, width, height):
    folder = root / f"f{frame}"
    position = read(folder / "main.position.raw", "<f2", (height, width, 4)).astype(np.float32)
    color = read(folder / "main.albedo.raw", "u1", (height, width, 4)).astype(np.float32) / 255.0
    ids = read(folder / "main.id.raw", "<u4", (height, width))
    trees = np.isin(ids, np.array(sorted(tree_ids(folder)), dtype=np.uint32))
    return position, color, trees


def depth_differs(a, b, relative):
    za, zb = a[..., 2], b[..., 2]
    return np.abs(za - zb) > relative * np.maximum(np.abs(za), 1.0)


def classify(still, vk_position, trees, grass_off, sunless, water, limits):
    z = still["position"][..., 2]
    sky = (z == 0) & (vk_position[..., 2] == 0)
    masks = {"sky": sky, "trees": trees}
    masks["grass"] = (depth_differs(still["position"], grass_off["position"], limits["depth_relative"])
                      if grass_off else np.zeros_like(sky))
    masks["water"] = water if water is not None else np.zeros_like(sky)
    if sunless:
        a, b = still["scene_color"][..., :3], sunless["scene_color"][..., :3]
        masks["shadow"] = (np.abs(a - b).max(axis=-1) <= 1.0 / 256) & (z != 0)
    else:
        masks["shadow"] = np.zeros_like(sky)
    masks["opaque"] = np.ones_like(sky)
    taken = np.zeros_like(sky)
    for name in CLASSES:
        masks[name] = masks[name] & ~taken
        taken |= masks[name]
    return masks


def measure(r4, position, color, masks, limits):
    albedo = np.abs(r4["color"] - color).max(axis=-1)
    bad = (albedo > limits["albedo_tolerance"]) | depth_differs(r4["position"], position, limits["depth_relative"])
    out = {}
    for name, mask in masks.items():
        n = int(mask.sum())
        out[name] = {"pixels": n,
                     "bad_ratio": float(bad[mask].mean()) if n else None,
                     "albedo_mae": float(albedo[mask].mean()) if n else None}
    return out


def score(args):
    limits = {"albedo_tolerance": args.albedo_tolerance, "depth_relative": args.depth_relative}
    gate = None
    if args.limits:
        gate = json.loads(args.limits.read_text())
        need(all(key in gate for key in LIMIT_KEYS), f"limits need {LIMIT_KEYS}")
        need(gate.get("status") == "approved", "limits are not approved (status)")
        limits = {key: gate[key] for key in ("albedo_tolerance", "depth_relative")}
    need(None not in limits.values(), "give --limits, or --albedo-tolerance and --depth-relative")
    waters = dict(item.split("=", 1) for item in args.water_mask)
    report = {"status": "measured", "limits": gate or limits, "frames": {}}
    failures, trees_still, trees_wind = [], [0, 0.0], [0, 0.0]
    for frame in args.frames:
        roles = ["position", "color"] + (["scene_color"] if args.sunless else [])
        width, height, still = r4_frame(args.r4, frame, roles)
        position, color, trees = vk_frame(args.vk, frame, width, height)
        other = lambda root, wanted: r4_frame(root, frame, wanted)
        grass_off = other(args.grass_off, ["position"])[2] if args.grass_off else None
        sunless = other(args.sunless, ["position", "scene_color"])[2] if args.sunless else None
        water = None
        if str(frame) in waters:
            water = read(Path(waters[str(frame)]), "u1", (height, width)) != 0
        masks = classify(still, position, trees, grass_off, sunless, water, limits)
        entry = {"still": measure(still, position, color, masks, limits)}
        if args.wind:
            entry["wind"] = measure(other(args.wind, ["position", "color"])[2], position, color, masks, limits)
            for total, key in ((trees_still, "still"), (trees_wind, "wind")):
                t = entry[key]["trees"]
                total[0] += t["pixels"]
                total[1] += (t["bad_ratio"] or 0.0) * t["pixels"]
        report["frames"][str(frame)] = entry
        if gate:
            for name, maximum in gate["max_bad_ratio"].items():
                ratio = entry["still"][name]["bad_ratio"]
                if ratio is not None and ratio > maximum:
                    failures.append(f"frame {frame} {name}: bad_ratio {ratio:.4f} > {maximum}")
    if args.wind:
        n = trees_still[0]
        planted = {"tree_pixels": n,
                   "still_bad_ratio": trees_still[1] / n if n else None,
                   "wind_bad_ratio": trees_wind[1] / n if n else None, "result": "unjudged"}
        if gate:
            if n < gate["min_class_pixels"]:
                planted["result"] = "inconclusive"
                failures.append(f"planted: only {n} tree pixels")
            elif planted["wind_bad_ratio"] - planted["still_bad_ratio"] >= gate["planted_min_increase"]:
                planted["result"] = "detected"
            else:
                planted["result"] = "missed"
                failures.append("planted: the wind run does not score worse on tree pixels")
        report["planted"] = planted
    if gate:
        if not args.wind:
            failures.append("planted: --wind not given")
        report["status"] = "gate_failed" if failures else "gate_passed"
        report["failures"] = failures
    return report


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--r4", type=Path, required=True, help="still-wind R4 dump dir (run 1)")
    p.add_argument("--vk", type=Path, required=True, help="Vulkan world capture root holding f<frame>")
    p.add_argument("--frames", type=lambda s: [int(x) for x in s.split(",")], required=True)
    p.add_argument("--wind", type=Path, help="wind R4 dump dir (planted fault)")
    p.add_argument("--grass-off", type=Path)
    p.add_argument("--sunless", type=Path)
    p.add_argument("--water-mask", action="append", default=[], metavar="FRAME=FILE")
    p.add_argument("--limits", type=Path)
    p.add_argument("--albedo-tolerance", type=float)
    p.add_argument("--depth-relative", type=float)
    p.add_argument("--out", type=Path)
    args = p.parse_args(argv)
    try:
        report = score(args)
    except (Bad, OSError, ValueError, KeyError, IndexError) as error:
        print(f"invalid: {error}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=1)
    if args.out:
        args.out.write_text(text)
    print(text)
    return 1 if report["status"] == "gate_failed" else 0


if __name__ == "__main__":
    sys.exit(main())
