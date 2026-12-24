#!/usr/bin/env python3
"""The lead's three V3 wind tests on R4 captures at frame 250, opaque and unlit separately.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

Bad pixels are the scorer's, still against wind. At most 0.1% of a class may be:
  1  bad and more than 64 px from every still-run tree pixel;
  2  bad with coverage equal and depth within the limit, more than 8 px from every tree pixel and
     every pixel whose coverage or depth changed.
  3  planted: per class, the largest square (at most 200 px) of that class far enough from both, its
     wind albedo shifted by 5 codes; test 1 or 2 of that class must fail.
The Vulkan run gives the tree object IDs and the load log; no Vulkan colour is read.
Exit: 0 passed, 1 failed, 2 bad input.
"""
import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np

import score_v3_r4 as s

FRAME, MAX_RATIO, SIDE, SHIFT = 250, 0.001, 200, 5
CLASSES = ("opaque", "unlit")


def within(mask, r):
    """Pixels at most r px (Euclidean) from a set pixel."""
    h, w = mask.shape
    x = np.arange(w)
    left = x - np.maximum.accumulate(np.where(mask, x, -10**7), axis=1)
    right = np.minimum.accumulate(np.where(mask, x, 10**7)[:, ::-1], axis=1)[:, ::-1] - x
    row = np.minimum(left, right)
    out = np.zeros_like(mask)
    for dy in range(-min(r, h - 1), min(r, h - 1) + 1):
        hit = row <= int((r * r - dy * dy) ** 0.5)
        out[max(0, dy):h + min(0, dy)] |= hit[max(0, -dy):h + min(0, -dy)]
    return out


def square(mask, limit):
    """(side, x, y) of the first largest all-set square, side at most limit."""
    total = np.zeros((mask.shape[0] + 1, mask.shape[1] + 1), np.int64)
    total[1:, 1:] = mask.cumsum(0).cumsum(1)

    def find(n):
        full = total[n:, n:] - total[:-n, n:] - total[n:, :-n] + total[:-n, :-n] == n * n
        ys, xs = np.nonzero(full)
        return (n, int(xs[0]), int(ys[0])) if len(ys) else None

    low, high, best = 1, min(limit, *mask.shape), (0, 0, 0)
    while low <= high:
        mid = (low + high) // 2
        found = find(mid)
        if found:
            best, low = found, mid + 1
        else:
            high = mid - 1
    return best


def evaluate(still, wind, trees, sunless, limits):
    """The report and the test masks of the unplanted frame."""
    classes = s.classify(still, still, wind, trees, sunless)
    far64 = ~within(trees, 64)

    def run(other):
        d = s.differences(still, other, limits)
        bad = np.logical_or.reduce([d[c] for c in s.CRITERIA])
        changed = d["coverage"] | d["depth"]
        near = within(trees | changed, 8)
        masks = {1: bad & far64, 2: bad & ~changed & ~near}
        return {(t, n): m & classes[n] for t, m in masks.items() for n in CLASSES}, near

    def numbers(mask, name):
        pixels, count = int(classes[name].sum()), int(mask.sum())
        ratio = count / pixels if pixels else 0.0
        return {"bad": count, "pixels": pixels, "ratio": ratio, "pass": pixels > 0 and ratio <= MAX_RATIO}

    base, near = run(wind)
    report = {"tests": {f"{t} {n}": numbers(m, n) for (t, n), m in base.items()}, "planted": {}}
    for name in CLASSES:
        side, x, y = square(classes[name] & far64 & ~near, SIDE)
        entry = {"side": side, "x": x, "y": y, "detected": False}
        if side:
            box = (slice(y, y + side), slice(x, x + side), slice(0, 3))
            rgb, old = still["color"][box].astype(np.int16), wind["color"][box].astype(np.int16)
            # Away from the still value, the other way where that leaves 0..255.
            new = np.where(old >= rgb, old + SHIFT, old - SHIFT)
            new = np.where((new < 0) | (new > 255), 2 * old - new, new)
            color = wind["color"].copy()
            color[box] = new
            after, _ = run({**wind, "color": color})
            entry.update({f"test {t}": numbers(after[t, name], name) for t in (1, 2)})
            entry["detected"] = any(not entry[f"test {t}"]["pass"] and after[t, name].sum() > base[t, name].sum()
                                    for t in (1, 2))
        report["planted"][name] = entry
    passed = all(v["pass"] for v in report["tests"].values()) and all(v["detected"] for v in report["planted"].values())
    report["status"] = "passed" if passed else "failed"
    return report, base, classes


def residual_ids(vk, masks, shape):
    """Top object IDs under each failing test, with the material kind and base texture from the load log."""
    log = (vk / "game.log").read_text(errors="ignore")
    tex = {int(m[1]): m[2] for m in re.finditer(r"LEVELTEX image (\d+) (\S+)", log)}
    kinds = ("diagnostic", "base", "terrain", "cutout")
    binds = {int(m[1]): f"{kinds[int(m[2])]} {tex.get(int(m[3]), '?')}"
             for m in re.finditer(r"LEVELMAT bind (\d+) (\d+) (\d+)", log)}
    folder = vk / "m" / f"f{FRAME}"
    ids = s.read(folder / "main.id.raw", "<u4", shape)
    issued = {int(line.split()[1]): line.split()
              for line in (folder / "main.issued").read_text().split("\n") if line}
    out = {}
    for key, mask in masks.items():
        value, count = np.unique(ids[mask], return_counts=True)
        rows = []
        for n, i in sorted(zip(count.tolist(), value.tolist()), reverse=True)[:5]:
            words = issued.get(i - 1)
            rows.append({"id": i, "visual": i - 1 if words else None, "pixels": n,
                         "shader": int(words[2]) if words else None,
                         "binding": binds.get(int(words[2]), "?") if words else "no draw"})
        out[key] = rows
    return out


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for flag in ("--still", "--wind", "--sunless", "--vk", "--out"):
        p.add_argument(flag, type=Path, required=True, help="output folder" if flag == "--out" else "run folder")
    args = p.parse_args(argv)
    try:
        limits = json.loads(s.LIMITS.read_text())
        s.same_inputs({"still": args.still, "wind": args.wind, "sunless": args.sunless, "vk": args.vk},
                      {"still", "wind", "vk"})
        still = s.r4_frame(args.still, FRAME, scene=True)
        sunless = s.r4_frame(args.sunless, FRAME, scene=True)
        wind = s.r4_frame(args.wind, FRAME)
        for other in (wind, sunless):
            s.check_matrix(still["matrix"], other["matrix"], f"frame {FRAME}")
        trees = s.vk_frame(args.vk, FRAME, still)["trees"]
        report, base, classes = evaluate(still, wind, trees, sunless, limits)
        failing = {f"{t} {n}": m for (t, n), m in base.items() if not report["tests"][f"{t} {n}"]["pass"]}
        args.out.mkdir(parents=True, exist_ok=True)
        if failing:
            report["residual_ids"] = residual_ids(args.vk, failing, trees.shape)
            from PIL import Image
            image = (np.repeat(still["color"][..., :3].max(-1)[..., None], 3, -1) // 2).astype(np.uint8)
            image[trees] = (0, 100, 0)
            for key, mask in failing.items():
                image[mask] = (255, 0, 0) if key.endswith("opaque") else (255, 255, 0)
            Image.fromarray(image).save(args.out / "residual.png")
    except (s.Bad, OSError, ValueError, KeyError, IndexError, TypeError, ImportError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=1)
    (args.out / "wind_tests.json").write_text(text)
    print(text)
    return 0 if report["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
