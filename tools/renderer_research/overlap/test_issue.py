import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import issue
import snapshot
from test_snapshot import fixture


def issue_fixture(mode='legacy'):
    out = []
    expected = None
    kind = None
    for line in fixture().splitlines():
        out.append(line)
        t = line.split()
        if t[:2] == ['R4SNAP', 'draw']:
            values = dict(zip(snapshot.FIELDS, map(int, t[2:])))
            expected = [values[k] for k in ('object', 'material', 'passindex', 'basev', 'starti', 'count')]
        if 'R4DRAW' in t and 'draw' in t:
            kind = 'opaque'
        elif t[:2] == ['R4CAST', 'draw']:
            kind = 'shadow'
        if t[:3] == ['R4SNAP', 'matrix', 'Pold'] or (kind == 'shadow' and t[:3] == ['R4SNAP', 'matrix', 'P']):
            out.append('R4ISSUE ' + mode + ' ' + ' '.join(map(str, expected + [int(kind == 'shadow')])))
    return '\n'.join(out) + '\n'


class IssueTests(unittest.TestCase):
    def test_modes_counts_and_digests(self):
        for mode in ('legacy', 'ordered'):
            result = issue.analyze(issue_fixture(mode).splitlines(), mode)
            self.assertEqual(result['views'][0]['issues'], 2)
            self.assertEqual(result['views'][0]['fallbacks'], 2)
            self.assertEqual(result['scopes'][4]['snapshots'], 3)
            self.assertEqual(result['scopes'][4]['fallbacks'], {'unsupported': 1})
            self.assertEqual(len(result['scopes'][4]['order_sha256']), 64)
            self.assertIsNone(result['scopes'][4]['history_sha256'])

    def test_main_only_requires_exact_view_and_cascade_set(self):
        full = issue_fixture('ordered')
        preview = full[:full.index('* R4DRAW scope pip')] + full[full.index('* R4DRAW scope main'):]
        preview = preview[:preview.index('R4CAST list pip')] + preview[preview.index('R4CAST list main'):]
        preview = preview.replace('R4DRAW end 42 5', 'R4DRAW end 42 1').replace('R4CAST end 42 6', 'R4CAST end 42 1')
        report = issue.analyze(preview.splitlines(), 'ordered', main_only=True)
        self.assertEqual([r['view'] for r in report['views']], ['main'])
        self.assertEqual(len(report['scopes']), 5)
        for text, flag in [(full, True), (preview, False),
                           (preview.replace('R4CAST list main 2 6 0', ''), True)]:
            with self.assertRaises(ValueError):
                issue.analyze(text.splitlines(), 'ordered', main_only=flag)

    def test_rejections(self):
        good = issue_fixture()
        record = next(line for line in good.splitlines() if line.startswith('R4ISSUE'))
        matrix = next(line for line in good.splitlines() if line.startswith('R4SNAP matrix Pold'))
        cases = [good.replace(record + '\n', '', 1), good.replace(record, record + '\n' + record, 1),
                 good.replace(matrix + '\n' + record, record + '\n' + matrix, 1),
                 good.replace(record, record.replace('legacy', 'ordered'), 1),
                 good.replace(record, record + ' 0', 1), good.replace(record, 'R4ISSUE error', 1),
                 good.replace('R4SNAP matrix W ', 'R4SNAP matrix X ', 1), good + 'R4ISSUE error\n']
        for i in range(2, 9):
            tokens = record.split()
            tokens[i] = str(int(tokens[i]) + 1)
            cases.append(good.replace(record, ' '.join(tokens), 1))
        for bad in cases:
            with self.subTest(bad=bad[:100]), self.assertRaises(ValueError):
                issue.analyze(bad.splitlines(), 'legacy')

    def test_digests_and_ignored_attachment(self):
        good = issue_fixture()
        base = issue.analyze(good.splitlines(), 'legacy')
        altered = good.replace('R4SNAP matrix Wold ' + '3f800000', 'R4SNAP matrix Wold 40000000', 1)
        changed = issue.analyze(altered.splitlines(), 'legacy')
        self.assertEqual(base['views'][0]['order_sha256'], changed['views'][0]['order_sha256'])
        self.assertEqual(base['views'][0]['transforms_sha256'], changed['views'][0]['transforms_sha256'])
        self.assertNotEqual(base['views'][0]['history_sha256'], changed['views'][0]['history_sha256'])
        self.assertEqual(base, issue.analyze(good.replace('R4ISSUE legacy', 'R4ATTACH arbitrary\nR4ISSUE legacy', 1).splitlines(), 'legacy'))

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'log'
            path.write_text(issue_fixture(), encoding='utf-8')
            cmd = [sys.executable, '-B', issue.__file__, str(path), '--mode', 'legacy']
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['frame'], 42)
            path.write_text(fixture(), encoding='utf-8')
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()
