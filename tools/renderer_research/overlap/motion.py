"""Compare two ordered static-draw captures across a camera movement."""
import argparse
import json
from pathlib import Path
import re
import struct
import sys

import casters
import freeze
import r4_draw
import selection

MOTION = re.compile(r'(?<!\S)R4MOTION(?=\s|$)')


def values(bits):
    return tuple(struct.unpack('!f', bytes.fromhex(x))[0] for x in bits)


def analyze(lines, archives):
    lines = list(lines)
    archives = list(archives)
    if len(archives) != 4:
        raise ValueError('expected four archives')
    # Reject duplicate or mixed markers even on otherwise ignored log lines.
    patterns = (MOTION, freeze.MARKER, r4_draw.MARKER, casters.MARKER, freeze.LIGHT,
                freeze.LENS, freeze.LINK)
    for line in lines:
        if sum(len(p.findall(line)) for p in patterns) > 1:
            raise ValueError('multiple capture records on one line')
    motions = [(i, line[m.start():].split()) for i, line in enumerate(lines)
               if (m := MOTION.search(line))]
    freezes = [i for i, line in enumerate(lines) if freeze.MARKER.search(line)]
    draws = [i for i, line in enumerate(lines) if r4_draw.MARKER.search(line)
             and line[r4_draw.MARKER.search(line).start():].split()[1:2] == ['begin']]
    cast_ends = [i for i, line in enumerate(lines) if (m := casters.MARKER.search(line))
                 and line[m.start():].split()[1:2] == ['end']]
    if (len(motions) != 2 or len(freezes) != 4 or len(draws) != 2 or len(cast_ends) != 2
            or any(len(t) != 3 for _, t in motions)
            or motions[0][1][1] != 'begin' or motions[1][1][1] != 'end'):
        raise ValueError('expected two motion markers, four freezes and two draw ledgers')
    first, second = (r4_draw.number(t[2]) for _, t in motions)
    if first == r4_draw.MAX or second != first + 1:
        raise ValueError('motion frames must be consecutive')
    if not (motions[0][0] < freezes[0] < freezes[1] < draws[0] < freezes[2]
            < freezes[3] < draws[1] < cast_ends[1] < motions[1][0]
            and draws[0] < cast_ends[0] < freezes[2]):
        raise ValueError('invalid motion capture order')
    # Each ledger must finish before the next capture starts. The per-frame
    # validators reject extra, incomplete, or out-of-order renderer records.
    groups = [lines[:freezes[2]], lines[freezes[2]:]]
    results, slots = [], []
    for frame_index, group in enumerate(groups):
        local_freezes = [i for i, line in enumerate(group) if freeze.MARKER.search(line)]
        model = selection.reconstruct(group, 'legacy')
        selection.verify(model)
        if model['frame'] != (first, second)[frame_index]:
            raise ValueError('ledger frame differs from motion marker')
        frame_results, frame_slots = [], []
        for view_index, view in enumerate(('pip', 'main')):
            selected = [line for i, line in enumerate(group)
                        if i not in local_freezes or i == local_freezes[view_index]]
            result = freeze.analyze(selected, archives[frame_index * 2 + view_index], pip=view == 'pip')
            row = next(r for r in model['original'] if r['scope'] == ['opaque', view, 'static'])
            frame_results.append(result)
            frame_slots.append(row['slots'][result['ordinal']])
        results.append(frame_results)
        slots.append(frame_slots)
    flat = [item for frame in results for item in frame]
    if len({item['ordinal'] for item in flat}) != 1:
        raise ValueError('freeze ordinals differ')
    geometry = ('base', 'start', 'count')
    if len({tuple(item['issue_args'][key] for key in geometry) for item in flat}) != 1:
        raise ValueError('geometry arguments differ')
    matrices = [[{name: values(bits) for name, bits in slot['matrices'].items()}
                 for slot in frame] for frame in slots]
    if any(m['W'] != matrices[0][0]['W'] for frame in matrices for m in frame):
        raise ValueError('static world matrix changed')
    if any(matrices[0][i]['V'] == matrices[1][i]['V'] for i in range(2)):
        raise ValueError('view matrix did not change in both views')
    comparisons = {}
    for i, view in enumerate(('pip', 'main')):
        current = matrices[1][i]
        comparisons[view] = {
            'Wold_matches_prior_W': current['Wold'] == matrices[0][i]['W'],
            'Vold_matches_prior_V': current['Vold'] == matrices[0][i]['V'],
            'Pold_matches_prior_pip_P': current['Pold'] == matrices[0][0]['P'],
            'Pold_matches_prior_main_P': current['Pold'] == matrices[0][1]['P'],
        }
    return {'frames': [first, second], 'ordinal': flat[0]['ordinal'],
            'draws': results, 'history': comparisons}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('base', type=Path)
    args = parser.parse_args(argv)
    try:
        archives = [Path(str(args.base) + suffix).read_bytes()
                    for suffix in ('.0.pip', '.0.main', '.1.pip', '.1.main')]
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, archives)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
