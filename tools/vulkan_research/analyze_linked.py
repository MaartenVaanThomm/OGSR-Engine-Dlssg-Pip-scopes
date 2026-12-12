"""Strict offline comparison of linked PiP RGBA16F readbacks. No tolerance.

Authors: Claude Haiku 5.5 (claude-haiku-5-5), GPT-6.3 Astra (Codex, D3D11 dump integration).

Input directory, tight little-endian RGBA16F rows (2560x1440 by default, no padding):
  producer.initial producer.ref producer.vk [producer.d3d]
  lens.initial     lens.ref     lens.vk     [lens.d3d]

Per stage, the game reference ("ref") is the baseline. Pairs compared:
  ref vs vk, and when present ref vs d3d and d3d vs vk.
Reported per pair: coverage (pixels changed by one side from "initial" only),
mismatched pixels and bytes, and per channel the worst absolute difference and
the worst half-precision ULP distance (binary16 steps), each with (x, y).

Any NaN or infinity in any input aborts with exit code 2 (fail closed).
Exit codes: 0 bit-exact, 1 strict mismatch, 2 invalid input.
"""
import argparse
from pathlib import Path
import sys

import numpy as np

WIDTH, HEIGHT = 2560, 1440
CHANNELS = 'RGBA'
STAGES = ('producer', 'lens')
REQUIRED = tuple(f'{stage}.{role}' for stage in STAGES for role in ('initial', 'ref', 'vk'))
EXPONENT_MASK = 0x7c00
SIGN_BIT = 0x8000


class AnalysisError(ValueError):
    """Input that cannot be compared exactly; the tool fails closed on it."""


def load(path, width, height):
    """Return (height, width, 4) uint16 binary16 bit patterns, rejecting nonfinite values."""
    if not path.is_file():
        raise AnalysisError(f'{path}: not a file')
    expected = width * height * len(CHANNELS) * 2
    size = path.stat().st_size
    if size != expected:
        raise AnalysisError(f'{path}: expected {expected} bytes, got {size}')
    bits = np.fromfile(path, dtype='<u2')
    if bits.size * 2 != expected:
        raise AnalysisError(f'{path}: short read ({bits.size * 2} of {expected} bytes)')
    bits = bits.reshape(height, width, len(CHANNELS))
    bad = (bits & EXPONENT_MASK) == EXPONENT_MASK
    if bad.any():
        y, x, c = (int(v) for v in np.argwhere(bad)[0])
        raise AnalysisError(f'{path}: {int(bad.sum())} nonfinite binary16 values; '
                            f'first at ({x}, {y}) channel {CHANNELS[c]}')
    return bits


def ordinal(bits):
    """Map binary16 bit patterns to a monotonic integer; adjacent finite values differ by 1."""
    b = bits.astype(np.int32)
    negative = (b & SIGN_BIT) != 0
    return np.where(negative, SIGN_BIT - (b & 0x7fff), SIGN_BIT + b)


def values(bits):
    return bits.view('<f2').astype(np.float64)


def first_true(mask):
    flat = np.flatnonzero(mask)
    if flat.size == 0:
        return None
    y, x = divmod(int(flat[0]), mask.shape[1])
    return x, y


def worst_at(diff, maximum):
    """(x, y) of the first maximum, or None when the maximum is zero."""
    if maximum == 0:
        return None
    y, x = divmod(int(np.argmax(diff)), diff.shape[1])
    return x, y


def compare_pair(name_a, a, name_b, b, initial):
    """Strict comparison of two readbacks of the same pass; a and b are uint16 bit arrays."""
    changed_a = (a != initial).any(axis=2)
    changed_b = (b != initial).any(axis=2)
    xor = a ^ b
    differs = xor != 0
    byte_map = ((xor & 0xff) != 0).astype(np.int64) + ((xor >> 8) != 0)
    value_a, value_b = values(a), values(b)
    ord_a, ord_b = ordinal(a), ordinal(b)
    channels = []
    for c, channel in enumerate(CHANNELS):
        abs_diff = np.abs(value_a[:, :, c] - value_b[:, :, c])
        ulp_diff = np.abs(ord_a[:, :, c] - ord_b[:, :, c])
        abs_max, ulp_max = float(abs_diff.max()), int(ulp_diff.max())
        abs_at = worst_at(abs_diff, abs_max)
        ulp_at = worst_at(ulp_diff, ulp_max)
        channels.append({
            'channel': channel,
            'mismatched_pixels': int(differs[:, :, c].sum()),
            'mismatched_bytes': int(byte_map[:, :, c].sum()),
            'max_abs': abs_max,
            'max_abs_at': abs_at,
            'max_abs_values': None if abs_at is None else (
                float(value_a[abs_at[1], abs_at[0], c]), float(value_b[abs_at[1], abs_at[0], c])),
            'max_ulp': ulp_max,
            'max_ulp_at': ulp_at,
            'max_ulp_values': None if ulp_at is None else (
                float(value_a[ulp_at[1], ulp_at[0], c]), float(value_b[ulp_at[1], ulp_at[0], c])),
        })
    return {
        'a': name_a,
        'b': name_b,
        'changed': {name_a: int(changed_a.sum()), name_b: int(changed_b.sum())},
        'coverage': {
            'a_only': int((changed_a & ~changed_b).sum()),
            'b_only': int((changed_b & ~changed_a).sum()),
            'first_a_only': first_true(changed_a & ~changed_b),
            'first_b_only': first_true(changed_b & ~changed_a),
        },
        'mismatched_pixels': int(differs.any(axis=2).sum()),
        'mismatched_bytes': int(byte_map.sum()),
        'channels': channels,
    }


def pair_is_exact(pair):
    coverage = pair['coverage']
    return (pair['mismatched_bytes'] == 0 and coverage['a_only'] == 0 and coverage['b_only'] == 0)


def analyze(directory, width=WIDTH, height=HEIGHT, dump_base=None):
    directory = Path(directory)
    if not directory.is_dir():
        raise AnalysisError(f'{directory}: not a directory')
    missing = [name for name in REQUIRED if not (directory / name).is_file()]
    if missing:
        raise AnalysisError(f'{directory}: missing {", ".join(missing)}')
    stages, passed = {}, True
    for stage in STAGES:
        initial, ref, vk = (load(directory / f'{stage}.{role}', width, height)
                            for role in ('initial', 'ref', 'vk'))
        sources = {'ref': ref, 'vk': vk}
        d3d_path = directory / f'{stage}.d3d'
        if dump_base is not None:
            if d3d_path.exists():
                raise AnalysisError('ambiguous D3D11 inputs')
            path = Path(f'{dump_base}.{STAGES.index(stage)}.bin')
            # frozen::ColourDump interleaves actual and game pixels.
            dump = load(path, 2 * width, height)
            if not np.array_equal(dump[:, 1::2], ref):
                raise AnalysisError(f'{path}: wrong game reference')
            sources['d3d'] = dump[:, ::2]
        elif d3d_path.exists():
            sources['d3d'] = load(d3d_path, width, height)
        pairs = [compare_pair('ref', ref, 'vk', vk, initial)]
        if 'd3d' in sources:
            pairs.append(compare_pair('ref', ref, 'd3d', sources['d3d'], initial))
            pairs.append(compare_pair('d3d', sources['d3d'], 'vk', vk, initial))
        passed = passed and all(pair_is_exact(pair) for pair in pairs)
        changed = {name: int((bits != initial).any(axis=2).sum()) for name, bits in sources.items()}
        stages[stage] = {'changed': changed, 'pairs': pairs}
    return {'directory': str(directory), 'width': width, 'height': height,
            'stages': stages, 'pass': passed}


def fmt_xy(point):
    return 'none' if point is None else f'({point[0]}, {point[1]})'


def format_report(report):
    lines = [f'{report["width"]}x{report["height"]} RGBA16F, strict (no tolerance): {report["directory"]}']
    for stage, data in report['stages'].items():
        changed = ', '.join(f'{name} {count}' for name, count in data['changed'].items())
        lines.append(f'{stage}: changed pixels vs initial: {changed}')
        for pair in data['pairs']:
            a, b, cov = pair['a'], pair['b'], pair['coverage']
            lines.append(f'  {a} vs {b}:')
            lines.append(f'    coverage: {a}-only {cov["a_only"]} (first {fmt_xy(cov["first_a_only"])}); '
                         f'{b}-only {cov["b_only"]} (first {fmt_xy(cov["first_b_only"])})')
            lines.append(f'    mismatched pixels {pair["mismatched_pixels"]}, bytes {pair["mismatched_bytes"]}')
            for ch in pair['channels']:
                abs_vals = ch['max_abs_values']
                ulp_vals = ch['max_ulp_values']
                abs_text = (f'{ch["max_abs"]!r} at {fmt_xy(ch["max_abs_at"])} '
                            f'({a} {abs_vals[0]!r}, {b} {abs_vals[1]!r})' if abs_vals else '0.0')
                ulp_text = (f'{ch["max_ulp"]} at {fmt_xy(ch["max_ulp_at"])} '
                            f'({a} {ulp_vals[0]!r}, {b} {ulp_vals[1]!r})' if ulp_vals else '0')
                lines.append(f'    {ch["channel"]}: pixels {ch["mismatched_pixels"]}, bytes {ch["mismatched_bytes"]}; '
                             f'worst abs {abs_text}; worst half ULP {ulp_text}')
    lines.append('RESULT: ' + ('PASS (bit-exact)' if report['pass'] else 'FAIL (strict mismatch)'))
    return '\n'.join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--dump-base', type=Path, help='frozen11 OGSR_COLOUR_DUMP_BASE stem')
    parser.add_argument('--width', type=int, default=WIDTH, help='image width (default 2560)')
    parser.add_argument('--height', type=int, default=HEIGHT, help='image height (default 1440)')
    args = parser.parse_args(argv)
    if args.width < 1 or args.height < 1:
        parser.error('width and height must be positive')
    try:
        report = analyze(args.directory, width=args.width, height=args.height, dump_base=args.dump_base)
    except (OSError, AnalysisError) as exc:
        print(f'error: {exc}', file=sys.stderr)
        return 2
    print(format_report(report))
    return 0 if report['pass'] else 1


if __name__ == '__main__':
    sys.exit(main())
