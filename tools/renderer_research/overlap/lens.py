"""Validate selected PiP lens diagnostics against ordered attachment captures."""
import argparse
import json
import math
from pathlib import Path
import sys

import attachments
import snapshot


def analyze(lines, scale):
    if scale not in (1.0, 0.65):
        raise ValueError('scale must be 1.0 or 0.65')
    lines = list(lines)
    lens = []
    other = []
    for number, line in enumerate(lines, 1):
        match = snapshot.RENDERER.search(line)
        if match and match.group(1) == 'R4LENS':
            lens.append((number, line[match.start():].split()))
        else:
            other.append(line)
    ledger = attachments.analyze(other, 'ordered')
    if len(lens) != 1:
        raise ValueError('expected exactly one R4LENS record')
    number, tokens = lens[0]
    try:
        if len(tokens) != 14:
            raise ValueError('expected 13 lens fields')
        if not all(attachments.DECIMAL.fullmatch(tokens[i]) for i in (1, 5, 6, 7, 8, 9, 10, 11)):
            raise ValueError('expected unsigned integer frame, scissor and dimensions')
        frame = int(tokens[1])
        effective, requested = map(float, tokens[2:4])
        path = tokens[4]
        enabled, width, height, x1, y1, x2, y2 = map(int, tokens[5:12])
        tan_x, tan_y = map(float, tokens[12:14])
        if not all(math.isfinite(v) for v in (effective, requested, tan_x, tan_y)):
            raise ValueError('non-finite scale or cull tangent')
        if abs(requested - scale) > 1e-5 or not (0 < effective <= min(1.0, requested) + 1e-5):
            raise ValueError('scale differs from request or effective scale is invalid')
        if path not in ('tight', 'formula') or enabled not in (0, 1):
            raise ValueError('invalid bounds path or scissor flag')
        if path == 'tight' and not enabled:
            raise ValueError('tight bounds require scissoring')
        if frame != ledger['frame']:
            raise ValueError('lens frame differs from selected frame')
        pip = ledger['attachments'][0]
        if (width, height) != (pip['width'], pip['height']):
            raise ValueError('lens dimensions differ from PiP attachment')
        if not (0 <= x1 < x2 <= width and 0 <= y1 < y2 <= height):
            raise ValueError('invalid scissor rectangle')
        if tan_x <= 0 or tan_y <= 0:
            raise ValueError('invalid cull tangents')
    except (ValueError, OverflowError) as error:
        raise ValueError(f'line {number}: {error}') from error
    return {'frame': frame, 'requested_scale': requested, 'effective_scale': effective,
            'bounds': path, 'scissor_enabled': bool(enabled), 'width': width, 'height': height,
            'rect': [x1, y1, x2, y2], 'cull_tan_x': tan_x, 'cull_tan_y': tan_y}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--scale', type=float, required=True, choices=(1.0, 0.65))
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.scale)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
