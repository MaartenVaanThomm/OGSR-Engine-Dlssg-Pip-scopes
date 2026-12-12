"""Validate a frozen draw archive against its legacy renderer capture."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

import r4_draw
import selection

MARKER = re.compile(r'(?<!\S)R4FREEZE(?=\s|$)')
HEADER = struct.Struct('<8sIQI')
DRAW = struct.Struct('<IIIIIi')
LIMIT = 1 << 30


def analyze(lines, archive):
    lines = list(lines)
    model = selection.reconstruct(lines, 'legacy')
    records = [line[m.start():].split() for line in lines if (m := MARKER.search(line))]
    if len(records) != 1 or len(records[0]) != 8 or records[0][1] != 'ok':
        raise ValueError('expected exactly one R4FREEZE ok record')
    t = records[0]
    frame, view, ordinal = map(r4_draw.number, t[2:5])
    if not re.fullmatch(r'-?[0-9]+', t[5]):
        raise ValueError('invalid signed base')
    base = int(t[5])
    if not -(1 << 31) <= base < (1 << 31):
        raise ValueError('signed base out of range')
    start, count = map(r4_draw.number, t[6:8])
    if frame != model['frame'] or view != 1:
        raise ValueError('freeze frame or view mismatch')
    row = next(r for r in model['original'] if r['scope'] == ['opaque', 'main', 'static'])
    if ordinal >= len(row['slots']) or 'fallback' in row['slots'][ordinal]:
        raise ValueError('freeze ordinal is missing or selects a fallback')
    args = row['slots'][ordinal]['issue']
    if [base, start, count] != args[3:6]:
        raise ValueError('freeze arguments differ from issue')
    if len(archive) < HEADER.size + DRAW.size or len(archive) > LIMIT:
        raise ValueError('invalid archive length')
    magic, version, size, _checksum = HEADER.unpack_from(archive)
    if magic != b'FROZEN11' or version != 1 or size != len(archive) - HEADER.size:
        raise ValueError('invalid archive header or length')
    if DRAW.unpack_from(archive, HEADER.size) != (frame, view, ordinal, count, start, base):
        raise ValueError('archive draw identity differs from freeze record')
    return {'archive_sha256': hashlib.sha256(archive).hexdigest(), 'frame': frame,
            'view': view, 'ordinal': ordinal, 'object': args[0], 'material': args[1],
            'issue_args': {'pass_index': args[2], 'base': args[3], 'start': args[4],
                           'count': args[5], 'shadow': args[6]}}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('archive', type=Path)
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.archive.read_bytes())
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
