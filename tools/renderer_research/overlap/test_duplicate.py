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


class DuplicateTests(unittest.TestCase):
    def check(self, text, mode='live'):
        return duplicate.analyze(text.splitlines(), LENS, SOURCE, 2, mode)

    def test_modes(self):
        self.assertEqual(self.check(fixture())['path']['path'], 'tight')
        self.assertEqual(self.check(fixture('R4DUP ok 42 0 100 200'), 'skip')['comparisons']['different'], 100)
        self.assertEqual(self.check(fixture(PROBES), 'probe')['comparisons']['ia']['bytes'], 3)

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
