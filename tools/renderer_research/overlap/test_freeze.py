import hashlib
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

    def test_lens_capture(self):
        text = (issue_fixture() + 'R4LENSISSUE begin 42 3 128\n'
                'R4FREEZE ok 42 1 4294967294 -2 7 12\nR4LENSISSUE end 42\n')
        data = archive(ordinal=4294967294, count=12, start=7, base=-2)
        result = freeze.analyze(text.splitlines(), data, lens=3)
        self.assertEqual((result['capture'], result['lens_ordinal'], result['gs_bytes']), ('lens', 3, 128))
        self.assertNotIn('object', result)
        for bad in [text.replace('begin 42 3 128', 'begin 43 3 128'),
                    text.replace('begin 42 3 128', 'begin 42 4 128'),
                    text.replace('begin 42 3 128', 'begin 42 3 0'),
                    text.replace('begin 42 3 128', 'begin 42 3 -1'),
                    text.replace('end 42', 'end 43'),
                    text.replace('R4LENSISSUE begin 42 3 128\n', ''),
                    text + 'R4LENSISSUE end 42\n',
                    text.replace('R4LENSISSUE end 42', 'R4LENSISSUE end 42 extra'),
                    text.replace('4294967294', '4294967295'),
                    text.replace('R4ISSUE legacy', 'R4ISSUE ordered', 1),
                    text.replace('R4LENSISSUE begin 42 3 128\n', '').replace(
                        'R4LENSISSUE end 42', 'R4LENSISSUE end 42\nR4LENSISSUE begin 42 3 128')]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                freeze.analyze(bad.splitlines(), data, lens=3)
        for kwargs in ({}, {'pip': True}, {'light': True}, {'lens': 3, 'pip': True},
                       {'lens': 3, 'light': True}, {'lens': -1}):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValueError):
                freeze.analyze(text.splitlines(), data, **kwargs)
        with self.assertRaises(ValueError):
            freeze.analyze(text.splitlines(), archive(ordinal=4294967294, count=12, start=7, base=-2, frame=43), lens=3)

    def test_linked_lens_capture(self):
        source_record = 'R4FREEZE ok 42 0 4294967293 -1 4 9\n'
        begin = 'R4LENSISSUE begin 42 3 128\n'
        lens_record = 'R4FREEZE ok 42 1 4294967294 -2 7 12\n'
        end = 'R4LENSISSUE end 42\n'
        link = 'R4LINK ok 42 127\n'
        text = issue_fixture() + source_record + begin + lens_record + end + link
        source = archive(view=0, ordinal=4294967293, count=9, start=4, base=-1)
        data = archive(ordinal=4294967294, count=12, start=7, base=-2)
        result = freeze.analyze(text.splitlines(), data, lens=3, source=source)
        self.assertEqual(result['source_sha256'], hashlib.sha256(source).hexdigest())
        self.assertEqual(result['archive_sha256'], hashlib.sha256(data).hexdigest())
        self.assertEqual(result['slot'], 127)
        bad_logs = [text.replace(link, ''), text + link, text.replace('R4LINK ok', 'R4LINK error'),
                    text.replace('R4LINK ok 42 127', 'R4LINK ok 43 127'),
                    text.replace('R4LINK ok 42 127', 'R4LINK ok 42 128'),
                    text.replace(source_record + begin, begin + source_record),
                    text.replace(end + link, link + end),
                    text.replace('R4ISSUE legacy', 'R4ISSUE ordered', 1),
                    text.replace(source_record, source_record.rstrip() + ' R4LIGHT begin 42\n'),
                    text.replace('R4FREEZE ok 42 0 4294967293', 'R4FREEZE ok 43 0 4294967293')]
        for bad in bad_logs:
            with self.subTest(bad=bad[-180:]), self.assertRaises(ValueError):
                freeze.analyze(bad.splitlines(), data, lens=3, source=source)
        for bad_source in (source[:-1], b'BADMAGIC' + source[8:], archive(view=1, ordinal=4294967293),
                           archive(view=0, ordinal=4294967293, count=10)):
            with self.subTest(bad_source=bad_source), self.assertRaises(ValueError):
                freeze.analyze(text.splitlines(), data, lens=3, source=bad_source)
        with self.assertRaises(ValueError):
            freeze.analyze(text.splitlines(), archive(ordinal=4294967294), lens=3, source=source)
        for kwargs in ({}, {'light': True}, {'pip': True}, {'lens': 3}):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValueError):
                freeze.analyze(text.splitlines(), data, **kwargs)
        with self.assertRaises(ValueError):
            freeze.analyze(log().splitlines(), archive(), source=source)
        with self.assertRaises(ValueError):
            freeze.analyze((log() + link).splitlines(), archive())

    def test_linked_lens_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            lp, ap, sp = [Path(temp) / name for name in ('log', 'lens', 'source')]
            lp.write_text(issue_fixture() + 'R4FREEZE ok 42 0 4294967293 0 0 6\n'
                          'R4LENSISSUE begin 42 0 128\n'
                          'R4FREEZE ok 42 1 4294967294 0 0 6\n'
                          'R4LENSISSUE end 42\nR4LINK ok 42 4\n', encoding='utf-8')
            ap.write_bytes(archive(ordinal=4294967294))
            sp.write_bytes(archive(view=0, ordinal=4294967293))
            cmd = [sys.executable, '-B', freeze.__file__, str(lp), str(ap)]
            run = subprocess.run(cmd + ['--lens', '0', '--source', str(sp)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['slot'], 4)
            self.assertNotEqual(subprocess.run(cmd + ['--source', str(sp)], capture_output=True).returncode, 0)

    def test_lens_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            lp, ap = Path(temp) / 'log', Path(temp) / 'draw'
            lp.write_text(issue_fixture() + 'R4LENSISSUE begin 42 0 128\n'
                          'R4FREEZE ok 42 1 4294967294 0 0 6\nR4LENSISSUE end 42\n', encoding='utf-8')
            ap.write_bytes(archive(ordinal=4294967294))
            cmd = [sys.executable, '-B', freeze.__file__, str(lp), str(ap), '--lens', '0']
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['gs_bytes'], 128)
            for extra in (['--light'], ['--pip'], ['--next', str(ap)]):
                self.assertNotEqual(subprocess.run(cmd + extra, capture_output=True).returncode, 0)
            for value in ('-1', '4294967296', 'abc'):
                self.assertNotEqual(subprocess.run(cmd[:-1] + [value], capture_output=True).returncode, 0)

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

    def test_pip_and_ordered_range(self):
        text = issue_fixture() + 'R4FREEZE ok 42 0 0 0 0 6\nR4FREEZE ok 42 0 1 0 0 6\n'
        data = [archive(view=0), archive(view=0, ordinal=1)]
        result = freeze.analyze_range(text.splitlines(), data, pip=True)
        self.assertEqual([d['ordinal'] for d in result['draws']], [0, 1])
        self.assertNotEqual(result['draws'][0]['issue_args']['pass_index'],
                            result['draws'][1]['issue_args']['pass_index'])
        for bad_text, bad_data in [
            (text, data[:1]), (text + 'R4FREEZE error failed\n', data),
            (text.replace('ok 42 0 1', 'ok 42 0 2'), data),
            (text.replace('ok 42 0 1', 'ok 43 0 1'), data),
            (text.replace('ok 42 0 1', 'ok 42 1 1'), data),
            (text, data[::-1]), (text, [data[0], archive(view=0, ordinal=1, count=7)]),
            (text + 'R4LIGHT begin 42\n', data),
        ]:
            with self.subTest(bad_text=bad_text[-100:]), self.assertRaises(ValueError):
                freeze.analyze_range(bad_text.splitlines(), bad_data, pip=True)
        with self.assertRaises(ValueError):
            freeze.analyze_range(text.splitlines(), data)
        with self.assertRaises(ValueError):
            freeze.analyze(text.splitlines(), data[0], light=True, pip=True)
        single = issue_fixture() + 'R4FREEZE ok 42 0 0 0 0 6\n'
        self.assertEqual(freeze.analyze(single.splitlines(), data[0], pip=True)['view'], 0)
        fallback = issue_fixture() + 'R4FREEZE ok 42 0 2 0 0 6\n'
        with self.assertRaises(ValueError):
            freeze.analyze(fallback.splitlines(), archive(view=0, ordinal=2), pip=True)

    def test_range_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            lp, a, b = [Path(temp) / name for name in ('log', 'first', 'second')]
            lp.write_text(issue_fixture() + 'R4FREEZE ok 42 0 0 0 0 6\n'
                          'R4FREEZE ok 42 0 1 0 0 6\n', encoding='utf-8')
            a.write_bytes(archive(view=0))
            b.write_bytes(archive(view=0, ordinal=1))
            cmd = [sys.executable, '-B', freeze.__file__, str(lp), str(a), '--pip', '--next', str(b)]
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(len(json.loads(run.stdout)['draws']), 2)
            for extra in (['--light'], ['--next', str(b)] * 7):
                run = subprocess.run(cmd + extra, capture_output=True, text=True)
                self.assertNotEqual(run.returncode, 0)
                self.assertFalse(run.stdout)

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
