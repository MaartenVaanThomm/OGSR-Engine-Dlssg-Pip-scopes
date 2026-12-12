import csv
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import series
from test_stationary import fixture, queries, cpu_detail

class SeriesTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        start = datetime(2026, 12, 12, tzinfo=timezone.utc)
        for index, run_id in enumerate(series.ORDER):
            mode = run_id[-1]
            flags = ' '.join(sorted(series.EXPECTED[mode]))
            meta = {'revision': 'a' * 40, 'mode': run_id, 'command': f'-nodlssg -r4_stationary {flags} -start test',
                    **{name: 'b' * 64 for name in ('exe', 'profile', 'save', 'scenario')},
                    'start': (start + timedelta(seconds=index * 2)).isoformat(),
                    'end': (start + timedelta(seconds=index * 2 + 1)).isoformat(), 'exit': 0}
            self.write_meta(run_id, meta)
            lines, rows = fixture()
            lines = [line.replace('bench.csv', 'sample.bench.csv') for line in lines]
            lines += queries() if mode == 'q' else cpu_detail() if mode == 'd' else []
            (self.directory / f'{run_id}-game.log').write_text('\n'.join(lines), encoding='utf-8')
            for row in rows[:400]:
                row['frame_ms'] = str({'a': 10, 'b': 12, 'q': 14, 'd': 15}[mode])
            with (self.directory / f'{run_id}-sample.bench.csv').open('w', newline='', encoding='utf-8') as stream:
                writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
                writer.writeheader()
                writer.writerows(rows)

    def write_meta(self, run_id, meta):
        (self.directory / f'{run_id}.json').write_text(json.dumps(meta), encoding='utf-8')

    def change(self, run_id, **changes):
        path = self.directory / f'{run_id}.json'
        meta = json.loads(path.read_text(encoding='utf-8'))
        meta.update(changes)
        self.write_meta(run_id, meta)

    def test_complete_series(self):
        report = series.analyze(self.directory)
        self.assertTrue(report['qualified'])
        self.assertEqual(report['runs']['1a']['matched_256']['count'], 256)
        self.assertEqual(report['runs']['1a']['full_segment']['count'], 400)
        self.assertEqual(report['blocks'][0]['matched_256']['mean_ms'], {'B-A': 2, 'Q-(A+B)/2': 3, 'D-(A+B)/2': 4})
        self.assertEqual(report['summary']['full_segment']['p95_ms']['B-A'], {'median': 2, 'min': 2, 'max': 2})

    def test_metadata_rejections(self):
        path = self.directory / '1b.json'
        original = path.read_text(encoding='utf-8')
        for changes in ({'mode': '1a'}, {'exit': True}, {'exe': 'f' * 64}, {'revision': 'bad'},
                        {'start': '2026-12-12T00:00:00+00:00'}, {'start': '2026-12-12T00:00:02'},
                        {'command': '-nodlssg -r4_stationary -r4_cpu -start test'}):
            with self.subTest(changes=changes):
                self.change('1b', **changes)
                with self.assertRaises(ValueError):
                    series.analyze(self.directory)
                path.write_text(original, encoding='utf-8')
        path.write_text(original.replace('"mode":', '"mode": "1b", "mode":'), encoding='utf-8')
        with self.assertRaises(ValueError):
            series.analyze(self.directory)

    def test_timestamp_precision_and_offsets(self):
        self.assertLess(series.timestamp('2026-12-12T01:00:00.0000001+01:00'),
                        series.timestamp('2026-12-12T00:00:00.0000002Z'))
        self.assertEqual(series.timestamp('2026-12-12T01:00:00+01:00'),
                         series.timestamp('2026-12-12T00:00:00Z'))

    def test_archives_revalidated_and_bound(self):
        log = self.directory / '1a-game.log'
        original = log.read_text(encoding='utf-8')
        for changed in (original.replace('csv=c:\\sample.bench.csv', 'csv=c:\\other.bench.csv'),
                        original.replace('R4ALIGN start 1000', 'R4ALIGN start 1001')):
            log.write_text(changed, encoding='utf-8')
            with self.assertRaises(ValueError):
                series.analyze(self.directory)
        log.write_text(original, encoding='utf-8')
        duplicate = self.directory / '1a-extra.log'
        duplicate.write_text(original, encoding='utf-8')
        with self.assertRaises(ValueError):
            series.analyze(self.directory)
        duplicate.unlink()
        (self.directory / '1a-sample.bench.csv').unlink()
        with self.assertRaises(ValueError):
            series.analyze(self.directory)

    def test_mode_validation_called(self):
        with patch.object(series.stationary, 'validate', wraps=series.stationary.validate) as validate:
            series.analyze(self.directory)
        self.assertEqual([call.args[2] for call in validate.call_args_list], [series.MODES[x[-1]] for x in series.ORDER])
        self.assertEqual(validate.call_args_list[0].args[3], r'c:\sample.bench.csv')

if __name__ == '__main__':
    unittest.main()
