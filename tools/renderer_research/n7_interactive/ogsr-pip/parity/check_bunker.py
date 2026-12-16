"""Offline OGSR-only Cordon checks for the pinned main-view route.

By GPT-6.3 Astra (Codex). Requires NumPy. See docs/renderer/N7_OGSR_BUNKER.md.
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
        samples.append(dict(play=play, static_pixels=count, forward=kinds, meadow_batches=batches))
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
