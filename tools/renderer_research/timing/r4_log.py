"""Parse provisional R4CAP v1 records from mixed game logs."""
import argparse
import json
import re
import sys
from collections import defaultdict

from reconcile import reconcile, ValidationError

FIELDS = {
    'sample': 'frame view invocation frequency t0 t1 t2 t3 t4 t5 t6 t7',
    'copies': 'frame view invocation observed skipped issued read_bytes write_bytes error independent',
    'summary': 'pending_estimate dropped invalid errors cancelled skipped',
}
EVENTS = {'enabled', 'tracy_conflict', 'no_device', 'initialize', 'cancel_error',
          'incomplete', 'marker', 'cancelled', 'begin', 'poll', 'copy_overflow_or_site',
          'skip_overflow', 'end_incomplete', 'shutdown_incomplete'}
MARKER = re.compile(r'(?<!\w)R4CAP\s+')
DECIMAL = re.compile(r'[0-9]+\Z')
HEX = re.compile(r'[0-9a-fA-F]{8}\Z')


def parse_record(text):
    parts = text.split()
    if not parts or parts[0] not in (*FIELDS, 'event'):
        raise ValueError('unknown record type')
    kind = parts[0]
    fields = {}
    for item in parts[1:]:
        if item.count('=') != 1:
            raise ValueError('expected key=value')
        name, value = item.split('=')
        if name in fields:
            raise ValueError('duplicate key ' + name)
        fields[name] = value
    if kind == 'event':
        reason = fields.get('reason')
        if reason not in EVENTS:
            raise ValueError('unknown event reason')
        expected = {'reason', 'frame', 'detail'}
        if reason == 'initialize':
            expected = {'reason', 'frame', 'hr'}
        elif reason == 'poll':
            expected.add('hr')
    else:
        expected = set(FIELDS[kind].split())
    if set(fields) != expected:
        raise ValueError('incorrect keys for ' + kind)
    for name, value in list(fields.items()):
        if name == 'view':
            if value not in ('main', 'pip'):
                raise ValueError('invalid view')
        elif name == 'independent':
            if value != 'unavailable':
                raise ValueError('invalid independent value')
        elif name == 'reason':
            pass
        elif name == 'hr':
            if not HEX.fullmatch(value):
                raise ValueError('invalid hr')
        else:
            if not DECIMAL.fullmatch(value):
                raise ValueError('invalid integer ' + name)
            fields[name] = int(value)
            bits = 32 if name in ('frame', 'detail') else 64
            if fields[name] >= 1 << bits:
                raise ValueError('integer out of range ' + name)
    if kind == 'sample' and not fields['frequency']:
        raise ValueError('zero frequency')
    if kind == 'copies' and fields['error'] > 9:
        raise ValueError('invalid copy error')
    return kind, fields


def _key(record):
    return record['frame'], record['view'], record['invocation']


def _reconcile(sample):
    key = {name: sample[name] for name in ('frame', 'view', 'invocation')}
    ticks = [sample['t' + str(i)] for i in range(8)]
    # The gap is a derived interval between adjacent named markers.
    spans = [('Gbuffer', ticks[1], ticks[2]), ('gap', ticks[2], ticks[3]),
             ('lights', ticks[3], ticks[4]), ('combine', ticks[5], ticks[6])]
    # Only the unnamed boundaries may coincide.
    if any(a > b for a, b in zip(ticks, ticks[1:])) or any(start >= end for _, start, end in spans):
        raise ValidationError('markers out of order or empty named span')
    schema = {'id': 'render', 'children': [{'id': name, 'children': []} for name, _, _ in spans]}
    root = {'id': 'render', 'key': key, 'status': 'enabled', 'start': ticks[0],
            'end': ticks[7], 'children': [dict(id=name, key=key, status='enabled',
            start=start, end=end, children=[]) for name, start, end in spans]}
    result = reconcile({'frequency_hz': sample['frequency'], 'disjoint': False,
                        'dropped_records': 0, 'expected_views': [{'key': key, 'root': schema}],
                        'observed_views': [{'key': key, 'root': root}]})['views'][0]['root']
    durations = {name: (end - start) * 1000 / sample['frequency']
                 for name, start, end in [('render', ticks[0], ticks[7]),
                 ('Gbuffer', ticks[1], ticks[2]), ('gap', ticks[2], ticks[3]),
                 ('lights', ticks[3], ticks[4]), ('combine', ticks[5], ticks[6])]}
    durations['unresolved'] = result['unresolved_ticks'] * 1000 / sample['frequency']
    return durations


def parse_log(lines, pip_window=False):
    sessions, global_diagnostics = [], []
    session = None
    for line_no, line in enumerate(lines, 1):
        match = MARKER.search(line)
        if not match:
            continue
        try:
            kind, record = parse_record(line[match.end():].strip())
        except ValueError as exc:
            (session['diagnostics'] if session else global_diagnostics).append(f'line {line_no}: {exc}')
            continue
        if kind == 'event' and record['reason'] == 'enabled':
            if session is not None:
                session['diagnostics'].append(f'line {line_no}: new enabled before summary')
            session = {'line': line_no, 'samples': {}, 'copies': {}, 'events': [],
                       'summary': None, 'diagnostics': []}
            sessions.append(session)
        elif session is None:
            global_diagnostics.append(f'line {line_no}: {kind} outside enabled session')
        elif kind == 'summary':
            session['summary'] = record
            session = None
        elif kind == 'event':
            session['events'].append(record)
        else:
            key = _key(record)
            bucket = session[kind + 's' if kind == 'sample' else 'copies']
            if key in bucket:
                session['diagnostics'].append(f'line {line_no}: duplicate {kind} {key}')
            else:
                bucket[key] = record
    reports = [_report(s, pip_window) for s in sessions]
    return {'qualified': bool(reports) and not global_diagnostics and all(s['qualified'] for s in reports),
            'diagnostics': global_diagnostics, 'sessions': reports}


def _report(session, pip_window=False):
    diagnostics = session['diagnostics'][:]
    summary = session['summary']
    if summary is None:
        diagnostics.append('missing summary; pending tail unresolved')
    else:
        for name in ('pending_estimate', 'dropped', 'invalid', 'errors', 'cancelled'):
            if summary[name]:
                diagnostics.append(f'{name}={summary[name]}: session incomplete')
    for event in session['events']:
        diagnostics.append(f"event {event['reason']} frame={event['frame']}: unresolved")
    samples, copies = session['samples'], session['copies']
    for key in sorted(samples.keys() - copies.keys()):
        diagnostics.append(f'missing copies for {key}')
    for key in sorted(copies.keys() - samples.keys()):
        diagnostics.append(f'missing sample for {key}')
    frames = defaultdict(list)
    for sample in samples.values():
        frames[sample['frame']].append(sample)
    for frame, views in frames.items():
        views.sort(key=lambda s: s['t0'])
        names = [s['view'] for s in views]
        if names not in (['main'], ['pip', 'main']):
            diagnostics.append(f'frame {frame}: expected main alone or pip then main')
        if len(views) == 2 and (views[0]['frequency'] != views[1]['frequency'] or
                                views[0]['t7'] > views[1]['t0'] or
                                views[0]['invocation'] >= views[1]['invocation']):
            diagnostics.append(f'frame {frame}: frequency, overlap or invocation order invalid')
    if pip_window and samples:
        ordered = sorted(samples.values(), key=lambda s: s['invocation'])
        ids = [s['invocation'] for s in ordered]
        if any(b != a + 1 for a, b in zip(ids, ids[1:])):
            diagnostics.append('invocation IDs are not contiguous and unique')
        if sum(s['view'] == 'main' for s in ordered) != 256:
            diagnostics.append('PiP window requires 256 main frames')
        if len(frames[ordered[0]['frame']]) != 2 or {s['view'] for s in frames[ordered[0]['frame']]} != {'pip', 'main'}:
            diagnostics.append('first recorded frame must have a PiP/main pair')
    totals = {view: {'count': 0, 'read_bytes': 0, 'write_bytes': 0,
                     'spans_ms': defaultdict(float)} for view in ('pip', 'main')}
    for key in sorted(samples.keys() & copies.keys()):
        sample, copy = samples[key], copies[key]
        if copy['error']:
            diagnostics.append(f"copy error {copy['error']} for {key}; totals invalid")
            continue
        counts = (copy['observed'], copy['issued'], copy['skipped'])
        valid_counts = ((3, 3, 0),) if key[1] == 'main' else ((1, 1, 0), (0, 0, 1))
        size = copy['read_bytes']
        if (counts not in valid_counts or size != copy['write_bytes'] or
                (copy['issued'] == 0 and size != 0) or
                (copy['issued'] > 0 and (size == 0 or size % 4 or
                 size > copy['issued'] * 16384 * 16384 * 4))):
            diagnostics.append(f'invalid successful copy record for {key}')
            continue
        try:
            durations = _reconcile(sample)
        except ValidationError as exc:
            diagnostics.append(f'{key}: {exc}')
            continue
        total = totals[key[1]]
        total['count'] += 1
        total['read_bytes'] += copy['read_bytes']
        total['write_bytes'] += copy['write_bytes']
        for name, value in durations.items():
            total['spans_ms'][name] += value
    if not samples:
        diagnostics.append('no samples')
    if summary and sum(c['skipped'] for c in copies.values()) != summary['skipped']:
        diagnostics.append('skipped total mismatch')
    return {'line': session['line'], 'qualified': not diagnostics, 'summary': summary,
            'diagnostics': diagnostics, 'views': totals}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pip-window', action='store_true', help='validate a -r4_capture_pip_window session')
    parser.add_argument('input', help='mixed game log')
    args = parser.parse_args(argv)
    try:
        with open(args.input, encoding='utf-8-sig', errors='replace') as stream:
            report = parse_log(stream, pip_window=args.pip_window)
    except OSError as exc:
        print(json.dumps({'error': str(exc)}), file=sys.stderr)
        return 1
    print(json.dumps(report, indent=2))
    return 0 if report['qualified'] else 1


if __name__ == '__main__':
    sys.exit(main())
