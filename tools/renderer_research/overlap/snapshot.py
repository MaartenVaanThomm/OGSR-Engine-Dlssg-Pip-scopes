"""Validate and summarize ordered R4SNAP records in a diagnostic log."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import re
import struct
import sys

import casters
import r4_draw

RENDERER = re.compile(r'(?<!\S)(R4[A-Z][A-Z0-9]*)(?=\s|$)')
HEX = re.compile(r'[0-9a-fA-F]{8}\Z', re.ASCII)
FIELDS = ('object', 'material', 'passindex', 'vb', 'ib', 'layout', 'vs', 'ps', 'gs',
          'rt0', 'rt1', 'rt2', 'rt3', 'dsv', 'stride', 'topology', 'basev', 'starti',
          'count', 'vertexcount', 'vb_bytes', 'ib_bytes')


def analyze(lines, main_only=False):
    lines = list(lines)
    baseline = casters.analyze(lines, main_only)
    groups = {}
    scope = None
    pending = None
    matrix_names = []
    phase = 'draw'
    identities = {kind: ({}, {}) for kind in ('layout', 'vb', 'ib', 'mesh', 'pool')}
    for line_no, line in enumerate(lines, 1):
        match = RENDERER.search(line)
        if not match:
            continue
        tokens = line[match.start():].split()
        marker = tokens[0]
        try:
            if marker == 'R4DRAW' and phase != 'draw':
                raise ValueError('R4DRAW block must precede R4CAST block')
            if marker == 'R4CAST' and phase != 'cast':
                raise ValueError('R4CAST block must follow R4DRAW block')
            if pending is not None:
                if marker != 'R4SNAP':
                    raise ValueError('expected snapshot immediately after draw or matrix')
                if pending.get('snapshot') is None:
                    if len(tokens) != len(FIELDS) + 2 or tokens[1] != 'draw':
                        raise ValueError('expected snapshot draw')
                    values = dict(zip(FIELDS, (r4_draw.number(t) for t in tokens[2:])))
                    required = ('object', 'material', 'vb', 'ib', 'layout', 'vs', 'dsv', 'stride', 'count', 'vertexcount')
                    if any(values[k] == 0 for k in required) or (pending['kind'] == 'opaque' and not values['rt0']):
                        raise ValueError('missing required binding or range')
                    if not 1 <= values['topology'] <= 5:
                        raise ValueError('invalid topology')
                    parent = pending['parent']
                    expected = {'object': parent[0], 'material': parent[2 if pending['kind'] == 'opaque' else 1],
                                'passindex': parent[5 if pending['kind'] == 'opaque' else 10]}
                    if pending['kind'] == 'shadow':
                        expected.update(zip(('stride', 'topology', 'basev', 'starti', 'count'), parent[5:10]))
                    if any(values[k] != v for k, v in expected.items()):
                        raise ValueError('snapshot differs from parent draw')
                    if pending['kind'] == 'opaque':
                        pool_key = tuple(values[k] for k in ('vb', 'ib', 'layout', 'stride', 'topology'))
                        mesh_key = pool_key + tuple(values[k] for k in ('basev', 'starti', 'count'))
                        for kind, draw_id, key in (('mesh', parent[1], mesh_key), ('pool', parent[3], pool_key)):
                            forward, reverse = identities[kind]
                            if (draw_id in forward and forward[draw_id] != key or
                                    key in reverse and reverse[key] != draw_id):
                                raise ValueError(f'inconsistent {kind} identity mapping')
                            forward[draw_id] = key
                            reverse[key] = draw_id
                    if pending['kind'] == 'shadow':
                        for kind, cast_id in zip(('layout', 'vb', 'ib'), parent[2:5]):
                            snap_id = values[kind]
                            forward, reverse = identities[kind]
                            if (cast_id in forward and forward[cast_id] != snap_id or
                                    snap_id in reverse and reverse[snap_id] != cast_id):
                                raise ValueError(f'inconsistent {kind} identity mapping')
                            forward[cast_id] = snap_id
                            reverse[snap_id] = cast_id
                    if (values['basev'] + values['vertexcount']) * values['stride'] > values['vb_bytes']:
                        raise ValueError('vertex range exceeds buffer')
                    if (values['starti'] + values['count']) * 2 > values['ib_bytes']:
                        raise ValueError('R16 index range exceeds buffer')
                    pending['snapshot'] = values
                    pending['matrices'] = []
                    continue
                if len(tokens) != 19 or tokens[1] != 'matrix' or tokens[2] != matrix_names[0]:
                    raise ValueError('expected ordered snapshot matrix')
                bits = tokens[3:]
                if not all(HEX.fullmatch(t) for t in bits):
                    raise ValueError('matrix requires sixteen eight-digit hexadecimal values')
                if not all(math.isfinite(struct.unpack('!f', bytes.fromhex(t))[0]) for t in bits):
                    raise ValueError('non-finite matrix')
                pending['matrices'].append(tuple(t.lower() for t in bits))
                matrix_names.pop(0)
                if not matrix_names:
                    groups.setdefault(scope, []).append(pending)
                    pending = None
                continue
            if marker == 'R4SNAP':
                raise ValueError('orphan snapshot record')
            if marker == 'R4DRAW' and tokens[1:2] == ['end']:
                phase = 'cast'
                scope = None
            elif marker == 'R4CAST' and tokens[1:2] == ['end']:
                phase = 'done'
                scope = None
            if marker == 'R4DRAW' and tokens[1:2] == ['scope']:
                scope = ('opaque', tokens[2], tokens[3])
            elif marker == 'R4CAST' and tokens[1:2] == ['list']:
                scope = ('shadow', tokens[2], tokens[3])
            elif marker in ('R4DRAW', 'R4CAST') and tokens[1:2] == ['draw']:
                kind = 'opaque' if marker == 'R4DRAW' else 'shadow'
                pending = {'kind': kind, 'parent': [r4_draw.number(t) for t in tokens[2:]], 'snapshot': None}
                matrix_names = ['W', 'V', 'P'] + (['Wold', 'Vold', 'Pold'] if kind == 'opaque' else [])
        except (ValueError, IndexError) as error:
            raise ValueError(f'line {line_no}: {error}') from error
    if pending is not None:
        raise ValueError('incomplete snapshot at end of log')
    _, opaque = r4_draw.convert(lines, main_only)
    rows = []
    scopes = r4_draw.SCOPES[2:] if main_only else r4_draw.SCOPES
    cascades = casters.LISTS[3:] if main_only else casters.LISTS
    for kind, view, family in [('opaque', v, f) for v, f in scopes] + [('shadow', v, str(c)) for v, c in cascades]:
        records = groups.get((kind, view, family), [])
        geometry = {tuple(r['snapshot'][k] for k in ('vb', 'ib', 'layout', 'stride', 'topology', 'basev', 'starti', 'count', 'vertexcount')) for r in records}
        targets = {tuple(r['snapshot'][k] for k in ('rt0', 'rt1', 'rt2', 'rt3', 'dsv')) for r in records}
        names = ['W', 'V', 'P'] + (['Wold', 'Vold', 'Pold'] if kind == 'opaque' else [])
        row = {'kind': kind, 'view': view, 'scope': family, 'snapshots': len(records),
               'distinct_geometry': len(geometry), 'distinct_targets': len(targets),
               'targets': [list(t) for t in sorted(targets)],
               'distinct_transforms': {name: len({r['matrices'][i] for r in records}) for i, name in enumerate(names)}}
        if kind == 'shadow':
            source = next(x for x in baseline['lists'] if x['view'] == view and x['cascade'] == int(family))
            row['submitted'], row['fallbacks'] = source['submitted'], source['fallbacks']
        else:
            pair = next(x for x in opaque['pairs'] if x['pass_family'] == family)
            source = pair[view]
            row['submitted'] = source['expected_submitted']
            row['fallbacks'] = dict(sorted(Counter(r['fallback_reason'] for r in source['records'] if r['fallback_reason'] is not None).items()))
        if row['snapshots'] + sum(row['fallbacks'].values()) != row['submitted']:
            raise ValueError('snapshot and fallback counts do not reconcile')
        rows.append(row)
    return {'frame': baseline['frame'], 'scopes': rows, 'casters': baseline}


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
