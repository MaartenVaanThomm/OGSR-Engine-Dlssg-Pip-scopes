import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

import freeze
from test_issue import issue_fixture


def archive(frame=42, view=1, ordinal=0, count=6, start=0, base=0):
    payload = struct.pack('<IIIIIi', frame, view, ordinal, count, start, base)
    return struct.pack('<8sIQI', b'FROZEN11', 1, len(payload), 0) + payload


def log(record='R4FREEZE ok 42 1 0 0 0 6'):
    return issue_fixture() + record + '\n'


class FreezeTests(unittest.TestCase):
    def test_light_capture(self):
        text = issue_fixture() + 'R4LIGHT begin 42\nR4FREEZE ok 42 1 4294967295 0 0 3\nR4LIGHT end 42\n'
        data = archive(ordinal=4294967295, count=3)
        result = freeze.analyze(text.splitlines(), data, light=True)
        self.assertEqual(result['capture'], 'light')
        self.assertNotIn('object', result)
        self.assertNotIn('material', result)
        with self.assertRaises(ValueError):
            freeze.analyze(text.splitlines(), data)
        for bad in [text.replace('begin 42', 'begin 43'), text.replace('end 42', 'end 43'),
                    text.replace('R4LIGHT begin 42\n', ''), text + 'R4LIGHT end 42\n',
                    text.replace('R4LIGHT begin 42\n', '').replace('R4LIGHT end 42',
                        'R4LIGHT end 42\nR4LIGHT begin 42'),
                    text.replace('4294967295 0 0 3', '0 0 0 3'),
                    text.replace('4294967295 0 0 3', '4294967295 0 0 4'),
                    text.replace('R4ISSUE legacy', 'R4ISSUE ordered', 1)]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                freeze.analyze(bad.splitlines(), data, light=True)
        with self.assertRaises(ValueError):
            freeze.analyze(text.splitlines(), archive(ordinal=4294967295, count=3, frame=43), light=True)

    def test_valid(self):
        result = freeze.analyze(log().splitlines(), archive())
        self.assertEqual((result['frame'], result['ordinal'], result['object'], result['material']), (42, 0, 1, 3))
        self.assertEqual(result['issue_args']['count'], 6)
        self.assertEqual(len(result['archive_sha256']), 64)

    def test_log_rejections(self):
        records = ['R4FREEZE error failed', 'R4FREEZE ok 43 1 0 0 0 6',
                   'R4FREEZE ok 42 0 0 0 0 6', 'R4FREEZE ok 42 1 1 0 0 6',
                   'R4FREEZE ok 42 1 0 1 0 6', 'R4FREEZE ok 42 1 0 0 1 6',
                   'R4FREEZE ok 42 1 0 0 0 7', 'R4FREEZE ok 42 1 0 2147483648 0 6']
        for record in records:
            with self.subTest(record=record), self.assertRaises(ValueError):
                freeze.analyze(log(record).splitlines(), archive())
        for text in [issue_fixture(), log() + 'R4FREEZE error extra\n',
                     log().replace('R4ISSUE legacy', 'R4ISSUE ordered', 1)]:
            with self.assertRaises(ValueError):
                freeze.analyze(text.splitlines(), archive())

    def test_fallback_counts_towards_ordinal(self):
        text = log('R4FREEZE ok 42 1 1 0 0 6')
        marker = '* R4DRAW scope main static 1'
        text = text.replace(marker, '* R4DRAW scope main static 2\n* R4DRAW fallback unavailable')
        text = text.replace('R4DRAW end 42 5', 'R4DRAW end 42 6')
        self.assertEqual(freeze.analyze(text.splitlines(), archive(ordinal=1))['ordinal'], 1)
        with self.assertRaises(ValueError):
            freeze.analyze(text.replace('ok 42 1 1', 'ok 42 1 0').splitlines(), archive())

    def test_archive_rejections(self):
        good = archive()
        for data in [good[:-1], good + b'x', b'BADMAGIC' + good[8:],
                     good[:8] + struct.pack('<I', 2) + good[12:],
                     archive(frame=43), archive(view=0), archive(ordinal=1),
                     archive(count=7), archive(start=1), archive(base=-1)]:
            with self.subTest(data=data), self.assertRaises(ValueError):
                freeze.analyze(log().splitlines(), data)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            lp, ap = Path(temp) / 'game.log', Path(temp) / 'draw.bin'
            lp.write_text(log(), encoding='utf-8')
            ap.write_bytes(archive())
            cmd = [sys.executable, '-B', freeze.__file__, str(lp), str(ap)]
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['frame'], 42)
            lp.write_text(issue_fixture() + 'R4LIGHT begin 42\nR4FREEZE ok 42 1 4294967295 0 0 3\nR4LIGHT end 42\n', encoding='utf-8')
            ap.write_bytes(archive(ordinal=4294967295, count=3))
            run = subprocess.run(cmd + ['--light'], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['capture'], 'light')
            ap.write_bytes(b'bad')
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()
