import csv
from datetime import datetime, timedelta, timezone
import hashlib
import io
import json
from contextlib import redirect_stdout
from pathlib import Path
import tempfile
import unittest

import r5_pairs
from test_stationary import fixture


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def value(run_id):
    if run_id[-1] == 'r':
        return 20.0
    if run_id[-1] == 'b':
        return 11.0 + int(run_id[0])
    return 10.0


def marker_lines(run_id):
    arm = run_id[-1]
    if arm in 'ab':
        return ['R5START requested=renderer_r4',
                'R5START active=renderer_r4 d3d11 vendor=10de device=2204 size=2560x1440 feature=b100']
    return ['R5START requested=renderer_r5',
            'R5START active=renderer_r5 d3d12 11on12 vendor=10de device=2204 size=2560x1440 feature=c000',
            'R5PRESENT first d3d12',
            'R5END retired=700']


def build(root, start):
    for i, run_id in enumerate(r5_pairs.ORDER):
        folder = root / run_id
        folder.mkdir()
        lines, rows = fixture()
        for row in rows[64:320]:
            row['frame_ms'] = str(value(run_id))
        log = folder / 'game.log'
        log.write_text('\n'.join(lines + marker_lines(run_id)) + '\n', encoding='utf-8')
        csv_path = folder / 'bench.csv'
        with csv_path.open('w', newline='', encoding='utf-8') as stream:
            writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
            writer.writeheader()
            writer.writerows(rows)
        meta = {'id': run_id, 'pressure': None, 'revision': 'd' * 40, 'exe_sha256': 'e' * 64,
                **{k + '_sha256': 'f' * 64 for k in ('profile', 'save', 'imr', 'content')},
                'csv': csv_path.name, 'csv_sha256': digest(csv_path), 'log_sha256': digest(log),
                'args': r5_pairs.ARGS[run_id[-1]],
                'started': (start + timedelta(seconds=i * 2)).isoformat(),
                'ended': (start + timedelta(seconds=i * 2 + 1)).isoformat(), 'exit': 0}
        (folder / 'run.json').write_text(json.dumps(meta), encoding='utf-8')


class R5PairsTests(unittest.TestCase):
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
        lines, _ = fixture()
        return lines + marker_lines(run_id)

    def test_complete_series(self):
        report = r5_pairs.analyze(self.root)
        self.assertTrue(report['qualified'])
        self.assertEqual(report['order'], r5_pairs.ORDER)
        self.assertEqual(len(report['runs']), 15)
        self.assertNotIn('0a', report['runs'])
        self.assertNotIn('0r', report['runs'])
        self.assertEqual(len(report['blocks']), 5)
        for n, block in enumerate(report['blocks'], 1):
            self.assertEqual(block['block'], n)
            self.assertEqual(block['B-A']['mean_ms'], 1.0 + n)
            self.assertEqual(block['R-M']['mean_ms'], 9.0 - (n - 1) / 2)
            for metric in r5_pairs.METRICS:
                self.assertEqual(block['B-A'][metric], block['B-A']['mean_ms'])
                self.assertEqual(block['R-M'][metric], block['R-M']['mean_ms'])
        self.assertEqual(report['summary']['B-A']['mean_ms'], {'median': 4.0, 'min': 2.0, 'max': 6.0})
        self.assertEqual(report['summary']['R-M']['mean_ms'], {'median': 8.0, 'min': 7.0, 'max': 9.0})
        self.assertEqual(report['control'], {'runs': 10, 'median_p95_ms': 11.0, 'stretch_p95_ms': 9.9})
        self.assertEqual(report['adapter'], {'vendor': '10de', 'device': '2204', 'size': '2560x1440'})
        self.assertEqual(report['build'], {'revision': 'd' * 40, 'exe_sha256': 'e' * 64})

    def test_stats(self):
        values = [float(i + 1) for i in range(256)]
        self.assertEqual(r5_pairs.stats(values), {'mean_ms': 128.5, 'p50_ms': 128.0, 'p95_ms': 244.0, 'p99_ms': 254.0})
        for bad in (values[:255], values + [1.0], [0.0] * 256, [-1.0] * 256,
                    [float('nan')] * 256, [float('inf')] * 256, ['10'] * 256):
            with self.subTest(bad=str(bad[:3])), self.assertRaises(ValueError):
                r5_pairs.stats(list(bad))

    def test_meta_rejections(self):
        path = self.root / '1b' / 'run.json'
        original = path.read_text(encoding='utf-8')
        self.restore([path])
        for changes in ({'id': '1a'}, {'exit': 1}, {'pressure': '1'}, {'revision': 'g' * 40},
                        {'exe_sha256': '0' * 64}, {'profile_sha256': '0' * 64}, {'args': '-nodlssg'},
                        {'csv': '../bench.csv'}, {'log_sha256': '0' * 64}, {'csv_sha256': '0' * 64},
                        {'started': '2026-12-13T00:00:02Z', 'ended': '2026-12-13T00:00:01Z'},
                        {'started': '2026-12-13T00:00:03Z'}):
            with self.subTest(changes=changes):
                meta = json.loads(original)
                meta.update(changes)
                path.write_text(json.dumps(meta), encoding='utf-8')
                with self.assertRaises(ValueError):
                    r5_pairs.analyze(self.root)
        path.write_text(original, encoding='utf-8')
        with self.subTest(changes='r-args-on-b'):
            meta = json.loads(original)
            meta['args'] = r5_pairs.ARGS['r']
            path.write_text(json.dumps(meta), encoding='utf-8')
            with self.assertRaises(ValueError):
                r5_pairs.analyze(self.root)

    def test_marker_rejections(self):
        cases = {
            'duplicate-requested': lambda lines: lines + ['R5START requested=renderer_r4'],
            'missing-active': lambda lines: [l for l in lines if 'active=' not in l],
            'extra-startup': lambda lines: lines + ['R5START calibrate done'],
            'wrong-requested': lambda lines: [l.replace('requested=renderer_r4', 'requested=renderer_r5') if 'requested=' in l else l for l in lines],
            'd3d12-in-r4': lambda lines: [l.replace('renderer_r4 d3d11', 'renderer_r4 d3d12 11on12') if 'active=' in l else l for l in lines],
            'present-in-r4': lambda lines: lines + ['R5PRESENT first d3d12'],
            'retired-in-r4': lambda lines: lines + ['R5END retired=700'],
            'bad-vendor': lambda lines: [l.replace('vendor=10de', 'vendor=') if 'active=' in l else l for l in lines],
            'bad-size': lambda lines: [l.replace('size=2560x1440', 'size=2560') if 'active=' in l else l for l in lines],
            'active-first': lambda lines: [lines[-1]] + lines[:-1],
            'fallback': lambda lines: lines + ['engine R5FALLBACK to r4'],
            'error': lambda lines: lines + ['R5ERROR present failed'],
            'lower-fallback': lambda lines: lines + ['renderer fallback engaged'],
        }
        for name, mutate in cases.items():
            with self.subTest(marker=name):
                self.rewrite_log('1a', mutate(self.base_lines('1a')))
                with self.assertRaises(ValueError):
                    r5_pairs.analyze(self.root)
        r_cases = {
            'missing-present': lambda lines: [l for l in lines if 'R5PRESENT' not in l],
            'missing-retired': lambda lines: [l for l in lines if 'R5END' not in l],
            'retired-low': lambda lines: [l.replace('retired=700', 'retired=649') for l in lines],
            'duplicate-retired': lambda lines: lines + ['R5END retired=700'],
            'retired-before-present': lambda lines: [l for l in lines if 'R5PRESENT' not in l] + ['R5PRESENT first d3d12'],
            'missing-requested': lambda lines: [l for l in lines if 'requested=' not in l],
        }
        for name, mutate in r_cases.items():
            with self.subTest(marker=name):
                self.rewrite_log('1r', mutate(self.base_lines('1r')))
                with self.assertRaises(ValueError):
                    r5_pairs.analyze(self.root)

    def test_retired_boundary_and_adapter_drift(self):
        self.rewrite_log('1r', [l.replace('retired=700', 'retired=650') for l in self.base_lines('1r')])
        self.assertEqual(r5_pairs.analyze(self.root)['blocks'][0]['R-M']['mean_ms'], 9.0)
        for run_id, token in (('2b', 'vendor=10de'), ('3r', 'size=2560x1440'), ('4a', 'device=2204')):
            with self.subTest(run=run_id):
                lines = [l.replace(token, token + '0') if 'active=' in l else l for l in self.base_lines(run_id)]
                self.rewrite_log(run_id, lines)
                with self.assertRaises(ValueError):
                    r5_pairs.analyze(self.root)

    def test_csv_and_lifecycle_rejections(self):
        csv_path = self.root / '1a' / 'bench.csv'
        meta_path = self.root / '1a' / 'run.json'
        self.restore([csv_path, meta_path])
        rows = list(csv_path.read_text(encoding='utf-8').splitlines())
        rows[65] = rows[65].replace(',10.0,', ',nan,')
        csv_path.write_text('\n'.join(rows) + '\n', encoding='utf-8')
        meta = json.loads(meta_path.read_text(encoding='utf-8'))
        meta['csv_sha256'] = digest(csv_path)
        meta_path.write_text(json.dumps(meta), encoding='utf-8')
        with self.assertRaises(ValueError):
            r5_pairs.analyze(self.root)

    def test_cli(self):
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(r5_pairs.main([str(self.root)]), 0)
        self.assertIn('"qualified": true', out.getvalue())
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(r5_pairs.main([str(self.root / 'missing')]), 1)
        self.assertIn('"qualified": false', out.getvalue())


if __name__ == '__main__':
    unittest.main()
