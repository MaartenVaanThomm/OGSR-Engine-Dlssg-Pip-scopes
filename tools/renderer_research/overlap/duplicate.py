"""Validate duplicate or input-replacement probe evidence for a linked lens capture."""
import argparse
import json
from pathlib import Path
import re
import sys

import freeze
import r4_draw
import transition

MARKER = re.compile(r'(?<!\S)(R4DUP|R4PROBE|R4ABSENT)(?=\s|$)')
VARIANTS = ('live', 'ps_srvs', 'constants', 'shaders', 'ia', 'combined')
SPLIT_VARIANTS = ('live', 'live2', 'vs', 'ps', 'gs', 'live3', 't5', 't6', 't7', 't8', 't9', 'live4')
AGE_VARIANTS = ('live', 'early', 'live2', 'ps', 'live3', 't0', 't1', 't2', 't3', 't4', 'live4')
SPLIT_CONTROLS = ('live', 'live2', 'live3', 'live4')


def analyze(lines, archive, source, lens, mode):
    if mode not in ('live', 'skip', 'probe', 'split', 'age'):
        raise ValueError('invalid mode')
    lines = list(lines)
    capture = freeze.analyze(lines, archive, lens=lens, source=source)
    trace = transition.analyze(lines)
    selected = [r for r in trace['records'] if r['frame'] == capture['frame']]
    if len(selected) != 1 or selected[0]['path'] not in ('tight', 'formula', 'disabled'):
        raise ValueError('capture frame has no unique active lens path')
    producer = next(i for i, line in enumerate(lines) if freeze.MARKER.search(line))
    begin = next(i for i, line in enumerate(lines) if freeze.LENS.search(line))
    records = []
    absent = []
    for i, line in enumerate(lines):
        matches = list(MARKER.finditer(line))
        if len(matches) > 1:
            raise ValueError('multiple duplicate or probe records on one line')
        if matches:
            m = matches[0]
            if any(p.search(line) for p in (freeze.MARKER, freeze.LENS, freeze.LINK, freeze.LIGHT)) or transition.RECORD.search(line):
                raise ValueError('conflicting records on one line')
            tokens = line[m.start():].split()
            if tokens[0] == 'R4ABSENT':
                if (mode != 'age' or len(tokens) != 3 or tokens[1] not in AGE_VARIANTS[5:10]
                        or not producer < i < begin or r4_draw.number(tokens[2]) != capture['frame']):
                    raise ValueError('invalid absent slot')
                absent.append(tokens[1])
                continue
            if len(tokens) != 6 or not producer < i < begin:
                raise ValueError('invalid duplicate or probe record placement or fields')
            frame, changed, different, byte_count = map(r4_draw.number, tokens[2:])
            if frame != capture['frame']:
                raise ValueError('duplicate or probe frame mismatch')
            width, height = selected[0]['dimensions']
            pixels = width * height
            if changed > pixels or different > pixels or not different <= byte_count <= different * 8:
                raise ValueError('impossible comparison counts')
            records.append((tokens[0], tokens[1], dict(changed=changed, different=different, bytes=byte_count)))
    controls_exact = None
    if mode in ('probe', 'split', 'age'):
        variants = VARIANTS if mode == 'probe' else SPLIT_VARIANTS
        if mode == 'age':
            if absent != [name for name in AGE_VARIANTS if name in absent]:
                raise ValueError('duplicate or unordered absent slots')
            variants = [name for name in AGE_VARIANTS if name not in absent]
        if [(kind, name) for kind, name, _ in records] != [('R4PROBE', name) for name in variants]:
            raise ValueError('expected exactly one ordered record for each probe variant')
        results = {name: counts for _, name, counts in records}
        live = results['live']
        if mode == 'probe' and (not live['changed'] or live['different'] or live['bytes']):
            raise ValueError('live probe must have positive coverage and match exactly')
        if mode in ('split', 'age'):
            if any(not results[name]['changed'] for name in SPLIT_CONTROLS):
                raise ValueError('split controls must have positive coverage')
            controls_exact = all(not results[name]['different'] and not results[name]['bytes']
                                 for name in SPLIT_CONTROLS)
    else:
        if len(records) != 1 or records[0][:2] != ('R4DUP', 'ok'):
            raise ValueError('expected exactly one R4DUP ok record')
        counts = records[0][2]
        if mode == 'live' and (not counts['changed'] or counts['different'] or counts['bytes']):
            raise ValueError('live duplicate must have positive coverage and match exactly')
        if mode == 'skip' and (counts['changed'] or not counts['different'] or not counts['bytes']):
            raise ValueError('skipped duplicate must be unchanged and differ from original')
        results = counts
    result = {'mode': mode, 'capture': capture, 'path': selected[0], 'comparisons': results}
    if mode in ('split', 'age'):
        result['controls_exact'] = controls_exact
    if mode == 'age':
        result['absent'] = absent
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('archive', type=Path)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--lens', required=True, type=r4_draw.number)
    parser.add_argument('--mode', required=True, choices=('live', 'skip', 'probe', 'split', 'age'))
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8') as stream:
            result = analyze(stream, args.archive.read_bytes(), args.source.read_bytes(), args.lens, args.mode)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
