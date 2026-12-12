"""Compare raw synthetic fixture attachments against a reference readback."""

import argparse
import math
from pathlib import Path
import struct
import sys

WIDTH = HEIGHT = 64
SIZE = WIDTH * HEIGHT * 4
ATTACHMENTS = ("shadow.depth", "main.color", "main.id", "main.depth",
               "pip.color", "pip.id", "pip.depth")
FILES = tuple(f"f{frame}-{attachment}" for frame in range(2)
              for attachment in ATTACHMENTS)


def load(directory):
    if not directory.is_dir():
        raise ValueError(f"{directory}: not a directory")
    actual = {entry.name for entry in directory.iterdir()}
    expected = set(FILES)
    if actual != expected:
        missing, extra = sorted(expected - actual), sorted(actual - expected)
        raise ValueError(f"{directory}: file set mismatch; missing={missing}, extra={extra}")
    result = {}
    for name in FILES:
        path = directory / name
        if not path.is_file():
            raise ValueError(f"{path}: not a file")
        data = path.read_bytes()
        if len(data) != SIZE:
            raise ValueError(f"{path}: expected {SIZE} bytes, got {len(data)}")
        result[name] = data
    return result


def compare(name, reference, candidate):
    kind = name.rsplit('.', 1)[1]
    count = 0
    first = None
    max_error = 0.0
    for index in range(WIDTH * HEIGHT):
        offset = index * 4
        a, b = reference[offset:offset + 4], candidate[offset:offset + 4]
        if kind == "depth":
            a, b = struct.unpack('<f', a)[0], struct.unpack('<f', b)[0]
            error = abs(a - b) if math.isfinite(a) and math.isfinite(b) else math.inf
            max_error = max(max_error, error)
            mismatch = error > 1e-6
        elif kind == "id":
            a, b = struct.unpack('<I', a)[0], struct.unpack('<I', b)[0]
            mismatch = a != b
        else:
            a, b = tuple(a), tuple(b)
            mismatch = a != b
        if mismatch:
            count += 1
            if first is None:
                first = (index % WIDTH, index // WIDTH, a, b)
    if count:
        x, y, a, b = first
        print(f"{name}: {count} mismatched pixels; first ({x}, {y}): reference={a}, candidate={b}")
    else:
        print(f"{name}: 0 mismatched pixels")
    if kind == "depth":
        print(f"{name}: max depth error={max_error}")
    return count


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference_dir', type=Path)
    parser.add_argument('candidate_dir', type=Path)
    args = parser.parse_args(argv)
    try:
        reference, candidate = load(args.reference_dir), load(args.candidate_dir)
        total = sum(compare(name, reference[name], candidate[name]) for name in FILES)
    except (OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    print(f"Total mismatched pixels: {total}")
    return 1 if total else 0


if __name__ == '__main__':
    sys.exit(main())
