import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import casters
from test_r4_draw import BLOCK

CAST = '''R4CAST begin 42
R4CAST list pip 0 1 4
R4CAST draw 1 2 3 4 5 16 3 0 0 6 0
R4CAST draw 1 2 3 4 5 16 3 0 0 6 0
R4CAST draw 9 2 3 4 5 16 3 0 0 6 0
R4CAST fallback unsupported
R4CAST list pip 1 2 1
R4CAST fallback unsupported
R4CAST list pip 2 3 0
R4CAST list main 0 4 1
R4CAST draw 9 2 3 4 5 16 3 0 0 6 0
R4CAST list main 1 5 0
R4CAST list main 2 6 0
R4CAST end 42 6
'''


class CasterTests(unittest.TestCase):
    def test_counts_and_view_local_identity(self):
        result = casters.analyze((BLOCK + CAST).splitlines())
        first = result['lists'][0]
        self.assertEqual((first['eligible_draws'], first['unique_static_visual_ids'],
                          first['opaque_intersection'], first['unseen_casters']), (3, 2, 1, 1))
        self.assertEqual(result['lists'][3]['unseen_casters'], 1)
        self.assertEqual(result['totals']['fallbacks'], {'unsupported': 2})
        self.assertEqual(result['totals']['unique_static_visual_ids'], 3)

    def test_bad_blocks(self):
        cases = [
            CAST.replace('begin 42', 'begin 43'),
            CAST.replace('end 42 6', 'end 42 5'),
            CAST.replace('end 42 6', 'end 43 6'),
            CAST.replace('end 42 6', ''),
            CAST + CAST,
            CAST.replace('list pip 1 2 1', 'list main 1 2 1'),
            CAST.replace('list pip 1 2 1', 'list pip 1 1 1'),
            CAST.replace('list pip 1 2 1', 'list pip 1 0 1'),
            CAST.replace('list pip 0 1 4', 'list pip 0 1 3'),
            CAST.replace('list pip 0 1 4', 'list pip 0 1 5'),
            CAST.replace('fallback unsupported', 'fallback BAD'),
            CAST.replace('draw 1 2 3 4 5 16 3 0 0 6 0', 'draw 0 2 3 4 5 16 3 0 0 6 0'),
            CAST.replace('draw 1 2 3 4 5 16 3 0 0 6 0', 'draw 1 2 3 4 5 0 3 0 0 6 0'),
            CAST.replace('draw 1 2 3 4 5 16 3 0 0 6 0', 'draw 1 2 3 4 5 16 6 0 0 6 0'),
            CAST.replace('draw 1 2 3 4 5 16 3 0 0 6 0', 'draw 1 2 3 4 5 16 3 0 0 0 0'),
            CAST.replace('draw 1 2 3 4 5 16 3 0 0 6 0', 'draw 1 2 3 4 5 16 3 4294967296 0 6 0'),
            CAST.replace('fallback unsupported', 'error broken'),
        ]
        for case in cases:
            with self.subTest(case=case), self.assertRaises(ValueError):
                casters.analyze((BLOCK + case).splitlines())
        with self.assertRaises(ValueError):
            casters.analyze(CAST.splitlines())
        with self.assertRaises(ValueError):
            casters.analyze((BLOCK + BLOCK + CAST).splitlines())

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'game.log'
            log.write_text(BLOCK + CAST, encoding='utf-8')
            command = [sys.executable, '-B', str(Path(casters.__file__)), str(log)]
            run = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['frame'], 42)
            log.write_text(BLOCK, encoding='utf-8')
            run = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()
