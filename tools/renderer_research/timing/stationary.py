"""Validate an aligned stationary replay and its optional R4 capture."""
import argparse
import csv
import importlib.util
import json
import math
import ntpath
from pathlib import Path
import re
import sys

import r4_log

DRAW_PATH = Path(__file__).resolve().parent.parent / 'overlap' / 'r4_draw.py'
spec = importlib.util.spec_from_file_location('r4_draw', DRAW_PATH)
r4_draw = importlib.util.module_from_spec(spec)
spec.loader.exec_module(r4_draw)
TOKEN = re.compile(r'(?<!\w)(R4ALIGN|R4CAP|R4DRAW)(?=\s|$)')
UINT = re.compile(r'[0-9]+\Z', re.ASCII)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def uint(value, name):
    require(isinstance(value, str) and UINT.fullmatch(value) is not None, f'invalid {name}')
    result = int(value)
    require(result < 2**32, f'{name} out of range')
    return result


def validate(lines, rows, mode, csv_path):
    require(mode in ('control', 'queries', 'draw'), 'invalid mode')
    require(rows, 'empty CSV')
    required = {'seg', 'pip', 'frame_ms', 'aimed', 'counted', 'snap_ok', 'pip_ran',
                'replay_frame', 'seg_name', 'marker', 'flash', 'zoomed', 'last_sample', 'engine_frame'}
    require(required <= rows[0].keys(), 'missing CSV columns: ' + ', '.join(sorted(required - rows[0].keys())))
    for i, row in enumerate(rows):
        require(required <= row.keys() and None not in row and all(v is not None for v in row.values()), f'row {i}: malformed CSV')
        for name in ('pip', 'aimed', 'counted', 'snap_ok', 'pip_ran', 'flash', 'zoomed', 'last_sample'):
            require(row[name] in ('0', '1'), f'row {i}: invalid {name}')
        for name in ('replay_frame', 'engine_frame'):
            uint(row[name], name)
    for name in ('replay_frame', 'engine_frame'):
        values = [int(row[name]) for row in rows]
        require(all(b == a + 1 for a, b in zip(values, values[1:])), f'{name} not consecutive')
    require([i for i, row in enumerate(rows) if row['last_sample'] == '1'] == [len(rows)-1], 'invalid last_sample')
    starts = [i for i, row in enumerate(rows) if row['marker'] == 'seg:still']
    ends = [i for i, row in enumerate(rows) if row['marker'] == 'seg_end']
    require(len(starts) == len(ends) == 1, 'expected one still start and end marker')
    start, end = starts[0], ends[0]
    require(end == start + 400, 'still segment must contain exactly 400 consecutive rows')
    segment = rows[start:end]
    require(all(row['seg'] == '0' and row['seg_name'] == 'still' and row['counted'] == '1'
                and all(row[name] == '1' for name in ('aimed', 'snap_ok', 'pip', 'pip_ran', 'zoomed'))
                and row['flash'] == row['last_sample'] == '0' for row in segment), 'invalid still row')
    require(all(row['counted'] == '0' and row['seg_name'] != 'still' for row in rows[:start] + rows[end:]), 'extra counted or still row')
    require(all(not row['marker'] for row in rows[start+1:end]), 'unexpected marker in still segment')
    times = []
    for row in segment:
        try:
            value = float(row['frame_ms'])
        except ValueError as exc:
            raise ValueError('invalid frame_ms') from exc
        require(math.isfinite(value) and value > 0, 'invalid frame_ms')
        times.append(value)
    frame = int(segment[0]['engine_frame'])
    require(frame + 319 < 2**32, 'capture frame out of range')
    records = {'R4ALIGN': [], 'R4CAP': [], 'R4DRAW': []}
    for line in lines:
        matches = list(TOKEN.finditer(line))
        require(len(matches) <= 1, 'multiple R4 records on one line')
        if matches:
            records[matches[0].group()].append(line[matches[0].start():].strip())
    require(records['R4ALIGN'] == [f'R4ALIGN start {frame}'], 'missing, extra or conflicting R4ALIGN')
    def events(pattern):
        return [m for line in lines if (m := re.search(pattern, line))]
    starts_log = events(r'immersion_replay: start (.+) csv=(.+)$')
    done = events(r'immersion_replay: done frames=([0-9]+) csv=(.+)$')
    finished = events(r'\[pip_bench\] replay finished reason=(\S+) completed=(\d+) csv_ok=(\d+) rows=(\d+) counted=(\d+) tag=(\S+) csv=(.+)$')
    bench_start = events(r'\[pip_bench\] replay started tag=(\S+) fixed_dt=(\S+) csv=(.+)$')
    require(len(starts_log) == len(done) == len(finished) == len(bench_start) == 1, 'missing, extra or malformed replay lifecycle logs')
    for token in ('immersion_replay: start', 'immersion_replay: done', '[pip_bench] replay started', '[pip_bench] replay finished'):
        require(sum(token in line for line in lines) == 1, 'extra or malformed replay lifecycle log: ' + token)
    require(not events(r'immersion_replay: error\b'), 'replay error')
    require(finished[0].group(1, 2, 3) == ('replay_done', '1', '1'), 'replay did not succeed')
    require(int(done[0][1]) == len(rows) == int(finished[0][4]) and int(finished[0][5]) == 400, 'replay summary counts mismatch')
    norm = lambda path: ntpath.normcase(ntpath.normpath(str(path)))
    require(norm(bench_start[0][3]) == norm(finished[0][7]) == norm(csv_path), 'bench CSV path mismatch')
    require(norm(starts_log[0][2]) == norm(done[0][2]), 'replay CSV path mismatch')
    require(bench_start[0][1] == finished[0][6], 'replay tag mismatch')
    markers = events(r'immersion_replay: marker (\S+) frame=([0-9]+)$')
    require(sum('immersion_replay: marker ' in line for line in lines) == 2, 'extra or malformed replay marker log')
    require([(m[1], int(m[2])) for m in markers] == [('seg:still', int(rows[start]['replay_frame'])), ('seg_end', int(rows[end]['replay_frame']))], 'replay marker logs mismatch')
    capture = None
    if mode == 'control':
        require(not records['R4CAP'] and not records['R4DRAW'], 'control has capture records')
    elif mode == 'queries':
        require(not records['R4DRAW'], 'queries has draw records')
        for record in records['R4CAP']:
            require(record.startswith('R4CAP '), 'malformed R4CAP record')
            r4_log.parse_record(record[len('R4CAP '):])
        capture = r4_log.parse_log(lines, pip_window=True)
        require(capture['qualified'] and len(capture['sessions']) == 1, 'invalid R4CAP session')
        samples = [r4_log.parse_record(line[len('R4CAP '):])[1] for line in records['R4CAP'] if line.startswith('R4CAP sample ')]
        keys = {(s['frame'], s['view']) for s in samples}
        require(len(samples) == 512 and keys == {(f, view) for f in range(frame + 64, frame + 320) for view in ('pip', 'main')}, 'R4CAP must cover 256 paired aligned frames')
    else:
        require(not records['R4CAP'], 'draw has query records')
        _, capture = r4_draw.convert(lines)
        require(all(pair['frame_id'] == frame + 64 for pair in capture['pairs']), 'R4DRAW frame mismatch')
    ordered = sorted(times)
    return {'qualified': True, 'mode': mode, 'rows': len(rows), 'counted': len(segment),
            'start_engine_frame': frame, 'start_replay_frame': int(segment[0]['replay_frame']),
            'capture_start_engine_frame': frame + 64 if mode != 'control' else None,
            'frame_ms_mean': sum(times) / len(times), 'frame_ms_p95': ordered[math.ceil(.95 * len(ordered)) - 1],
            'capture': capture}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('bench_csv', type=Path)
    parser.add_argument('--mode', required=True, choices=('control', 'queries', 'draw'))
    args = parser.parse_args(argv)
    try:
        with args.log.open(encoding='utf-8-sig', errors='replace') as stream:
            lines = stream.readlines()
        with args.bench_csv.open(encoding='utf-8-sig', newline='') as stream:
            reader = csv.DictReader(stream, strict=True)
            require(reader.fieldnames and len(reader.fieldnames) == len(set(reader.fieldnames)), 'missing or duplicate CSV header')
            rows = list(reader)
        report = validate(lines, rows, args.mode, args.bench_csv.resolve())
        print(json.dumps(report, indent=2, allow_nan=False))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}))
        return 1


if __name__ == '__main__':
    sys.exit(main())
