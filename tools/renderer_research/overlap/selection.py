"""Reconstruct and replay frame-local static-leaf selections from an issue log."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import sys

import issue
import r4_draw
import snapshot


def reconstruct(lines, mode):
    lines = list(lines)
    baseline = issue.analyze(lines, mode)
    candidates = {}
    selections = []
    original = []
    scope = None
    record = None
    for line in lines:
        match = snapshot.RENDERER.search(line)
        if not match:
            continue
        t = line[match.start():].split()
        if t[0] == 'R4DRAW' and t[1:2] == ['scope']:
            scope = ('opaque', t[2], t[3])
            selections.append({'scope': list(scope), 'slots': []})
            original.append({'scope': list(scope), 'slots': []})
        elif t[0] == 'R4CAST' and t[1:2] == ['list']:
            scope = ('shadow', t[2], t[3])
            selections.append({'scope': list(scope), 'slots': []})
            original.append({'scope': list(scope), 'slots': []})
        elif t[0] in ('R4DRAW', 'R4CAST') and t[1:2] == ['fallback']:
            slot = {'fallback': t[2]}
            selections[-1]['slots'].append(slot.copy())
            original[-1]['slots'].append(slot)
        elif t[:2] == ['R4SNAP', 'draw']:
            values = [r4_draw.number(x) for x in t[2:]]
            record = {'snapshot': dict(zip(snapshot.FIELDS, values)), 'matrices': {}}
        elif t[:2] == ['R4SNAP', 'matrix']:
            record['matrices'][t[2]] = [x.lower() for x in t[3:]]
        elif t[0] == 'R4ISSUE':
            record['issue'] = [r4_draw.number(x) for x in t[2:]]
            leaf = record['snapshot']['object']
            variants = candidates.setdefault(leaf, [])
            # Keep full bindings and all matrices in the variant; identity is only the leaf.
            try:
                variant = variants.index(record)
            except ValueError:
                variant = len(variants)
                variants.append(record)
            selections[-1]['slots'].append({'leaf': leaf, 'variant': variant})
            original[-1]['slots'].append(deepcopy(record))
            record = None
    return {'frame': baseline['frame'], 'mode': mode, 'candidates': candidates,
            'selections': selections, 'original': original}


def verify(model):
    """Expand every selected variant and compare all slots to the source ledger."""
    expanded = []
    try:
        for selection in model['selections']:
            slots = []
            for slot in selection['slots']:
                if 'fallback' in slot:
                    if set(slot) != {'fallback'}:
                        raise ValueError('invalid fallback slot')
                    slots.append({'fallback': slot['fallback']})
                else:
                    if set(slot) != {'leaf', 'variant'} or slot['variant'] < 0:
                        raise ValueError('invalid candidate slot')
                    slots.append(model['candidates'][slot['leaf']][slot['variant']])
            expanded.append({'scope': selection['scope'], 'slots': slots})
    except (KeyError, IndexError, TypeError) as error:
        raise ValueError('invalid selection reference') from error
    if expanded != model['original']:
        raise ValueError('replayed selection differs from original ledger')
    return expanded


def analyze(lines, mode):
    model = reconstruct(lines, mode)
    verify(model)
    opaque = {s['leaf'] for row in model['selections'] if row['scope'][0] == 'opaque'
              for s in row['slots'] if 'leaf' in s}
    shadow = {s['leaf'] for row in model['selections'] if row['scope'][0] == 'shadow'
              for s in row['slots'] if 'leaf' in s}
    return {'frame': model['frame'], 'mode': mode, 'candidates': len(model['candidates']),
            'opaque_candidates': len(opaque), 'shadow_candidates': len(shadow),
            'shadow_only_candidates': len(shadow - opaque),
            'variants': sum(map(len, model['candidates'].values())),
            'scopes': [{'kind': r['scope'][0], 'view': r['scope'][1], 'scope': r['scope'][2],
                        'slots': len(r['slots']), 'fallbacks': sum('fallback' in s for s in r['slots'])}
                       for r in model['selections']], 'replay_matches': True}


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
