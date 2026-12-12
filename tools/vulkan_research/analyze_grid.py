"""Compare tagged mip samples at known, axis-aligned texture gradients."""
import sys
from pathlib import Path
import numpy as np


def grid(root):
    def image(n, role, dtype="u1"):
        return np.fromfile(root / "grid" / f"{n}.{role}", dtype=dtype).reshape(1440, 2560, 4)

    mask = image(4, "ref")[:, :, 3] != image(4, "initial")[:, :, 3]
    y, x = np.where(mask)
    cell = (y % 128) * 256 + x % 256
    keys, first, reverse = np.unique(cell, return_index=True, return_inverse=True)
    if len(keys) != 32768:
        raise ValueError(f"incomplete grid: {len(keys)}")
    outputs = []
    for role in ("ref", "vk"):
        coords = image(0, role, "<f2")[mask]
        if not (np.all(coords[:, 0] == (x % 256 + 1) / 32)
                and np.all(coords[:, 1] == (y % 128 + 4) / 4)):
            raise ValueError("unexpected gradient coordinates")
        sample = image(1, role)[mask]
        table = sample[first]
        if not np.array_equal(table[reverse], sample):
            raise ValueError("inconsistent duplicate cells")
        if np.any(table[:, 2]) or np.any(table[:, 3] != 255):
            raise ValueError("invalid mip tags")
        outputs.append(table.reshape(128, 256, 4).astype(int))
    return outputs


if __name__ == "__main__":
    ref, vk = grid(Path(sys.argv[1]))
    delta = vk - ref
    changed = np.any(delta, axis=2)
    print("cells differing", changed.sum(), "of", changed.size,
          "red range", delta[:, :, 0].min(), delta[:, :, 0].max())
    for i, row in enumerate(changed):
        if row.any():
            columns = np.flatnonzero(row)
            print("ratio", 1+i/4, "cells", len(columns), "minor range",
                  (columns[0]+1)/32, (columns[-1]+1)/32)
