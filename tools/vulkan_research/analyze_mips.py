"""Check the mip-ID control independently of whole-draw parity."""
import sys
from pathlib import Path
import numpy as np


def check(folder):
    def load(case, target, suffix):
        return np.fromfile(folder / case / f"{target}.{suffix}", dtype="u1").reshape(1440, 2560, 4)

    mask = load("implicit", 4, "ref")[:, :, 3] != load("implicit", 4, "initial")[:, :, 3]
    if not mask.any():
        raise ValueError("empty stencil mask")
    for case in ("implicit", "coarse", "level"):
        ref, vk = (load(case, 1, role) for role in ("ref", "vk"))
        if not np.array_equal(ref[~mask], vk[~mask]):
            raise ValueError("difference outside stencil coverage")
        for role, img in (("ref", ref), ("vk", vk)):
            samples = img[mask]
            if np.any(samples[:, 2] != 0) or np.any(samples[:, 3] != 255):
                raise ValueError("invalid BC1 tag channels")
            if case == "level" and not np.all(samples == [8, 0, 0, 255]):
                raise ValueError("unexpected level-zero color")
            if case == "coarse" and not np.array_equal(load("implicit", 1, role), img):
                raise ValueError("coarse and implicit outputs differ")
        diff = np.abs(ref[mask].astype(int) - vk[mask])
        print(folder.name, case, "covered", int(mask.sum()), "different", int(diff.any(axis=1).sum()),
              "channel counts", np.count_nonzero(diff, axis=0), "max", diff.max(axis=0))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("usage: analyze_mips.py <probe directory> ...")
    for arg in sys.argv[1:]:
        check(Path(arg))
