"""Validate final-frame parity and optional compact binding-bank evidence."""
import argparse
import json
from pathlib import Path
import sys

import r4_draw
import snapshot
import twin

BINDINGS = ('vb', 'ib', 'layout', 'vs', 'ps', 'gs', 'rt0', 'rt1', 'rt2', 'rt3', 'dsv')


def analyze(lines, mode, rebind=None):
    if mode not in ('legacy', 'ordered', 'compact'):
        raise ValueError('invalid mode')
    if rebind not in (None, 'normal', 'stress'):
        raise ValueError('invalid rebind mode')
    if rebind and mode == 'legacy':
        raise ValueError('rebind requires ordered or compact mode')
    lines = list(lines)
    result = twin.analyze(lines, 'ordered' if mode == 'compact' else mode)
    finals, banks, binds = [], [], []
    packets = naive = 0
    for line_no, line in enumerate(lines, 1):
        match = snapshot.RENDERER.search(line)
        if not match:
            continue
        tokens = line[match.start():].split()
        marker = tokens[0]
        try:
            if marker == 'R4SNAP' and tokens[1:2] == ['draw']:
                values = dict(zip(snapshot.FIELDS, (r4_draw.number(t) for t in tokens[2:])))
                packets += 1
                naive += sum(values[k] != 0 for k in BINDINGS)
            elif marker == 'R4FINAL':
                if len(tokens) != 10 or tokens[1] != 'diff':
                    raise ValueError('expected final diff record')
                frame, width, height, fmt, draws, different, x, y = map(r4_draw.number, tokens[2:])
                if frame != result['frame']:
                    raise ValueError('final frame differs from selected frame')
                if (width, height, fmt) != (2560, 1440, 28):
                    raise ValueError('expected GA final image 2560x1440 format 28')
                if not draws or different or x or y:
                    raise ValueError('final comparison requires draws, zero differences and zero coordinates')
                finals.append({'frame': frame, 'width': width, 'height': height, 'format': fmt,
                               'draws': draws, 'different_pixels': different, 'first_x': x, 'first_y': y})
            elif marker == 'R4BANK':
                if mode != 'compact':
                    raise ValueError('bank record requires compact mode')
                if len(tokens) != 5:
                    raise ValueError('expected bank summary')
                values = list(map(r4_draw.number, tokens[1:]))
                banks.append(values)
            elif marker == 'R4BIND':
                if not rebind:
                    raise ValueError('bind record requires rebind mode')
                if len(tokens) != 5:
                    raise ValueError('expected bind summary')
                binds.append(list(map(r4_draw.number, tokens[1:])))
        except (ValueError, KeyError) as error:
            raise ValueError(f'line {line_no}: {error}') from error
    if len(finals) != 1:
        raise ValueError('expected exactly one final diff record')
    if mode == 'compact':
        if len(banks) != 1:
            raise ValueError('expected exactly one bank summary')
        count, sets, retained, reported_naive = banks[0]
        if count != packets or reported_naive != naive:
            raise ValueError('bank packets or naive references differ from snapshots')
        if not (1 <= sets <= count and 5 * sets <= retained <= 11 * sets and retained < naive):
            raise ValueError('invalid bank bounds or no reference savings')
        result['bank'] = {'packets': count, 'binding_sets': sets,
                          'retained_refs': retained, 'naive_refs': reported_naive}
    if rebind:
        if len(binds) != 1:
            raise ValueError('expected exactly one bind summary')
        count, applied, skipped, clears = binds[0]
        if count != packets or applied + skipped != packets:
            raise ValueError('bind packet or group counts differ from snapshots')
        if mode == 'ordered' and skipped:
            raise ValueError('ordered rebind cannot skip groups')
        if mode == 'compact' and (not skipped or applied < result['bank']['binding_sets']):
            raise ValueError('compact rebind requires skips and at least one application per binding set')
        if clears != (applied if rebind == 'stress' else 0):
            raise ValueError('invalid rebind stress clears')
        result['rebind'] = {'mode': rebind, 'packets': count, 'groups_applied': applied,
                            'groups_skipped': skipped, 'stress_clears': clears}
    result['mode'] = mode
    result['final'] = finals[0]
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--mode', required=True, choices=('legacy', 'ordered', 'compact'))
    parser.add_argument('--rebind', choices=('normal', 'stress'))
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.mode, args.rebind)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
