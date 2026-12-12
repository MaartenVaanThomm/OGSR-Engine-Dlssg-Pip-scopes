"""Bind a frozen static range to its original view and verified bounds."""
import argparse
import hashlib
import json
from pathlib import Path

import candidates
import freeze


def encode(data, reference, draws, view):
    camera = data['views'][view]
    slots = next(row['slots'] for row in camera['scopes']
                 if row['scope'] == ['opaque', view, 'static'])
    bounds = {row['leaf']: row['bounds'] for row in data['candidates']}
    # Nine significant decimal digits round-trip a finite binary32.
    def values(row):
        return ' '.join(format(value, '.9g') for value in row)
    lines = [f"R5SLOTS 1 {data['frame']} {len(draws)}",
             values(camera['view']), values(camera['projection'])]
    for i, draw in enumerate(draws):
        index, leaf = draw['ordinal'], draw['object']
        if (draw['frame'] != data['frame'] or draw['view'] != int(view == 'main')
                or index != draws[0]['ordinal'] + i or not 0 <= index < len(slots)
                or 'fallback' in slots[index] or slots[index]['snapshot']['object'] != leaf
                or leaf not in reference[view]['visible']):
            raise ValueError('ineligible or mismatched static slot')
        lines.append(f'{index} {leaf} ' + values(bounds[leaf]))
    return ('\n'.join(lines) + '\n').encode('ascii')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('archives', type=Path, nargs='+')
    parser.add_argument('--pip', action='store_true')
    args = parser.parse_args()
    if len(args.archives) > 8:
        parser.error('at most eight consecutive archives')
    raw = args.log.read_bytes()
    lines = raw.decode().splitlines()
    data, reference = candidates.freeze(lines)
    candidates.verify_geometry(candidates.geometry(data), data['frame'], reference)
    result = freeze.analyze_range(lines, (path.read_bytes() for path in args.archives), args.pip)
    view = 'pip' if args.pip else 'main'
    payload = encode(data, reference, result['draws'], view)
    with args.output.open('xb') as stream:
        stream.write(payload)
    result.update(log_sha256=hashlib.sha256(raw).hexdigest(),
                  slots_sha256=hashlib.sha256(payload).hexdigest(), view=view)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
