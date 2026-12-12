import csv
from datetime import datetime, timedelta, timezone
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import overhead


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class OverheadTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        start = datetime(2026, 12, 12, tzinfo=timezone.utc)
        for i, run_id in enumerate(overhead.ORDER):
            folder = self.root / run_id
            folder.mkdir()
            log = folder / 'game.log'
            log.write_text('[pip_bench] replay started tag=x fixed_dt=0.01 csv=C:\\run\\bench.csv\n', encoding='utf-8')
            csv_path = folder / 'bench.csv'
            with csv_path.open('w', newline='', encoding='utf-8') as f:
                writer = csv.DictWriter(f, fieldnames=['play_frame', 'frame_ms'])
                writer.writeheader()
                writer.writerows({'play_frame': n, 'frame_ms': str('abc dqs'.replace(' ', '').index(run_id[-1]) + 10)} for n in range(314, 570))
            meta = {'id': run_id, 'revision': 'a' * 40, 'exe_sha256': ('b' if run_id[-1] in 'ab' else 'c') * 64,
                    **{k + '_sha256': 'd' * 64 for k in ('profile', 'save', 'imr', 'content')},
                    'csv': csv_path.name, 'csv_sha256': digest(csv_path), 'log_sha256': digest(log),
                    'args': '-nodlssg' + overhead.FLAGS[run_id[-1]] + overhead.TAIL,
                    'started': (start + timedelta(seconds=i * 2)).isoformat(),
                    'ended': (start + timedelta(seconds=i * 2 + 1)).isoformat(), 'exit': 0}
            (folder / 'run.json').write_text(json.dumps(meta), encoding='utf-8')
        self.legacy = patch.object(overhead.importlib, 'import_module').start()
        self.addCleanup(patch.stopall)
        self.legacy.return_value.validate.return_value = [10.0] * 256
        self.stationary = patch.object(overhead.stationary, 'validate').start()

    def test_complete(self):
        report = overhead.analyze(self.root)
        self.assertEqual(len(report['runs']), 30)
        self.assertEqual(self.legacy.return_value.validate.call_count, 17)
        self.assertEqual(self.stationary.call_count, 15)
        self.assertEqual(report['summary']['B-A']['mean_ms']['median'], 0)
        self.assertEqual(report['summary']['Q-D']['p99_ms']['median'], 1)
        self.assertEqual(self.stationary.call_args_list[0].args[2], 'control')

    def test_rejections(self):
        path = self.root / '1b' / 'run.json'
        original = path.read_text(encoding='utf-8')
        for changes in ({'id': '1a'}, {'exit': True}, {'args': '-nodlssg'}, {'exe_sha256': 'c' * 64},
                        {'profile_sha256': 'e' * 64}, {'csv': '../bench.csv'}, {'log_sha256': '0' * 64},
                        {'started': '2026-12-12T00:00:00'}, {'ended': '2026-12-12T00:00:00Z'}):
            with self.subTest(changes=changes):
                meta = json.loads(original)
                meta.update(changes)
                path.write_text(json.dumps(meta), encoding='utf-8')
                with self.assertRaises((ValueError, OSError)):
                    overhead.analyze(self.root)
        path.write_text(original, encoding='utf-8')
        (self.root / '1b' / 'game.log').write_text('tampered', encoding='utf-8')
        with self.assertRaises(ValueError):
            overhead.analyze(self.root)

    def test_validator_failure_and_invalid_samples(self):
        self.legacy.return_value.validate.return_value = [float('nan')] * 256
        with self.assertRaises(ValueError):
            overhead.analyze(self.root)
        self.legacy.return_value.validate.return_value = [10.] * 256
        self.stationary.side_effect = ValueError('bad capture')
        with self.assertRaisesRegex(ValueError, 'bad capture'):
            overhead.analyze(self.root)


if __name__ == '__main__':
    unittest.main()
