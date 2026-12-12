import csv
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import legacy
from test_stationary import fixture


class LegacyTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        self.log = self.directory / 'run.log'
        self.csv = self.directory / 'bench.csv'
        self.lines, self.rows = fixture()
        for row in self.rows:
            row.pop('engine_frame')
        self.write()

    def write(self):
        self.log.write_text('\n'.join(self.lines), encoding='utf-8')
        with self.csv.open('w', encoding='utf-8', newline='') as stream:
            writer = csv.DictWriter(stream, fieldnames=list(self.rows[0]))
            writer.writeheader()
            writer.writerows(self.rows)

    def test_valid_and_archived(self):
        self.rows[64]['frame_ms'] = '12.5'
        self.write()
        self.assertEqual(legacy.validate(self.log, self.csv), [12.5] + [10.0] * 255)
        for row in self.rows:
            row['engine_frame'] = 'ignored'
        self.write()
        self.assertEqual(len(legacy.validate(self.log, self.csv)), 256)

    def test_invalid_rows_and_lifecycle(self):
        changes = [('frame_ms', 'nan'), ('counted', '0'), ('play_frame', '315'),
                   ('replay_frame', '9999'), ('snap_ok', '0'), ('marker', 'other')]
        for field, value in changes:
            with self.subTest(field=field):
                old = self.rows[64][field]
                self.rows[64][field] = value
                self.write()
                with self.assertRaises(ValueError):
                    legacy.validate(self.log, self.csv)
                self.rows[64][field] = old
        self.lines.append(self.lines[0])
        self.write()
        with self.assertRaises(ValueError):
            legacy.validate(self.log, self.csv)

    def test_path_and_cli(self):
        other = self.directory / 'other.csv'
        other.write_bytes(self.csv.read_bytes())
        with self.assertRaises(ValueError):
            legacy.validate(self.log, other)
        result = subprocess.run([sys.executable, str(Path(legacy.__file__)), str(self.log), str(self.csv)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('"qualified": true', result.stdout)


if __name__ == '__main__':
    unittest.main()
