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
LEVELINV begin draw 7 100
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
LEVELINV begin cast 7 100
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
        self.assertEqual(result['dynamic_views'], {'pip': ['dynamic'], 'main': []})
        self.assertEqual(result['visual_count'], 100)
        self.assertEqual(result['shaders']['count'], 1)
        self.assertEqual(len(result['buffers_sha256']), 64)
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

    def test_shader_name_pair_and_cross_block(self):
        name = 'def_shaders\\def_vertex\\mtl\\synthetic'
        # Wrong name in both blocks: single log is internally consistent, pair must differ.
        changed = LOG.replace(name, 'bogus_shaders')
        self.assertNotEqual(changed, LOG)
        diffs = level_inventory.compare(level_inventory.analyze(LOG.splitlines()),
                                        level_inventory.analyze(changed.splitlines()))
        self.assertTrue(any('shader' in d for d in diffs), diffs)
        # Wrong name in the first (draw) block only: cross-block consistency rejects it alone.
        with self.assertRaises(ValueError):
            level_inventory.analyze(LOG.replace(name, 'bogus_shaders', 1).splitlines())
        # Missing material metadata in the cast block: rejected alone.
        with self.assertRaises(ValueError):
            level_inventory.analyze(LOG.replace(
                f'LEVELINV shader 3 {name}\nLEVELINV end cast', 'LEVELINV end cast').splitlines())

    def test_buffer_exactness_pair_and_truncated(self):
        base = level_inventory.analyze(LOG.splitlines())
        cases = [
            # Vertex count change (analogue of 65535 -> 65536 on a real vb line).
            LOG.replace('LEVELINV vb n 0 100 32', 'LEVELINV vb n 0 101 32'),
            # Same-size type substitution: c4u8 and u4 are both 4 bytes.
            LOG.replace('c4u8:nrm0', 'u4:nrm0'),
            # Same type/size, different usage.
            LOG.replace('c4u8:nrm0', 'c4u8:pos0'),
            # Index buffer size change.
            LOG.replace('LEVELINV ib n 0 10000', 'LEVELINV ib n 0 10001'),
        ]
        for changed in cases:
            with self.subTest(case=changed[:60]):
                self.assertNotEqual(changed, LOG)
                diffs = level_inventory.compare(base, level_inventory.analyze(changed.splitlines()))
                self.assertTrue(any('buffer' in d for d in diffs), diffs)
        # A truncated layout is rejected even in a single log.
        with self.assertRaises(ValueError):
            level_inventory.analyze(LOG.replace(
                'LEVELINV vb n 0 100 32 ' + LAYOUT,
                'LEVELINV vb n 0 100 32 ' + LAYOUT + ';truncated').splitlines())

    def test_visual_count_and_level_id(self):
        # Known level id must be < visual count (100 here).
        bad_level = LOG.replace('LEVELINV draw pip 0 1 ok 0 ' + OK_NO_LOD,
                                'LEVELINV draw pip 0 1 ok 0 ' + OK_NO_LOD.replace('10 2', '100 2'))
        with self.assertRaises(ValueError):
            level_inventory.analyze(bad_level.splitlines())
        # Cast begin visual count must equal draw begin visual count.
        with self.assertRaises(ValueError):
            level_inventory.analyze(LOG.replace('LEVELINV begin cast 7 100',
                                                'LEVELINV begin cast 7 99').splitlines())
        # A consistently different visual count passes alone but fails the pair.
        other = LOG.replace('LEVELINV begin draw 7 100', 'LEVELINV begin draw 7 101')
        other = other.replace('LEVELINV begin cast 7 100', 'LEVELINV begin cast 7 101')
        diffs = level_inventory.compare(level_inventory.analyze(LOG.splitlines()),
                                        level_inventory.analyze(other.splitlines()))
        self.assertTrue(any('visual count' in d for d in diffs), diffs)

    def test_pair_frame_mismatch(self):
        other = LOG
        for prefix in ('R4DRAW begin 7', 'R4DRAW end 7', 'LEVELINV begin draw 7',
                       'LEVELINV end draw 7', 'R4CAST begin 7', 'R4CAST end 7',
                       'LEVELINV begin cast 7', 'LEVELINV end cast 7'):
            other = other.replace(prefix, prefix[:-1] + '8')
        self.assertEqual(level_inventory.analyze(other.splitlines())['frame'], 8)
        diffs = level_inventory.compare(level_inventory.analyze(LOG.splitlines()),
                                        level_inventory.analyze(other.splitlines()))
        self.assertIn('frame differs', diffs)

    def test_dynamic_fallback_moved_across_views(self):
        moved = LOG.replace('R4DRAW scope pip dynamic 1\nR4DRAW fallback dynamic\n'
                            'R4DRAW scope main static 1',
                            'R4DRAW scope pip dynamic 0\nR4DRAW scope main static 1')
        moved = moved.replace('R4DRAW scope main dynamic 0',
                              'R4DRAW scope main dynamic 1\nR4DRAW fallback dynamic')
        self.assertNotEqual(moved, LOG)
        base = level_inventory.analyze(LOG.splitlines())
        other = level_inventory.analyze(moved.splitlines())
        # Aggregate counts are identical; only the per-view sequence catches the move.
        self.assertEqual(base['dynamic_fallbacks'], other['dynamic_fallbacks'])
        self.assertEqual(other['dynamic_views'], {'pip': [], 'main': ['dynamic']})
        diffs = level_inventory.compare(base, other)
        self.assertTrue(any('dynamic' in d for d in diffs), diffs)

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
