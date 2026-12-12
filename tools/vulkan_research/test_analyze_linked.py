"""CPU-only synthetic tests for analyze_linked.py. Authors: Claude Haiku 5.5 and GPT-6.3 Astra (Codex)."""

import contextlib
import io
from pathlib import Path
import tempfile
import unittest

import numpy as np

import analyze_linked as analyzer

W, H = 4, 3


def bits_of(value, shape=(H, W, 4)):
    """uint16 binary16 bit pattern array filled with value (float or 2-D list of floats per pixel)."""
    arr = np.zeros(shape, dtype='<f2')
    arr[...] = value
    return arr.view('<u2')


def write(path, bits):
    bits.astype('<u2').tofile(path)


class AnalyzeLinkedTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.dir = Path(self.temp.name)
        self.base = {name: bits_of(0.5) for name in analyzer.REQUIRED}
        self.write_all()

    def write_all(self, extra=None):
        for name, bits in self.base.items():
            write(self.dir / name, bits)
        for name, bits in (extra or {}).items():
            write(self.dir / name, bits)

    def run_main(self):
        out, err = io.StringIO(), io.StringIO()
        argv = [str(self.dir), '--width', str(W), '--height', str(H)]
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = analyzer.main(argv)
        return status, out.getvalue(), err.getvalue()

    def analyze(self):
        return analyzer.analyze(self.dir, width=W, height=H)

    def test_interleaved_reference(self):
        for i in range(2):
            write(self.dir / f'pair.{i}.bin', bits_of(0.5, (H, W * 2, 4)))
        def run():
            return analyzer.analyze(self.dir, W, H, self.dir / 'pair')
        self.assertTrue(run()['pass'])
        pair = bits_of(0.5, (H, W * 2, 4))
        pair[0, 0, 0] += 1
        write(self.dir / 'pair.1.bin', pair)
        self.assertFalse(run()['pass'])
        pair[0, 1, 0] += 1
        write(self.dir / 'pair.1.bin', pair)
        with self.assertRaisesRegex(analyzer.AnalysisError, 'wrong game reference'):
            run()

    # --- helpers ---

    def test_ordinal_adjacent_values_and_signed_zero(self):
        neg_small = np.array([0x8001], dtype=np.uint16)
        pos_small = np.array([0x0001], dtype=np.uint16)
        neg_zero = np.array([0x8000], dtype=np.uint16)
        pos_zero = np.array([0x0000], dtype=np.uint16)
        self.assertEqual(analyzer.ordinal(pos_zero)[0], analyzer.ordinal(neg_zero)[0])
        self.assertEqual(analyzer.ordinal(pos_small)[0] - analyzer.ordinal(pos_zero)[0], 1)
        self.assertEqual(analyzer.ordinal(pos_zero)[0] - analyzer.ordinal(neg_small)[0], 1)
        self.assertEqual(analyzer.ordinal(pos_small)[0] - analyzer.ordinal(neg_small)[0], 2)

    # --- exact and mismatch cases ---

    def test_identical_inputs_pass_with_no_changes(self):
        report = self.analyze()
        self.assertTrue(report['pass'])
        for stage in analyzer.STAGES:
            data = report['stages'][stage]
            self.assertEqual(data['changed'], {'ref': 0, 'vk': 0})
            pair = data['pairs'][0]
            self.assertEqual(pair['mismatched_bytes'], 0)
            self.assertEqual(pair['channels'][0]['max_abs'], 0.0)
            self.assertIsNone(pair['channels'][0]['max_abs_at'])
            self.assertEqual(pair['channels'][0]['max_ulp'], 0)

    def test_single_vk_difference_reports_bytes_abs_ulp_and_coordinates(self):
        # ref 0.5 at (2,1) red; vk differs by one binary16 step (half ULP) at 0.5.
        self.base['producer.ref'][1, 2, 0] = np.float16(1.0).view('<u2')
        self.base['producer.vk'][1, 2, 0] = np.float16(1.0).view('<u2') + 1
        self.write_all()
        report = self.analyze()
        self.assertFalse(report['pass'])
        pair = report['stages']['producer']['pairs'][0]
        self.assertEqual((pair['a'], pair['b']), ('ref', 'vk'))
        self.assertEqual(pair['mismatched_pixels'], 1)
        self.assertEqual(pair['mismatched_bytes'], 1)
        red = pair['channels'][0]
        self.assertEqual(red['mismatched_pixels'], 1)
        self.assertEqual(red['max_ulp'], 1)
        self.assertEqual(red['max_ulp_at'], (2, 1))
        self.assertEqual(red['max_abs_at'], (2, 1))
        self.assertAlmostEqual(red['max_abs'], 2.0 ** -10, places=12)
        self.assertEqual(red['max_ulp_values'], (1.0, float(np.array([0x3c01], np.uint16).view('<f2')[0])))
        self.assertEqual(pair['channels'][1]['mismatched_pixels'], 0)

    def test_worst_abs_and_worst_ulp_can_be_at_different_pixels(self):
        # (0,0): 1000 -> 1000.5 : abs 0.5, ULP 1.
        # (2,1): 0.5 -> 0.5 + 3 ULP (3 * 2^-11): abs ~0.00146, ULP 3.
        self.base['lens.ref'][0, 0, 0] = np.float16(1000.0).view('<u2')
        self.base['lens.vk'][0, 0, 0] = np.float16(1000.5).view('<u2')
        self.base['lens.ref'][1, 2, 0] = np.float16(0.5).view('<u2')
        self.base['lens.vk'][1, 2, 0] = np.float16(0.5).view('<u2') + 3
        self.write_all()
        red = self.analyze()['stages']['lens']['pairs'][0]['channels'][0]
        self.assertEqual(red['max_abs_at'], (0, 0))
        self.assertEqual(red['max_abs'], 0.5)
        self.assertEqual(red['max_ulp_at'], (2, 1))
        self.assertEqual(red['max_ulp'], 3)

    def test_signed_zero_difference_is_a_strict_mismatch(self):
        self.base['producer.ref'][0, 0, 3] = np.uint16(0x0000)
        self.base['producer.vk'][0, 0, 3] = np.uint16(0x8000)
        self.base['producer.initial'][0, 0, 3] = np.uint16(0x3c00)
        self.write_all()
        report = self.analyze()
        pair = report['stages']['producer']['pairs'][0]
        self.assertFalse(report['pass'])
        self.assertEqual(pair['mismatched_pixels'], 1)
        self.assertEqual(pair['mismatched_bytes'], 1)
        alpha = pair['channels'][3]
        self.assertEqual(alpha['max_abs'], 0.0)
        self.assertEqual(alpha['max_ulp'], 0)

    def test_coverage_difference_is_reported_separately(self):
        # ref changes pixel (1,0) from initial; vk leaves it at initial.
        self.base['lens.ref'][0, 1, :] = np.float16(2.0).view('<u2')
        self.base['lens.initial'][0, 1, :] = np.float16(0.5).view('<u2')
        self.base['lens.vk'][0, 1, :] = np.float16(0.5).view('<u2')
        self.write_all()
        pair = self.analyze()['stages']['lens']['pairs'][0]
        self.assertEqual(pair['coverage']['a_only'], 1)
        self.assertEqual(pair['coverage']['b_only'], 0)
        self.assertEqual(pair['coverage']['first_a_only'], (1, 0))
        self.assertIsNone(pair['coverage']['first_b_only'])
        self.assertEqual(pair['mismatched_pixels'], 1)

    # --- optional D3D ---

    def test_d3d_adds_ref_vs_d3d_and_d3d_vs_vk_pairs(self):
        write(self.dir / 'producer.d3d', self.base['producer.ref'])
        report = self.analyze()
        pairs = report['stages']['producer']['pairs']
        self.assertEqual([(p['a'], p['b']) for p in pairs], [('ref', 'vk'), ('ref', 'd3d'), ('d3d', 'vk')])
        self.assertEqual(set(report['stages']['producer']['changed']), {'ref', 'vk', 'd3d'})
        self.assertEqual(len(report['stages']['lens']['pairs']), 1)
        self.assertTrue(report['pass'])

    def test_d3d_mismatch_fails_even_when_vk_matches_ref(self):
        d3d = self.base['lens.vk'].copy()
        d3d[2, 3, 2] ^= np.uint16(1)
        write(self.dir / 'lens.d3d', d3d)
        report = self.analyze()
        self.assertFalse(report['pass'])
        self.assertEqual(report['stages']['lens']['pairs'][0]['mismatched_bytes'], 0)
        self.assertEqual(report['stages']['lens']['pairs'][1]['mismatched_bytes'], 1)

    # --- fail-closed inputs ---

    def test_nonfinite_values_in_any_input_fail_closed(self):
        for name in analyzer.REQUIRED:
            with self.subTest(name=name):
                nan = self.base[name].copy()
                nan[0, 0, 0] = np.uint16(0x7e00)
                write(self.dir / name, nan)
                with self.assertRaisesRegex(analyzer.AnalysisError, 'nonfinite'):
                    self.analyze()
                write(self.dir / name, self.base[name])

    def test_infinity_in_optional_d3d_fails_closed(self):
        inf = self.base['producer.ref'].copy()
        inf[2, 3, 1] = np.uint16(0x7c00)
        write(self.dir / 'producer.d3d', inf)
        with self.assertRaisesRegex(analyzer.AnalysisError, r'first at \(3, 2\) channel G'):
            self.analyze()

    def test_wrong_size_and_missing_file_fail_closed(self):
        (self.dir / 'lens.vk').write_bytes(b'\x00' * 10)
        with self.assertRaisesRegex(analyzer.AnalysisError, 'expected 96 bytes, got 10'):
            self.analyze()
        self.write_all()
        (self.dir / 'lens.ref').unlink()
        with self.assertRaisesRegex(analyzer.AnalysisError, 'missing lens.ref'):
            self.analyze()

    def test_main_exit_codes(self):
        status, out, _ = self.run_main()
        self.assertEqual(status, 0)
        self.assertIn('RESULT: PASS (bit-exact)', out)

        self.base['lens.vk'][0, 0, 0] ^= np.uint16(1)
        self.write_all()
        status, out, _ = self.run_main()
        self.assertEqual(status, 1)
        self.assertIn('RESULT: FAIL (strict mismatch)', out)

        write(self.dir / 'lens.vk', np.zeros((1,), dtype='<u2'))
        status, _, err = self.run_main()
        self.assertEqual(status, 2)
        self.assertIn('error:', err)


if __name__ == '__main__':
    unittest.main()
