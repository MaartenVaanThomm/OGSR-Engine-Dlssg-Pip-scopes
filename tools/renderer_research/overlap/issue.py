"""Validate R4 issue records against the complete frame-local snapshot ledger."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

import r4_draw
import snapshot


def digest(entries):
    data = json.dumps(entries, separators=(',', ':'), ensure_ascii=True).encode('ascii')
    return hashlib.sha256(data).hexdigest()


def analyze(lines, mode, main_only=False):
    if mode not in ('legacy', 'ordered'):
        raise ValueError('invalid issue mode')
    # Attachment instrumentation is independent of the issue/snapshot stream.
    lines = [line for line in lines if not ((m := snapshot.RENDERER.search(line)) and m.group(1) == 'R4ATTACH')]
    baseline = snapshot.analyze(lines, main_only)
    groups = {(r['kind'], r['view'], r['scope']): {'order': [], 'transforms': [], 'history': []}
              for r in baseline['scopes']}
    scope = None
    pending = None
    expected_issue = False
    for line_no, line in enumerate(lines, 1):
        match = snapshot.RENDERER.search(line)
        if not match:
            continue
        t = line[match.start():].split()
        marker = t[0]
        try:
            if expected_issue:
                if marker != 'R4ISSUE' or len(t) != 9 or t[1] != mode:
                    raise ValueError('expected issue record with requested mode immediately after snapshot')
                values = [r4_draw.number(x) for x in t[2:]]
                if values != pending['expected']:
                    raise ValueError('issue arguments differ from snapshot')
                group = groups[scope]
                group['order'].append(['issue', *values])
                group['transforms'].append(pending['current'])
                if scope[0] == 'opaque':
                    group['history'].append(pending['history'])
                pending = None
                expected_issue = False
                continue
            if marker == 'R4ISSUE':
                raise ValueError('orphan or duplicate issue record')
            if marker == 'R4DRAW' and t[1:2] == ['scope']:
                scope = ('opaque', t[2], t[3])
            elif marker == 'R4CAST' and t[1:2] == ['list']:
                scope = ('shadow', t[2], t[3])
            elif marker in ('R4DRAW', 'R4CAST') and t[1:2] == ['fallback']:
                groups[scope]['order'].append(['fallback', t[2]])
            elif marker == 'R4SNAP' and t[1:2] == ['draw']:
                values = dict(zip(snapshot.FIELDS, (r4_draw.number(x) for x in t[2:])))
                pending = {'expected': [values[k] for k in ('object', 'material', 'passindex', 'basev', 'starti', 'count')] + [int(scope[0] == 'shadow')],
                           'current': [], 'history': []}
            elif marker == 'R4SNAP' and t[1:2] == ['matrix']:
                name = t[2]
                pending['history' if name.endswith('old') else 'current'].append([name, *[x.lower() for x in t[3:]]])
                if name == ('Pold' if scope[0] == 'opaque' else 'P'):
                    expected_issue = True
        except (ValueError, IndexError, KeyError, TypeError) as error:
            raise ValueError(f'line {line_no}: {error}') from error
    if expected_issue:
        raise ValueError('missing issue record at end of log')
    rows = []
    for row in baseline['scopes']:
        group = groups[(row['kind'], row['view'], row['scope'])]
        rows.append({**{k: row[k] for k in ('kind', 'view', 'scope', 'submitted', 'snapshots', 'fallbacks')},
                     'order_sha256': digest(group['order']),
                     'transforms_sha256': digest(group['transforms']),
                     'history_sha256': digest(group['history']) if row['kind'] == 'opaque' else None})
    # Preserve family boundaries when aggregating each opaque view.
    views = []
    for view in (('main',) if main_only else ('pip', 'main')):
        selected = [(r, groups[(r['kind'], r['view'], r['scope'])]) for r in baseline['scopes']
                    if r['kind'] == 'opaque' and r['view'] == view]
        views.append({'view': view, 'order_sha256': digest([[r['scope'], g['order']] for r, g in selected]),
                      'transforms_sha256': digest([[r['scope'], g['transforms']] for r, g in selected]),
                      'history_sha256': digest([[r['scope'], g['history']] for r, g in selected]),
                      'submitted': sum(r['submitted'] for r, _ in selected),
                      'issues': sum(r['snapshots'] for r, _ in selected),
                      'fallbacks': sum(sum(r['fallbacks'].values()) for r, _ in selected)})
    return {'frame': baseline['frame'], 'mode': mode, 'views': views, 'scopes': rows}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--mode', required=True, choices=('legacy', 'ordered'))
    parser.add_argument('--main-only', action='store_true', help='Require only main-view scopes and three main cascades')
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.mode, args.main_only)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
