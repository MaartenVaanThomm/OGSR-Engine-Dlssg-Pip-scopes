"""Summarize one aligned R4DRAW and R4CAST diagnostic capture."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import sys

import r4_draw

MARKER = re.compile(r'(?<!\S)R4CAST(?=\s|$)')
LISTS = [(view, cascade) for view in ('pip', 'main') for cascade in range(3)]


def analyze(lines, main_only=False):
    expected = LISTS[3:] if main_only else LISTS
    lines = list(lines)
    _, opaque = r4_draw.convert(lines, main_only)
    opaque_frame = opaque['pairs'][0]['frame_id']
    opaque_ids = {view: {r['object_id'] for r in opaque['pairs'][0][view]['records']
                         if r['fallback_reason'] is None} for view in (('main',) if main_only else ('pip', 'main'))}
    frame = None
    ended = False
    lists = []
    generations = set()
    total = 0
    for line_no, line in enumerate(lines, 1):
        match = MARKER.search(line)
        if not match:
            continue
        tokens = line[match.start():].split()
        try:
            if ended:
                raise ValueError('record after end')
            if frame is None:
                if len(tokens) != 3 or tokens[1] != 'begin':
                    raise ValueError('expected begin')
                frame = r4_draw.number(tokens[2])
                continue
            if len(tokens) == 6 and tokens[1] == 'list':
                if lists and lists[-1]['submitted'] != lists[-1]['seen']:
                    raise ValueError('list count mismatch')
                if len(lists) >= len(expected):
                    raise ValueError('too many lists')
                cascade = r4_draw.number(tokens[3])
                if (tokens[2], cascade) != expected[len(lists)]:
                    raise ValueError('unexpected list order')
                generation = r4_draw.number(tokens[4], True)
                if generation in generations:
                    raise ValueError('duplicate generation')
                generations.add(generation)
                lists.append({'view': tokens[2], 'cascade': cascade, 'generation': generation,
                              'submitted': r4_draw.number(tokens[5]), 'seen': 0,
                              'eligible_draws': 0, 'ids': set(), 'fallbacks': Counter()})
                continue
            if len(tokens) == 4 and tokens[1] == 'end':
                if len(lists) != len(expected) or r4_draw.number(tokens[2]) != frame:
                    raise ValueError('unexpected end frame or missing lists')
                if lists[-1]['seen'] != lists[-1]['submitted']:
                    raise ValueError('list count mismatch')
                if r4_draw.number(tokens[3]) != total:
                    raise ValueError('total count mismatch')
                ended = True
                continue
            if not lists:
                raise ValueError('expected list')
            current = lists[-1]
            if current['seen'] >= current['submitted']:
                raise ValueError('too many records in list')
            if len(tokens) == 13 and tokens[1] == 'draw':
                values = [r4_draw.number(t, i < 6 or i == 9) for i, t in enumerate(tokens[2:])]
                # object, material, layout, VB, IB and stride are positive;
                # topology is 1..5, count is positive; offsets and pass may be zero.
                if not 1 <= values[6] <= 5 or values[9] == 0:
                    raise ValueError('invalid topology or count')
                current['eligible_draws'] += 1
                current['ids'].add(values[0])
            elif len(tokens) == 3 and tokens[1] == 'fallback' and r4_draw.REASON.fullmatch(tokens[2]):
                current['fallbacks'][tokens[2]] += 1
            else:
                raise ValueError('unexpected or malformed record')
            current['seen'] += 1
            total += 1
            if total > r4_draw.MAX:
                raise ValueError('total exceeds uint32 range')
        except ValueError as error:
            raise ValueError(f'line {line_no}: {error}') from error
    if not ended:
        raise ValueError('incomplete R4CAST block')
    if frame != opaque_frame:
        raise ValueError('R4DRAW and R4CAST frames differ')
    output = []
    totals = {'submitted': 0, 'eligible_draws': 0, 'unique_static_visual_ids': 0,
              'opaque_intersection': 0, 'unseen_casters': 0, 'fallbacks': Counter()}
    for item in lists:
        ids = item['ids']
        overlap = ids & opaque_ids[item['view']]
        row = {'view': item['view'], 'cascade': item['cascade'], 'generation': item['generation'],
               'submitted': item['submitted'], 'eligible_draws': item['eligible_draws'],
               'unique_static_visual_ids': len(ids), 'opaque_intersection': len(overlap),
               'unseen_casters': len(ids - opaque_ids[item['view']]),
               'fallbacks': dict(sorted(item['fallbacks'].items()))}
        output.append(row)
        for key in ('submitted', 'eligible_draws', 'unique_static_visual_ids', 'opaque_intersection', 'unseen_casters'):
            totals[key] += row[key]
        totals['fallbacks'].update(item['fallbacks'])
    totals['fallbacks'] = dict(sorted(totals['fallbacks'].items()))
    return {'frame': frame, 'lists': output, 'totals': totals}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--main-only', action='store_true', help='Require only main-view scopes and three main cascades')
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.main_only)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
