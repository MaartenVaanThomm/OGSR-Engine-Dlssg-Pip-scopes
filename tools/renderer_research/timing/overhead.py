"""Validate and summarize the fixed instrumentation-overhead series."""
import argparse
import csv
import importlib
import json
import math
import ntpath
from pathlib import Path
import statistics
import sys

import series
import stationary

ORDER = '0a 0c 1a 1b 1c 1d 1q 1s 2s 2q 2d 2c 2b 2a 3c 3a 3s 3q 3b 3d 4d 4b 4q 4s 4a 4c 5b 5q 5a 5c 5d 5s'.split()
FLAGS = {'a': '', 'b': '', 'c': '', 'd': ' -r4_stationary',
         'q': ' -r4_stationary -r4_capture -r4_capture_pip_window',
         's': ' -r4_stationary -r4_capture -r4_capture_pip_window -r4_gap -r4_sun'}
TAIL = r' -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)'
METRICS = ('mean_ms', 'p50_ms', 'p95_ms', 'p99_ms')
COMPARISONS = {'B-A': ('b', 'a'), 'C-A': ('c', 'a'), 'D-C': ('d', 'c'),
               'Q-D': ('q', 'd'), 'S-Q': ('s', 'q')}


def stats(values):
    series.require(len(values) == 256 and all(type(x) in (int, float) and math.isfinite(x) and x > 0 for x in values), 'invalid matched frame times')
    ordered = sorted(values)
    return {'mean_ms': statistics.mean(values), **{f'p{p}_ms': ordered[math.ceil(p * len(ordered) / 100) - 1] for p in (50, 95, 99)}}


def analyze(directory):
    directory = Path(directory)
    series.require(directory.is_dir(), 'series directory missing')
    legacy = importlib.import_module('legacy')
    runs, common, executables, revisions, previous_end = {}, None, {}, {}, None
    for run_id in ORDER:
        folder = directory / run_id
        meta = json.loads((folder / 'run.json').read_text(encoding='utf-8-sig'), object_pairs_hook=series.unique_json)
        series.require(isinstance(meta, dict) and meta.get('id') == run_id, f'{run_id}: invalid id')
        series.require(type(meta.get('exit')) is int and meta['exit'] == 0, f'{run_id}: invalid exit')
        series.require(isinstance(meta.get('revision'), str) and series.REV.fullmatch(meta['revision']), f'{run_id}: invalid revision')
        for field in ('exe_sha256', 'profile_sha256', 'save_sha256', 'imr_sha256', 'content_sha256', 'csv_sha256', 'log_sha256'):
            series.require(isinstance(meta.get(field), str) and series.HEX.fullmatch(meta[field]), f'{run_id}: invalid {field}')
        identity = tuple(meta[k].lower() for k in ('profile_sha256', 'save_sha256', 'imr_sha256', 'content_sha256'))
        if common is None:
            common = identity
        series.require(identity == common, f'{run_id}: input identity mismatch')
        arm = run_id[-1]
        exe_group = 'clean' if arm in 'ab' else 'instrumented'
        revision = meta['revision'].lower()
        revisions.setdefault(exe_group, revision)
        series.require(revision == revisions[exe_group], f'{run_id}: revision mismatch')
        exe = meta['exe_sha256'].lower()
        executables.setdefault(exe_group, exe)
        series.require(exe == executables[exe_group], f'{run_id}: executable mismatch')
        start, end = series.timestamp(meta.get('started')), series.timestamp(meta.get('ended'))
        series.require(start < end and (previous_end is None or start >= previous_end), f'{run_id}: runs overlap or are out of order')
        previous_end = end
        series.require(meta.get('args') == '-nodlssg' + FLAGS[arm] + TAIL, f'{run_id}: incorrect args')
        name = meta.get('csv')
        series.require(isinstance(name, str) and name not in ('', '.', '..', 'game.log', 'run.json') and ntpath.basename(name) == name and '/' not in name and ':' not in name, f'{run_id}: invalid CSV basename')
        log, csv_path = folder / 'game.log', folder / name
        series.require(series.digest(log) == meta['log_sha256'].lower() and series.digest(csv_path) == meta['csv_sha256'].lower(), f'{run_id}: file hash mismatch')
        lines = log.read_text(encoding='utf-8-sig', errors='replace').splitlines()
        paths = [m.group(1) for line in lines if (m := series.LOG_PATH.search(line))]
        series.require(len(paths) == 1 and ntpath.basename(paths[0]).lower() == name.lower(), f'{run_id}: logged CSV basename mismatch')
        if arm in 'abc':
            series.require(not any(stationary.TOKEN.search(line) for line in lines), f'{run_id}: unexpected R4 marker')
            with csv_path.open(encoding='utf-8-sig', newline='') as stream:
                header = next(csv.reader(stream, strict=True), [])
            series.require('engine_frame' not in header, f'{run_id}: unexpected engine_frame column')
            values = legacy.validate(log, csv_path)
        else:
            with csv_path.open(encoding='utf-8-sig', newline='') as stream:
                reader = csv.DictReader(stream, strict=True)
                series.require(reader.fieldnames and len(reader.fieldnames) == len(set(reader.fieldnames)), f'{run_id}: invalid CSV header')
                rows = list(reader)
            stationary.validate(lines, rows, {'d': 'control', 'q': 'queries', 's': 'sun'}[arm], paths[0])
            values = [float(row['frame_ms']) for row in rows if row.get('play_frame') in {str(i) for i in range(314, 570)}]
            series.require([row['play_frame'] for row in rows if row.get('play_frame') in {str(i) for i in range(314, 570)}] == list(map(str, range(314, 570))), f'{run_id}: invalid matched frames')
        runs[run_id] = stats(values)
    series.require(revisions['clean'] != revisions['instrumented'], 'clean and instrumented revisions must differ')
    series.require(executables['clean'] != executables['instrumented'], 'clean and instrumented executables must differ')
    blocks = []
    for number in range(1, 6):
        blocks.append({name: {metric: runs[f'{number}{right}'][metric] - runs[f'{number}{left}'][metric] for metric in METRICS} for name, (right, left) in COMPARISONS.items()})
    summary = {name: {metric: {'median': statistics.median(v), 'min': min(v), 'max': max(v)} for metric in METRICS if (v := [block[name][metric] for block in blocks])} for name in COMPARISONS}
    return {'qualified': True, 'order': ORDER, 'identity': dict(zip(('profile_sha256', 'save_sha256', 'imr_sha256', 'content_sha256'), common)), 'executables': executables, 'revisions': revisions, 'runs': {k: v for k, v in runs.items() if not k.startswith('0')}, 'blocks': blocks, 'summary': summary, 'noise_reference': 'Compare each paired difference spread with B-A; descriptive only.'}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args(argv)
    try:
        print(json.dumps(analyze(args.directory), indent=2, allow_nan=False))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError, KeyError, TypeError, ImportError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}))
        return 1


if __name__ == '__main__':
    sys.exit(main())
