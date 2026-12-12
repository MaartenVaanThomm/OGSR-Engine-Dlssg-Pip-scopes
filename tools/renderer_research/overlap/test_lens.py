import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import lens
from test_attachments import fixture


class LensTests(unittest.TestCase):
    def test_valid(self):
        for scale, path, enabled in ((1.0, 'tight', 1), (0.65, 'formula', 0)):
            row = f'R4LENS 42 {scale} {scale} {path} {enabled} 1920 1080 10 20 1900 1060 0.4 0.3'
            result = lens.analyze((row + '\n' + fixture('ordered')).splitlines(), scale)
            self.assertEqual(result['bounds'], path)
            self.assertEqual(result['scissor_enabled'], bool(enabled))

    def test_invalid(self):
        row = 'R4LENS 42 0.65 0.65 tight 1 1920 1080 10 20 1900 1060 0.4 0.3'
        base = fixture('ordered')
        for changed in (row.replace('42', '43', 1), row.replace('0.65', 'nan', 1),
                        row.replace('0.65 0.65', '0.65 1'), row.replace('tight', 'other'),
                        row.replace('tight 1', 'tight 0'), row.replace('1920', '1919'),
                        row.replace('1900', '1921'), row.replace('0.4', '0'), row + ' extra'):
            with self.subTest(changed=changed), self.assertRaises(ValueError):
                lens.analyze((changed + '\n' + base).splitlines(), 0.65)
        for prefix in ('', row + '\n' + row + '\n'):
            with self.assertRaises(ValueError):
                lens.analyze((prefix + base).splitlines(), 0.65)
        with self.assertRaises(ValueError):
            lens.analyze((row + '\n' + fixture('legacy')).splitlines(), 0.65)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'log'
            path.write_text('R4LENS 42 1 1 formula 1 1920 1080 0 0 1920 1080 0.4 0.3\n' + fixture('ordered'), encoding='utf-8')
            cmd = [sys.executable, '-B', lens.__file__, str(path), '--scale', '1.0']
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['bounds'], 'formula')
            run = subprocess.run(cmd[:-1] + ['0.65'], capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()
