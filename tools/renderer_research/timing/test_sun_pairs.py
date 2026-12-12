import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch
import series
import sun_pairs


class SunPairsTests(unittest.TestCase):
    def setUp(self):
        source = Path('E:/Gry/OGSR-R4-smoke-1797084300128/sunorder-20261212160615')
        if not source.is_dir():
            self.skipTest('archived control series unavailable')
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name)
        for p in source.iterdir():
            if p.name == 'inline.ltx' or any(p.name.startswith(x + '-') or p.name == x + '.json' for x in sun_pairs.ORDER):
                shutil.copyfile(p, self.path / p.name)

    def test_control_revalidated(self):
        with patch.object(sun_pairs.stationary, 'validate', wraps=sun_pairs.stationary.validate) as validate:
            report = sun_pairs.analyze(self.path, 'control')
        self.assertEqual(len(validate.call_args_list), 10)
        self.assertEqual(len(report['blocks']), 5)
        self.assertEqual(report['runs']['1a']['matched_256']['count'], 256)

    def test_rejects_bad_inputs(self):
        for filename, text in [('1b-end.ltx', 'r_mt_sun_draw on'), ('inline.ltx', 'changed'), ('1b.json', '{}')]:
            path = self.path / filename
            original = path.read_bytes()
            path.write_text(text, encoding='utf-8')
            with self.subTest(filename=filename), self.assertRaises(ValueError):
                sun_pairs.analyze(self.path, 'control')
            path.write_bytes(original)

    def test_incomplete(self):
        (self.path / '5b.json').unlink()
        with self.assertRaises(OSError):
            sun_pairs.analyze(self.path, 'control')


if __name__ == '__main__':
    unittest.main()

class SyntheticDetailTests(unittest.TestCase):
    def test_detail_and_mode_rejection(self):
        import csv
        from datetime import datetime, timedelta, timezone
        from test_stationary import fixture, cpu_detail
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'inline.ltx').write_text('inline', encoding='utf-8')
            inline_hash = series.digest(root / 'inline.ltx')
            start = datetime(2026, 12, 12, tzinfo=timezone.utc)
            for i, run_id in enumerate(sun_pairs.ORDER):
                arm = run_id[-1]
                meta = {'revision': 'a'*40, 'exe': 'b'*64, 'save': 'c'*64, 'scenario': 'd'*64,
                        'profile': 'e'*64 if arm == 'a' else inline_hash, 'mode': run_id, 'exit': 0,
                        'command': '-nodlssg -r4_stationary -r4_cpu -r4_cpu_detail',
                        'start': (start + timedelta(seconds=i*2)).isoformat(),
                        'end': (start + timedelta(seconds=i*2+1)).isoformat()}
                (root / f'{run_id}.json').write_text(json.dumps(meta), encoding='utf-8')
                (root / f'{run_id}-end.ltx').write_text('r_mt_sun_draw ' + ('on' if arm == 'a' else 'off'), encoding='utf-8')
                lines, rows = fixture()
                lines = [line.replace('bench.csv', 'sample.bench.csv') for line in lines]
                details = cpu_detail()
                for j, line in enumerate(details):
                    if line.startswith('R4CPU view') and ' main ' in line:
                        details[j] = line.replace(' apply ', ' sync ')
                    elif line.startswith('R4CPU sun') and ' main ' in line:
                        frame = int(line.split()[2]); t = 100*(frame-1064)+25
                        details[j] = f'R4CPU sun {frame} main {t+11} {t+12} draw {t+13} {t+14} {t+16} {t+17}'
                if arm == 'b':
                    details = [line.replace(' draw ', ' inline ') for line in details]
                (root / f'{run_id}-game.log').write_text('\n'.join(lines + details), encoding='utf-8')
                with (root / f'{run_id}-sample.bench.csv').open('w', encoding='utf-8', newline='') as stream:
                    writer = csv.DictWriter(stream, fieldnames=rows[0]); writer.writeheader(); writer.writerows(rows)
            result = sun_pairs.analyze(root, 'cpu-detail')
            self.assertEqual(result['runs']['1a']['cpu']['total_sync']['mean_ms'], 16)
            self.assertEqual(result['median_differences']['cpu']['total_sync']['p95_ms'], 0)
            path = root / '1b-game.log'
            path.write_text(path.read_text(encoding='utf-8').replace(' inline ', ' draw ', 1), encoding='utf-8')
            with self.assertRaises(ValueError):
                sun_pairs.analyze(root, 'cpu-detail')

