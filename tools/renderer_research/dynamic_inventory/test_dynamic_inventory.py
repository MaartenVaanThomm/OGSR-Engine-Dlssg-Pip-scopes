import json
from pathlib import Path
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
