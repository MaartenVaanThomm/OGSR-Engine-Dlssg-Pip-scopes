"""Conditional scheduler coverage of pre-qualified stationary sun captures."""
import argparse
import bisect
import csv
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'timing'))
import r4_log

FIELDS = 'qpc,pid,tid,entry_index,adapter,node,engine,cpu_timestamp0,gpu_timestamp0,cpu_timestamp1,gpu_timestamp1,gpu_timestamp,context,state'.split(',')
FREQUENCY = 1_000_000_000
MARGIN = 10_000_000
SHIFTS = (-10_000, 0, 10_000)
TOKEN = re.compile(r'(?<!\w)(R4GAP|R4CAP)(?=\s|$)')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def uint(s):
    require(bool(re.fullmatch(r'[0-9]+', s)) and int(s) < 2**64, 'invalid unsigned integer')
    return int(s)


def read_spans(lines):
    samples, gaps = {}, {}
    for line in lines:
        match = TOKEN.search(line)
        if not match:
            continue
        parts = line[match.start():].strip().split()
        if parts[0] == 'R4CAP' and len(parts) > 1 and parts[1] == 'sample':
            _, s = r4_log.parse_record(' '.join(parts[1:]))
            key = (s['frame'], s['view'], s['invocation'])
            require(key not in samples and s['frequency'] == FREQUENCY, 'duplicate sample or frequency mismatch')
            samples[key] = s
        elif parts[0] == 'R4GAP':
            require(len(parts) == 11, 'invalid R4GAP')
            key = (uint(parts[1]), parts[2], uint(parts[3]))
            require(key not in gaps, 'duplicate R4GAP')
            gaps[key] = list(map(uint, parts[4:]))
    require(len(samples) == len(gaps) == 512 and samples.keys() == gaps.keys(), 'missing or unmatched samples/gaps')
    frames = sorted({key[0] for key in samples})
    require(len(frames) == 256 and frames == list(range(frames[0], frames[0] + 256)), 'expected 256 consecutive frames')
    spans = []
    for frame in frames:
        for view in ('pip', 'main'):
            keys = [k for k in samples if k[:2] == (frame, view)]
            require(len(keys) == 1, 'missing or duplicate frame/view')
            key = keys[0]
            s, g = samples[key], gaps[key]
            bounds = [s['t2']] + g + [s['t3']]
            require(all(a <= b for a, b in zip(bounds, bounds[1:])), 'invalid gap ordering')
            require(g[4] < g[5], 'empty sun span')
            spans.append((view, g[4], g[5]))
    require(all(a[2] <= b[1] for a, b in zip(spans, spans[1:])), 'overlapping or reordered spans')
    return spans


def read_schedule(stream, low, high):
    reader = csv.DictReader(stream, strict=True)
    require(reader.fieldnames == FIELDS, 'unexpected schedule header')
    local = []
    adapters = set()
    for row in reader:
        require(None not in row and all(v is not None for v in row.values()), 'malformed schedule row')
        n = {k: uint(v) for k, v in row.items()}
        adapters.add(n['adapter'])
        require(n['node'] == n['engine'] == 0, 'unexpected node or engine')
        require(n['state'] in (0, 1, 2, 3), 'invalid state')
        if low <= n['gpu_timestamp'] <= high:
            local.append((n['gpu_timestamp'], n['context'], n['state']))
    require(len(adapters) == 1 and local, 'expected one adapter and local records')
    require(all(a[0] <= b[0] for a, b in zip(local, local[1:])), 'local schedule is not monotone')
    return local


def intervals(rows, start, end):
    require(rows[0][0] < start and rows[-1][0] > end, 'missing bracketing schedule data')
    result = []
    running = None
    for index, (t, context, state) in enumerate(rows):
        require(state in (0, 1), 'ambiguous local state')
        if state == 1:
            require(running is None, 'overlapping running states')
            running = (t, context)
        elif running is not None:
            require(context == running[1], 'running/idle context mismatch')
            result.append((running[0], t, context))
            running = None
        else:
            # A leading idle marks a boundary; further idles are ambiguous.
            require(index == 0, 'idle without preceding running')
    require(running is None or running[0] > end, 'unclosed running state')
    require(result and result[0][0] < start and result[-1][1] > end, 'missing paired bracketing data')
    return result


def report(spans, runs):
    starts = [r[0] for r in runs]
    output = {}
    for shift in SHIFTS:
        views = {v: {'span_count': 0, 'total_ticks': 0, 'any_ticks': 0, 'same_context_ticks': 0, 'any_wholly_covered': 0, 'same_context_wholly_covered': 0} for v in ('pip', 'main')}
        for view, left, right in spans:
            left += shift
            right += shift
            i = max(0, bisect.bisect_right(starts, left) - 1)
            context = runs[i][2] if runs[i][0] <= left < runs[i][1] else None
            any_ticks = same_ticks = 0
            while i < len(runs) and runs[i][0] < right:
                a, b, ctx = runs[i]
                overlap = max(0, min(b, right) - max(a, left))
                any_ticks += overlap
                if context is not None and ctx == context:
                    same_ticks += overlap
                i += 1
            v = views[view]
            duration = right - left
            v['span_count'] += 1
            v['total_ticks'] += duration
            v['any_ticks'] += any_ticks
            v['same_context_ticks'] += same_ticks
            v['any_wholly_covered'] += any_ticks == duration
            v['same_context_wholly_covered'] += same_ticks == duration
        for v in views.values():
            v['any_ratio'] = v['any_ticks'] / v['total_ticks']
            v['same_context_ratio'] = v['same_context_ticks'] / v['total_ticks']
        output[str(shift)] = views
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('schedule', type=Path)
    args = parser.parse_args()
    try:
        with args.log.open(encoding='utf-8-sig', errors='replace') as f:
            spans = read_spans(f)
        start = min(s[1] for s in spans) + min(SHIFTS)
        end = max(s[2] for s in spans) + max(SHIFTS)
        with args.schedule.open(encoding='utf-8-sig', newline='') as f:
            rows = read_schedule(f, start - MARGIN, end + MARGIN)
        runs = intervals(rows, start, end)
        print(json.dumps({'qualified': True, 'frequency_hz': FREQUENCY, 'shifts': report(spans, runs)}, indent=2))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
