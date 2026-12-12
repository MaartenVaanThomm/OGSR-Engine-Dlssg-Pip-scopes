"""Estimate texture-space footprint singular values from paired coarse gradients."""
from pathlib import Path
import sys
import numpy as np


def analyze(derivatives, tags):
    def read(folder, name, dtype="u1"):
        return np.fromfile(folder / name, dtype=dtype).reshape(1440, 2560, 4)

    covered = read(tags, "4.ref")[:, :, 3] != read(tags, "4.initial")[:, :, 3]
    changed = np.any(read(tags, "1.ref")[covered] != read(tags, "1.vk")[covered], axis=1)

    def gradient(axis):
        path = derivatives / ("coarse-" + axis)
        if not np.array_equal(read(path, "4.ref"), read(tags, "4.ref")):
            raise ValueError("depth/stencil mismatch between probes")
        for i in (0, 1):
            if (path / f"{i}.ref").read_bytes() != (path / f"{i}.vk").read_bytes():
                raise ValueError("gradient mismatch")
        u = read(path, "0.ref", "<f2")[covered]
        v = read(path, "1.ref")[covered]
        if not np.array_equal(u.astype("u1"), u):
            raise ValueError("invalid gradient byte encoding")
        pair = np.stack([q.view("<f4").ravel() for q in (u.astype("u1"), v)], axis=1)
        if not np.isfinite(pair).all():
            raise ValueError("nonfinite gradient")
        return pair.astype(float) * 2048

    x, y = gradient("x"), gradient("y")
    # Singular values of the Jacobian. These describe the footprint,
    # independent of either driver's particular sampling algorithm.
    a, b = ((g*g).sum(axis=1) for g in (x, y))
    c = (x*y).sum(axis=1)
    major = np.sqrt((a+b+np.sqrt((a-b)**2+4*c*c))/2)
    minor = np.abs(x[:, 0]*y[:, 1] - x[:, 1]*y[:, 0]) / major
    if not np.all(minor > 0):
        raise ValueError("degenerate gradient")
    print(tags, "differing pixels", changed.sum())
    for name, value in (("major", major), ("minor", minor), ("ratio", major/minor)):
        print(name, "min/median/max", np.percentile(value[changed], [0, 50, 100]))


if __name__ == "__main__":
    analyze(Path(sys.argv[1]), Path(sys.argv[2]) / "implicit")
