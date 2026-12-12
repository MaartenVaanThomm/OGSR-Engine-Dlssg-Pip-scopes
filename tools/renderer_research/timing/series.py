"""Validate and summarize a complete stationary timing series."""
import argparse
import csv
from datetime import datetime
from decimal import Decimal
import hashlib
import json
import ntpath
from pathlib import Path
import re
import statistics
import sys

import stationary

ORDER = '1a 1b 1q 1d 2d 2q 2b 2a 3q 3a 3d 3b 4b 4d 4a 4q 5a 5q 5b 5d'.split()
MODES = {'a': 'control', 'b': 'control', 'q': 'queries', 'd': 'cpu-detail'}
FLAGS = {'-r4_capture', '-r4_capture_pip_window', '-r4_cpu', '-r4_cpu_detail', '-r4_draw_capture'}
EXPECTED = {'a': set(), 'b': set(), 'q': {'-r4_capture', '-r4_capture_pip_window'},
            'd': {'-r4_cpu', '-r4_cpu_detail'}}
HEX = re.compile(r'[0-9a-fA-F]{64}\Z')
REV = re.compile(r'[0-9a-fA-F]{40}\Z')
LOG_PATH = re.compile(r'\[pip_bench\] replay started tag=\S+ fixed_dt=\S+ csv=(.+)$')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def unique_json(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, 'duplicate JSON key: ' + key)
        result[key] = value
    return result


def timestamp(value):
    require(isinstance(value, str) and re.fullmatch(r'\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d+)?(?:Z|[+-]\d\d:\d\d)', value), 'invalid ISO timestamp')
    try:
        parsed = datetime.fromisoformat(value.replace('Z', '+00:00')).replace(microsecond=0)
        fraction = re.search(r':\d\d(?:\.(\d+))?(?:Z|[+-]\d\d:\d\d)$', value).group(1)
        return parsed, Decimal('0.' + (fraction or '0'))
    except ValueError as exc:
        raise ValueError('invalid ISO timestamp') from exc


def analyze(directory):
    directory = Path(directory)
    require(directory.is_dir(), 'series directory missing')
    entries = list(directory.iterdir())
    for path in entries:
        if re.fullmatch(r'[^-]+-.*(?:\.log|\.bench\.csv)', path.name, re.IGNORECASE):
            require(path.name.split('-', 1)[0] in ORDER, 'unexpected archived file: ' + path.name)
    runs = {}
    common = None
    baseline = None
    previous_end = None
    for run_id in ORDER:
        prefix = run_id + '-'
        def one(suffix):
            matches = [p for p in entries if p.name.startswith(prefix) and p.name.lower().endswith(suffix)]
            require(len(matches) == 1 and matches[0].is_file(), f'{run_id}: expected exactly one {suffix} file')
            return matches[0]
        meta_path = directory / (run_id + '.json')
        require(meta_path.is_file(), f'{run_id}: missing metadata')
        meta = json.loads(meta_path.read_text(encoding='utf-8-sig'), object_pairs_hook=unique_json)
        require(isinstance(meta, dict) and meta.get('mode') == run_id, f'{run_id}: metadata mode mismatch')
        require(type(meta.get('exit')) is int and meta['exit'] == 0, f'{run_id}: nonzero or invalid exit')
        revision = meta.get('revision')
        require(isinstance(revision, str) and REV.fullmatch(revision), f'{run_id}: invalid revision')
        for field in ('exe', 'profile', 'save', 'scenario'):
            require(isinstance(meta.get(field), str) and HEX.fullmatch(meta[field]), f'{run_id}: invalid {field} SHA256')
        identity = tuple(meta[x].lower() for x in ('revision', 'exe', 'profile', 'save', 'scenario'))
        if common is None:
            common = identity
        require(identity == common, f'{run_id}: revision or input hash mismatch')
        start, end = timestamp(meta.get('start')), timestamp(meta.get('end'))
        require(start < end and (previous_end is None or start >= previous_end), f'{run_id}: timestamps overlap or are out of order')
        previous_end = end
        command = meta.get('command')
        require(isinstance(command, str), f'{run_id}: invalid command')
        tokens = command.split()
        require(tokens.count('-nodlssg') == tokens.count('-r4_stationary') == 1, f'{run_id}: missing or duplicate required flags')
        actual = [token for token in tokens if token in FLAGS]
        require(set(actual) == EXPECTED[run_id[-1]] and len(actual) == len(set(actual)), f'{run_id}: invalid mode flags')
        base = tuple(token for token in tokens if token not in FLAGS)
        if baseline is None:
            baseline = base
        require(base == baseline, f'{run_id}: command mismatch')
        log, bench = one('.log'), one('.bench.csv')
        lines = log.read_text(encoding='utf-8-sig', errors='replace').splitlines()
        paths = [m.group(1) for line in lines if (m := LOG_PATH.search(line))]
        require(len(paths) == 1 and ntpath.basename(paths[0]).lower() == bench.name[len(prefix):].lower(), f'{run_id}: archived CSV filename mismatch')
        with bench.open(encoding='utf-8-sig', newline='') as stream:
            reader = csv.DictReader(stream, strict=True)
            require(reader.fieldnames and len(reader.fieldnames) == len(set(reader.fieldnames)), f'{run_id}: missing or duplicate CSV header')
            rows = list(reader)
        validated = stationary.validate(lines, rows, MODES[run_id[-1]], paths[0])
        runs[run_id] = {'mode': MODES[run_id[-1]], 'metadata_sha256': digest(meta_path),
                        'log_sha256': digest(log), 'bench_csv_sha256': digest(bench),
                        'log': log.name, 'bench_csv': bench.name,
                        'matched_256': validated['matched_frame_ms'],
                        'full_segment': {'count': validated['counted'], 'mean_ms': validated['frame_ms_mean'], 'p95_ms': validated['frame_ms_p95']}}
    blocks = []
    for number in range(1, 6):
        block = {'block': number}
        for window in ('matched_256', 'full_segment'):
            block[window] = {}
            for metric in ('mean_ms', 'p95_ms'):
                a, b, q, d = (runs[f'{number}{x}'][window][metric] for x in 'abqd')
                block[window][metric] = {'B-A': b-a, 'Q-(A+B)/2': q-(a+b)/2, 'D-(A+B)/2': d-(a+b)/2}
        blocks.append(block)
    summary = {}
    for window in ('matched_256', 'full_segment'):
        summary[window] = {}
        for metric in ('mean_ms', 'p95_ms'):
            summary[window][metric] = {}
            for comparison in ('B-A', 'Q-(A+B)/2', 'D-(A+B)/2'):
                values = [b[window][metric][comparison] for b in blocks]
                summary[window][metric][comparison] = {'median': statistics.median(values), 'min': min(values), 'max': max(values)}
    return {'qualified': True, 'identity': dict(zip(('revision', 'exe', 'profile', 'save', 'scenario'), common)),
            'order': ORDER, 'runs': runs, 'blocks': blocks, 'summary': summary}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('series_dir', type=Path)
    args = parser.parse_args(argv)
    try:
        print(json.dumps(analyze(args.series_dir), indent=2, allow_nan=False))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError, KeyError, TypeError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}))
        return 1


if __name__ == '__main__':
    sys.exit(main())
