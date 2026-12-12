import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import attachments
from test_issue import issue_fixture


def records():
    return [f'R4ATTACH hash 42 {view} {role} {1024 if role.startswith("sun") else 1920} '
            f'{1024 if role.startswith("sun") else 1080} {fmt} 0123456789abcdef'
            for view, role, fmt in attachments.PROFILE]


def fixture(mode='legacy'):
    return issue_fixture(mode) + '\n'.join(records()) + '\n'


class AttachmentTests(unittest.TestCase):
    def test_valid_modes_and_output(self):
        for mode in ('legacy', 'ordered'):
            result = attachments.analyze(fixture(mode).splitlines(), mode)
            self.assertEqual(result['frame'], 42)
            self.assertEqual(len(result['attachments']), 14)
            self.assertEqual(result['attachments'][0]['fnv1a64'], '0123456789abcdef')
            self.assertEqual(result['attachments'][8]['format'], 34)
            self.assertTrue(result['scopes'])

    def test_rejections(self):
        good = fixture()
        rows = records()
        bad = [good.replace(rows[0] + '\n', '', 1), good + rows[0] + '\n',
               good.replace(rows[0] + '\n' + rows[1], rows[1] + '\n' + rows[0]),
               good.replace(rows[0], rows[0].replace('hash', 'error')),
               good.replace(rows[0], rows[0] + ' extra'),
               good.replace(rows[0], rows[0].replace(' 42 ', ' 43 ')),
               good.replace(rows[0], rows[0].replace(' 1920 ', ' 0 ')),
               good.replace(rows[0], rows[0].replace(' 1920 ', ' 16385 ')),
               good.replace(rows[0], rows[0].replace(' 10 ', ' 28 ')),
               good.replace(rows[0], rows[0][:-1] + 'z'),
               good.replace(rows[1], rows[1].replace(' 1920 ', ' 1919 ')),
               good.replace(rows[3], rows[3].replace(' 1024 1024 ', ' 1024 512 ')),
               good.replace(rows[11], rows[11].replace(' 1024 1024 ', ' 512 512 ')),
               good.replace('R4ISSUE legacy', 'R4ISSUE ordered', 1)]
        for case in bad:
            with self.subTest(case=case[-150:]), self.assertRaises(ValueError):
                attachments.analyze(case.splitlines(), 'legacy')

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'log'
            path.write_text(fixture(), encoding='utf-8')
            cmd = [sys.executable, '-B', attachments.__file__, str(path), '--mode', 'legacy']
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(len(json.loads(run.stdout)['attachments']), 14)
            path.write_text(issue_fixture(), encoding='utf-8')
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()

