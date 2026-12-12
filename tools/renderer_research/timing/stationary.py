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
TOKEN = re.compile(r'(?<!\w)(R4ALIGN|R4CAP|R4DRAW|R4CPU|R4GAP|R4SUNGPU|R4SUN|R4CAS)(?=\s|$)')
UINT = re.compile(r'[0-9]+\Z', re.ASCII)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def uint(value, name):
    require(isinstance(value, str) and UINT.fullmatch(value) is not None, f'invalid {name}')
    result = int(value)
    require(result < 2**32, f'{name} out of range')
    return result


def stats(values):
    ordered = sorted(values)
    return {'count': len(values), 'mean_ms': sum(values) / len(values),
            'p95_ms': ordered[math.ceil(.95 * len(ordered)) - 1]}


def gap_capture(records, samples):
    names = ('light_wait_occq', 'scene_part1', 'depth_decision', 'wallmarks',
             'rain', 'sun', 'emissive', 'tail')
    expected = {(s['frame'], s['view'], s['invocation']): s for s in samples}
    require(len(records) == len(samples) == len(expected), 'invalid R4GAP record count')
    values = {view: {name: [] for name in names} for view in ('pip', 'main')}
    seen = set()
    for record in records:
        parts = record.split()
        require(len(parts) == 11 and parts[0] == 'R4GAP', 'invalid R4GAP record')
        require(UINT.fullmatch(parts[3]) is not None and int(parts[3]) < 2**64, 'invalid gap invocation')
        key = (uint(parts[1], 'gap frame'), parts[2], int(parts[3]))
        require(key in expected and key not in seen, 'unexpected or duplicate R4GAP key')
        seen.add(key)
        require(all(UINT.fullmatch(tick) is not None and int(tick) < 2**64 for tick in parts[4:]), 'invalid gap tick')
        sample = expected[key]
        boundaries = [sample['t2']] + [int(tick) for tick in parts[4:]] + [sample['t3']]
        require(all(a <= b for a, b in zip(boundaries, boundaries[1:])), 'gap ticks out of order')
        durations = [b - a for a, b in zip(boundaries, boundaries[1:])]
        require(sum(durations) == sample['t3'] - sample['t2'], 'gap durations do not add up')
        for name, duration in zip(names, durations):
            values[key[1]][name].append(duration * 1000 / sample['frequency'])
    require(seen == expected.keys(), 'missing R4GAP record')
    return {view: {name: stats(timings) for name, timings in spans.items()}
            for view, spans in values.items()}


def sun_capture(records, gpu_records, gaps, samples):
    expected = {(s['frame'], s['view'], s['invocation']): s for s in samples}
    gap_by_key = {}
    for record in gaps:
        p = record.split()
        gap_by_key[(int(p[1]), p[2], int(p[3]))] = list(map(int, p[4:]))
    views = {view: {} for view in ('pip', 'main')}
    def add(view, name, ticks, frequency):
        views[view].setdefault(name, []).append(ticks * 1000 / frequency)
    def number(value):
        require(UINT.fullmatch(value) is not None and int(value) < 2**64, 'invalid sun tick')
        return int(value)
    keys = {(s['frame'], s['view']) for s in samples}
    require(len(records) == len(keys) * 4, 'invalid R4SUN/R4CAS count')
    seen = set()
    ordered_keys = sorted(keys, key=lambda key: (key[0], 0 if key[1] == 'pip' else 1))
    previous_end = 0
    frequency = None
    for offset in range(0, len(records), 4):
        p = records[offset].split()
        require(len(p) == 14 and p[0] == 'R4SUN', 'invalid R4SUN record')
        key = (uint(p[1], 'sun frame'), p[2])
        require(key in keys and key not in seen, 'unexpected or duplicate R4SUN key')
        require(key == ordered_keys[offset // 4], 'sun CPU views out of order')
        seen.add(key)
        freq, ce, cb, cx, de, db, dx, sync, ready, fb, fe = map(number, p[3:])
        require(freq > 0 and all((ce, cb, cx, de, db, dx, sync, ready, fb, fe)), 'invalid sun frequency or zero QPC tick')
        require(frequency is None or freq == frequency, 'sun frequency changed')
        frequency = freq
        require(previous_end <= ce, 'sun CPU views overlap')
        previous_end = fe
        require(ce <= cb <= cx <= de <= db <= dx, 'sun worker ticks out of order')
        require(ce <= sync <= ready <= fb <= fe and dx <= ready, 'sun synchronization ticks out of order')
        for name, duration in (('calc_schedule', cb-ce), ('calc_duration', cx-cb),
                               ('draw_schedule', db-de), ('draw_duration', dx-db),
                               ('wait', ready-sync), ('flush', fe-fb)):
            add(key[1], name, duration, freq)
        previous_execute_end = fb
        for index in range(3):
            c = records[offset + index + 1].split()
            require(len(c) == 11 and c[0] == 'R4CAS' and c[1:3] == p[1:3] and c[3] == str(index), 'invalid R4CAS record or order')
            enqueue, begin, end, finish_begin, finish_end, execute_begin, execute_end = map(number, c[4:])
            require(all((enqueue, begin, end, finish_begin, finish_end, execute_begin, execute_end)), 'zero cascade QPC tick')
            require(db <= enqueue <= begin <= end <= dx, 'cascade worker ticks out of order')
            require(previous_execute_end <= finish_begin <= finish_end <= execute_begin <= execute_end <= fe, 'cascade flush ticks out of order')
            previous_execute_end = execute_end
            for name, duration in ((f'cascade_{index}_schedule', begin-enqueue),
                                   (f'cascade_{index}_duration', end-begin),
                                   (f'cascade_{index}_finish', finish_end-finish_begin),
                                   (f'cascade_{index}_execute', execute_end-execute_begin)):
                add(key[1], name, duration, freq)
    require(seen == keys, 'missing R4SUN record')
    require(len(gpu_records) == len(expected), 'invalid R4SUNGPU count')
    seen_gpu = set()
    for record in gpu_records:
        p = record.split()
        require(len(p) == 10 and p[0] == 'R4SUNGPU', 'invalid R4SUNGPU record')
        invocation = number(p[3])
        key = (uint(p[1], 'sun GPU frame'), p[2], invocation)
        require(key in expected and key not in seen_gpu, 'unexpected or duplicate R4SUNGPU key')
        seen_gpu.add(key)
        ticks = list(map(number, p[4:]))
        gap = gap_by_key[key]
        require(gap[4] <= ticks[0] and ticks[-1] <= gap[5] and all(a <= b for a, b in zip(ticks, ticks[1:])), 'sun GPU ticks out of order')
        durations = [ticks[2*i+1] - ticks[2*i] for i in range(3)]
        frequency = expected[key]['frequency']
        for i, duration in enumerate(durations):
            add(key[1], f'gpu_cascade_{i}', duration, frequency)
        add(key[1], 'gpu_sun_remaining', gap[5] - gap[4] - sum(durations), frequency)
    return {view: {name: stats(values) for name, values in spans.items()} for view, spans in views.items()}


def cpu_capture(records, first, detailed=False):
    require(len(records) == (1538 if detailed else 770), 'invalid R4CPU record count')
    begin = records[0].split()
    require(len(begin) == 4 and begin[:2] == ['R4CPU', 'begin'], 'invalid R4CPU begin')
    require(uint(begin[2], 'CPU first frame') == first, 'R4CPU first frame mismatch')
    def tick(value):
        require(UINT.fullmatch(value) is not None, 'invalid CPU tick')
        result = int(value)
        require(result <= 2**63 - 1, 'CPU tick out of range')
        return result
    frequency = tick(begin[3])
    require(frequency > 0, 'invalid CPU frequency')
    require(records[-1].split() == ['R4CPU', 'end', str(first + 255), '256'], 'invalid R4CPU end')
    values = {view: {} for view in ('pip', 'main')}
    present = []
    swap = []
    previous = 0
    for i in range(256):
        frame = first + i
        for j, view in enumerate(('pip', 'main')):
            index = 1 + (6*i + 2*j if detailed else 3*i + j)
            parts = records[index].split()
            require(len(parts) == 18 and parts[:4] == ['R4CPU', 'view', str(frame), view], 'invalid R4CPU view')
            require(parts[11] in ('sync', 'apply') and parts[14] in ('sync', 'apply', 'off'), 'invalid CPU mode')
            require(view != 'pip' or (parts[11] != 'apply' and parts[14] != 'apply'), 'PiP apply is invalid')
            raw = parts[4:11] + parts[12:14] + parts[15:18]
            ticks = [tick(x) for x in raw]
            if parts[14] == 'off':
                require(ticks[9:11] == [0, 0], 'disabled sun must have zero ticks')
                timeline = ticks[:9] + ticks[11:]
            else:
                timeline = ticks
            require(previous <= timeline[0] and all(a <= b for a, b in zip(timeline, timeline[1:])), 'CPU ticks out of order')
            previous = timeline[-1]
            spans = [('view', ticks[0], ticks[11]), ('static', ticks[1], ticks[2]),
                     ('dynamic', ticks[3], ticks[4]), ('light', ticks[5], ticks[6]),
                     ('rain_' + parts[11], ticks[7], ticks[8])]
            if parts[14] != 'off':
                spans.append(('sun_' + parts[14], ticks[9], ticks[10]))
            if detailed:
                detail = records[index + 1].split()
                require(len(detail) == 11 and detail[:4] == ['R4CPU', 'sun', str(frame), view], 'invalid R4CPU sun')
                require(detail[6] in ('draw', 'inline', 'none'), 'invalid sun work mode')
                calc0, calc1, work0, work1, flush0, flush1 = [tick(x) for x in detail[4:6] + detail[7:11]]
                if parts[14] != 'sync':
                    require(detail[6] == 'none' and [calc0, calc1, work0, work1, flush0, flush1] == [0] * 6, 'non-sync sun must have zero detail')
                else:
                    require(detail[6] in ('draw', 'inline'), 'sync sun requires work')
                    calc_absent = calc0 == calc1 == 0
                    order = ([ticks[9]] + ([] if calc_absent else [calc0, calc1]) +
                             [work0, work1, flush0, flush1, ticks[10]])
                    require(all(a <= b for a, b in zip(order, order[1:])), 'sun detail ticks out of order')
                    calc_duration = 0 if calc_absent else calc1 - calc0
                    work_duration = work1 - work0
                    flush_duration = flush1 - flush0
                    if not calc_absent:
                        values[view].setdefault('sun_calc_wait', []).append(calc_duration * 1000 / frequency)
                    for name, duration in (('sun_' + detail[6], work_duration),
                                           ('sun_flush', flush_duration),
                                           ('sun_unassigned', ticks[10] - ticks[9] - calc_duration - work_duration - flush_duration)):
                        values[view].setdefault(name, []).append(duration * 1000 / frequency)
            for name, start, end in spans:
                values[view].setdefault(name, []).append((end - start) * 1000 / frequency)
        if detailed:
            parts = records[1 + 6*i + 4].split()
            require(len(parts) == 5 and parts[:3] == ['R4CPU', 'swap', str(frame)], 'invalid R4CPU swap')
            start, end = map(tick, parts[3:])
            require(previous <= start <= end, 'CPU ticks out of order')
            previous = end
            swap.append((end - start) * 1000 / frequency)
        parts = records[1 + 6*i + 5 if detailed else 3 + 3*i].split()
        require(len(parts) == 5 and parts[:3] == ['R4CPU', 'present', str(frame)], 'invalid R4CPU present')
        start, end = map(tick, parts[3:])
        require(previous <= start <= end, 'CPU ticks out of order')
        previous = end
        present.append((end - start) * 1000 / frequency)
    result = {'frequency_hz': frequency,
            'views': {view: {name: stats(samples) for name, samples in spans.items()}
                      for view, spans in values.items()},
            'present_cpu': stats(present)}
    if detailed:
        result['swap_wait'] = stats(swap)
    return result


def validate(lines, rows, mode, csv_path, draw_offset=64):
    require(mode in ('control', 'queries', 'gap', 'draw', 'cpu', 'cpu-detail', 'sun'), 'invalid mode')
    require(type(draw_offset) is int and 64 <= draw_offset <= 319, 'draw offset must be an integer in 64..319')
    require(mode == 'draw' or draw_offset == 64, 'draw offset is only valid for draw mode')
    require(rows, 'empty CSV')
    required = {'seg', 'pip', 'frame_ms', 'aimed', 'counted', 'snap_ok', 'pip_ran',
                'replay_frame', 'play_frame', 'seg_name', 'marker', 'flash', 'zoomed', 'last_sample', 'engine_frame'}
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
    frame = int(segment[0]['engine_frame'])
    require(frame + 319 < 2**32, 'capture frame out of range')
    records = {'R4ALIGN': [], 'R4CAP': [], 'R4DRAW': [], 'R4CPU': [], 'R4GAP': [], 'R4SUN': [], 'R4CAS': [], 'R4SUNGPU': []}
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
    try:
        fixed_dt = float(bench_start[0][2])
    except ValueError as exc:
        raise ValueError('invalid fixed_dt') from exc
    require(fixed_dt == 0.01, 'fixed_dt must be 0.01')
    markers = events(r'immersion_replay: marker (\S+) frame=([0-9]+)$')
    require(sum('immersion_replay: marker ' in line for line in lines) == 2, 'extra or malformed replay marker log')
    require([(m[1], int(m[2])) for m in markers] == [('seg:still', int(rows[start]['replay_frame'])), ('seg_end', int(rows[end]['replay_frame']))], 'replay marker logs mismatch')
    capture = None
    if mode != 'sun':
        require(not records['R4SUN'] and not records['R4CAS'] and not records['R4SUNGPU'], 'unexpected sun records')
    if mode not in ('gap', 'sun'):
        require(not records['R4GAP'], 'unexpected R4GAP records')
    if mode not in ('cpu', 'cpu-detail'):
        require(not records['R4CPU'], 'unexpected R4CPU records')
    if mode == 'control':
        require(not records['R4CAP'] and not records['R4DRAW'], 'control has capture records')
    elif mode in ('queries', 'gap', 'sun'):
        require(not records['R4DRAW'], 'queries has draw records')
        for record in records['R4CAP']:
            require(record.startswith('R4CAP '), 'malformed R4CAP record')
            r4_log.parse_record(record[len('R4CAP '):])
        capture = r4_log.parse_log(lines, pip_window=True)
        require(capture['qualified'] and len(capture['sessions']) == 1, 'invalid R4CAP session')
        samples = [r4_log.parse_record(line[len('R4CAP '):])[1] for line in records['R4CAP'] if line.startswith('R4CAP sample ')]
        keys = {(s['frame'], s['view']) for s in samples}
        require(len(samples) == 512 and keys == {(f, view) for f in range(frame + 64, frame + 320) for view in ('pip', 'main')}, 'R4CAP must cover 256 paired aligned frames')
        if mode in ('gap', 'sun'):
            capture['gap_views'] = gap_capture(records['R4GAP'], samples)
        if mode == 'sun':
            ordered_sun = []
            for line in lines:
                match = re.search(r'(?<!\w)(R4SUN|R4CAS)(?=\s|$)', line)
                if match:
                    ordered_sun.append(line[match.start():].strip())
            capture['sun_views'] = sun_capture(ordered_sun, records['R4SUNGPU'], records['R4GAP'], samples)
    elif mode == 'draw':
        require(not records['R4CAP'], 'draw has query records')
        _, capture = r4_draw.convert(lines)
        draw_frame = int(segment[draw_offset]['engine_frame'])
        require(all(pair['frame_id'] == draw_frame for pair in capture['pairs']), 'R4DRAW frame mismatch')
    else:
        require(not records['R4CAP'] and not records['R4DRAW'], 'cpu has capture records')
        if mode == 'cpu-detail':
            for index, line in enumerate(lines):
                if re.search(r'(?<!\w)R4CPU\s+view\s', line):
                    require(index + 1 < len(lines) and re.search(r'(?<!\w)R4CPU\s+sun\s', lines[index + 1]), 'sun detail must immediately follow view')
        capture = cpu_capture(records['R4CPU'], frame + 64, detailed=mode == 'cpu-detail')
    ordered = sorted(times)
    return {'qualified': True, 'mode': mode, 'rows': len(rows), 'counted': len(segment),
            'start_engine_frame': frame, 'start_replay_frame': int(segment[0]['replay_frame']),
            'capture_start_engine_frame': (int(segment[draw_offset]['engine_frame']) if mode == 'draw'
                                           else frame + 64 if mode != 'control' else None),
            'frame_ms_mean': sum(times) / len(times), 'frame_ms_p95': ordered[math.ceil(.95 * len(ordered)) - 1],
            'matched_frame_ms': stats(times[64:320]), 'capture': capture}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('bench_csv', type=Path)
    parser.add_argument('--mode', required=True, choices=('control', 'queries', 'gap', 'draw', 'cpu', 'cpu-detail', 'sun'))
    parser.add_argument('--draw-offset', type=int, default=None, metavar='N', help='draw capture row offset from seg:still (64..319; default 64)')
    args = parser.parse_args(argv)
    try:
        require(args.draw_offset is None or args.mode == 'draw', '--draw-offset is only valid for draw mode')
        with args.log.open(encoding='utf-8-sig', errors='replace') as stream:
            lines = stream.readlines()
        with args.bench_csv.open(encoding='utf-8-sig', newline='') as stream:
            reader = csv.DictReader(stream, strict=True)
            require(reader.fieldnames and len(reader.fieldnames) == len(set(reader.fieldnames)), 'missing or duplicate CSV header')
            rows = list(reader)
        report = validate(lines, rows, args.mode, args.bench_csv.resolve(),
                          draw_offset=64 if args.draw_offset is None else args.draw_offset)
        print(json.dumps(report, indent=2, allow_nan=False))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}))
        return 1


if __name__ == '__main__':
    sys.exit(main())
