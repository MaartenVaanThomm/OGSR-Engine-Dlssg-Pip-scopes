import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import snapshot
from test_r4_draw import BLOCK
from test_casters import CAST


def fixture():
    result = []
    for line in (BLOCK + CAST).splitlines():
        result.append(line)
        match = snapshot.RENDERER.search(line)
        t = line[match.start():].split() if match else []
        if len(t) < 2 or t[1] != 'draw':
            continue
        p = list(map(int, t[2:]))
        if t[0] == 'R4DRAW':
            values = [p[0], p[2], p[5], 4, 5, 3, 6, 0, 0, 7, 0, 0, 0, 8, 16, 3, 0, 0, 6, 3, 48, 12]
            names = ('W', 'V', 'P', 'Wold', 'Vold', 'Pold')
        else:
            values = [p[0], p[1], p[10], p[3], p[4], p[2], 6, 0, 0, 0, 0, 0, 0, 8, *p[5:10], 3, 48, 12]
            names = ('W', 'V', 'P')
        result.append('ordinary log message')
        result.append('R4SNAP draw ' + ' '.join(map(str, values)))
        result.extend('R4SNAP matrix ' + n + ' ' + ' '.join(['3f800000'] * 16) for n in names)
    return '\n'.join(result) + '\n'


class SnapshotTests(unittest.TestCase):
    def test_summary(self):
        result = snapshot.analyze(fixture().splitlines())
        self.assertEqual(result['frame'], 42)
        shadow = result['scopes'][4]
        self.assertEqual((shadow['snapshots'], shadow['distinct_geometry']), (3, 1))
        self.assertEqual(shadow['fallbacks'], {'unsupported': 1})
        self.assertEqual(shadow['distinct_transforms']['W'], 1)

    def test_corruption(self):
        good = fixture()
        draw = next(x for x in good.splitlines() if x.startswith('R4SNAP draw'))
        matrix = 'R4SNAP matrix W ' + ' '.join(['3f800000'] * 16)
        cases = [good.replace(draw + '\n', '', 1), good.replace(matrix, '', 1),
                 good.replace(matrix, matrix + '\n' + matrix, 1),
                 good.replace(matrix, matrix.replace('matrix W ', 'matrix V '), 1),
                 good.replace('3f800000', '7f800000', 1), good.replace('3f800000', '123', 1),
                 good.replace(draw, draw.replace('R4SNAP draw ', 'R4SNAP draw 4294967296 ', 1), 1),
                 good.replace(draw, ' '.join(draw.split()[:2] + ['999'] + draw.split()[3:]), 1),
                 good.replace(draw, ' '.join(draw.split()[:6] + ['0'] + draw.split()[7:]), 1),
                 good.replace(draw, ' '.join(draw.split()[:-2] + ['1', '12']), 1),
                 good.replace(draw, ' '.join(draw.split()[:-1] + ['1']), 1),
                 good.replace(draw, 'R4DRAW fallback broken\n' + draw, 1),
                 good + 'R4SNAP matrix W\n']
        for case in cases:
            with self.subTest(case=case[:80]), self.assertRaises(ValueError):
                snapshot.analyze(case.splitlines())

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'game.log'
            path.write_text(fixture(), encoding='utf-8')
            command = [sys.executable, '-B', snapshot.__file__, str(path)]
            run = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['frame'], 42)
            path.write_text(BLOCK + CAST, encoding='utf-8')
            run = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()

