import contextlib
import io
from pathlib import Path
import struct
import tempfile
import unittest

import compare_fixture as comparator


class CompareFixtureTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.reference = Path(self.temp.name) / 'reference'
        self.candidate = Path(self.temp.name) / 'candidate'
        for directory in (self.reference, self.candidate):
            directory.mkdir()
            for name in comparator.FILES:
                value = struct.pack('<f', 1.0) if name.endswith('.depth') else bytes(4)
                (directory / name).write_bytes(value * (64 * 64))

    def run_compare(self):
        output, errors = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(errors):
            status = comparator.main([str(self.reference), str(self.candidate)])
        return status, output.getvalue(), errors.getvalue()

    def change(self, name, index, value):
        path = self.candidate / name
        data = bytearray(path.read_bytes())
        data[index * 4:index * 4 + 4] = value
        path.write_bytes(data)

    def test_equal(self):
        status, output, _ = self.run_compare()
        self.assertEqual(status, 0)
        self.assertIn('Total mismatched pixels: 0', output)

    def test_color_and_id_diagnostics(self):
        self.change('f0-main.color', 64 + 2, bytes((1, 2, 3, 4)))
        self.change('f1-pip.id', 0, struct.pack('<I', 0x12345678))
        status, output, _ = self.run_compare()
        self.assertEqual(status, 1)
        self.assertIn('first (2, 1): reference=(0, 0, 0, 0), candidate=(1, 2, 3, 4)', output)
        self.assertIn('candidate=305419896', output)
        self.assertIn('Total mismatched pixels: 2', output)

    def test_depth_tolerance_and_nonfinite(self):
        self.change('f0-shadow.depth', 0, struct.pack('<f', 1.0 + 5e-7))
        self.assertEqual(self.run_compare()[0], 0)
        self.change('f0-shadow.depth', 1, struct.pack('<f', 1.0 + 2e-6))
        self.change('f0-shadow.depth', 2, struct.pack('<f', float('nan')))
        status, output, _ = self.run_compare()
        self.assertEqual(status, 1)
        self.assertIn('f0-shadow.depth: 2 mismatched pixels; first (1, 0)', output)
        self.assertIn('max depth error=inf', output)
        # Non-finite reference values must fail even when both sides agree.
        for directory in (self.reference, self.candidate):
            path = directory / 'f1-main.depth'
            data = bytearray(path.read_bytes())
            data[:4] = struct.pack('<f', float('inf'))
            path.write_bytes(data)
        self.assertIn('f1-main.depth: 1 mismatched pixels', self.run_compare()[1])

    def test_strict_files_and_size(self):
        (self.candidate / 'f0-main.id').unlink()
        (self.candidate / 'f0-shadow.color').write_bytes(b'')
        status, _, error = self.run_compare()
        self.assertEqual(status, 2)
        self.assertIn('f0-main.id', error)
        self.assertIn('f0-shadow.color', error)
        (self.candidate / 'f0-shadow.color').unlink()
        (self.candidate / 'f0-main.id').write_bytes(b'bad')
        status, _, error = self.run_compare()
        self.assertEqual(status, 2)
        self.assertIn('expected 16384 bytes, got 3', error)


if __name__ == '__main__':
    unittest.main()
