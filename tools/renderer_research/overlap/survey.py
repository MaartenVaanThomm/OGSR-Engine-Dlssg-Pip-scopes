"""Find visible candidate ranges, never a substitute for pixel and skip tests."""
import argparse
import json
from pathlib import Path
import re
import selection


def ranges(model, view, records):
    scope = ['opaque', view, 'static']
    slots, = (r['slots'] for r in model['original'] if r['scope'] == scope)
    eligible = [i for i, slot in enumerate(slots) if 'fallback' not in slot]
    if not eligible or len(records) != len(eligible)+1 or records[-1] != ['end', str(len(eligible))]:
        raise ValueError('incomplete survey')
    counts = {}
    for i, values in zip(eligible, records):
        if (len(values) != 4 or values[:3] != [str(model['frame']), str(int(view == 'main')), str(i)]
                or not re.fullmatch('[0-9]+', values[3]) or int(values[3]) >= 2**64):
            raise ValueError(f'invalid survey at ordinal {i}')
        counts[i] = int(values[3])
    windows = []
    for i in eligible:
        if not counts[i] or counts.get(i-1):
            continue
        j = i
        while counts.get(j):
            j += 1
        windows.append((i, j))
    candidates = []
    width = min(8, max((j-i for i, j in windows), default=0))
    for start, end in windows:
        for i in range(start, end-width+1):
            samples = [counts[k] for k in range(i, i+width)]
            candidates.append(dict(first=i, samples=samples))
    candidates.sort(key=lambda c: (min(c['samples']), sum(c['samples'])), reverse=True)
    return dict(frame=model['frame'], view=view, eligible=len(eligible), visible=sum(bool(n) for n in counts.values()),
                longest=max((j-i for i, j in windows), default=0), candidates=candidates)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('view', choices=('main', 'pip'))
    args = parser.parse_args()
    lines = args.log.read_text(encoding='utf-8').splitlines()
    model = selection.reconstruct(lines, 'legacy')
    records = [line.split('R4SURVEY', 1)[1].split() for line in lines if 'R4SURVEY' in line]
    print(json.dumps(ranges(model, args.view, records), indent=2))


if __name__ == '__main__':
    main()
