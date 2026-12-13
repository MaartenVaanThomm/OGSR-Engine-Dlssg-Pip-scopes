import hashlib
import io
import json
from contextlib import redirect_stdout
from datetime import datetime, timedelta, timezone
from pathlib import Path
import tempfile
import unittest

import yard

FREQ = 10000000
FIRST_MS = 30.0


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def value(run_id):
    if run_id[-1] == 'r':
        return 20.0
    if run_id[-1] == 'b':
        return 11.0 + int(run_id[0])
    return 10.0


def ms_to_ticks(ms, freq=FREQ):
    return int(round(ms * freq / 1000))


def log_lines(run_id, frame_ms=None, first_ms=FIRST_MS, freq=FREQ, retired=360):
    arm = run_id[-1]
    frame_ms = value(run_id) if frame_ms is None else frame_ms
    if arm in 'ab':
        lines = ['R5START requested=renderer_r4',
                 'R5START active=renderer_r4 d3d11 vendor=10de device=2204 size=2560x1440 feature=b100']
    else:
        lines = ['R5START requested=renderer_r5',
                 'R5START active=renderer_r5 d3d12 11on12 vendor=10de device=2204 size=2560x1440 feature=c000',
                 'R5PRESENT first d3d12']
    lines.append(f'R5YARD begin api={5 if arm == "r" else 4} width=2560 height=1440 test=0 bench=1')
    lines.append(f'R5YARD clock={freq}')
    deltas = [ms_to_ticks(first_ms, freq)] + [ms_to_ticks(frame_ms, freq)] * 359
    lines.extend(f'R5YARD tick {i} {delta}' for i, delta in enumerate(deltas))
    lines.append('R5YARD end frames=360')
    if arm == 'r':
        lines.append(f'R5END retired={retired}')
    return lines


def build(root, start):
    for i, run_id in enumerate(yard.ORDER):
        folder = root / run_id
        folder.mkdir()
        log = folder / 'game.log'
        log.write_text('\n'.join(log_lines(run_id)) + '\n', encoding='utf-8')
        meta = {'id': run_id, 'revision': 'd' * 40, 'exe_sha256': 'e' * 64,
                'profile_sha256': 'f' * 64, 'log_sha256': digest(log),
                'args': yard.ARGS[run_id[-1]],
                'started': (start + timedelta(seconds=i * 2)).isoformat(),
                'ended': (start + timedelta(seconds=i * 2 + 1)).isoformat(), 'exit': 0}
        (folder / 'run.json').write_text(json.dumps(meta), encoding='utf-8')


class YardTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.start = datetime(2026, 12, 13, tzinfo=timezone.utc)
        build(self.root, self.start)

    def restore(self, paths):
        originals = {p: p.read_bytes() for p in paths}
        self.addCleanup(lambda: [p.write_bytes(b) for p, b in originals.items()])

    def rewrite_log(self, run_id, lines):
        log = self.root / run_id / 'game.log'
        meta_path = self.root / run_id / 'run.json'
        self.restore([log, meta_path])
        log.write_text('\n'.join(lines) + '\n', encoding='utf-8')
        meta = json.loads(meta_path.read_text(encoding='utf-8'))
        meta['log_sha256'] = digest(log)
        meta_path.write_text(json.dumps(meta), encoding='utf-8')
        return lines

    def base_lines(self, run_id):
        return log_lines(run_id)

    def test_complete_series(self):
        report = yard.analyze(self.root)
        self.assertTrue(report['qualified'])
        self.assertEqual(report['order'], yard.ORDER)
        self.assertEqual(report['warmups'], ['0a', '0r'])
        self.assertEqual(report['window'], {'start': 60, 'count': 300})
        self.assertEqual(len(report['runs']), 17)
        self.assertEqual(report['runs']['1a'],
                         {'mean_ms': 10.0, 'p50_ms': 10.0, 'p95_ms': 10.0, 'p99_ms': 10.0,
                          'first_frame_ms': FIRST_MS})
        self.assertEqual(report['runs']['0r']['first_frame_ms'], FIRST_MS)
        self.assertEqual(len(report['blocks']), 5)
        for n, block in enumerate(report['blocks'], 1):
            self.assertEqual(block['block'], n)
            self.assertEqual(block['B-A']['mean_ms'], 1.0 + n)
            self.assertEqual(block['R-M']['mean_ms'], 9.5 - n / 2)
            for metric in yard.METRICS:
                self.assertEqual(block['B-A'][metric], block['B-A']['mean_ms'])
                self.assertEqual(block['R-M'][metric], block['R-M']['mean_ms'])
        self.assertEqual(report['summary']['B-A']['mean_ms'], {'median': 4.0, 'min': 2.0, 'max': 6.0})
        self.assertEqual(report['summary']['R-M']['mean_ms'], {'median': 8.0, 'min': 7.0, 'max': 9.0})
        self.assertAlmostEqual(report['summary']['R-rel-pct']['mean_ms']['median'], (12.0 - 20) / 12.0 * 100)
        self.assertEqual(report['control'], {'runs': 10, 'median_p95_ms': 11.0, 'stretch_p95_ms': 9.9})
        self.assertEqual(report['adapter'], {'vendor': '10de', 'device': '2204', 'size': '2560x1440'})
        self.assertEqual(report['build'], {'revision': 'd' * 40, 'exe_sha256': 'e' * 64})
        self.assertEqual(report['identity'], {'profile_sha256': 'f' * 64})

    def test_window_and_first_frame(self):
        deltas = [(i + 1) * (FREQ // 1000) for i in range(360)]
        lines = self.base_lines('1a')
        head, tail = lines.index(next(l for l in lines if 'R5YARD tick' in l)), lines.index('R5YARD end frames=360')
        lines[head:tail] = [f'R5YARD tick {i} {delta}' for i, delta in enumerate(deltas)]
        self.rewrite_log('1a', lines)
        run = yard.analyze(self.root)['runs']['1a']
        self.assertEqual(run, {'mean_ms': 210.5, 'p50_ms': 210.0, 'p95_ms': 345.0,
                               'p99_ms': 357.0, 'first_frame_ms': 1.0})

    def test_stats(self):
        values = [float(i + 1) for i in range(300)]
        self.assertEqual(yard.stats(values), {'mean_ms': 150.5, 'p50_ms': 150.0, 'p95_ms': 285.0, 'p99_ms': 297.0})
        for bad in (values[:299], values + [1.0], [0.0] * 300, [-1.0] * 300,
                    [float('nan')] * 300, [float('inf')] * 300, ['10'] * 300):
            with self.subTest(bad=str(bad[:3])), self.assertRaises(ValueError):
                yard.stats(list(bad))

    def test_meta_rejections(self):
        path = self.root / '1b' / 'run.json'
        original = path.read_text(encoding='utf-8')
        self.restore([path])
        for changes in ({'id': '1a'}, {'exit': 1}, {'exit': '0'}, {'revision': 'g' * 40},
                        {'exe_sha256': '0' * 64}, {'profile_sha256': '0' * 64}, {'log_sha256': '0' * 64},
                        {'args': '-nodlssg'}, {'started': '2026-12-13T00:00:02Z', 'ended': '2026-12-13T00:00:01Z'},
                        {'started': '2026-12-13T00:00:03Z'}):
            with self.subTest(changes=changes):
                meta = json.loads(original)
                meta.update(changes)
                path.write_text(json.dumps(meta), encoding='utf-8')
                with self.assertRaises(ValueError):
                    yard.analyze(self.root)
        path.write_text(original, encoding='utf-8')
        with self.subTest(changes='r-args-on-b'):
            meta = json.loads(original)
            meta['args'] = yard.ARGS['r']
            path.write_text(json.dumps(meta), encoding='utf-8')
            with self.assertRaises(ValueError):
                yard.analyze(self.root)
        with self.subTest(changes='log-hash-mismatch'):
            path.write_text(original, encoding='utf-8')
            log = self.root / '1b' / 'game.log'
            self.restore([log])
            with log.open('a', encoding='utf-8') as stream:
                stream.write('R5YARD end frames=360\n')
            with self.assertRaises(ValueError):
                yard.analyze(self.root)

    def test_marker_rejections(self):
        cases = {
            'missing-requested': lambda lines: [l for l in lines if 'requested=' not in l],
            'missing-active': lambda lines: [l for l in lines if 'active=' not in l],
            'extra-startup': lambda lines: lines + ['R5START calibrate done'],
            'wrong-requested': lambda lines: [l.replace('requested=renderer_r4', 'requested=renderer_r5') if 'requested=' in l else l for l in lines],
            'd3d12-in-r4': lambda lines: [l.replace('renderer_r4 d3d11', 'renderer_r4 d3d12 11on12') if 'active=' in l else l for l in lines],
            'present-in-r4': lambda lines: lines + ['R5PRESENT first d3d12'],
            'retired-in-r4': lambda lines: lines + ['R5END retired=360'],
            'bad-vendor': lambda lines: [l.replace('vendor=10de', 'vendor=') if 'active=' in l else l for l in lines],
            'bad-size': lambda lines: [l.replace('size=2560x1440', 'size=2560') if 'active=' in l else l for l in lines],
            'active-first': lambda lines: [lines[1], lines[0]] + lines[2:],
            'fallback': lambda lines: lines + ['engine R5FALLBACK to r4'],
            'error': lambda lines: lines + ['R5ERROR present failed'],
            'lower-fallback': lambda lines: lines + ['renderer fallback engaged'],
            'missing-begin': lambda lines: [l for l in lines if 'R5YARD begin' not in l],
            'duplicate-begin': lambda lines: lines + [next(l for l in lines if 'R5YARD begin' in l)],
            'wrong-api': lambda lines: [l.replace('api=4', 'api=5') if 'R5YARD begin' in l else l for l in lines],
            'test-set': lambda lines: [l.replace('test=0', 'test=1') if 'R5YARD begin' in l else l for l in lines],
            'bench-unset': lambda lines: [l.replace('bench=1', 'bench=0') if 'R5YARD begin' in l else l for l in lines],
            'inactive': lambda lines: lines + ['R5YARD active=0 frame=100'],
            'reset': lambda lines: lines + ['R5YARD reset frame=80 size=1280x720'],
            'focus': lambda lines: lines + ['R5YARD focus left=1 paused=1 restored=1'],
            'missing-clock': lambda lines: [l for l in lines if 'R5YARD clock' not in l],
            'zero-clock': lambda lines: [l.replace('clock=10000000', 'clock=0') if 'R5YARD clock' in l else l for l in lines],
            'duplicate-clock': lambda lines: lines + ['R5YARD clock=10000000'],
            'missing-tick': lambda lines: [l for l in lines if l != 'R5YARD tick 359 100000'],
            'extra-tick': lambda lines: lines + ['R5YARD tick 360 100000'],
            'swapped-ticks': lambda lines: [l.replace('tick 1 ', 'tick X ').replace('tick 2 ', 'tick 1 ').replace('tick X ', 'tick 2 ') for l in lines],
            'zero-delta': lambda lines: ['R5YARD tick 100 0' if l == 'R5YARD tick 100 100000' else l for l in lines],
            'negative-delta': lambda lines: ['R5YARD tick 100 -5' if l == 'R5YARD tick 100 100000' else l for l in lines],
            'missing-end': lambda lines: [l for l in lines if 'R5YARD end' not in l],
            'end-frames-low': lambda lines: [l.replace('frames=360', 'frames=359') if 'R5YARD end' in l else l for l in lines],
        }
        for name, mutate in cases.items():
            with self.subTest(marker=name):
                self.rewrite_log('1a', mutate(self.base_lines('1a')))
                with self.assertRaises(ValueError):
                    yard.analyze(self.root)
        r_cases = {
            'missing-retired': lambda lines: [l for l in lines if 'R5END' not in l],
            'retired-low': lambda lines: [l.replace('retired=360', 'retired=359') for l in lines],
            'duplicate-retired': lambda lines: lines + ['R5END retired=360'],
            'missing-requested': lambda lines: [l for l in lines if 'requested=' not in l],
            'r-api-4': lambda lines: [l.replace('api=5', 'api=4') if 'R5YARD begin' in l else l for l in lines],
            'r-active-r4': lambda lines: [l.replace('active=renderer_r5 d3d12 11on12', 'active=renderer_r4 d3d11') if 'active=' in l else l for l in lines],
        }
        for name, mutate in r_cases.items():
            with self.subTest(marker=name):
                self.rewrite_log('1r', mutate(self.base_lines('1r')))
                with self.assertRaises(ValueError):
                    yard.analyze(self.root)

    def test_retired_boundary_and_adapter_drift(self):
        self.rewrite_log('1r', [l.replace('retired=360', 'retired=361') for l in self.base_lines('1r')])
        self.assertEqual(yard.analyze(self.root)['blocks'][0]['R-M']['mean_ms'], 9.0)
        for run_id, token in (('2b', 'vendor=10de'), ('3r', 'size=2560x1440'), ('4a', 'device=2204')):
            with self.subTest(run=run_id):
                lines = [l.replace(token, token + '0') if 'active=' in l else l for l in self.base_lines(run_id)]
                self.rewrite_log(run_id, lines)
                with self.assertRaises(ValueError):
                    yard.analyze(self.root)

    def test_cli(self):
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(yard.main([str(self.root)]), 0)
        self.assertIn('"qualified": true', out.getvalue())
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(yard.main([str(self.root / 'missing')]), 1)
        self.assertIn('"qualified": false', out.getvalue())


if __name__ == '__main__':
    unittest.main()