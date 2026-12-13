"""Validate and compare the fixed R4 vs R5 serial series.

CPU-only analyzer for the archive produced by run_r5.ps1 in its default
order. Every run must pass legacy.validate() over its 256 matched frame
times; the report compares per-run mean/p50/p95/p99, five per-block B-A
(R4-vs-R4 noise) and R-minus-mean(A,B) differences with spread and median,
and the ten R4 control p95 median with its .90 stretch.
"""
import argparse
import csv
import json
import math
import ntpath
from pathlib import Path
import re
import statistics
import sys

import legacy
import series

ORDER = ('0a 0r 1a 1b 1r 2r 2b 2a 3b 3a 3r 4r 4a 4b 5a 5r 5b').split()
WARMUPS = {'0a', '0r'}
TAIL = r' -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)'
ARGS = {'a': '-nodlssg' + TAIL, 'b': '-nodlssg' + TAIL, 'r': '-nodlssg -r5' + TAIL}
EXPECTED_RENDERER = {'a': 'renderer_r4', 'b': 'renderer_r4', 'r': 'renderer_r5'}
METRICS = ('mean_ms', 'p50_ms', 'p95_ms', 'p99_ms')
HEXWORD = re.compile(r'[0-9a-fA-F]+\Z')
SIZE = re.compile(r'[0-9]+x[0-9]+\Z')
REQUESTED = re.compile(r'R5START requested=(renderer_r4|renderer_r5)(?=\s|$)')
ACTIVE = re.compile(r'R5START active=(renderer_r4|renderer_r5)(?=\s|$)')
PRESENT = re.compile(r'R5PRESENT first d3d12(?=\s|$)')
RETIRED = re.compile(r'R5END retired=([0-9]+)(?=\s|$)')
BAD = re.compile(r'R5ERROR|R5FALLBACK|fallback', re.IGNORECASE)


def stats(values):
    series.require(len(values) == 256 and all(type(x) in (int, float) and math.isfinite(x) and x > 0 for x in values), 'invalid matched frame times')
    ordered = sorted(values)
    return {'mean_ms': statistics.mean(values), **{f'p{p}_ms': ordered[math.ceil(p * len(ordered) / 100) - 1] for p in (50, 95, 99)}}


def markers(run_id, lines):
    arm = run_id[-1]
    renderer = EXPECTED_RENDERER[arm]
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
        series.require(len(present) == 1 and PRESENT.search(lines[present[0]]) is not None, f'{run_id}: missing, extra or malformed R5PRESENT marker')
        series.require(len(retired) == 1 and RETIRED.search(lines[retired[0]]) is not None, f'{run_id}: missing, extra or malformed R5END marker')
        series.require(active[0] < present[0] < retired[0], f'{run_id}: R5 markers out of order')
        series.require(int(RETIRED.search(lines[retired[0]]).group(1)) >= 650, f'{run_id}: retired frames below 650')
    return fields['vendor'].lower(), fields['device'].lower(), fields['size']


def analyze(directory):
    directory = Path(directory)
    series.require(directory.is_dir(), 'series directory missing')
    runs, common, build, adapter, previous_end = {}, None, None, None, None
    for run_id in ORDER:
        folder = directory / run_id
        meta = json.loads((folder / 'run.json').read_text(encoding='utf-8-sig'), object_pairs_hook=series.unique_json)
        series.require(isinstance(meta, dict) and meta.get('id') == run_id, f'{run_id}: invalid id')
        series.require(type(meta.get('exit')) is int and meta['exit'] == 0, f'{run_id}: invalid exit')
        series.require(meta.get('pressure') in (None, ''), f'{run_id}: unexpected pressure')
        series.require(isinstance(meta.get('revision'), str) and series.REV.fullmatch(meta['revision']), f'{run_id}: invalid revision')
        for field in ('exe_sha256', 'profile_sha256', 'save_sha256', 'imr_sha256', 'content_sha256', 'csv_sha256', 'log_sha256'):
            series.require(isinstance(meta.get(field), str) and series.HEX.fullmatch(meta[field]), f'{run_id}: invalid {field}')
        identity = tuple(meta[k].lower() for k in ('profile_sha256', 'save_sha256', 'imr_sha256', 'content_sha256'))
        if common is None:
            common = identity
        series.require(identity == common, f'{run_id}: input identity mismatch')
        current = (meta['revision'].lower(), meta['exe_sha256'].lower())
        if build is None:
            build = current
        series.require(current == build, f'{run_id}: executable or revision mismatch')
        start, end = series.timestamp(meta.get('started')), series.timestamp(meta.get('ended'))
        series.require(start < end and (previous_end is None or start >= previous_end), f'{run_id}: runs overlap or are out of order')
        previous_end = end
        series.require(meta.get('args') == ARGS[run_id[-1]], f'{run_id}: incorrect args')
        name = meta.get('csv')
        series.require(isinstance(name, str) and name not in ('', '.', '..', 'game.log', 'run.json') and ntpath.basename(name) == name and '/' not in name and ':' not in name, f'{run_id}: invalid CSV basename')
        log, csv_path = folder / 'game.log', folder / name
        series.require(series.digest(log) == meta['log_sha256'].lower() and series.digest(csv_path) == meta['csv_sha256'].lower(), f'{run_id}: file hash mismatch')
        lines = log.read_text(encoding='utf-8-sig', errors='replace').splitlines()
        triple = markers(run_id, lines)
        if adapter is None:
            adapter = triple
        series.require(triple == adapter, f'{run_id}: adapter vendor, device or size changed')
        paths = [m.group(1) for line in lines if (m := series.LOG_PATH.search(line))]
        series.require(len(paths) == 1 and ntpath.basename(paths[0]).lower() == name.lower(), f'{run_id}: logged CSV basename mismatch')
        runs[run_id] = stats(legacy.validate(log, csv_path))
    blocks = []
    for number in range(1, 6):
        a, b, r = (runs[f'{number}{arm}'] for arm in 'abr')
        blocks.append({'block': number,
                       'B-A': {metric: b[metric] - a[metric] for metric in METRICS},
                       'R-M': {metric: r[metric] - (a[metric] + b[metric]) / 2 for metric in METRICS}})
    summary = {name: {metric: {'median': statistics.median(v), 'min': min(v), 'max': max(v)} for metric in METRICS if (v := [block[name][metric] for block in blocks])} for name in ('B-A', 'R-M')}
    controls = [runs[f'{n}{arm}']['p95_ms'] for n in range(1, 6) for arm in 'ab']
    control = statistics.median(controls)
    return {'qualified': True, 'order': ORDER, 'identity': dict(zip(('profile_sha256', 'save_sha256', 'imr_sha256', 'content_sha256'), common)),
            'build': dict(zip(('revision', 'exe_sha256'), build)), 'adapter': dict(zip(('vendor', 'device', 'size'), adapter)),
            'runs': {k: v for k, v in runs.items() if k not in WARMUPS}, 'blocks': blocks, 'summary': summary,
            'control': {'runs': 10, 'median_p95_ms': control, 'stretch_p95_ms': .9 * control},
            'noise_reference': 'B-A compares the two R4 controls per block; compare the R-M spread with it; descriptive only.'}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args(argv)
    try:
        print(json.dumps(analyze(args.directory), indent=2, allow_nan=False))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError, KeyError, TypeError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}))
        return 1


if __name__ == '__main__':
    sys.exit(main())
