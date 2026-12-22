#!/usr/bin/env python3
"""Compare sun cascade depth maps of two runs and say whether a receiver in
view samples a differing texel.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

  py -3 sun_depth_compare.py --a <R4 dump dir> --a-log <game.log>
      (--b <R4 dump dir> | --hybrid <level_live dir>) [--radius 4] [--margin 0]

--a and --b are -r4_attach_dump_dir folders: sun_smap maps and, from --a, the
gbuffer view-space positions. --a-log holds the R4SUN matrix lines of --a.
--hybrid is a -level_live_dir folder (f<play>/main.sun<c>.raw); its cascade
matrices are not logged, --a's are assumed.

Per play and cascade: texels whose depth codes differ, and receiver pixels for
which the two maps disagree about occlusion (depth < receiver - margin), at the
receiver's texel and anywhere within --radius texels (the filter footprint).
"finest" counts receivers no finer cascade contains. The test is geometric: it
does not model the shader's bias, filter weights or cascade blending.

Every frame listed in --a's manifest header needs all three maps (a cascade that
did not render is not dumped, and is reported missing). Sun map records must be
d24_unorm_s8_uint with the file size their width and height give; hybrid maps
must have that size and a zero high byte. A verdict needs receivers: each
cascade must contain at least one, and each play at least --min-receivers
(default 1000) pixels inside some cascade.

Exit 0 no receiver disagrees, 1 some do, 2 bad or missing input or too few
receivers (no verdict).
"""

import argparse
import json
import os
import re
import struct
import sys

import numpy as np

DEPTH_MAX = float((1 << 24) - 1)
R4SUN = re.compile(r"R4SUN play=(\d+) view=(main|pip) cascade=(\d) combine=([0-9a-f,]+) camview=([0-9a-f,]+)")


def matrix(words):
    values = [struct.unpack("<f", struct.pack("<I", int(w, 16)))[0] for w in words.split(",")]
    return np.array(values, dtype=np.float64).reshape(4, 4)


def matrices(log):
    """(play, cascade) -> (combine, camera view) of the main view; row vectors."""
    out = {}
    with open(log, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = R4SUN.search(line)
            if m and m.group(2) == "main":
                out[(int(m.group(1)), int(m.group(3)))] = (matrix(m.group(4)), matrix(m.group(5)))
    return out


def dumps(folder):
    """((play, stage, role) -> manifest record of the main view, frames asked for)."""
    out, frames = {}, set()
    with open(os.path.join(folder, "manifest.jsonl"), encoding="utf-8") as f:
        for line in f:
            r = json.loads(line)
            if r.get("kind") == "run":
                frames.update(r.get("frames", []))
            if r.get("kind") == "dump" and r.get("view") == "main":
                out[(r["play_frame"], r["stage"], r["role"])] = r
    return out, frames


def depth_codes(path, record, hybrid=False):
    """Depth codes of one map. record is its manifest line; for a hybrid map,
    which has none, the line of the map it is compared with."""
    if record.get("format") != "d24_unorm_s8_uint":
        raise ValueError("%s: sun map format %s" % (path, record.get("format")))
    edge = record.get("width")
    if not edge or record.get("height") != edge or os.path.getsize(path) != edge * edge * 4:
        raise ValueError("%s: size does not match a %sx%s map" % (path, edge, record.get("height")))
    codes = np.fromfile(path, dtype="<u4")
    if hybrid and (codes >> 24).any():
        raise ValueError("%s: hybrid depth codes with a non-zero high byte" % path)
    return (codes & 0xFFFFFF).reshape(edge, edge)


def receivers(folder, record, camview):
    if record["format"] != "r16g16b16a16_float":
        raise ValueError("position format %s" % record["format"])
    data = np.fromfile(os.path.join(folder, record["file"]), dtype="<f2")
    view = data.reshape(-1, 4)[:, :3].astype(np.float64)
    view = view[view[:, 2] > 0]  # sky has no position
    homogeneous = np.c_[view, np.ones(len(view))]
    return homogeneous @ np.linalg.inv(camview)


def compare(a, b, world, combine, radius, margin, taken):
    """One cascade. taken marks receivers a finer cascade already contains."""
    if a.shape != b.shape:
        raise ValueError("map sizes differ: %s %s" % (a.shape, b.shape))
    edge = a.shape[0]
    differ = a != b
    clip = world @ combine
    ndc = clip[:, :3] / clip[:, 3:4]
    u = np.floor((ndc[:, 0] * 0.5 + 0.5) * edge).astype(np.int64)
    v = np.floor((-ndc[:, 1] * 0.5 + 0.5) * edge).astype(np.int64)
    inside = (u >= 0) & (u < edge) & (v >= 0) & (v < edge) & (ndc[:, 2] >= 0) & (ndc[:, 2] <= 1)
    z = (ndc[:, 2] - margin) * DEPTH_MAX
    center = np.zeros(len(world), dtype=bool)
    near = np.zeros(len(world), dtype=bool)
    if differ.any():
        index = np.nonzero(inside)[0]
        for dv in range(-radius, radius + 1):
            for du in range(-radius, radius + 1):
                x = np.clip(u[index] + du, 0, edge - 1)
                y = np.clip(v[index] + dv, 0, edge - 1)
                flip = (a[y, x] < z[index]) != (b[y, x] < z[index])
                near[index] |= flip
                if du == 0 and dv == 0:
                    center[index] = flip
    finest = inside & ~taken
    result = {
        "edge": edge,
        "texels_differ": int(differ.sum()),
        "texels_nearer_in_a": int((a < b).sum()),
        "texels_nearer_in_b": int((b < a).sum()),
        "receivers_inside": int(inside.sum()),
        "receivers_finest": int(finest.sum()),
        "flipped_center": int((center & inside).sum()),
        "flipped_footprint": int((near & inside).sum()),
        "flipped_footprint_finest": int((near & finest).sum()),
    }
    return result, taken | inside


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--a", required=True)
    ap.add_argument("--a-log", required=True)
    other = ap.add_mutually_exclusive_group(required=True)
    other.add_argument("--b")
    other.add_argument("--hybrid")
    ap.add_argument("--radius", type=int, default=4)
    ap.add_argument("--margin", type=float, default=0.0)
    ap.add_argument("--min-receivers", type=int, default=1000)
    args = ap.parse_args(argv)
    if args.min_receivers < 1:
        ap.error("--min-receivers must be at least 1")
    rows, errors = [], []
    try:
        mats = matrices(args.a_log)
        a, frames = dumps(args.a)
        b = dumps(args.b)[0] if args.b else None
        plays = sorted(frames | {k[0] for k in a if k[1] == "sun_smap"})
        if not plays:
            errors.append("no frames or sun_smap dumps in --a")
        for play in plays:
            taken = None
            for cascade in range(3):
                role = "sun%d" % cascade
                record = a.get((play, "sun_smap", role))
                position = a.get((play, "gbuffer", "position"))
                if b is None:
                    r = record
                    path = os.path.join(args.hybrid, "f%d" % play, "main.%s.raw" % role)
                else:
                    r = b.get((play, "sun_smap", role))
                    path = os.path.join(args.b, r["file"]) if r else None
                if not record or not position or (play, cascade) not in mats or not path or not os.path.exists(path):
                    errors.append("play %d %s: missing map, position or matrix" % (play, role))
                    continue
                combine, camview = mats[(play, cascade)]
                world = receivers(args.a, position, camview)
                if taken is None:
                    taken = np.zeros(len(world), dtype=bool)
                row, taken = compare(depth_codes(os.path.join(args.a, record["file"]), record),
                                     depth_codes(path, r, b is None),
                                     world, combine, args.radius, args.margin, taken)
                rows.append(dict(play=play, cascade=cascade, **row))
                if not row["receivers_inside"]:
                    errors.append("play %d %s: no receiver inside the cascade" % (play, role))
            covered = 0 if taken is None else int(taken.sum())
            if covered < args.min_receivers:
                errors.append("play %d: %d receivers, floor %d" % (play, covered, args.min_receivers))
    except (OSError, ValueError, KeyError) as e:
        print(e)
        return 2
    print(json.dumps({"radius": args.radius, "margin": args.margin, "cascades": rows, "errors": errors}, indent=1))
    if errors:
        return 2
    return 1 if any(r["flipped_footprint"] for r in rows) else 0


if __name__ == "__main__":
    sys.exit(main())
