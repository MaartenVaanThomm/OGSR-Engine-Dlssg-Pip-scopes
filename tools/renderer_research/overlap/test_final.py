import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import final
import twin
from test_twin import fixture


def sample(mode='ordered'):
    base, rows = fixture()
    if mode == 'legacy':
        base = base.replace('R4ISSUE ordered', 'R4ISSUE legacy')
    return base + '\n'.join(rows) + '\nR4FINAL diff 42 2560 1440 28 1 0 0 0\n'


def bank(log):
    draws = [line.split()[2:] for line in log.splitlines() if line.startswith('R4SNAP draw ')]
    indices = [3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13]
    naive = sum(int(row[i]) != 0 for row in draws for i in indices)
    return f'R4BANK {len(draws)} 1 5 {naive}'


class FinalTests(unittest.TestCase):
    def test_valid_modes(self):
        for mode in ('legacy', 'ordered', 'compact'):
            log = sample(mode)
            if mode == 'compact':
                log += bank(log) + '\n'
            result = final.analyze(log.splitlines(), mode)
            self.assertEqual(result['mode'], mode)
            self.assertEqual(result['final']['frame'], 42)
            self.assertEqual(len(result['twins']), 14)
        self.assertEqual(twin.analyze(sample('legacy').splitlines(), 'legacy')['mode'], 'legacy')

    def test_final_rejections(self):
        log = sample()
        original = 'R4FINAL diff 42 2560 1440 28 1 0 0 0'
        for record in ('', original + '\n' + original, 'R4FINAL error readback',
                       original + ' extra', 'R4FINAL diff 43 2560 1440 28 1 0 0 0',
                       'R4FINAL diff 42 2560 1440 28 0 0 0 0',
                       'R4FINAL diff 42 2560 1440 28 1 1 0 0',
                       'R4FINAL diff 42 2560 1440 28 1 0 1 0',
                       'R4FINAL diff 42 1920 1440 28 1 0 0 0',
                       'R4FINAL diff 42 2560 1440 10 1 0 0 0',
                       'R4FINAL diff 42 2560 1440 28 -1 0 0 0'):
            with self.subTest(record=record), self.assertRaises(ValueError):
                final.analyze(log.replace(original, record).splitlines(), 'ordered')
        with self.assertRaises(ValueError):
            final.analyze(log.replace('R4TWIN diff', 'R4TWIN error', 1).splitlines(), 'ordered')
        with self.assertRaises(ValueError):
            final.analyze(log.splitlines(), 'legacy')

    def test_bank_rejections(self):
        log = sample()
        good = bank(log)
        count, sets, retained, naive = map(int, good.split()[1:])
        bad = ['', good + '\n' + good, 'R4BANK error', good + ' extra',
               f'R4BANK {count + 1} {sets} {retained} {naive}',
               f'R4BANK {count} {sets} {retained} {naive + 1}',
               f'R4BANK {count} 0 5 {naive}', f'R4BANK {count} {count + 1} 5 {naive}',
               f'R4BANK {count} 1 4 {naive}', f'R4BANK {count} 1 12 {naive}',
               f'R4BANK {count} {count} {naive} {naive}']
        for record in bad:
            with self.subTest(record=record), self.assertRaises(ValueError):
                final.analyze((log + record).splitlines(), 'compact')
        for mode in ('legacy', 'ordered'):
            with self.assertRaises(ValueError):
                final.analyze((sample(mode) + good).splitlines(), mode)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'log'
            log = sample()
            path.write_text(log + bank(log), encoding='utf-8')
            cmd = [sys.executable, '-B', final.__file__, str(path), '--mode', 'compact']
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['mode'], 'compact')
            path.write_text(log, encoding='utf-8')
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()
