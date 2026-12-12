"""Compare DXBC stream output against alternative dot product evaluation orders."""
import argparse
from itertools import permutations
from pathlib import Path
import numpy as np


def probe(path):
    data = np.fromfile(path, dtype="<f4")
    constants = data[:116].reshape(-1, 4)
    xyz = data[116:116+339*3].reshape(339, 3)
    expected = data[116+339*3:].reshape(339, 12)
    if not np.isfinite(expected).all() or not expected.any():
        raise ValueError("invalid stream")
    vertices = np.column_stack((xyz, np.ones(339, dtype=np.float32)))
    transforms = np.vstack((constants[:4], constants[13:17]))
    # float64 products of float32 operands are exact. This models contraction
    # for the observed range, without claiming IEEE binary32 fma emulation.
    terms = vertices[:, None, :].astype(np.float64) * transforms
    results = []
    for order in permutations(range(4)):
        for fused in (True, False):
            values = terms[:, :, order[0]].astype(np.float32)
            for i in order[1:]:
                term = terms[:, :, i]
                values = (values + (term if fused else term.astype(np.float32))).astype(np.float32)
            mismatch = np.count_nonzero(values.view("u4") != expected[:, :8].copy().view("u4"))
            results.append((int(mismatch), order, fused))
    print(path, "best (differences of 2712, order, fused)", sorted(results)[:4])
    for fused in (True, False):
        jitter = expected[:, 3:4].astype(np.float64) * constants[25, :2]
        clip = expected[:, :4].copy()
        clip[:, :2] = clip[:, :2] + (jitter if fused else jitter.astype(np.float32))
        print("jitter fused", fused, "mismatches", np.count_nonzero(clip.view("u4") != expected[:, 8:].copy().view("u4")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stream", type=Path, nargs="+")
    for path in parser.parse_args().stream:
        probe(path)
