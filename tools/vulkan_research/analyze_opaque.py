"""Offline diagnostic only. Any byte mismatch still fails the opaque gate."""
import argparse
from pathlib import Path
import numpy as np


def analyze(root):
    def load(i, role, dtype):
        data = np.fromfile(root / f"{i}.{role}", dtype=dtype)
        return data.reshape(1440, 2560, -1)

    initial, ref, vk = (load(4, role, "<u4")[:, :, 0] for role in ("initial", "ref", "vk"))
    masks = [(x >> 24) != (initial >> 24) for x in (ref, vk)]
    shared = masks[0] & masks[1]
    print("stencil mismatches", np.count_nonzero((ref ^ vk) >> 24),
          "coverage ref/vk/shared", *(int(x.sum()) for x in (*masks, shared)))
    delta = (vk & 0xffffff).astype(np.int64) - (ref & 0xffffff)
    print("D24 mismatches", np.count_nonzero(delta), "shared range",
          delta[shared].min(initial=0), delta[shared].max(initial=0))
    for i, dtype in enumerate(("<f2", "u1", "<f2", "u1")):
        expected, actual = (load(i, role, dtype) for role in ("ref", "vk"))
        error = np.abs(actual.astype(np.float64) - expected)
        raw = (actual.view("u1") != expected.view("u1")).any(axis=2)
        print(f"RT{i} different pixels {raw.sum()} outside reference coverage {(raw & ~masks[0]).sum()}")
        if shared.any():
            diff = error[shared]
            print("  shared numeric differences", np.count_nonzero(diff, axis=0),
                  "max", diff.max(axis=0), "nonfinite", (~np.isfinite(diff)).sum())
            if i == 2:
                print("  max velocity error (pixels)", diff.max(axis=0) * [1280, 720])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dump", type=Path)
    analyze(parser.parse_args().dump)
