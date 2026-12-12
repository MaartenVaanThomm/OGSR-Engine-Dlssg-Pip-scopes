"""Correlate a pre-qualified stationary sun log with an offline ETW CSV."""
import argparse
import bisect
import csv
import json
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

FIELDS = 'qpc,pid,tid,provider,event_id,version,context,command_list,packet_type,submit_sequence,dma_buffer,queue_packet,hw_queue,progress_fence'.split(',')
TOKEN = re.compile(r'(?<!\w)(R4SUN|R4CAS)(?=\s|$)')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def uint(value):
    require(bool(re.fullmatch(r'[0-9]+', value)), 'invalid unsigned integer: ' + value)
    n = int(value)
    require(n < 2**64, 'integer out of range')
    return n


def cascades(lines, frequency):
    records = []
    for line in lines:
        m = TOKEN.search(line)
        if m:
            records.append(line[m.start():].strip().split())
    require(len(records) == 512 * 4, 'expected 512 R4SUN and 1536 R4CAS records')
    result = []
    first_frame = None
    for group in range(512):
        sun = records[group * 4]
        require(len(sun) == 14 and sun[0] == 'R4SUN', 'invalid R4SUN record/order')
        frame = uint(sun[1])
        if first_frame is None:
            first_frame = frame
        view = ('pip', 'main')[group % 2]
        require(frame == first_frame + group // 2 and sun[2] == view, 'invalid frame/view order')
        require(uint(sun[3]) == frequency and frequency > 0, 'R4SUN frequency mismatch')
        for index in range(3):
            c = records[group * 4 + index + 1]
            require(len(c) == 11 and c[:4] == ['R4CAS', sun[1], view, str(index)], 'invalid R4CAS record/order')
            ticks = list(map(uint, c[4:]))
            require(all(ticks) and ticks[3] <= ticks[4] <= ticks[5] <= ticks[6], 'invalid cascade timestamps')
            result.append((view, ticks[3], ticks[4], ticks[6]))
    require(all(result[i][3] <= result[i+1][1] for i in range(len(result)-1)), 'cascade intervals overlap or are reordered')
    return result


def read_events(stream, pid):
    reader = csv.DictReader(stream, strict=True)
    require(reader.fieldnames == FIELDS, 'unexpected CSV header')
    rows = []
    last = -1
    for row in reader:
        require(None not in row and all(v is not None for v in row.values()), 'malformed CSV row')
        qpc, event_pid, tid, event_id, version = (uint(row[k]) for k in ('qpc', 'pid', 'tid', 'event_id', 'version'))
        require(qpc >= last, 'CSV timestamps are out of order')
        last = qpc
        provider = row['provider']
        require((provider, event_id, version) in {('Direct3D11', 42, 0), ('Direct3D11', 43, 0), ('DxgKrnl', 178, 1), ('DxgKrnl', 450, 0), ('DxgKrnl', 451, 0)}, 'unexpected event')
        require(event_id == 451 or event_pid == pid, 'unexpected PID')
        required = {42: ('context', 'command_list'), 43: ('context', 'command_list'), 178: ('context', 'packet_type', 'submit_sequence', 'dma_buffer', 'queue_packet', 'progress_fence'), 450: ('dma_buffer', 'hw_queue', 'progress_fence'), 451: ('hw_queue', 'progress_fence')}[event_id]
        values = {k: uint(row[k]) for k in required}
        require(all(not row[k] for k in FIELDS[6:] if k not in required), 'unexpected event field')
        rows.append((qpc, event_pid, tid, provider, event_id, values))
    return rows


def verify(records, rows, pid):
    direct = [(i, row) for i, row in enumerate(rows) if row[3] == 'Direct3D11']
    times = [row[0] for _, row in direct]
    counts = Counter()
    used = set()
    for i, (view, begin, finish_end, execute_end) in enumerate(records):
        limit = records[i+1][1] if i+1 < len(records) else None
        candidates = []
        for j in range(bisect.bisect_left(times, begin), bisect.bisect_right(times, finish_end)):
            original, r = direct[j]
            if r[3:5] != ('Direct3D11', 42) or r[1] != pid or j + 1 >= len(direct):
                continue
            end_index, end = direct[j+1]
            if (end[3:5] == ('Direct3D11', 43) and end[1:3] == r[1:3]
                    and end[5] == r[5] and end[0] >= execute_end
                    and (limit is None or end[0] < limit)):
                candidates.append((original, end_index))
        require(len(candidates) == 1, f'cascade {i} ({view}) has {len(candidates)} matching adjacent event pairs')
        pair = candidates[0]
        require(not used.intersection(pair), 'event index reused')
        used.update(pair)
        counts[view] += 1
    require(len(records) == 1536 and counts == {'pip': 768, 'main': 768}, 'unexpected cascade counts')
    queues = defaultdict(lambda: [[], []])
    for idx, row in enumerate(rows):
        if row[3] == 'DxgKrnl' and row[4] in (450, 451):
            v = row[5]
            queues[(v['hw_queue'], v['progress_fence'])][row[4]-450].append((idx, row[0]))
    notifications = Counter(dict.fromkeys(('matched', 'missing_450', 'missing_451', 'ambiguous', 'reversed'), 0))
    for starts, ends in queues.values():
        if len(starts) > 1 or len(ends) > 1:
            notifications['ambiguous'] += 1
        elif not starts:
            notifications['missing_450'] += 1
        elif not ends:
            notifications['missing_451'] += 1
        elif starts[0][0] >= ends[0][0] or starts[0][1] > ends[0][1]:
            notifications['reversed'] += 1
        else:
            notifications['matched'] += 1
    return {'qualified': True, 'cascades_by_view': dict(counts), 'queue_fence_keys': dict(notifications)}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('events_csv', type=Path)
    parser.add_argument('pid', type=int)
    parser.add_argument('frequency_hz', type=int)
    args = parser.parse_args(argv)
    try:
        require(args.pid > 0 and args.frequency_hz > 0, 'PID and frequency must be positive')
        with args.log.open(encoding='utf-8-sig', errors='replace') as f:
            records = cascades(f, args.frequency_hz)
        with args.events_csv.open(encoding='utf-8-sig', newline='') as f:
            rows = read_events(f, args.pid)
        print(json.dumps(verify(records, rows, args.pid), indent=2))
        return 0
    except (OSError, UnicodeError, csv.Error, ValueError) as exc:
        print(json.dumps({'qualified': False, 'error': str(exc)}), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
