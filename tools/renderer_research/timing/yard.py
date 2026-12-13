"""Validate and compare the R4 vs R5 yard benchmark series.

CPU-only analyzer for an archive of ``-r5_yard_bench`` launches in fixed
serial order. Every launch must log one R5START requested/active pair, one
R5YARD begin marker (api 4 or 5, test 0, bench 1), one positive QPC clock,
exactly 360 sequential positive R5YARD tick records and one R5YARD end
marker, with no inactive, reset or focus events; R launches must retire at
least 360 presents while A/B launches must log no present or retired
markers. The report covers per-launch mean/p50/p95/p99 over frames 60..359
in milliseconds (nearest rank) plus the first frame separately, five
per-block B-A (R4-vs-R4 noise) and R-minus-mean(A,B) differences with median
and range, relative improvements, and the ten R4 control p95 median with its
.90 stretch. Warmup launches (0a, 0r) are validated but excluded from every
aggregate. Descriptive only: never infer production hardware speed from it.
"""
import argparse
import json
import math
from pathlib import Path
import re
import statistics
import sys

import series

ORDER = ('0a 0r 1a 1b 1r 2r 2b 2a 3b 3a 3r 4r 4a 4b 5a 5r 5b').split()
WARMUPS = {'0a', '0r'}
ARGS = {'a': '-nodlssg -r5_yard_bench -r4',
        'b': '-nodlssg -r5_yard_bench -r4',
        'r': '-nodlssg -r5_yard_bench -r5'}
EXPECTED_RENDERER = {'a': 'renderer_r4', 'b': 'renderer_r4', 'r': 'renderer_r5'}
EXPECTED_API = {'a': 4, 'b': 4, 'r': 5}
METRICS = ('mean_ms', 'p50_ms', 'p95_ms', 'p99_ms')
WINDOW_START = 60
WINDOW_COUNT = 300
TICK_COUNT = 360
HEXWORD = re.compile(r'[0-9a-fA-F]+\Z')
SIZE = re.compile(r'[0-9]+x[0-9]+\Z')
REQUESTED = re.compile(r'R5START requested=(renderer_r4|renderer_r5)(?=\s|$)')
ACTIVE = re.compile(r'R5START active=(renderer_r4|renderer_r5)(?=\s|$)')
BEGIN = re.compile(r'R5YARD begin api=([0-9]+) width=([0-9]+) height=([0-9]+) test=([0-9]+) bench=([0-9]+)(?=\s|$)')
CLOCK = re.compile(r'R5YARD clock=(-?[0-9]+)(?=\s|$)')
TICK = re.compile(r'R5YARD tick ([0-9]+) (-?[0-9]+)(?=\s|$)')
END = re.compile(r'R5YARD end frames=([0-9]+)(?=\s|$)')
RETIRED = re.compile(r'R5END retired=([0-9]+)(?=\s|$)')
BAD = re.compile(r'R5ERROR|R5FALLBACK|fallback', re.IGNORECASE)


def stats(values):
    series.require(len(values) == WINDOW_COUNT and all(type(x) in (int, float) and math.isfinite(x) and x > 0 for x in values), 'invalid yard frame times')
    ordered = sorted(values)
    return {'mean_ms': statistics.mean(values), **{f'p{p}_ms': ordered[math.ceil(p * len(ordered) / 100) - 1] for p in (50, 95, 99)}}


def markers(run_id, lines):
    arm = run_id[-1]
    renderer, api = EXPECTED_RENDERER[arm], EXPECTED_API[arm]
    series.require(not any(BAD.search(line) for line in lines), f'{run_id}: renderer error or fallback')
    startup = [i for i, line in enumerate(lines) if 'R5START' in line]
    series.require(len(startup) == 2, f'{run_id}: missing, extra or malformed R5START marker')
    requested = [i for i in startup if REQUESTED.search(lines[i])]
    active = [i for i in startup if ACTIVE.search(lines[i])]
    series.require(len(requested) == 1 and len(active) == 1, f'{run_id}: missing, extra or malformed R5START marker')
    series.require(requested[0] < active[0], f'{run_id}: R5START requested must precede active')
    series.require(REQUESTED.search(lines[requested[0]]).group(1) == renderer, f'{run_id}: unexpected requested renderer')
    tokens = lines[active[0]][lines[active[0]].index('R5START'):].split()
    if arm == 'r':
        series.require(len(tokens) == 8 and tokens[1] == 'active=renderer_r5' and tokens[2] == 'd3d12' and tokens[3] == '11on12',
                       f'{run_id}: malformed R5 active marker')
    else:
        series.require(len(tokens) == 7 and tokens[1] == 'active=renderer_r4' and tokens[2] == 'd3d11',
                       f'{run_id}: malformed R5 active marker')
    fields = dict(token.split('=', 1) for token in tokens[-4:])
    series.require(set(fields) == {'vendor', 'device', 'size', 'feature'}, f'{run_id}: malformed R5 active marker')
    series.require(HEXWORD.fullmatch(fields['vendor']) is not None and HEXWORD.fullmatch(fields['device']) is not None,
                   f'{run_id}: invalid vendor or device')
    series.require(SIZE.fullmatch(fields['size']) is not None, f'{run_id}: invalid size')
    series.require(HEXWORD.fullmatch(fields['feature']) is not None, f'{run_id}: invalid feature')
    present = [i for i, line in enumerate(lines) if 'R5PRESENT' in line]
    retired = [i for i, line in enumerate(lines) if 'R5END' in line]
    if arm in 'ab':
        series.require(not present and not retired, f'{run_id}: unexpected R4 present or retired marker')
    else:
        series.require(len(retired) == 1 and RETIRED.search(lines[retired[0]]) is not None, f'{run_id}: missing, extra or malformed R5END marker')
        series.require(int(RETIRED.search(lines[retired[0]]).group(1)) >= TICK_COUNT, f'{run_id}: retired frames below 360')
    begin = [i for i, line in enumerate(lines) if 'R5YARD begin' in line]
    series.require(len(begin) == 1, f'{run_id}: missing, extra or malformed R5YARD begin marker')
    match = BEGIN.search(lines[begin[0]])
    series.require(match is not None, f'{run_id}: malformed R5YARD begin marker')
    series.require(int(match.group(1)) == api and int(match.group(4)) == 0 and int(match.group(5)) == 1,
                   f'{run_id}: unexpected R5YARD begin api, test or bench')
    series.require(int(match.group(2)) > 0 and int(match.group(3)) > 0, f'{run_id}: invalid R5YARD begin size')
    series.require(not any('R5YARD active=' in line for line in lines), f'{run_id}: yard went inactive during benchmark')
    series.require(not any('R5YARD reset' in line for line in lines), f'{run_id}: yard reset during benchmark')
    series.require(not any('R5YARD focus' in line for line in lines), f'{run_id}: yard focus event during benchmark')
    clocks = [i for i, line in enumerate(lines) if 'R5YARD clock' in line]
    series.require(len(clocks) == 1, f'{run_id}: missing, extra or malformed R5YARD clock')
    clocked = CLOCK.search(lines[clocks[0]])
    series.require(clocked is not None and int(clocked.group(1)) > 0, f'{run_id}: invalid QPC frequency')
    frequency = int(clocked.group(1))
    ticks = [i for i, line in enumerate(lines) if 'R5YARD tick' in line]
    series.require(len(ticks) == TICK_COUNT, f'{run_id}: missing, extra or malformed R5YARD tick records')
    pairs = []
    for i in ticks:
        ticked = TICK.search(lines[i])
        series.require(ticked is not None, f'{run_id}: malformed R5YARD tick record')
        pairs.append((int(ticked.group(1)), int(ticked.group(2))))
    series.require([index for index, _ in pairs] == list(range(TICK_COUNT)), f'{run_id}: tick records not sequential')
    series.require(all(delta > 0 for _, delta in pairs), f'{run_id}: tick delta not positive')
    ends = [i for i, line in enumerate(lines) if 'R5YARD end' in line]
    series.require(len(ends) == 1, f'{run_id}: missing, extra or malformed R5YARD end marker')
    ended = END.search(lines[ends[0]])
    series.require(ended is not None and int(ended.group(1)) == TICK_COUNT, f'{run_id}: malformed R5YARD end marker')
    series.require(active[0] < begin[0] < clocks[0] < ticks[0] < ticks[-1] < ends[0], f'{run_id}: yard markers out of order')
    if arm == 'r':
        series.require(ends[0] < retired[0], f'{run_id}: R5 markers out of order')
    return fields['vendor'].lower(), fields['device'].lower(), fields['size'], frequency, [delta for _, delta in pairs]


def analyze(directory):
    directory = Path(directory)
    series.require(directory.is_dir(), 'yard series directory missing')
    runs, common, build, adapter, previous_end = {}, None, None, None, None
    for run_id in ORDER:
        folder = directory / run_id
        meta = json.loads((folder / 'run.json').read_text(encoding='utf-8-sig'), object_pairs_hook=series.unique_json)
        series.require(isinstance(meta, dict) and meta.get('sampled_memory', False) is False, 'exclude memory sampling from timing')
        series.require(isinstance(meta, dict) and meta.get('id') == run_id, f'{run_id}: invalid id')
        series.require(type(meta.get('exit')) is int and meta['exit'] == 0, f'{run_id}: invalid exit')
        series.require(isinstance(meta.get('revision'), str) and series.REV.fullmatch(meta['revision']), f'{run_id}: invalid revision')
        for field in ('exe_sha256', 'profile_sha256', 'log_sha256'):
            series.require(isinstance(meta.get(field), str) and series.HEX.fullmatch(meta[field]), f'{run_id}: invalid {field}')
        identity = meta['profile_sha256'].lower()
        if common is None:
            common = identity
        series.require(identity == common, f'{run_id}: profile mismatch')
        current = (meta['revision'].lower(), meta['exe_sha256'].lower())
        if build is None:
            build = current
        series.require(current == build, f'{run_id}: executable or revision mismatch')
        start, end = series.timestamp(meta.get('started')), series.timestamp(meta.get('ended'))
        series.require(start < end and (previous_end is None or start >= previous_end), f'{run_id}: runs overlap or are out of order')
        previous_end = end
        series.require(meta.get('args') == ARGS[run_id[-1]], f'{run_id}: incorrect args')
        log = folder / 'game.log'
        series.require(log.is_file(), f'{run_id}: missing game.log')
        series.require(series.digest(log) == meta['log_sha256'].lower(), f'{run_id}: file hash mismatch')
        lines = log.read_text(encoding='utf-8-sig', errors='replace').splitlines()
        vendor, device, size, frequency, deltas = markers(run_id, lines)
        triple = (vendor, device, size)
        if adapter is None:
            adapter = triple
        series.require(triple == adapter, f'{run_id}: adapter vendor, device or size changed')
        frames = [delta * 1000.0 / frequency for delta in deltas]
        runs[run_id] = {**stats(frames[WINDOW_START:WINDOW_START + WINDOW_COUNT]), 'first_frame_ms': frames[0]}
    measured = {key: value for key, value in runs.items() if key not in WARMUPS}
    blocks = []
    for number in range(1, 6):
        a, b, r = (measured[f'{number}{arm}'] for arm in 'abr')
        block = {'block': number, 'B-A': {}, 'R-M': {}, 'R-rel-pct': {}}
        for metric in METRICS:
            midpoint = (a[metric] + b[metric]) / 2
            block['B-A'][metric] = b[metric] - a[metric]
            block['R-M'][metric] = r[metric] - midpoint
            block['R-rel-pct'][metric] = (midpoint - r[metric]) / midpoint * 100
        blocks.append(block)
    summary = {name: {metric: {'median': statistics.median(v), 'min': min(v), 'max': max(v)} for metric in METRICS if (v := [block[name][metric] for block in blocks])} for name in ('B-A', 'R-M', 'R-rel-pct')}
    controls = [measured[f'{n}{arm}']['p95_ms'] for n in range(1, 6) for arm in 'ab']
    control = statistics.median(controls)
    return {'qualified': True, 'order': ORDER, 'warmups': sorted(WARMUPS),
            'window': {'start': WINDOW_START, 'count': WINDOW_COUNT},
            'identity': {'profile_sha256': common}, 'build': dict(zip(('revision', 'exe_sha256'), build)),
            'adapter': dict(zip(('vendor', 'device', 'size'), adapter)),
            'runs': runs, 'blocks': blocks, 'summary': summary,
            'control': {'runs': 10, 'median_p95_ms': control, 'stretch_p95_ms': .9 * control},
            'noise_reference': 'B-A compares the two R4 controls per block; compare the R-M spread with it; R-rel-pct is (midpoint-R)/midpoint in percent; descriptive only.'}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args(argv)
    try:
        print(json.dumps(analyze(args.directory), indent=2, allow_nan=False))
        return 0
    except (OSError, UnicodeError, ValueError, KeyError, TypeError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}))
        return 1


if __name__ == '__main__':
    sys.exit(main())