"""Validate an opt-in R4 lens transition trace from a real replay."""
import argparse
import json
import math
from pathlib import Path
import re
import sys

RECORD = re.compile(r'(?<!\w)R4LENSTRACE\s+(.*)')
UINT = re.compile(r'\d+\Z')


def analyze(lines):
    records = []
    for number, line in enumerate(lines, 1):
        match = RECORD.search(line)
        if not match:
            continue
        try:
            t = match.group(1).split()
            if len(t) != 13 or not all(UINT.fullmatch(t[i]) for i in (0, 1, 6, 7, 8, 9, 10, 11, 12)):
                raise ValueError('invalid fields')
            frame, zoom = int(t[0]), int(t[1])
            aim, effective, requested = float(t[2]), float(t[4]), float(t[5])
            path = t[3]
            width, height, x1, y1, x2, y2, scissor = map(int, t[6:])
            if zoom not in (0, 1) or scissor not in (0, 1) or not all(map(math.isfinite, (aim, effective, requested))):
                raise ValueError('invalid zoom, scissor or non-finite value')
            if records and frame <= records[-1]['frame']:
                raise ValueError('frames must increase strictly')
            if path in ('inactive', 'unavailable'):
                if any((effective, width, height, x1, y1, x2, y2, scissor)):
                    raise ValueError('skipped invocation has rectangle or effective scale')
            elif path in ('tight', 'formula', 'disabled'):
                if not zoom or not (0 < effective <= 1 and requested > 0):
                    raise ValueError('invalid active zoom or scale')
                if not (0 <= x1 < x2 <= width and 0 <= y1 < y2 <= height):
                    raise ValueError('rectangle outside render dimensions')
                if scissor != (path != 'disabled'):
                    raise ValueError('path and scissor disagree')
            else:
                raise ValueError('unknown path')
            records.append(dict(frame=frame, zoom=zoom, aim=aim, path=path,
                                effective_scale=effective, requested_scale=requested,
                                dimensions=[width, height], rect=[x1, y1, x2, y2], scissor=scissor))
        except (ValueError, OverflowError) as error:
            raise ValueError(f'line {number}: {error}') from error
    if not records:
        raise ValueError('no R4LENSTRACE records')
    starts = [i for i in range(1, len(records)) if not records[i-1]['zoom'] and records[i]['zoom']]
    if not any(any(not r['zoom'] for r in records[i+1:]) for i in starts):
        raise ValueError('trace must include zoom-in and subsequent zoom-exit')
    sequence = []
    for r in records:
        if not sequence or sequence[-1]['path'] != r['path']:
            sequence.append(dict(path=r['path'], first_frame=r['frame'], last_frame=r['frame'], count=1))
        else:
            sequence[-1]['last_frame'] = r['frame']
            sequence[-1]['count'] += 1
    return {'invocations': len(records), 'observed_paths': sorted({r['path'] for r in records}),
            'sequence': sequence, 'records': records}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            print(json.dumps(analyze(stream), indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
