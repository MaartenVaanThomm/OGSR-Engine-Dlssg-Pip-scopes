"""Offline OGSR-only Cordon checks for the pinned main-view route.

By GPT-6.3 Astra (Codex). Requires NumPy. See docs/renderer/native/N7_OGSR_BUNKER.md.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

import numpy as np


ROUTE = "674fe2ebdf5113b35372358daaa754da9c043e57e3a60640d6929d7128e457a1"
# Issued priority-one kinds in order, vegetation batches, surviving static pixels.
SAMPLES = {
    5: ([3, 4], 3, 3401881),
    20: ([3, 4], 3, 3404953),
    65: ([1, 4], 15, 3684792),
    100: ([1] * 7 + [4], 16, 2917357),
    125: ([1, 1], 11, 2990390),
    176: ([1], 11, 2833384),
    250: ([1, 1, 1], 11, 2861546),
}
SIZE = 2560 * 1440


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def read(path, size):
    require(path.is_file() and path.stat().st_size == size, f"invalid length or missing {path}")
    return path.read_bytes()


def highlight(folder):
    # Natural indoor light plane. Read the green channel at (1464, 0).
    for role, expected in (("lit", 1.0166015625), ("transparent", 1.78515625),
                           ("bloom_input", 1.78515625), ("scene", 1.78515625), ("color", 255)):
        path = folder / f"main.{role}.raw"
        fmt = "<B" if role == "color" else "<e"
        width = struct.calcsize(fmt)
        require(path.stat().st_size == SIZE * 4 * width, f"invalid length {path}")
        with path.open("rb") as stream:
            stream.seek((1464 * 4 + 1) * width)
            actual, = struct.unpack(fmt, stream.read(width))
        require(actual == expected, f"{path} expected {expected}, got {actual}")


def verify_run(run, renderer, full):
    routes = list(run.glob("*.route.csv"))
    require(len(routes) == 1 and hashlib.sha256(routes[0].read_bytes()).hexdigest() == ROUTE,
            f"route mismatch in {run}")
    text = (run / "game.log").read_text(errors="replace")
    commands = [s.split("CommandLine: ", 1)[1] for s in text.splitlines() if "CommandLine: " in s]
    require(len(commands) == 1, f"missing or duplicate command in {run}")
    flags = commands[0].split()
    required = {renderer, "-immersion_reference"}
    if renderer == "-r4":
        required.add("-level_live_control")
    else:
        required.update(("-level_live", "-level_live_no_import"))
        require("R5NATIVE end presents=544 retired=544" in text, f"retirement mismatch in {run}")
    if full:
        required.update(("-level_sun", "-level_deferred", "-level_ui"))
    require(required.issubset(flags) and ("-level_fx" in flags) == full
            and "-n7_interactive" not in flags, f"wrong renderer or profile in {run}")
    require("N7OMIT" not in text and "LEVELFORWARDREJECT" not in text, f"omission or rejection in {run}")
    return text.splitlines()


# Pin the OGSR-only level slots independently of LEVELMAT. The two reduced
# renderers share the surface loader and can agree on the same missing textures.
TERRAIN_MATERIALS = (43, 338, 340, 341)
TERRAIN_PIXELS = {100: 1302809, 125: 1730549, 176: 2086270, 250: 1461981}


def compare_ground(ref, native, mask, play):
    # Compare pre-light RGB only. Gloss occupies A. TAA jitter moves texture
    # samples and edges in the game G-buffer, so also check local contrast.
    pairs = mask[:, 1:] & mask[:, :-1]
    require(pairs.any(), f"no terrain neighbours {play}")
    ref, native = (rgb.astype(np.int16, copy=False) for rgb in (ref, native))
    error = np.abs(ref[mask] - native[mask]).max(axis=1)
    within = float(np.mean(error <= 5))

    def contrast(rgb):
        delta = np.abs(rgb[:, 1:][pairs] - rgb[:, :-1][pairs]).max(axis=1)
        return float(np.mean(delta >= 4))

    control, actual = contrast(ref), contrast(native)
    require(control > 0.5 and abs(actual - control) <= 0.05,
            f"terrain contrast {play}: R4 {control:.4f}, native {actual:.4f}")
    require(within >= 0.60, f"terrain RGB {play}: only {within:.4f} within five codes")
    return dict(pixels=int(mask.sum()), within5=within, r4_contrast=control, native_contrast=actual)


def terrain_sample(r4, ref, n7, ids, play):
    if play not in TERRAIN_PIXELS:
        return None
    issued = ref / "main.issued"
    require(issued.read_bytes() == (n7 / "main.issued").read_bytes(), f"N7 issued {play}")
    rows = np.loadtxt(issued, dtype=np.uint32, ndmin=2)
    require(rows.shape[1] == 10, f"issued columns {play}")
    visual_ids = rows[np.isin(rows[:, 2], TERRAIN_MATERIALS), 1] + 1
    mask = np.isin(ids, visual_ids).reshape(1440, 2560)
    require(mask.sum() == TERRAIN_PIXELS[play], f"terrain coverage {play}")

    def rgb(path):
        rgba = np.frombuffer(read(path, SIZE * 4), np.uint8).reshape(1440, 2560, 4)
        return rgba[:, :, :3]

    # The independent R4 game pass is in r/. The control in l/ is insufficient.
    return compare_ground(rgb(r4 / "r" / f"f{play}_main_01_gbuffer_color.raw"),
                          rgb(n7 / "main.albedo.raw"), mask, play)


def check(r4, static, native):
    verify_run(r4, "-r4", False)
    verify_run(static, "-r5_native", False)
    log = verify_run(native, "-r5_native", True)
    draws = iter(line.split("LEVELFORWARDDRAW ", 1)[1].split()
                 for line in log if "LEVELFORWARDDRAW " in line)
    samples = []
    for play, (kinds, batches, count) in SAMPLES.items():
        ref, n4, n7 = (run / "l" / f"f{play}" for run in (r4, static, native))
        for suffix in ("color.raw", "depth.raw", "id.raw", "issued", "trees"):
            name = f"main.{suffix}"
            size = SIZE * 4 if suffix.endswith(".raw") else (ref / name).stat().st_size
            require(read(ref / name, size) == read(n4 / name, size), f"N4 {play} {name}")

        def words(folder, role):
            return np.frombuffer(read(folder / f"main.{role}.raw", SIZE * 4), "<u4")

        ids = words(n7, "id")
        # Compare only visible static level IDs after dynamic geometry and grass.
        mask = (ids != 0) & (ids < 0x40000000)
        require(np.count_nonzero(mask) == count, f"N7 static coverage {play}")
        for role in ("id", "depth"):
            require(np.array_equal(words(ref, role)[mask], words(n7, role)[mask]),
                    f"N7 static {play} {role}")

        receipt = read(n7 / "main.forward", 56 * len(kinds))
        for ordinal, kind in enumerate(kinds):
            row = next(draws, [])
            require(len(row) == 17 and row[:5] == [str(257 + play), str(play), "main",
                                                   str(ordinal), str(kind)], f"draw order {play}")
            values = list(map(int, row[3:]))
            expected = struct.pack("<13Ii", *values)
            require(receipt[56 * ordinal:56 * (ordinal + 1)] == expected, f"forward receipt {play}")
        read(n7 / "main.meadow", batches * 48)
        for cascade, edge in enumerate((2048, 2048, 1024)):
            raw = read(n7 / f"main.sun{cascade}.raw", edge * edge * 4)
            depth = np.frombuffer(raw, "<u4")
            require(depth.max() <= 0xffffff and depth.min() < 0xffffff, f"D24 {play}/{cascade}")
        if play in (5, 20):
            highlight(n7)
        ground = terrain_sample(r4, ref, n7, ids, play)
        samples.append(dict(play=play, static_pixels=count, forward=kinds,
                            meadow_batches=batches, terrain=ground))
    require(next(draws, None) is None, "extra forward rows")
    return samples


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("r4", "static", "native"):
        parser.add_argument("--" + arg, required=True, type=Path)
    try:
        print(json.dumps(check(**vars(parser.parse_args())), indent=2))
    except (OSError, ValueError, struct.error) as error:
        sys.exit(str(error))
