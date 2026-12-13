import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

import dynamic_inventory


def dig(model):
    return format(dynamic_inventory.fnv1a(model), '08x')


MODEL_A = 'actors\\alpha:1'
MODEL_B = 'actors\\beta:2'
OK_TAIL = '10 2 3 n 0 0 50 100 36 - - - - - ok'


def unk_tail(base, start, count):
    return f'- - - - - - {base} {start} {count} - - - - - unk'


DYN_DRAW_PIP0 = (f'DYNINV draw pip 0 4 0 100 0 10 3f800000 11111111 {dig(MODEL_A)} '
                 f'7 42 {MODEL_A} 1.000 2.000 3.000')
DYN_DRAW_PIP1 = ('DYNINV draw pip 1 4 0 50 5 20 00000000 unknown unknown '
                 'unknown unknown unknown -1.500 0.000 9.250')
DYN_DRAW_MAIN0 = (f'DYNINV draw main 0 2 1 60 0 30 3f000000 abcdef01 {dig(MODEL_B)} '
                  f'unknown 9 {MODEL_B} 4.000 5.000 6.000')
DYN_CAST_PIP1 = (f'DYNINV cast pip 0 1 4 0 12 0 200 3f800000 22222222 {dig(MODEL_A)} '
                 f'unknown unknown {MODEL_A} 1.000 2.000 3.000')
DYN_CAST_PIP2 = (f'DYNINV cast pip 0 2 4 0 24 0 300 3f800000 33333333 {dig(MODEL_B)} '
                 f'11 43 {MODEL_B} 7.000 8.000 9.000')
DYN_CAST_MAIN0 = (f'DYNINV cast main 2 0 4 0 18 0 500 3f800000 44444444 {dig(MODEL_A)} '
                  f'12 unknown {MODEL_A} 0.100 0.200 0.300')
DYN_CAST_MAIN1 = (f'DYNINV cast main 2 1 4 0 30 0 600 3f800000 55555555 {dig(MODEL_B)} '
                  f'13 123 {MODEL_B} -0.500 1.500 2.500')

LOG = '\n'.join([
    'R4DRAW begin 7',
    'R4DRAW scope pip static 1',
    'R4DRAW draw 1 9 8 7 6 0',
    'R4DRAW scope pip dynamic 2',
    'R4DRAW fallback dynamic',
    'R4DRAW fallback dynamic',
    'R4DRAW scope main static 1',
    'R4DRAW fallback unsupported',
    'R4DRAW scope main dynamic 1',
    'R4DRAW fallback dynamic',
    'R4DRAW end 7 5',
    'LEVELINV begin draw 7 100',
    f'LEVELINV draw pip 0 1 ok 0 {OK_TAIL}',
    f'LEVELINV draw main 0 0 unsupported 0 {OK_TAIL}',
    'LEVELINV shader 3 synthetic',
    'LEVELINV end draw 7 2',
    'DYNINV begin draw 7 3',
    DYN_DRAW_PIP0,
    DYN_DRAW_PIP1,
    DYN_DRAW_MAIN0,
    'DYNINV end draw 7 3',
    'R4CAST begin 7',
    'R4CAST list pip 0 1 4',
    'R4CAST draw 1 2 3 4 5 32 3 50 100 36 0',
    'R4CAST fallback missing',
    'R4CAST fallback missing',
    'R4CAST fallback accumulation',
    'R4CAST list pip 1 2 0',
    'R4CAST list pip 2 3 1',
    'R4CAST fallback missing',
    'R4CAST list main 0 4 0',
    'R4CAST list main 1 5 0',
    'R4CAST list main 2 6 2',
    'R4CAST fallback missing',
    'R4CAST fallback missing',
    'R4CAST end 7 7',
    'LEVELINV begin cast 7 100',
    f'LEVELINV cast pip 0 1 0 ok 0 {OK_TAIL}',
    f'LEVELINV cast pip 0 1 1 missing 0 {unk_tail(0, 200, 12)}',
    f'LEVELINV cast pip 0 1 2 missing 0 {unk_tail(0, 300, 24)}',
    f'LEVELINV cast pip 0 1 3 accumulation 0 {unk_tail(0, 0, 0)}',
    f'LEVELINV cast pip 2 3 0 missing 0 {unk_tail(5, 400, 6)}',
    f'LEVELINV cast main 2 6 0 missing 0 {unk_tail(0, 500, 18)}',
    f'LEVELINV cast main 2 6 1 missing 0 {unk_tail(0, 600, 30)}',
    'LEVELINV shader 3 synthetic',
    'LEVELINV end cast 7 7',
    'R4CASTMISS begin 7 5',
    'R4CASTMISS pip 0 1 1 1 4 44 0 200 12',
    'R4CASTMISS pip 0 1 2 9 4 44 0 300 24',
    'R4CASTMISS pip 2 3 0 8 4 44 5 400 6',
    'R4CASTMISS main 2 6 0 1 4 44 0 500 18',
    'R4CASTMISS main 2 6 1 1 4 44 0 600 30',
    'R4CASTMISS end 7 5',
    'DYNINV begin cast 7 4',
    DYN_CAST_PIP1,
    DYN_CAST_PIP2,
    DYN_CAST_MAIN0,
    DYN_CAST_MAIN1,
    'DYNINV end cast 7 4',
]) + '\n'


def analyze(text=LOG):
    return dynamic_inventory.analyze(text.splitlines())


def matrix_floats(trans=(0.0, 0.0, 0.0), changes=None):
    values = [1.0, 0.0, 0.0, 0.0,
              0.0, 1.0, 0.0, 0.0,
              0.0, 0.0, 1.0, 0.0,
              trans[0], trans[1], trans[2], 1.0]
    for index, value in (changes or {}).items():
        values[index] = value
    return values


def words_hex(floats):
    words = struct.unpack('<16I', struct.pack('<16f', *floats))
    return [format(w, '08x') for w in words], words


def xfp_hex(words):
    return format(dynamic_inventory.matrix_fingerprint(words), '08x')


# (kind, view, cascade, ordinal, translation, source row, gameplay object)
MAT_ENTRIES = [
    ('draw', 'pip', 0, 0, (1.0, 2.0, 3.0), DYN_DRAW_PIP0, 42),
    ('draw', 'pip', 0, 1, (-1.5, 0.0, 9.25), DYN_DRAW_PIP1, 43),
    ('draw', 'main', 0, 0, (4.0, 5.0, 6.0), DYN_DRAW_MAIN0, 9),
    ('cast', 'pip', 0, 1, (1.0, 2.0, 3.0), DYN_CAST_PIP1, 44),
    ('cast', 'pip', 0, 2, (7.0, 8.0, 9.0), DYN_CAST_PIP2, 43),
    ('cast', 'main', 2, 0, (0.1, 0.2, 0.3), DYN_CAST_MAIN0, 45),
    ('cast', 'main', 2, 1, (-0.5, 1.5, 2.5), DYN_CAST_MAIN1, 123),
]


def build_strict_log(known_evidence=False, mat_changes=None, drop_keys=(),
                     unknown_keys=(), extra_mat=None, lod_changes=None,
                     mat_trans=None, dyn_trans=None):
    """LOG plus aligned DYNMAT rows and matching DYNINV xfp tokens."""
    lines = LOG.splitlines()
    out = []
    mat_changes = mat_changes or {}
    lod_changes = lod_changes or {}
    mat_trans = mat_trans or {}
    dyn_trans = dyn_trans or {}
    by_row = {entry[5]: entry for entry in MAT_ENTRIES}
    for line in lines:
        entry = by_row.get(line)
        if entry is None:
            out.append(line)
            continue
        kind, view, cascade, ordinal, trans, _row, obj = entry
        key = (kind, view, cascade, ordinal)
        floats = matrix_floats(mat_trans.get(key, trans),
                               mat_changes.get(key))
        hex_words, words = words_hex(floats)
        tokens = line.split()
        xfp_index = 10 if kind == 'draw' else 11
        tokens[xfp_index] = xfp_hex(words)
        if key in lod_changes:
            lod_index = 9 if kind == 'draw' else 10
            tokens[lod_index] = lod_changes[key]
        if key in dyn_trans:
            tokens[-3:] = dyn_trans[key]
        if known_evidence:
            obj_index = 13 if kind == 'draw' else 14
            tokens[obj_index] = str(obj)
            if kind == 'draw' and (view, ordinal) == ('pip', 1):
                tokens[11] = dig(MODEL_A)
                tokens[12] = '5'
                tokens[14] = MODEL_A
            if kind == 'cast' and (view, cascade, ordinal) == ('pip', 0, 1):
                tokens[13] = '5'
            if kind == 'cast' and (view, cascade, ordinal) == ('main', 2, 0):
                tokens[14] = str(obj)
        out.append(' '.join(tokens))
        if key in drop_keys:
            continue
        if key in unknown_keys:
            payload = ['unknown']
        else:
            payload = hex_words
        if kind == 'draw':
            out.append(' '.join(['DYNMAT', 'draw', view, str(ordinal), *payload]))
        else:
            out.append(' '.join(['DYNMAT', 'cast', view, str(cascade),
                                 str(ordinal), *payload]))
    if extra_mat is not None:
        out.append(extra_mat)
    return '\n'.join(out) + '\n'


def analyze_strict(text, **kwargs):
    return dynamic_inventory.analyze(text.splitlines(), **kwargs)


class DynamicInventoryTests(unittest.TestCase):
    def test_positive_counts_unknowns_and_digests(self):
        result = analyze()
        self.assertEqual(result['frame'], 7)
        self.assertEqual(result['draw']['count'], 3)
        self.assertEqual(result['cast']['count'], 4)
        self.assertEqual(result['draw_views']['pip']['count'], 2)
        self.assertEqual(result['draw_views']['main']['count'], 1)
        self.assertEqual([c['count'] for c in result['cast_cascades']],
                         [2, 0, 0, 0, 0, 2])
        self.assertEqual(result['castmiss'], {'count': 5, 'bit1': 4, 'without_bit1': 1})
        # Literal unknowns are quantified, never guessed: pip1 draw is fully
        # unknown; cast pip1 has unknown material/object.
        self.assertEqual(result['draw']['unknowns'],
                         {'type': 0, 'xfp': 1, 'model': 1, 'material': 2, 'object': 1})
        self.assertEqual(result['cast']['unknowns']['object'], 2)
        self.assertEqual(len(result['draw']['identity_sha256']), 64)
        self.assertEqual(len(result['cast']['transform_sha256']), 64)

    def test_self_pair_matches(self):
        self.assertEqual(dynamic_inventory.compare(analyze(), analyze()), [])

    def test_transform_only_difference_is_separate_from_identity(self):
        base = analyze()
        moved = analyze(LOG.replace(DYN_CAST_MAIN1, DYN_CAST_MAIN1.replace(
            '-0.500 1.500 2.500', '-0.500 1.500 2.750')))
        self.assertEqual(base['cast']['identity_sha256'], moved['cast']['identity_sha256'])
        self.assertNotEqual(base['cast']['transform_sha256'],
                            moved['cast']['transform_sha256'])
        diffs = dynamic_inventory.compare(base, moved)
        self.assertTrue(any('transform_sha256' in d for d in diffs), diffs)
        self.assertFalse(any('identity_sha256' in d for d in diffs), diffs)

    def test_lod_bits_difference_is_transform_group(self):
        base = analyze()
        lod = analyze(LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace('3f800000', '3f800001')))
        self.assertEqual(base['draw']['identity_sha256'], lod['draw']['identity_sha256'])
        diffs = dynamic_inventory.compare(base, lod)
        self.assertTrue(any('transform_sha256' in d for d in diffs), diffs)

    def test_identity_difference_in_object_model_and_geometry(self):
        base = analyze()
        cases = [
            # Gameplay object id: integer 123 -> unknown changes identity and unknowns.
            LOG.replace(DYN_CAST_MAIN1, DYN_CAST_MAIN1.replace(' 123 ', ' unknown ')),
            # Object id integer change.
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace(' 42 ', ' 43 ')),
            # Geometry range change, kept consistent across all three streams.
            LOG.replace('0 200 12', '0 200 13').replace('12 0 200', '13 0 200'),
        ]
        for changed in cases:
            with self.subTest(case=changed[:40]):
                self.assertNotEqual(changed, LOG)
                diffs = dynamic_inventory.compare(base, analyze(changed))
                self.assertTrue(any('identity_sha256' in d for d in diffs), diffs)

    def test_truncated_model_name_uses_canonical_digest(self):
        long_name = 'a' * 63  # stored length: may be truncated, digest is canonical
        row = DYN_DRAW_MAIN0.replace(MODEL_B, long_name)
        changed = LOG.replace(DYN_DRAW_MAIN0, row)
        result = analyze(changed)
        self.assertEqual(result['draw']['count'], 3)
        # A different digest for the same truncated name changes identity.
        other = changed.replace(row, row.replace(dig(MODEL_B), '00000001'))
        diffs = dynamic_inventory.compare(result, analyze(other))
        self.assertTrue(any('identity_sha256' in d for d in diffs), diffs)

    def test_bad_logs_rejected(self):
        cases = [
            # A dynamic fallback loses its DYNINV draw record (counts adjusted).
            LOG.replace(DYN_DRAW_PIP1 + '\n', '')
             .replace('DYNINV begin draw 7 3', 'DYNINV begin draw 7 2')
             .replace('DYNINV end draw 7 3', 'DYNINV end draw 7 2'),
            # DYNINV draw ordinal points at the wrong submitted record.
            LOG.replace(DYN_DRAW_PIP1, DYN_DRAW_PIP1.replace('pip 1 ', 'pip 7 ')),
            # Duplicate DYNINV draw record.
            LOG.replace(DYN_DRAW_PIP1 + '\n', DYN_DRAW_PIP1 + '\n' + DYN_DRAW_PIP1 + '\n')
             .replace('DYNINV begin draw 7 3', 'DYNINV begin draw 7 4')
             .replace('DYNINV end draw 7 3', 'DYNINV end draw 7 4'),
            # Swapped DYNINV cast order (same set, wrong order).
            LOG.replace(DYN_CAST_PIP1 + '\n' + DYN_CAST_PIP2,
                        DYN_CAST_PIP2 + '\n' + DYN_CAST_PIP1),
            # Bit-1 missing fallback loses its DYNINV cast record.
            LOG.replace(DYN_CAST_MAIN0 + '\n', '')
             .replace('DYNINV begin cast 7 4', 'DYNINV begin cast 7 3')
             .replace('DYNINV end cast 7 4', 'DYNINV end cast 7 3'),
            # Extra DYNINV cast record for the missing row without bit 1.
            LOG.replace('DYNINV end cast 7 4',
                        'DYNINV cast pip 2 0 4 0 6 5 400 3f800000 66666666 '
                        f'{dig(MODEL_A)} 1 2 {MODEL_A} 0.000 0.000 0.000\n'
                        'DYNINV end cast 7 5')
             .replace('DYNINV begin cast 7 4', 'DYNINV begin cast 7 5'),
            # Geometry disagreement: DYNINV vs R4CASTMISS.
            LOG.replace(DYN_CAST_PIP1, DYN_CAST_PIP1.replace('12 0 200', '12 0 201')),
            # Geometry disagreement: LEVELINV cast vs R4CASTMISS.
            LOG.replace(unk_tail(0, 200, 12), unk_tail(0, 201, 12)),
            # R4CASTMISS row for a non-missing ordinal.
            LOG.replace('R4CASTMISS pip 0 1 1 1', 'R4CASTMISS pip 0 1 3 1'),
            # Cause bits outside the defined mask.
            LOG.replace('R4CASTMISS pip 0 1 1 1 4', 'R4CASTMISS pip 0 1 1 65 4'),
            # Malformed: extra token (e.g. whitespace inside a field).
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace(MODEL_A, MODEL_A + ' extra')),
            # Nonfinite translation and nonfinite LOD float bits.
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace('1.000 2.000 3.000', 'nan 2.000 3.000')),
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace('1.000 2.000 3.000', '1.000 inf 3.000')),
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace('3f800000', '7f800000')),
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace('3f800000', '3F800000')),
            # Digest does not match a short model name.
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace(dig(MODEL_A), '00000001')),
            # Unknown model with known digest, and the reverse.
            LOG.replace(DYN_DRAW_PIP1, DYN_DRAW_PIP1.replace('unknown unknown -1.500',
                                                            'unknown 11111111 -1.500')),
            LOG.replace(DYN_DRAW_MAIN0, DYN_DRAW_MAIN0.replace(
                f'unknown 9 {MODEL_B}', 'unknown 9 unknown')),
            # Zero index count and uint32 range overflow.
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace('100 0 10', '0 0 10')),
            LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace('100 0 10', '100 0 4294967295')),
            # Block count mismatch.
            LOG.replace('DYNINV end draw 7 3', 'DYNINV end draw 7 2'),
            # Truncated log.
            '\n'.join(LOG.splitlines()[:-1]) + '\n',
            # Duplicate whole DYNINV cast block.
            LOG + 'DYNINV begin cast 7 0\nDYNINV end cast 7 0\n',
            '',
        ]
        for case in cases:
            with self.subTest(case=case[:60].replace('\n', '|')), \
                    self.assertRaises(ValueError):
                analyze(case)

    def test_pair_frame_mismatch(self):
        other = LOG
        for prefix in ('R4DRAW begin 7', 'R4DRAW end 7', 'LEVELINV begin draw 7',
                       'LEVELINV end draw 7', 'DYNINV begin draw 7', 'DYNINV end draw 7',
                       'R4CAST begin 7', 'R4CAST end 7', 'LEVELINV begin cast 7',
                       'LEVELINV end cast 7', 'R4CASTMISS begin 7', 'R4CASTMISS end 7',
                       'DYNINV begin cast 7', 'DYNINV end cast 7'):
            other = other.replace(prefix, prefix[:-1] + '8')
        # LEVELINV/R4CAST blocks carry the frame in more positions than above;
        # analyze() must reject a mixed-frame log outright or report frame 8.
        try:
            other_result = analyze(other)
        except ValueError:
            return
        self.assertIn('frame differs', dynamic_inventory.compare(analyze(), other_result))

    def test_default_preserves_old_logs_without_matrices(self):
        result = analyze()
        self.assertNotIn('matrices', result)
        self.assertNotIn('matrix_tolerances', result)

    def test_require_matrices_passes_aligned_log(self):
        result = analyze_strict(build_strict_log(), require_matrices=True)
        self.assertEqual(len(result['matrices']['draw']), 3)
        self.assertEqual(len(result['matrices']['cast']), 4)
        self.assertEqual(result['matrices']['draw'][0]['words'][12],
                         struct.unpack('<I', struct.pack('<f', 1.0))[0])

    def test_require_matrices_fails_closed(self):
        key = ('cast', 'main', 2, 1)
        cases = [
            LOG,  # old log: no DYNMAT at all
            build_strict_log(drop_keys={key}),
            build_strict_log(unknown_keys={key}),
            build_strict_log(extra_mat='DYNMAT draw pip 0 ' + ' '.join(['3f800000'] * 16)),
            # Nonfinite basis word.
            build_strict_log(mat_changes={key: {0: float('inf')}}),
            # Non-affine last column.
            build_strict_log(mat_changes={key: {3: 1.0}}),
            build_strict_log(mat_changes={key: {15: 0.0}}),
            # Matrix translation disagrees with rounded DYNINV text.
            build_strict_log(mat_trans={key: (-0.5, 1.5, 2.75)}),
        ]
        for case in cases:
            with self.subTest(case=case[:60].replace('\n', '|')), \
                    self.assertRaises(ValueError):
                analyze_strict(case, require_matrices=True)
        # Fingerprint mismatch: corrupt one DYNMAT word after building.
        good = build_strict_log()
        bad = good.replace('3f800000 00000000 00000000', '3f800000 00000000 00000001', 1)
        self.assertNotEqual(bad, good)
        with self.assertRaises(ValueError):
            analyze_strict(bad, require_matrices=True)
        # Reordered DYNMAT draw rows.
        lines = build_strict_log().splitlines()
        idx = [i for i, line in enumerate(lines) if line.startswith('DYNMAT draw')]
        lines[idx[0]], lines[idx[1]] = lines[idx[1]], lines[idx[0]]
        with self.assertRaises(ValueError):
            analyze_strict('\n'.join(lines) + '\n', require_matrices=True)

    def test_matrix_tolerances_validate_shape(self):
        good = {'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 0.0}
        self.assertEqual(dynamic_inventory.validate_matrix_tolerances(good),
                         {'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 0.0})
        for bad in ({'translation_m': 0.5, 'basis_abs': 0.25},
                    {**good, 'extra': 1},
                    {**good, 'basis_abs': -1},
                    {**good, 'basis_abs': float('inf')},
                    {**good, 'basis_abs': float('nan')},
                    {**good, 'basis_abs': True},
                    {**good, 'basis_abs': '0.25'},
                    [0.5, 0.25, 0.0]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                dynamic_inventory.validate_matrix_tolerances(bad)

    def test_matrix_tolerances_require_full_evidence(self):
        tol = {'translation_m': 1.0, 'basis_abs': 1.0, 'lod_abs': 1.0}
        # Strict log still has unknown gameplay objects / model digests.
        with self.assertRaises(ValueError):
            analyze_strict(build_strict_log(), matrix_tolerances=tol)
        result = analyze_strict(build_strict_log(known_evidence=True),
                                matrix_tolerances=tol)
        self.assertEqual(result['matrix_tolerances'], tol)

    def test_matrix_tolerances_pair_within_and_beyond_bounds(self):
        tol = {'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 1e-6}
        key = ('cast', 'main', 2, 1)
        first = analyze_strict(build_strict_log(known_evidence=True),
                               matrix_tolerances=tol)
        within = analyze_strict(build_strict_log(
            known_evidence=True,
            mat_trans={key: (-0.2, 1.9, 2.5)},
            dyn_trans={key: ['-0.200', '1.900', '2.500']},
            mat_changes={key: {0: 1.25}},
            lod_changes={key: '3f800001'}), matrix_tolerances=tol)
        self.assertEqual(dynamic_inventory.compare(first, within,
                                                   matrix_tolerances=tol), [])
        # Same pair still differs under the exact default comparison.
        self.assertTrue(dynamic_inventory.compare(
            analyze_strict(build_strict_log(known_evidence=True),
                           require_matrices=True),
            analyze_strict(build_strict_log(
                known_evidence=True, mat_trans={key: (-0.2, 1.9, 2.5)},
                dyn_trans={key: ['-0.200', '1.900', '2.500']},
                mat_changes={key: {0: 1.25}},
                lod_changes={key: '3f800001'}), require_matrices=True)))
        report = dynamic_inventory.compare_matrices(first, within, tol)
        self.assertAlmostEqual(report['maxima']['translation_m'], 0.5, places=6)
        self.assertAlmostEqual(report['maxima']['basis_abs'], 0.25, places=6)
        self.assertGreater(report['maxima']['lod_abs'], 0.0)
        self.assertLessEqual(report['maxima']['lod_abs'], 1e-6)
        self.assertEqual(report['differing_entry_count'], 0)
        self.assertEqual(report['entries_with_any_difference'], 1)
        slot = [s for s in report['per_slot'] if s['slot'] == 'cast main 2'][0]
        self.assertEqual(slot['worst']['translation_m']['ordinal'], 1)
        self.assertEqual(slot['worst']['translation_m']['object'], 123)
        self.assertEqual(slot['worst_object']['basis_abs'],
                         {'ordinal': 1, 'object': 123})
        # Beyond each bound in turn.
        beyond_cases = [
            build_strict_log(known_evidence=True,
                             mat_trans={key: (0.1, 1.5, 2.5)},
                             dyn_trans={key: ['0.100', '1.500', '2.500']}),
            build_strict_log(known_evidence=True, mat_changes={key: {0: 1.5}}),
            build_strict_log(known_evidence=True, lod_changes={key: '3f801000'}),
        ]
        for case in beyond_cases:
            other = analyze_strict(case, matrix_tolerances=tol)
            diffs = dynamic_inventory.compare(first, other, matrix_tolerances=tol)
            self.assertTrue(any('exceeds tolerance' in d for d in diffs), diffs)
            rep = dynamic_inventory.compare_matrices(first, other, tol)
            self.assertGreaterEqual(rep['differing_entry_count'], 1)
        # Identity stays exact even under tolerances: object change fails.
        changed = build_strict_log(known_evidence=True).replace(' 123 ', ' 124 ')
        other = analyze_strict(changed, matrix_tolerances=tol)
        diffs = dynamic_inventory.compare(first, other, matrix_tolerances=tol)
        self.assertTrue(any('identity' in d for d in diffs), diffs)
        # Affine words stay exact: a non-affine matrix is rejected outright.
        with self.assertRaises(ValueError):
            analyze_strict(build_strict_log(known_evidence=True,
                                            mat_changes={key: {11: 1.0}}),
                           matrix_tolerances=tol)

    def test_object_tolerances_validate_shape(self):
        good = {'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 0.0}
        self.assertEqual(dynamic_inventory.validate_object_tolerances({}), {})
        self.assertEqual(
            dynamic_inventory.validate_object_tolerances({'42': good, 9: good}),
            {42: good, 9: good})
        bad_values = [
            {'translation_m': 0.5, 'basis_abs': 0.25},          # missing bound
            {**good, 'extra': 1},                               # unknown bound
            {**good, 'basis_abs': -1},
            {**good, 'basis_abs': float('inf')},
            {**good, 'basis_abs': float('nan')},
            {**good, 'basis_abs': True},                        # wrong bool
            {**good, 'basis_abs': '0.25'},
            [0.5, 0.25, 0.0],
            '42',
        ]
        for item in bad_values:
            with self.subTest(item=item), self.assertRaises(ValueError):
                dynamic_inventory.validate_object_tolerances({'42': item})
        for bad_id in ('042', '+42', '-1', '42.0', ' 42', '42 ', '', 'unknown',
                       '4294967296', '4294967295', 42.0, True, -1, 4294967296,
                       4294967295):
            with self.subTest(bad_id=bad_id), self.assertRaises(ValueError):
                dynamic_inventory.validate_object_tolerances({bad_id: good})
        # Duplicate after normalization: '42' and 42 are the same id.
        with self.assertRaises(ValueError):
            dynamic_inventory.validate_object_tolerances({'42': good, 42: good})

    def test_object_tolerances_load_rejects_bad_json(self):
        good = '{"translation_m": 0.5, "basis_abs": 0.25, "lod_abs": 0.0}'
        cases = [
            ('{}', {}),
            ('{"42": ' + good + '}', {42: {'translation_m': 0.5,
                                           'basis_abs': 0.25, 'lod_abs': 0.0}}),
            ('{"42": ' + good + ', "42": ' + good + '}', None),   # duplicate id
            ('{"42": {"translation_m": 0.5, "translation_m": 0.5, '
             '"basis_abs": 0.25, "lod_abs": 0.0}}', None),        # duplicate bound
            ('{"042": ' + good + '}', None),
            ('{"unknown": ' + good + '}', None),
            ('{"42": {"translation_m": NaN, "basis_abs": 0.25, '
             '"lod_abs": 0.0}}', None),
            ('{"42": {"translation_m": Infinity, "basis_abs": 0.25, '
             '"lod_abs": 0.0}}', None),
            ('{"42": {"translation_m": true, "basis_abs": 0.25, '
             '"lod_abs": 0.0}}', None),
            ('{"42": {"translation_m": 0.5, "basis_abs": 0.25}}', None),
            ('[42]', None),
            ('not json', None),
            ('', None),
        ]
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'objects.json'
            for text, expected in cases:
                with self.subTest(text=text[:40]):
                    path.write_text(text, encoding='utf-8')
                    if expected is None:
                        with self.assertRaises(ValueError):
                            dynamic_inventory.load_object_tolerances(path)
                    else:
                        self.assertEqual(
                            dynamic_inventory.load_object_tolerances(path),
                            expected)

    def test_object_tolerances_pair_allowed_disallowed_and_exact(self):
        tol123 = {123: {'translation_m': 0.5, 'basis_abs': 0.25,
                        'lod_abs': 1e-6}}
        key = ('cast', 'main', 2, 1)  # object 123
        first = analyze_strict(build_strict_log(known_evidence=True),
                               object_tolerances=tol123)
        self.assertEqual(first['object_tolerances'],
                         {'123': tol123[123]})
        self.assertNotIn('matrix_tolerances', first)
        within = analyze_strict(build_strict_log(
            known_evidence=True,
            mat_trans={key: (-0.2, 1.9, 2.5)},
            dyn_trans={key: ['-0.200', '1.900', '2.500']},
            mat_changes={key: {0: 1.25}},
            lod_changes={key: '3f800001'}), object_tolerances=tol123)
        self.assertEqual(dynamic_inventory.compare(
            first, within, object_tolerances=tol123), [])
        report = dynamic_inventory.compare_matrices(
            first, within, object_tolerances=tol123)
        for field in ('tolerances', 'maxima', 'differing_entry_count',
                      'entries_with_any_difference', 'affine_difference_count',
                      'exceeds_tolerances', 'misaligned', 'per_slot'):
            self.assertIn(field, report)
        self.assertEqual(report['tolerances'], {'123': tol123[123]})
        self.assertEqual(report['object_tolerances'], {'123': tol123[123]})
        self.assertEqual(report['differing_entry_count'], 0)
        self.assertEqual(report['entries_with_any_difference'], 1)
        self.assertEqual(report['violations'], [])
        self.assertEqual(report['violations_by_object'], [])
        self.assertAlmostEqual(report['maxima']['translation_m'], 0.5, places=6)
        # Beyond the listed object's own bound: recorded by object.
        beyond = analyze_strict(build_strict_log(
            known_evidence=True,
            mat_trans={key: (0.1, 1.5, 2.5)},
            dyn_trans={key: ['0.100', '1.500', '2.500']}),
            object_tolerances=tol123)
        diffs = dynamic_inventory.compare(first, beyond,
                                          object_tolerances=tol123)
        self.assertTrue(any('object 123' in d and 'exceeds tolerance' in d
                            for d in diffs), diffs)
        report = dynamic_inventory.compare_matrices(
            first, beyond, object_tolerances=tol123)
        self.assertEqual(report['differing_entry_count'], 1)
        self.assertEqual(len(report['violations_by_object']), 1)
        by_object = report['violations_by_object'][0]
        self.assertEqual(by_object['object'], 123)
        self.assertEqual(by_object['count'], 1)
        self.assertAlmostEqual(by_object['maxima']['translation_m'], 0.6,
                               places=6)
        self.assertEqual(by_object['entries'][0]['ordinal'], 1)
        # A disallowed object (object 9, draw main 0) drifting by the same
        # amount fails bit-exact even though 123 is allowed to drift.
        key9 = ('draw', 'main', 0, 0)
        drift9 = analyze_strict(build_strict_log(
            known_evidence=True,
            mat_trans={key9: (4.3, 5.0, 6.0)},
            dyn_trans={key9: ['4.300', '5.000', '6.000']},
            lod_changes={key9: '3f000001'}), object_tolerances=tol123)
        diffs = dynamic_inventory.compare(first, drift9,
                                          object_tolerances=tol123)
        self.assertTrue(any('object 9' in d and 'bit-exact' in d
                            for d in diffs), diffs)
        report = dynamic_inventory.compare_matrices(
            first, drift9, object_tolerances=tol123)
        self.assertEqual([v['object'] for v in report['violations_by_object']],
                         [9])
        self.assertTrue(report['violations'][0]['bit_exact'])
        # Empty map: every object is bit-exact, including LOD-only drift.
        exact = analyze_strict(build_strict_log(known_evidence=True),
                               object_tolerances={})
        lod_only = analyze_strict(build_strict_log(
            known_evidence=True, lod_changes={key: '3f800001'}),
            object_tolerances={})
        diffs = dynamic_inventory.compare(exact, lod_only, object_tolerances={})
        self.assertTrue(any('object 123' in d and 'bit-exact' in d
                            for d in diffs), diffs)
        # Bit-exact words: -0.0 basis differs in bits but not numerically.
        neg_zero = analyze_strict(build_strict_log(
            known_evidence=True, mat_changes={key: {1: -0.0}}),
            object_tolerances={})
        diffs = dynamic_inventory.compare(exact, neg_zero, object_tolerances={})
        self.assertTrue(any('bit-exact' in d for d in diffs), diffs)
        # Self-pair under an empty map still passes.
        self.assertEqual(dynamic_inventory.compare(
            exact, exact, object_tolerances={}), [])
        # Defaults unchanged: no object_tolerances key without the option.
        self.assertNotIn('object_tolerances', analyze())
        self.assertNotIn('object_tolerances', analyze_strict(
            build_strict_log(), require_matrices=True))

    def test_object_tolerances_reject_metadata_affine_geometry_order(self):
        tol = {}
        # Missing metadata: unknown object, unknown digest, unknown model.
        with self.assertRaises(ValueError):
            analyze_strict(build_strict_log(), object_tolerances=tol)
        known = build_strict_log(known_evidence=True)
        with self.assertRaises(ValueError):
            analyze_strict(known.replace(' 123 ', ' unknown ', 1),
                           object_tolerances=tol)
        # Affine last column stays exact even for a listed object.
        key = ('cast', 'main', 2, 1)
        with self.assertRaises(ValueError):
            analyze_strict(build_strict_log(
                known_evidence=True, mat_changes={key: {11: 1.0}}),
                object_tolerances={123: {'translation_m': 9.0,
                                         'basis_abs': 9.0, 'lod_abs': 9.0}})
        # Geometry disagreement is rejected before any tolerance applies.
        with self.assertRaises(ValueError):
            analyze_strict(known.replace('30 0 600', '31 0 600', 1),
                           object_tolerances=tol)
        # Reordered DYNINV cast records are rejected.
        lines = known.splitlines()
        first_i = next(i for i, line in enumerate(lines)
                       if line.startswith('DYNINV cast pip 0 1 '))
        second_i = next(i for i, line in enumerate(lines)
                        if line.startswith('DYNINV cast pip 0 2 '))
        lines[first_i], lines[second_i] = lines[second_i], lines[first_i]
        with self.assertRaises(ValueError):
            analyze_strict('\n'.join(lines) + '\n', object_tolerances=tol)
        # Identity drift (object id change) stays exact under tolerances.
        base = analyze_strict(known, object_tolerances=tol)
        other = analyze_strict(known.replace(' 123 ', ' 124 ', 1),
                               object_tolerances=tol)
        diffs = dynamic_inventory.compare(base, other, object_tolerances=tol)
        self.assertTrue(any('identity' in d for d in diffs), diffs)
        # Mutual exclusion in every API entry point.
        global_tol = {'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 0.0}
        with self.assertRaises(ValueError):
            analyze_strict(known, matrix_tolerances=global_tol,
                           object_tolerances=tol)
        with self.assertRaises(ValueError):
            dynamic_inventory.compare(base, base, matrix_tolerances=global_tol,
                                      object_tolerances=tol)
        with self.assertRaises(ValueError):
            dynamic_inventory.compare_matrices(
                base, base, global_tol, object_tolerances=tol)

    def test_cli_object_tolerances(self):
        key = ('cast', 'main', 2, 1)  # object 123
        key9 = ('draw', 'main', 0, 0)  # object 9
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'game.log'
            other = Path(temp) / 'other.log'
            obj_file = Path(temp) / 'objects.json'
            glob_file = Path(temp) / 'tol.json'
            command = [sys.executable, '-B', str(Path(dynamic_inventory.__file__))]
            log.write_text(build_strict_log(known_evidence=True),
                           encoding='utf-8')
            # Allowed drift for object 123 only.
            obj_file.write_text(json.dumps({'123': {
                'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 0.0}}),
                encoding='utf-8')
            other.write_text(build_strict_log(
                known_evidence=True,
                mat_trans={key: (-0.2, 1.9, 2.5)},
                dyn_trans={key: ['-0.200', '1.900', '2.500']},
                mat_changes={key: {0: 1.25}}), encoding='utf-8')
            run = subprocess.run(command + [str(log), str(other),
                                            '--object-tolerances',
                                            str(obj_file)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            payload = json.loads(run.stdout)
            self.assertTrue(payload['match'])
            self.assertEqual(payload['first']['object_tolerances'],
                             {'123': {'translation_m': 0.5,
                                      'basis_abs': 0.25, 'lod_abs': 0.0}})
            self.assertIn('matrix_comparison', payload)
            self.assertEqual(payload['matrix_comparison']
                             ['differing_entry_count'], 0)
            # Disallowed object 9 drifting fails and names the object.
            other.write_text(build_strict_log(
                known_evidence=True,
                mat_trans={key9: (4.3, 5.0, 6.0)},
                dyn_trans={key9: ['4.300', '5.000', '6.000']}),
                encoding='utf-8')
            run = subprocess.run(command + [str(log), str(other),
                                            '--object-tolerances',
                                            str(obj_file)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1, run.stderr)
            payload = json.loads(run.stdout)
            self.assertFalse(payload['match'])
            self.assertTrue(any('object 9' in d for d in payload['differences']))
            self.assertEqual([v['object'] for v in payload['matrix_comparison']
                              ['violations_by_object']], [9])
            # Empty map means all bit-exact: the allowed drift now fails.
            obj_file.write_text('{}', encoding='utf-8')
            other.write_text(build_strict_log(
                known_evidence=True,
                mat_trans={key: (-0.2, 1.9, 2.5)},
                dyn_trans={key: ['-0.200', '1.900', '2.500']}),
                encoding='utf-8')
            run = subprocess.run(command + [str(log), str(other),
                                            '--object-tolerances',
                                            str(obj_file)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1, run.stderr)
            self.assertFalse(json.loads(run.stdout)['match'])
            # Mutual exclusion with --matrix-tolerances.
            glob_file.write_text(json.dumps({
                'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 0.0}),
                encoding='utf-8')
            run = subprocess.run(command + [str(log),
                                            '--matrix-tolerances',
                                            str(glob_file),
                                            '--object-tolerances',
                                            str(obj_file)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1)
            self.assertFalse(run.stdout)
            self.assertIn('mutually exclusive', run.stderr)
            # Duplicate keys and invalid ids fail with no JSON on stdout.
            for text in ('{"123": {"translation_m": 0.5, "basis_abs": 0.25, '
                         '"lod_abs": 0.0}, "123": {"translation_m": 0.5, '
                         '"basis_abs": 0.25, "lod_abs": 0.0}}',
                         '{"0123": {"translation_m": 0.5, "basis_abs": 0.25, '
                         '"lod_abs": 0.0}}',
                         '{"123": {"translation_m": true, "basis_abs": 0.25, '
                         '"lod_abs": 0.0}}'):
                obj_file.write_text(text, encoding='utf-8')
                run = subprocess.run(command + [str(log),
                                                '--object-tolerances',
                                                str(obj_file)],
                                     capture_output=True, text=True)
                self.assertEqual(run.returncode, 1, text)
                self.assertFalse(run.stdout)
                self.assertIn('error:', run.stderr)

    def test_cli_matrix_flags(self):
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'game.log'
            other = Path(temp) / 'other.log'
            tol_file = Path(temp) / 'tol.json'
            command = [sys.executable, '-B', str(Path(dynamic_inventory.__file__))]
            # Old log passes by default, fails closed when matrices required.
            log.write_text(LOG, encoding='utf-8')
            run = subprocess.run(command + [str(log)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            run = subprocess.run(command + [str(log), '--require-matrices'],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1)
            self.assertFalse(run.stdout)
            self.assertIn('DYNMAT', run.stderr)
            # Strict log passes with --require-matrices.
            log.write_text(build_strict_log(), encoding='utf-8')
            run = subprocess.run(command + [str(log), '--require-matrices'],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(len(json.loads(run.stdout)['matrices']['cast']), 4)
            # Tolerances imply matrices and full evidence.
            key = ('cast', 'main', 2, 1)
            tol_file.write_text(json.dumps(
                {'translation_m': 0.5, 'basis_abs': 0.25, 'lod_abs': 0.0}),
                encoding='utf-8')
            run = subprocess.run(command + [str(log), '--matrix-tolerances',
                                            str(tol_file)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1)  # unknown evidence in fixture
            log.write_text(build_strict_log(known_evidence=True), encoding='utf-8')
            other.write_text(build_strict_log(
                known_evidence=True, mat_trans={key: (-0.2, 1.9, 2.5)},
                dyn_trans={key: ['-0.200', '1.900', '2.500']},
                mat_changes={key: {0: 1.25}}), encoding='utf-8')
            run = subprocess.run(command + [str(log), str(other),
                                            '--matrix-tolerances', str(tol_file)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            payload = json.loads(run.stdout)
            self.assertTrue(payload['match'])
            self.assertAlmostEqual(
                payload['matrix_comparison']['maxima']['translation_m'], 0.5,
                places=6)
            self.assertEqual(
                payload['matrix_comparison']['differing_entry_count'], 0)
            # Invalid tolerance file: nonzero, no JSON.
            tol_file.write_text('{"translation_m": 0.5}', encoding='utf-8')
            run = subprocess.run(command + [str(log), '--matrix-tolerances',
                                            str(tol_file)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1)
            self.assertFalse(run.stdout)

    def test_cli_exit_codes_and_json_report(self):
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'game.log'
            other = Path(temp) / 'other.log'
            report = Path(temp) / 'report.json'
            command = [sys.executable, '-B', str(Path(dynamic_inventory.__file__))]
            log.write_text(LOG, encoding='utf-8')
            other.write_text(LOG, encoding='utf-8')
            run = subprocess.run(command + [str(log)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['draw']['count'], 3)
            run = subprocess.run(command + [str(log), str(other), '--output', str(report)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertTrue(json.loads(run.stdout)['match'])
            self.assertTrue(json.loads(report.read_text(encoding='utf-8'))['match'])
            # Transform-only difference: JSON report, exit nonzero.
            other.write_text(LOG.replace('7.000 8.000 9.000', '7.000 8.000 9.001'),
                             encoding='utf-8')
            run = subprocess.run(command + [str(log), str(other)],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 1, run.stderr)
            payload = json.loads(run.stdout)
            self.assertFalse(payload['match'])
            self.assertEqual(payload['first']['cast']['identity_sha256'],
                             payload['second']['cast']['identity_sha256'])
            # Invalid data: exit nonzero, error on stderr, no JSON on stdout.
            log.write_text(LOG.replace(DYN_DRAW_PIP0, DYN_DRAW_PIP0.replace(' 42 ', ' x ')),
                           encoding='utf-8')
            run = subprocess.run(command + [str(log)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 1)
            self.assertFalse(run.stdout)
            self.assertIn('error:', run.stderr)


if __name__ == '__main__':
    unittest.main()
