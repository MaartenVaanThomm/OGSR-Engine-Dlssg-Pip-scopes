import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import level_inventory

# Geometry tails: level type shader set vb ib baseV startI count lod lodCount winOff winVerts winTris range
OK_NO_LOD = '10 2 3 n 0 0 50 0 12 - - - - - ok'
OK_LOD = '10 2 3 x 0 0 50 100 36 1 4 100 20 12 ok'
UNKNOWN = '- - - - - - 18 0 6 - - - - - unk'
LAYOUT = 's0:o0:f3:pos0;s0:o12:c4u8:nrm0;s0:o24:s4:tex0'
LOG = f'''R4DRAW begin 7
R4DRAW scope pip static 2
R4DRAW draw 1 9 8 7 6 0
R4DRAW fallback unsupported
R4DRAW scope pip dynamic 1
R4DRAW fallback dynamic
R4DRAW scope main static 1
R4DRAW draw 2 9 8 7 6 0
R4DRAW scope main dynamic 0
R4DRAW end 7 4
LEVELINV begin draw 7 3
LEVELINV draw pip 0 1 ok 0 {OK_NO_LOD}
LEVELINV draw pip 1 0 unsupported 0 {OK_NO_LOD}
LEVELINV draw main 0 2 ok 0 {OK_NO_LOD}
LEVELINV shader 3 def_shaders\\def_vertex\\mtl\\synthetic
LEVELINV buffers n 1 1
LEVELINV vb n 0 100 32 {LAYOUT}
LEVELINV ib n 0 10000
LEVELINV buffers x 1 1
LEVELINV vb x 0 100 32 s0:o0:f3:pos0;s0:o12:s4:tex0
LEVELINV ib x 0 10000
LEVELINV end draw 7 3
R4CAST begin 7
R4CAST list pip 0 1 3
R4CAST draw 1 2 3 4 5 32 3 50 100 36 0
R4CAST fallback accumulation
R4CAST fallback instanced
R4CAST list pip 1 2 0
R4CAST list pip 2 3 0
R4CAST list main 0 4 0
R4CAST list main 1 5 0
R4CAST list main 2 6 1
R4CAST draw 2 2 3 4 5 32 3 50 100 36 0
R4CAST end 7 4
LEVELINV begin cast 7 3
LEVELINV cast pip 0 1 0 ok 0 {OK_LOD}
LEVELINV cast pip 0 1 1 accumulation 0 {UNKNOWN}
LEVELINV cast pip 0 1 2 instanced 0 {UNKNOWN}
LEVELINV cast main 2 6 0 ok 0 {OK_LOD}
LEVELINV shader 3 def_shaders\\def_vertex\\mtl\\synthetic
LEVELINV end cast 7 4
'''


class LevelInventoryTests(unittest.TestCase):
    def test_positive_counts_hashes_and_unknown(self):
        result = level_inventory.analyze(LOG.splitlines())
        self.assertEqual(result['frame'], 7)
        self.assertEqual([v['submitted'] for v in result['views']], [2, 1])
        self.assertEqual(result['views'][0]['fallbacks'], {'unsupported': 1})
        self.assertEqual(result['dynamic_fallbacks'], {'dynamic': 1})
        first = result['cascades'][0]
        self.assertEqual(first['fallbacks'], {'accumulation': 1, 'instanced': 1})
        self.assertEqual(first['unknown'], 2)
        self.assertEqual(result['buffers'], {'n': {'vb': 1, 'ib': 1}, 'x': {'vb': 1, 'ib': 1}})

    def test_unknown_transient_offsets_do_not_change_identity(self):
        changed = LOG.replace('- - - - - - 18 0 6 - - - - - unk', '- - - - - - 999 12345 6 - - - - - unk')
        self.assertNotEqual(changed, LOG)
        self.assertEqual(level_inventory.analyze(LOG.splitlines())['cascades'],
                         level_inventory.analyze(changed.splitlines())['cascades'])

    def test_pair_positive_and_negative(self):
        self.assertEqual(level_inventory.compare(level_inventory.analyze(LOG.splitlines()),
                                                 level_inventory.analyze(LOG.splitlines())), [])
        reordered = LOG.replace('R4CAST fallback accumulation\nR4CAST fallback instanced',
                                'R4CAST fallback instanced\nR4CAST fallback accumulation')
        reordered = reordered.replace('LEVELINV cast pip 0 1 1 accumulation 0',
                                      'LEVELINV cast pip 0 1 1 instanced 0')
        reordered = reordered.replace('LEVELINV cast pip 0 1 2 instanced 0',
                                      'LEVELINV cast pip 0 1 2 accumulation 0')
        diffs = level_inventory.compare(level_inventory.analyze(LOG.splitlines()),
                                        level_inventory.analyze(reordered.splitlines()))
        self.assertTrue(any('order_sha256' in d for d in diffs), diffs)

    def test_bad_logs_rejected(self):
        truncated_cast = '\n'.join(LOG.splitlines()[:-1]) + '\n'
        cases = [
            truncated_cast,
            LOG.replace('LEVELINV end cast 7 4\n', ''),
            LOG.replace('LEVELINV draw pip 1 ', 'LEVELINV draw pip 7 '),
            LOG.replace('R4DRAW scope pip static 2', 'R4DRAW scope pip static 3'),
            LOG.replace('LEVELINV draw pip 1 0 unsupported', 'LEVELINV draw pip 1 0 instanced'),
            LOG.replace('R4CAST fallback accumulation', 'R4CAST fallback missing'),
            LOG.replace('LEVELINV cast main 2 6 0 ok 0 ' + OK_LOD,
                        'LEVELINV cast main 2 6 0 ok 0 ' + OK_LOD.replace(' x 0 0 ', ' x 9 0 ')),
            LOG.replace(OK_NO_LOD, OK_NO_LOD.replace('0 12 -', '99999 12 -'), 1),
            LOG.replace(OK_LOD, OK_LOD.replace('36 1 4', '35 1 4'), 1),
            LOG.replace(OK_LOD, OK_LOD.replace(' ok', ' bad'), 1),
            UNKNOWN.replace('- - - - - -', '- - - n 0 0'),
            LOG.replace('LEVELINV shader 3 def_shaders\\def_vertex\\mtl\\synthetic\nLEVELINV buffers n',
                        'LEVELINV buffers n'),
            LOG.replace('R4DRAW draw 1 9 8 7 6 0', 'R4DRAW draw 9 9 8 7 6 0'),
            LOG + 'LEVELINV begin draw 7 0\n',
            LOG.replace('LEVELINV vb n 0 100 32 ' + LAYOUT,
                        'LEVELINV vb n 0 100 32 s0:o0:f3:pos0;s0:o8:f3:pos0'),
            LOG.replace('LEVELINV end draw 7 3', 'LEVELINV end draw 7 2'),
            '',
        ]
        # The UNKNOWN-claims-identity case must be built as a replacement, not a bare tail.
        cases[10] = LOG.replace(UNKNOWN, UNKNOWN.replace('- - - - - -', '- - - n 0 0'))
        for case in cases:
            with self.subTest(case=case[:80]), self.assertRaises(ValueError):
                level_inventory.analyze(case.splitlines())

    def test_cli_and_pair_exit_codes(self):
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'game.log'
            other = Path(temp) / 'other.log'
            command = [sys.executable, '-B', str(Path(level_inventory.__file__))]
            log.write_text(LOG, encoding='utf-8')
            other.write_text(LOG, encoding='utf-8')
            run = subprocess.run(command + [str(log)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['frame'], 7)
            run = subprocess.run(command + [str(log), '--pair', str(other)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertTrue(json.loads(run.stdout)['match'])
            other.write_text(LOG.replace('LEVELINV draw main 0 2 ok 0 ' + OK_NO_LOD,
                                         'LEVELINV draw main 0 2 ok 0 ' + OK_NO_LOD.replace('10 2', '11 2')),
                             encoding='utf-8')
            run = subprocess.run(command + [str(log), '--pair', str(other)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1, run.stderr)
            self.assertFalse(json.loads(run.stdout)['match'])
            log.write_text(LOG.split('LEVELINV end cast')[0], encoding='utf-8')
            run = subprocess.run(command + [str(log)], capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()
