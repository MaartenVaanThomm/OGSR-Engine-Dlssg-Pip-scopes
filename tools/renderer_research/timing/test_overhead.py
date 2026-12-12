import csv
from datetime import datetime, timedelta, timezone
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import overhead
from test_stationary import fixture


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
            meta = {'id': run_id, 'revision': ('a' if run_id[-1] in 'ab' else 'e') * 40, 'exe_sha256': ('b' if run_id[-1] in 'ab' else 'c') * 64,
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
        self.assertEqual(report['revisions'], {'clean': 'a' * 40, 'instrumented': 'e' * 40})
        self.assertNotIn('revision', report['identity'])
        self.assertEqual(self.legacy.return_value.validate.call_count, 17)
        self.assertEqual(self.stationary.call_count, 15)
        self.assertEqual(report['summary']['B-A']['mean_ms']['median'], 0)
        self.assertEqual(report['summary']['Q-D']['p99_ms']['median'], 1)
        self.assertEqual(self.stationary.call_args_list[0].args[2], 'control')

    def test_rejections(self):
        path = self.root / '1b' / 'run.json'
        original = path.read_text(encoding='utf-8')
        for changes in ({'id': '1a'}, {'exit': True}, {'args': '-nodlssg'}, {'exe_sha256': 'c' * 64},
                        {'revision': 'f' * 40}, {'profile_sha256': 'e' * 64}, {'csv': '../bench.csv'}, {'log_sha256': '0' * 64},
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

    def test_equal_revisions_rejected(self):
        for run_id in overhead.ORDER:
            if run_id[-1] not in 'ab':
                path = self.root / run_id / 'run.json'
                meta = json.loads(path.read_text(encoding='utf-8'))
                meta['revision'] = 'a' * 40
                path.write_text(json.dumps(meta), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'revisions must differ'):
            overhead.analyze(self.root)

    def test_legacy_arms_reject_r4_and_engine_frame(self):
        for arm in 'abc':
            folder = self.root / ('1' + arm)
            meta_path = folder / 'run.json'
            original_meta = meta_path.read_text(encoding='utf-8')
            for filename, field in (('game.log', 'log_sha256'), ('bench.csv', 'csv_sha256')):
                with self.subTest(arm=arm, filename=filename):
                    path = folder / filename
                    original = path.read_text(encoding='utf-8')
                    changed = original + 'R4ALIGN start 1\n' if filename == 'game.log' else original.replace('play_frame,frame_ms', 'play_frame,frame_ms,engine_frame')
                    path.write_text(changed, encoding='utf-8')
                    meta = json.loads(original_meta)
                    meta[field] = digest(path)
                    meta_path.write_text(json.dumps(meta), encoding='utf-8')
                    with self.assertRaisesRegex(ValueError, 'unexpected'):
                        overhead.analyze(self.root)
                    path.write_text(original, encoding='utf-8')
                    meta_path.write_text(original_meta, encoding='utf-8')

    def test_real_stationary_validator_receives_logged_path(self):
        lines, rows = fixture()
        folder = self.root / '1d'
        log = folder / 'game.log'
        log.write_text('\n'.join(lines) + '\n', encoding='utf-8')
        csv_path = folder / 'bench.csv'
        with csv_path.open('w', newline='', encoding='utf-8') as stream:
            writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
            writer.writeheader()
            writer.writerows(rows)
        path = folder / 'run.json'
        meta = json.loads(path.read_text(encoding='utf-8'))
        meta.update(log_sha256=digest(log), csv_sha256=digest(csv_path))
        path.write_text(json.dumps(meta), encoding='utf-8')
        self.stationary.stop()
        real_validate = overhead.stationary.validate
        with patch.object(overhead.stationary, 'validate', side_effect=lambda lines, rows, mode, path: real_validate(lines, rows, mode, path) if mode == 'control' else None) as validator:
            overhead.analyze(self.root)
        self.assertEqual(validator.call_args_list[0].args[3], r'c:\bench.csv')

    def test_timestamps_offsets_precision_and_overlap(self):
        path = self.root / '1b' / 'run.json'
        meta = json.loads(path.read_text(encoding='utf-8'))
        meta.update(started='2026-12-12T01:00:06.0000001+01:00', ended='2026-12-12T00:00:07Z')
        path.write_text(json.dumps(meta), encoding='utf-8')
        overhead.analyze(self.root)
        meta['started'] = '2026-12-12T00:00:04.9999999Z'
        path.write_text(json.dumps(meta), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'overlap'):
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
