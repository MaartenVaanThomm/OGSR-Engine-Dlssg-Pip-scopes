import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import transition


def row(frame, zoom, path, rect='100 100 900 700', scissor=1):
    if path in ('inactive', 'unavailable'):
        return f'R4LENSTRACE {frame} {zoom} 0 {path} 0 1 0 0 0 0 0 0 0'
    return f'R4LENSTRACE {frame} {zoom} 1 {path} 1 1 1000 800 {rect} {int(scissor)}'


class TransitionTests(unittest.TestCase):
    def test_sequences(self):
        for paths in (('formula', 'tight'), ('tight', 'tight'), ('disabled', 'disabled')):
            lines = [row(1, 0, 'inactive'), row(2, 1, paths[0], scissor=paths[0] != 'disabled'),
                     row(3, 1, paths[1], scissor=paths[1] != 'disabled'), row(4, 0, 'inactive')]
            result = transition.analyze(lines)
            self.assertEqual(result['invocations'], 4)
            self.assertEqual(set(result['observed_paths']), {'inactive', *paths})

    def test_invalid(self):
        good = [row(1, 0, 'inactive'), row(2, 1, 'tight'), row(3, 0, 'inactive')]
        for lines in ([], good[1:], good[:-1], [good[0], good[1], good[1], good[2]],
                      [good[0], row(2, 1, 'tight', rect='0 0 1001 800'), good[2]],
                      [good[0], row(2, 1, 'tight', scissor=0), good[2]],
                      [good[0], good[1].replace(' 1 1 1000', ' nan 1 1000'), good[2]],
                      [good[0], good[1] + ' extra', good[2]]):
            with self.subTest(lines=lines), self.assertRaises(ValueError):
                transition.analyze(lines)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'game.log'
            log.write_text('\n'.join([row(1, 0, 'inactive'), row(2, 1, 'formula'),
                                      row(3, 1, 'tight'), row(4, 0, 'inactive')]), encoding='utf-8')
            run = subprocess.run([sys.executable, '-B', transition.__file__, str(log)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual([x['path'] for x in json.loads(run.stdout)['sequence']],
                             ['inactive', 'formula', 'tight', 'inactive'])


if __name__ == '__main__':
    unittest.main()

