"""Validate the measured GA attachment readback profile and full issue ledger."""
import argparse
import json
from pathlib import Path
import re
import sys

import issue
import snapshot

PROFILE = [(view, role, fmt) for view, roles in (
    ('pip', [('rt0', 10), ('rt1', 28), ('depth', 44), ('sun0', 44), ('sun1', 44), ('sun2', 44)]),
    ('main', [('rt0', 10), ('rt1', 28), ('rt2', 34), ('rt3', 28), ('depth', 44), ('sun0', 44), ('sun1', 44), ('sun2', 44)]),
) for role, fmt in roles]
DECIMAL = re.compile(r'[0-9]+\Z', re.ASCII)
HASH = re.compile(r'[0-9a-fA-F]{16}\Z', re.ASCII)


def analyze(lines, mode):
    lines = list(lines)
    ledger = issue.analyze(lines, mode)
    rows = []
    for line_no, line in enumerate(lines, 1):
        match = snapshot.RENDERER.search(line)
        if not match or match.group(1) != 'R4ATTACH':
            continue
        tokens = line[match.start():].split()
        try:
            if len(tokens) != 9 or tokens[1] != 'hash':
                raise ValueError('expected attachment hash record')
            if len(rows) >= len(PROFILE):
                raise ValueError('extra attachment record')
            frame, width, height, fmt = (tokens[i] for i in (2, 5, 6, 7))
            if not all(DECIMAL.fullmatch(x) for x in (frame, width, height, fmt)):
                raise ValueError('expected unsigned decimal frame, size and format')
            frame, width, height, fmt = map(int, (frame, width, height, fmt))
            view, role, expected_fmt = PROFILE[len(rows)]
            if (tokens[3], tokens[4]) != (view, role):
                raise ValueError(f'expected {view} {role} in profile order')
            if frame != ledger['frame']:
                raise ValueError('attachment frame differs from selected frame')
            if not (1 <= width <= 16384 and 1 <= height <= 16384):
                raise ValueError('invalid Texture2D dimensions')
            if fmt != expected_fmt:
                raise ValueError(f'expected DXGI format {expected_fmt}')
            if not HASH.fullmatch(tokens[8]):
                raise ValueError('expected sixteen hexadecimal hash digits')
            rows.append({'view': view, 'role': role, 'width': width, 'height': height,
                         'format': fmt, 'fnv1a64': tokens[8].lower()})
        except ValueError as error:
            raise ValueError(f'line {line_no}: {error}') from error
    if len(rows) != len(PROFILE):
        view, role, _ = PROFILE[len(rows)]
        raise ValueError(f'missing attachment record: {view} {role}')
    by_key = {(r['view'], r['role']): r for r in rows}
    for view in ('pip', 'main'):
        dims = {(r['width'], r['height']) for r in rows if r['view'] == view and not r['role'].startswith('sun')}
        if len(dims) != 1:
            raise ValueError(f'{view} G-buffer dimensions differ')
        for cascade in range(3):
            row = by_key[view, f'sun{cascade}']
            if row['width'] != row['height']:
                raise ValueError(f'{view} sun{cascade} is not square')
    for cascade in range(3):
        pip, main = (by_key[view, f'sun{cascade}'] for view in ('pip', 'main'))
        if (pip['width'], pip['height']) != (main['width'], main['height']):
            raise ValueError(f'sun{cascade} dimensions differ between views')
    return {**ledger, 'attachments': rows}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--mode', required=True, choices=('legacy', 'ordered'))
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.mode)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
