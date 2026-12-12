"""Validate the CPU frame times of an original stationary replay."""
import argparse
import csv
import json
import math
import ntpath
from pathlib import Path
import re
import sys

UINT = re.compile(r'[0-9]+\Z', re.ASCII)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def uint(value, name):
    require(isinstance(value, str) and UINT.fullmatch(value) is not None, f'invalid {name}')
    number = int(value)
    require(number < 2**32, f'{name} out of range')
    return number


def validate(log: Path, csv_path: Path) -> list[float]:
    with log.open(encoding='utf-8-sig', errors='replace') as stream:
        lines = stream.readlines()
    with csv_path.open(encoding='utf-8-sig', newline='') as stream:
        reader = csv.DictReader(stream, strict=True)
        require(reader.fieldnames and len(reader.fieldnames) == len(set(reader.fieldnames)), 'missing or duplicate CSV header')
        rows = list(reader)
    require(rows, 'empty CSV')
    required = {'seg', 'pip', 'frame_ms', 'aimed', 'counted', 'snap_ok', 'pip_ran',
                'replay_frame', 'play_frame', 'seg_name', 'marker', 'flash', 'zoomed', 'last_sample'}
    require(required <= rows[0].keys(), 'missing CSV columns')
    for i, row in enumerate(rows):
        require(required <= row.keys() and None not in row and all(v is not None for v in row.values()), f'row {i}: malformed CSV')
        for name in ('pip', 'aimed', 'counted', 'snap_ok', 'pip_ran', 'flash', 'zoomed', 'last_sample'):
            require(row[name] in ('0', '1'), f'row {i}: invalid {name}')
        uint(row['replay_frame'], 'replay_frame')
    frames = [int(row['replay_frame']) for row in rows]
    require(all(b == a + 1 for a, b in zip(frames, frames[1:])), 'replay_frame not consecutive')
    require([i for i, row in enumerate(rows) if row['last_sample'] == '1'] == [len(rows)-1], 'invalid last_sample')
    starts = [i for i, row in enumerate(rows) if row['marker'] == 'seg:still']
    ends = [i for i, row in enumerate(rows) if row['marker'] == 'seg_end']
    require(len(starts) == len(ends) == 1, 'expected one still start and end marker')
    start, end = starts[0], ends[0]
    require(end == start + 400, 'still segment must contain 400 rows')
    segment = rows[start:end]
    require([uint(row['play_frame'], 'play_frame') for row in segment] == list(range(250, 650)), 'still play frames must be 250..649')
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

    def events(pattern):
        return [m for line in lines if (m := re.search(pattern, line))]
    patterns = (r'immersion_replay: start (.+) csv=(.+)$',
                r'immersion_replay: done frames=([0-9]+) csv=(.+)$',
                r'\[pip_bench\] replay started tag=(\S+) fixed_dt=(\S+) csv=(.+)$',
                r'\[pip_bench\] replay finished reason=(\S+) completed=(\d+) csv_ok=(\d+) rows=(\d+) counted=(\d+) tag=(\S+) csv=(.+)$')
    tokens = ('immersion_replay: start', 'immersion_replay: done', '[pip_bench] replay started', '[pip_bench] replay finished')
    matches = [events(pattern) for pattern in patterns]
    require(all(len(m) == 1 for m in matches) and all(sum(token in line for line in lines) == 1 for token in tokens), 'missing, extra or malformed replay lifecycle logs')
    replay_start, done, bench_start, finished = (m[0] for m in matches)
    require(not events(r'immersion_replay: error\b'), 'replay error')
    require(finished.group(1, 2, 3) == ('replay_done', '1', '1'), 'replay did not succeed')
    require(int(done[1]) == len(rows) == int(finished[4]) and int(finished[5]) == 400, 'replay summary counts mismatch')
    norm = lambda path: ntpath.normcase(ntpath.normpath(str(path)))
    require(norm(bench_start[3]) == norm(finished[7]), 'bench CSV path mismatch')
    require(ntpath.basename(str(csv_path)) == ntpath.basename(bench_start[3]), 'bench CSV basename mismatch')
    require(norm(replay_start[2]) == norm(done[2]), 'replay CSV path mismatch')
    require(bench_start[1] == finished[6], 'replay tag mismatch')
    try:
        fixed_dt = float(bench_start[2])
    except ValueError as exc:
        raise ValueError('invalid fixed_dt') from exc
    require(fixed_dt == 0.01, 'fixed_dt must be 0.01')
    markers = events(r'immersion_replay: marker (\S+) frame=([0-9]+)$')
    require(sum('immersion_replay: marker ' in line for line in lines) == 2, 'extra or malformed replay marker log')
    require([(m[1], int(m[2])) for m in markers] == [('seg:still', int(rows[start]['replay_frame'])), ('seg_end', int(rows[end]['replay_frame']))], 'replay marker logs mismatch')
    return times[64:320]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('bench_csv', type=Path)
    args = parser.parse_args(argv)
    try:
        print(json.dumps({'qualified': True, 'frame_ms': validate(args.log, args.bench_csv)}, allow_nan=False))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}))
        return 1


if __name__ == '__main__':
    sys.exit(main())
