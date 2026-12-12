import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import duplicate
from test_freeze import archive
from test_issue import issue_fixture
from test_transition import row


def fixture(record='R4DUP ok 42 100 0 0'):
    return (issue_fixture() + '\n'.join([row(41, 0, 'inactive'), row(42, 1, 'tight'),
            'R4FREEZE ok 42 0 4294967293 0 0 3', record,
            'R4LENSISSUE begin 42 2 128', 'R4FREEZE ok 42 1 4294967294 0 0 12',
            'R4LENSISSUE end 42', 'R4LINK ok 42 5', row(43, 0, 'inactive')]) + '\n')


SOURCE = archive(frame=42, view=0, ordinal=4294967293, count=3)
LENS = archive(frame=42, ordinal=4294967294, count=12)
PROBES = '\n'.join(f'R4PROBE {name} 42 100 {2 if name == "ia" else 0} {3 if name == "ia" else 0}'
                   for name in duplicate.VARIANTS)
SPLIT = '\n'.join(f'R4PROBE {name} 42 100 0 0' for name in
                  ('live', 'live2', 'vs', 'ps', 'gs', 'live3', 't5', 't6', 't7', 't8', 't9', 'live4'))


class DuplicateTests(unittest.TestCase):
    def check(self, text, mode='live'):
        return duplicate.analyze(text.splitlines(), LENS, SOURCE, 2, mode)

    def test_modes(self):
        self.assertEqual(self.check(fixture())['path']['path'], 'tight')
        self.assertEqual(self.check(fixture('R4DUP ok 42 0 100 200'), 'skip')['comparisons']['different'], 100)
        self.assertEqual(self.check(fixture(PROBES), 'probe')['comparisons']['ia']['bytes'], 3)
        self.assertTrue(self.check(fixture(SPLIT), 'split')['controls_exact'])

    def test_split_controls_and_order(self):
        for name in duplicate.SPLIT_CONTROLS:
            with self.subTest(control=name):
                record = f'R4PROBE {name} 42 100 0 0'
                mismatch = SPLIT.replace(record, f'R4PROBE {name} 42 100 1 1')
                self.assertFalse(self.check(fixture(mismatch), 'split')['controls_exact'])
                with self.assertRaises(ValueError):
                    self.check(fixture(SPLIT.replace(record, f'R4PROBE {name} 42 0 0 0')), 'split')
        for bad in (SPLIT.replace('R4PROBE live2', 'R4PROBE unknown'),
                    SPLIT.replace('R4PROBE live2 42 100 0 0\n', ''),
                    SPLIT + '\nR4PROBE live4 42 100 0 0',
                    SPLIT.replace('R4PROBE ps 42 100 0 0\nR4PROBE gs 42 100 0 0',
                                  'R4PROBE gs 42 100 0 0\nR4PROBE ps 42 100 0 0')):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.check(fixture(bad), 'split')
        self.assertTrue(self.check(fixture(SPLIT.replace('R4PROBE ps 42 100 0 0',
                                                       'R4PROBE ps 42 0 1 1')), 'split')['controls_exact'])

    def test_split_rejects_missing_vs(self):
        with self.assertRaises(ValueError):
            self.check(fixture(SPLIT.replace('R4PROBE vs 42 100 0 0\n', '')), 'split')

    def test_age(self):
        names = 'live early live2 ps live3 t0 t2 live4'.split()
        rows = ['R4ABSENT t1 42', 'R4ABSENT t3 42', 'R4ABSENT t4 42']
        rows += [f'R4PROBE {name} 42 100 0 0' for name in names]
        report = self.check(fixture('\n'.join(rows)), 'age')
        self.assertEqual(report['absent'], ['t1', 't3', 't4'])
        self.assertTrue(report['controls_exact'])
        for bad in (rows[1:], rows + rows[:1], rows[:-1], [rows[0] + '0'] + rows[1:],
                    rows + ['R4ABSENT early 42'], rows + ['R4ABSENT t0 42']):
            with self.assertRaises(ValueError):
                self.check(fixture('\n'.join(bad)), 'age')

    def test_reject_invalid(self):
        good = fixture()
        for bad, mode in [
            (good.replace('42 100 0 0', '43 100 0 0'), 'live'),
            (good.replace('42 100 0 0', '42 0 0 0'), 'live'),
            (good.replace('42 100 0 0', '42 100 1 1'), 'live'),
            (good.replace('42 100 0 0', '42 1 1 1'), 'skip'),
            (good.replace('42 100 0 0', '42 0 0 0'), 'skip'),
            (good.replace('42 100 0 0', '42 0 1 9'), 'skip'),
            (good.replace('R4DUP ok', 'R4DUP error'), 'live'),
            (good + 'R4PROBE error failed\n', 'live'),
            (good.replace('R4DUP ok 42 100 0 0', 'R4DUP ok 42 100 0 0\nR4DUP ok 42 100 0 0'), 'live'),
            (good.replace('R4DUP ok 42 100 0 0\n', '') + 'R4DUP ok 42 100 0 0\n', 'live'),
            (good.replace('R4DUP ok 42 100 0 0', 'R4DUP ok 42 100 0 0 extra'), 'live'),
            (good.replace(row(42, 1, 'tight'), row(42, 0, 'inactive')), 'live'),
            (fixture(PROBES.replace('R4PROBE live 42 100 0 0', 'R4PROBE live 42 0 0 0')), 'probe'),
            (fixture(PROBES.replace('R4PROBE ia 42 100 2 3', 'R4PROBE ia 42 100 2 1')), 'probe'),
            (fixture(PROBES + '\nR4PROBE live 42 100 0 0'), 'probe'),
            (fixture(PROBES.replace('R4PROBE combined', 'R4PROBE unknown')), 'probe'),
            (fixture(PROBES), 'live'),
        ]:
            with self.subTest(bad=bad[-250:], mode=mode), self.assertRaises(ValueError):
                self.check(bad, mode)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'game.log').write_text(fixture(), encoding='utf-8')
            (root / 'lens.bin').write_bytes(LENS)
            (root / 'source.bin').write_bytes(SOURCE)
            run = subprocess.run([sys.executable, '-B', duplicate.__file__, str(root / 'game.log'),
                                  str(root / 'lens.bin'), '--source', str(root / 'source.bin'),
                                  '--lens', '2', '--mode', 'live'], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['capture']['frame'], 42)


if __name__ == '__main__':
    unittest.main()
