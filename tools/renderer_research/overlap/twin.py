"""Validate ordered attachment and twin comparison evidence from one frame."""
import argparse
import json
from pathlib import Path
import sys

import attachments
import r4_draw
import snapshot

# These labels are emitted by the current draw and caster capture code.
FALLBACKS = {'dynamic', 'instanced', 'missing', 'unsupported', 'nonindexed'}


def analyze(lines, mode='ordered', *, caster_test=None):
    lines = list(lines)
    ledger = attachments.analyze(lines, mode)
    expected = {}
    for scope in ledger['scopes']:
        labels = set(scope['fallbacks'])
        allowed = FALLBACKS | ({'accumulation'} if scope['kind'] == 'shadow' else set())
        if labels - allowed:
            raise ValueError(f"unknown {scope['kind']} fallback labels: {', '.join(sorted(labels - allowed))}")
        key = (scope['view'], 'gbuffer' if scope['kind'] == 'opaque' else 'sun' + scope['scope'])
        count = scope['submitted'] - scope['fallbacks'].get('accumulation', 0)
        expected[key] = expected.get(key, 0) + count

    if caster_test is not None:
        if caster_test not in ('normal', 'skip', 'matrix') or mode != 'ordered':
            raise ValueError('invalid caster control')
        expected_tests = []
        for scope in ledger['scopes']:
            if scope['kind'] == 'shadow':
                expected_tests.append(['R4CASTTEST', str(ledger['frame']), scope['view'],
                                       scope['scope'], caster_test, str(scope['snapshots'])])
        actual = [line[m.start():].split() for line in lines
                  if (m := snapshot.RENDERER.search(line)) and m.group(1) == 'R4CASTTEST']
        if actual != expected_tests or len(actual) != 6:
            raise ValueError('caster controls disagree with playback ledger')
    rows = []
    for line_no, line in enumerate(lines, 1):
        match = snapshot.RENDERER.search(line)
        if not match or match.group(1) != 'R4TWIN':
            continue
        tokens = line[match.start():].split()
        try:
            if len(tokens) != 12 or tokens[1] != 'diff':
                raise ValueError('expected twin diff record')
            if len(rows) >= len(attachments.PROFILE):
                raise ValueError('extra twin record')
            frame, width, height, fmt, draws, different, x, y = (
                r4_draw.number(tokens[i]) for i in (2, 5, 6, 7, 8, 9, 10, 11))
            attachment = ledger['attachments'][len(rows)]
            view, role = attachment['view'], attachment['role']
            if tokens[3:5] != [view, role]:
                raise ValueError(f'expected {view} {role} in profile order')
            if frame != ledger['frame']:
                raise ValueError('twin frame differs from selected frame')
            if (width, height, fmt) != (attachment['width'], attachment['height'], attachment['format']):
                raise ValueError('twin dimensions or format differ from attachment')
            key = (view, role if role.startswith('sun') else 'gbuffer')
            if draws != expected[key]:
                raise ValueError(f'{view} {key[1]} draws: expected {expected[key]}, got {draws}')
            if different > width * height:
                raise ValueError('different pixel count exceeds image size')
            if different:
                if x >= width or y >= height:
                    raise ValueError('first different pixel outside image')
                if caster_test not in ('skip', 'matrix') or not role.startswith('sun'):
                    raise ValueError(f'{different} different pixels; first at {x},{y}')
            elif x or y:
                raise ValueError('equal images require first coordinates 0 0')
            rows.append({'view': view, 'role': role, 'width': width, 'height': height,
                         'format': fmt, 'draws': draws, 'different_pixels': different,
                         'first_x': x, 'first_y': y})
        except ValueError as error:
            raise ValueError(f'line {line_no}: {error}') from error
    if len(rows) != len(attachments.PROFILE):
        view, role, _ = attachments.PROFILE[len(rows)]
        raise ValueError(f'missing twin record: {view} {role}')
    if caster_test in ('skip', 'matrix'):
        for row, test in zip((r for r in rows if r['role'].startswith('sun')), actual):
            if not int(test[-1]) or not row['different_pixels']:
                raise ValueError('shadow negative control had no effect')
    return {**ledger, 'twins': rows}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--caster-test', choices=('normal', 'skip', 'matrix'))
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, caster_test=args.caster_test)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
