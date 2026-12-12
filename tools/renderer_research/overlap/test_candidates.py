import unittest

import candidates
from test_issue import issue_fixture


IDENTITY = ' '.join('3f800000' if i % 5 == 0 else '00000000' for i in range(16))
BOX = '* R4BOX 1 00000000 00000000 00000000 3f800000 3f800000 3f800000'


def fixture():
    lines = []
    for line in issue_fixture().splitlines():
        if line.startswith('* R4DRAW draw'):
            lines.append(BOX)
        if line.startswith('R4SNAP matrix'):
            line = ' '.join(line.split()[:3]) + ' ' + IDENTITY
        lines.append(line)
    return lines


class CandidateTests(unittest.TestCase):
    def test_duplicate_leaf_preserves_passes_and_fallbacks(self):
        data, oracle = candidates.freeze(fixture())
        self.assertEqual(len(data['candidates']), 1)
        self.assertEqual(oracle['pip']['visible'], [1])
        static, dynamic = data['views']['pip']['scopes']
        self.assertEqual([s['snapshot']['passindex'] for s in static['slots'][:2]], [0, 1])
        self.assertEqual(static['slots'][2], {'fallback': 'unavailable'})
        self.assertEqual(dynamic['slots'], [{'fallback': 'dynamic_object'}])

    def test_geometry_independent_of_submission(self):
        lines = fixture()
        start = next(i for i, line in enumerate(lines) if 'scope main static' in line)
        i = lines.index('R4SNAP matrix V ' + IDENTITY, start)
        parts = lines[i].split()
        parts[3 + 12] = '41200000'
        lines[i] = ' '.join(parts)
        _, oracle = candidates.freeze(lines)
        self.assertEqual(oracle['main']['visible'], [])
        self.assertEqual(oracle['main']['rejected_submissions'], [1])
        self.assertEqual(oracle['pip']['visible'], [1])

    def test_reject_bad_bounds(self):
        for replacement in ['', BOX + '\n' + BOX, BOX.replace('BOX 1', 'BOX 2'),
                            BOX[:-8] + '40000000', BOX[:-8] + 'ffffffff', BOX[:-1]]:
            with self.subTest(replacement=replacement), self.assertRaises(ValueError):
                candidates.freeze('\n'.join(fixture()).replace(BOX, replacement, 1).splitlines())

    def test_inconsistent_camera_and_nonstatic_world(self):
        for name in ('W', 'V', 'P'):
            line = 'R4SNAP matrix ' + name + ' ' + IDENTITY
            lines = fixture()
            lines[lines.index(line)] = line.replace('3f800000', '40000000', 1)
            with self.assertRaises(ValueError):
                candidates.freeze(lines)

    def test_geometry_has_no_submission_bits(self):
        import struct
        data, _ = candidates.freeze(fixture())
        raw = candidates.geometry(data)
        self.assertEqual(struct.unpack_from('<4sIII', raw), (b'R5VS', 1, 42, 1))
        self.assertEqual(struct.unpack('<I6f', raw[272:]), (1, 0, 0, 0, 1, 1, 1))
        data['views']['main']['scopes'].clear()
        self.assertEqual(candidates.geometry(data), raw)

    def test_packed_geometry_cross_check(self):
        import struct
        data, oracle = candidates.freeze(fixture())
        raw = bytearray(candidates.geometry(data))
        candidates.verify_geometry(raw, 42, oracle)
        with self.assertRaises(ValueError):
            candidates.verify_geometry(raw[:-1], 42, oracle)
        struct.pack_into('<f', raw, 16 + 12 * 4, 10.0)
        with self.assertRaisesRegex(ValueError, 'pip'):
            candidates.verify_geometry(raw, 42, oracle)
