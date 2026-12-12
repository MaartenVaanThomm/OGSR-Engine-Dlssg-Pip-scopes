#!/usr/bin/env python3
"""Compare two frozen colour dumps; authored by GPT-6.1-Terra."""
import argparse
import os
import struct
import sys

WIDTH, HEIGHT = 2560, 1440
SIZE = WIDTH * HEIGHT * 16
PIXEL = struct.Struct('<8H')
CHANNELS = 'RGBA'


def ordered(bits):
    return 0x8000 - (bits & 0x7fff) if bits & 0x8000 else 0x8000 + bits


def finite(bits):
    return bits & 0x7c00 != 0x7c00


def compare(path11, path12):
    for path in (path11, path12):
        if os.path.getsize(path) != SIZE:
            raise ValueError(f'{path}: expected exactly {SIZE} bytes')
    maxima = [[0] * 4 for _ in range(3)]
    counts = [[0] * 4 for _ in range(3)]
    nonfinite = [[0] * 4 for _ in range(3)]
    only11 = only12 = same = different_value = 0
    with open(path11, 'rb') as f11, open(path12, 'rb') as f12:
        for start in range(0, WIDTH * HEIGHT, 4096):
            n = min(4096, WIDTH * HEIGHT - start)
            b11, b12 = f11.read(n * 16), f12.read(n * 16)
            if len(b11) != n * 16 or len(b12) != n * 16:
                raise ValueError('file changed or was truncated during reading')
            for i, (p11, p12) in enumerate(zip(PIXEL.iter_unpack(b11), PIXEL.iter_unpack(b12))):
                if p11[4:] != p12[4:]:
                    pixel = start + i
                    raise ValueError(f'expected images differ at ({pixel % WIDTH}, {pixel // WIDTH})')
                for c in range(4):
                    a, b, expected = p11[c], p12[c], p11[c + 4]
                    outliers = [False, False]
                    for j, (left, right) in enumerate(((a, expected), (b, expected), (a, b))):
                        if not finite(left) or not finite(right):
                            nonfinite[j][c] += 1
                            continue
                        distance = abs(ordered(left) - ordered(right))
                        maxima[j][c] = max(maxima[j][c], distance)
                        counts[j][c] += distance > 8
                        if j < 2:
                            outliers[j] = distance > 8
                    if outliers == [True, True]:
                        if a == b:
                            same += 1
                        else:
                            different_value += 1
                    elif outliers[0]:
                        only11 += 1
                    elif outliers[1]:
                        only12 += 1
        if f11.read(1) or f12.read(1):
            raise ValueError('file grew during reading')
    for j, label in enumerate(('11 vs original', '12 vs original', '11 vs 12')):
        print(label + ':')
        for c, name in enumerate(CHANNELS):
            print(f'  {name}: max binary16 distance={maxima[j][c]} above 8={counts[j][c]} nonfinite pairs={nonfinite[j][c]}')
    print(f'Outlier components: same x/y/channel/value={same}, same x/y/channel but different value={different_value}, 11 only={only11}, 12 only={only12}')
    print('Outliers coincide in x/y/channel/value: ' + ('yes' if not (only11 or only12 or different_value) else 'no'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dump11')
    parser.add_argument('dump12')
    args = parser.parse_args()
    try:
        compare(args.dump11, args.dump12)
    except (OSError, ValueError) as exc:
        print(f'error: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
