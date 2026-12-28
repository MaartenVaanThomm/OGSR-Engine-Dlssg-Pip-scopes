#!/usr/bin/env python3
"""V6 review pictures: what the lead looks at before signing the result.

One PNG per view (Val included) and scored frame, at `presented`: R4 | Vulkan | difference, side by side at
full size, no scaling and no tone change. The difference is |R4 - Vulkan| x8; pixels the scorer calls bad are
magenta. White columns part the three. pictures.json lists each file, its SHA-256 and its bad pixel count.

It reads nothing without the blind record: the record is checked whole by the scorer's validator
(score_v5.check_record) and every run read has its seal verified, so no Vulkan colour is opened before the
blind checks have passed. Not part of the scorer digest.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C

    v6_pictures.py --blind blind.json --out NEW_FOLDER [--limits v6_r4_limits.json]
Exit: 0 done, 2 refused.
"""
import argparse
import hashlib
import json
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

import score_v5 as s
import v6_seal

LIMITS = Path(__file__).with_name("v6_r4_limits.json")
GAIN, MARK, GAP = 8, (255, 0, 255), 8


def r4_side(run, frame):
    """(presented RGB bytes, geometry) of an R4 run."""
    records = s.manifest(run)
    rgb = s.plane(run, records, frame, *s.STAGES["presented"][:2])[..., :3]
    return rgb, s.plane(run, records, frame, "gbuffer", "position")[..., 2] != 0


def vk_side(run, frame, shape):
    folder = run / "m" / f"f{frame}"
    bgra = s.v3.read(folder / s.STAGES["presented"][2], "u1", shape + (4,))
    return bgra[..., 2::-1], s.v3.read(folder / "main.position.raw", "<f2", shape + (4,))[..., 2] != 0


def compose(ref, other, limits):
    """(the three panels, bad pixels). ref, other: (RGB bytes, geometry)."""
    a, b = ref[0], other[0]
    s.need(a.shape == b.shape and a.dtype == b.dtype == np.uint8, "the two sides differ in size or format")
    bad = s.compare(a.astype(np.float32) / 255, ref[1], b.astype(np.float32) / 255, other[1], limits)["bad"]
    difference = np.minimum(np.abs(a.astype(np.int16) - b) * GAIN, 255).astype(np.uint8)
    difference[bad] = MARK
    gap = np.full((a.shape[0], GAP, 3), 255, np.uint8)
    return np.hstack([a, gap, b, gap, difference]), int(bad.sum())


def write_png(path, image):
    """8-bit RGB, unfiltered rows."""
    height, width, _ = image.shape

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = np.hstack([np.zeros((height, 1), np.uint8), image.reshape(height, width * 3)])
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows.tobytes(), 6)) + chunk(b"IEND", b""))


def pictures(blind_file, out, limits_path=LIMITS):
    s.need(not out.exists(), f"{out} exists: give a new folder, so no old picture is taken for this set's")
    data = blind_file.read_bytes()
    record = json.loads(data)
    limits = json.loads(limits_path.read_text())
    s.check_record(record, limits_path, limits)
    # Every run that will be read, verified before any of them is read.
    for key, runs in record["runs"].items():
        for name in ("r4-a", "vk"):
            s.need(v6_seal.verify(Path(runs[name]["path"]), limits) == runs[name]["seal_sha256"],
                   f"{key} {name}: seal.json is not the one of the blind record")
    out.mkdir(parents=True)
    rows = []
    for key, runs in record["runs"].items():
        for frame in record["frames"][key]:
            ref = r4_side(Path(runs["r4-a"]["path"]), frame)
            image, bad = compose(ref, vk_side(Path(runs["vk"]["path"]), frame, ref[0].shape[:2]), limits)
            file = out / f"{key.replace(' ', '-')}-{frame}.png"
            write_png(file, image)
            rows.append({"file": file.name, "view": key, "frame": frame, "bad_pixels": bad,
                         "sha256": hashlib.sha256(file.read_bytes()).hexdigest()})
    report = {"blind_sha256": hashlib.sha256(data).hexdigest(), "pictures": rows}
    (out / "pictures.json").write_text(json.dumps(report, indent=1))
    return report


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, allow_abbrev=False,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--blind", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--limits", type=Path, default=LIMITS)
    args = p.parse_args(argv)
    try:
        report = pictures(args.blind, args.out, args.limits)
    except (s.Bad, OSError, ValueError, KeyError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    print(json.dumps(report, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
