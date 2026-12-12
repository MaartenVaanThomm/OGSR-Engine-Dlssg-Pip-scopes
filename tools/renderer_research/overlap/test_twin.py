import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import attachments
import twin
from test_attachments import fixture as attachment_fixture


def fixture():
    base = attachment_fixture('ordered').replace('fallback unavailable', 'fallback missing').replace(
        'fallback dynamic_object', 'fallback dynamic')
    base = base.replace('R4CAST fallback unsupported', 'R4CAST fallback accumulation', 1)
    ledger = attachments.analyze(base.splitlines(), 'ordered')
    rows = []
    for a in ledger['attachments']:
        scopes = [s for s in ledger['scopes'] if s['view'] == a['view'] and
                  ((s['kind'] == 'shadow' and a['role'] == 'sun' + s['scope']) or
                   (s['kind'] == 'opaque' and not a['role'].startswith('sun')))]
        draws = sum(s['submitted'] - s['fallbacks'].get('accumulation', 0) for s in scopes)
        rows.append(f"R4TWIN diff 42 {a['view']} {a['role']} {a['width']} {a['height']} {a['format']} {draws} 0 0 0")
    return base, rows


class TwinTests(unittest.TestCase):
    def test_valid(self):
        base, rows = fixture()
        result = twin.analyze((base + '\n'.join(rows)).splitlines())
        self.assertEqual(len(result['twins']), 14)
        shadow = next(s for s in result['scopes'] if s['kind'] == 'shadow')
        self.assertEqual(result['twins'][3]['draws'], shadow['submitted'] - 1)
        self.assertEqual(result['mode'], 'ordered')

    def test_invalid_records(self):
        base, rows = fixture()
        first = rows[0]
        fields = first.split()
        mutations = []
        for index, value in [(1, 'error'), (2, '43'), (3, 'main'), (4, 'rt1'),
                             (5, '1919'), (6, '0'), (7, '28'), (8, str(int(fields[8]) + 1)),
                             (9, '1'), (9, '99999999'), (10, '1'), (11, '1'),
                             (8, '-1'), (8, '4294967296')]:
            changed = fields.copy()
            changed[index] = value
            mutations.append([' '.join(changed)] + rows[1:])
        mutations += [rows[1:], rows + [first], [rows[1], rows[0]] + rows[2:],
                      [first + ' extra'] + rows[1:], ['R4TWIN error readback'] + rows[1:]]
        for records in mutations:
            with self.subTest(record=records[0]), self.assertRaises(ValueError):
                twin.analyze((base + '\n'.join(records)).splitlines())
        for altered in [base.replace('R4ISSUE ordered', 'R4ISSUE legacy', 1),
                        base.replace('R4ATTACH hash', 'R4ATTACH error', 1),
                        base.replace('fallback accumulation', 'fallback unknown', 1)]:
            with self.assertRaises(ValueError):
                twin.analyze((altered + '\n'.join(rows)).splitlines())

    def test_cli(self):
        base, rows = fixture()
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'game.log'
            log.write_text(base + '\n'.join(rows), encoding='utf-8')
            cmd = [sys.executable, '-B', twin.__file__, str(log)]
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(len(json.loads(run.stdout)['twins']), 14)
            log.write_text(base, encoding='utf-8')
            run = subprocess.run(cmd, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertEqual(run.stdout, '')


class CasterControls(unittest.TestCase):
    def test_require_every_playback(self):
        base, rows = fixture()
        lines = (base + '\n'.join(rows)).splitlines()
        controls = [f"R4CASTTEST 42 {s['view']} {s['scope']} normal {s['snapshots']}"
                    for s in twin.analyze(lines)['scopes'] if s['kind'] == 'shadow']
        twin.analyze(lines + controls, caster_test='normal')
        for bad in (controls[:-1], controls[::-1], controls * 2,
                    [controls[0] + '0', *controls[1:]]):
            with self.assertRaises(ValueError):
                twin.analyze(lines + bad, caster_test='normal')
        for mode in ('skip', 'matrix'):
            with self.assertRaisesRegex(ValueError, 'no effect'):
                twin.analyze(lines + [r.replace('normal', mode) for r in controls], caster_test=mode)


if __name__ == '__main__':
    unittest.main()
