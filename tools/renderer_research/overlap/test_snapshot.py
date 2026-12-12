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

    def test_opaque_geometry_identity_mappings(self):
        lines = fixture().splitlines()
        draws = [i for i, line in enumerate(lines) if 'R4DRAW draw' in line]
        # Repeated geometry and IDs span passes and both views.
        snapshot.analyze(lines)
        last = draws[-1]
        for field in ('vb', 'ib', 'layout', 'stride', 'topology', 'basev', 'starti', 'count'):
            with self.subTest(field=field, direction='forward'):
                bad = lines.copy()
                values = bad[last + 2].split()
                index = snapshot.FIELDS.index(field) + 2
                values[index] = {'stride': '8', 'topology': '2', 'basev': '1',
                                 'starti': '1', 'count': '5'}.get(field, '99')
                # Keep the modified ranges within the synthetic buffers.
                values[-2:] = ['256', '256']
                bad[last + 2] = ' '.join(values)
                with self.assertRaisesRegex(ValueError, 'identity mapping'):
                    snapshot.analyze(bad)
        for field, index in (('mesh', 3), ('pool', 5)):
            with self.subTest(field=field, direction='reverse'):
                bad = lines.copy()
                values = bad[last].split()
                # The original lines have a leading log prefix.
                values[index + 1] = '99'
                bad[last] = ' '.join(values)
                with self.assertRaisesRegex(ValueError, f'inconsistent {field} identity mapping'):
                    snapshot.analyze(bad)
        # Vertex count is not part of either key, even for the same mesh.
        good = lines.copy()
        values = good[last + 2].split()
        values[snapshot.FIELDS.index('vertexcount') + 2] = '2'
        good[last + 2] = ' '.join(values)
        snapshot.analyze(good)
        # Distinct geometry may use distinct mesh and pool IDs.
        good = lines.copy()
        parent = good[last].split()
        parent[4], parent[6] = '99', '99'
        good[last] = ' '.join(parent)
        values = good[last + 2].split()
        values[snapshot.FIELDS.index('vb') + 2] = '99'
        good[last + 2] = ' '.join(values)
        snapshot.analyze(good)
        # A new mesh range may share a pool; vertex count is not part of either key.
        good = lines.copy()
        parent = good[last].split()
        parent[4] = '99'
        good[last] = ' '.join(parent)
        values = good[last + 2].split()
        values[snapshot.FIELDS.index('count') + 2] = '5'
        values[snapshot.FIELDS.index('vertexcount') + 2] = '2'
        good[last + 2] = ' '.join(values)
        snapshot.analyze(good)

    def test_shadow_identity_namespaces_and_conflicts(self):
        lines = fixture().splitlines()
        shadow_draws = [i for i, line in enumerate(lines) if line.startswith('R4CAST draw')]
        # The same R4CAST number in each per-kind namespace can map independently.
        for i in shadow_draws:
            parent = lines[i].split()
            parent[4:7] = ['1', '1', '1']
            lines[i] = ' '.join(parent)
            snap = lines[i + 2].split()
            snap[5:8] = ['40', '50', '30']  # VB, IB, layout
            lines[i + 2] = ' '.join(snap)
        snapshot.analyze(lines)
        for parent_index, snap_index in ((4, 7), (5, 5), (6, 6)):
            with self.subTest(kind=parent_index, direction='forward'):
                bad = lines.copy()
                values = bad[shadow_draws[-1] + 2].split()
                values[snap_index] = '99'
                bad[shadow_draws[-1] + 2] = ' '.join(values)
                with self.assertRaisesRegex(ValueError, 'identity mapping'):
                    snapshot.analyze(bad)
            with self.subTest(kind=parent_index, direction='reverse'):
                bad = lines.copy()
                values = bad[shadow_draws[-1]].split()
                values[parent_index] = '2'
                bad[shadow_draws[-1]] = ' '.join(values)
                with self.assertRaisesRegex(ValueError, 'identity mapping'):
                    snapshot.analyze(bad)

    def test_block_order(self):
        good = fixture()
        cast_start = good.index('R4CAST begin')
        draw, cast = good[:cast_start], good[cast_start:]
        insert = draw.index('* R4DRAW scope main static')
        for bad in (cast + draw, draw[:insert] + cast + draw[insert:]):
            with self.subTest(prefix=bad[:100]), self.assertRaisesRegex(ValueError, 'block'):
                snapshot.analyze(bad.splitlines())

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
