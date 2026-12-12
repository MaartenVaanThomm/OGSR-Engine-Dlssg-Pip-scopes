import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import selection
from test_issue import issue_fixture


class SelectionTests(unittest.TestCase):
    def test_replay_and_shadow_only(self):
        for mode in ('legacy', 'ordered'):
            model = selection.reconstruct(issue_fixture(mode).splitlines(), mode)
            self.assertEqual(selection.verify(model), model['original'])
            self.assertIn(9, model['candidates'])
            self.assertEqual(selection.analyze(issue_fixture(mode).splitlines(), mode)['shadow_only_candidates'], 1)
            self.assertEqual(len(model['selections']), 10)

    def test_detects_omissions_order_and_stale_history(self):
        model = selection.reconstruct(issue_fixture().splitlines(), 'legacy')
        cases = []
        bad = copy.deepcopy(model)
        del bad['candidates'][9]
        cases.append(bad)
        bad = copy.deepcopy(model)
        bad['selections'][0]['slots'].pop()
        cases.append(bad)
        bad = copy.deepcopy(model)
        bad['selections'][0]['slots'].reverse()
        cases.append(bad)
        bad = copy.deepcopy(model)
        bad['candidates'][1][0]['matrices']['Pold'][0] = '40000000'
        cases.append(bad)
        for bad in cases:
            with self.subTest(case=cases.index(bad)), self.assertRaises(ValueError):
                selection.verify(bad)

    def test_view_specific_projection_and_shared_history(self):
        log = issue_fixture()
        marker = '* R4DRAW scope main static'
        before, after = log.split(marker, 1)
        after = after.replace('R4SNAP matrix P 3f800000', 'R4SNAP matrix P 40000000', 1)
        model = selection.reconstruct((before + marker + after).splitlines(), 'legacy')
        expanded = selection.verify(model)
        pip = expanded[0]['slots'][0]['matrices']
        main = expanded[2]['slots'][0]['matrices']
        self.assertNotEqual(pip['P'], main['P'])
        for name in ('Wold', 'Vold', 'Pold'):
            self.assertEqual(pip[name], main[name])
        bad = copy.deepcopy(model)
        main_slot = bad['selections'][2]['slots'][0]
        main_slot['variant'] = bad['selections'][0]['slots'][0]['variant']
        with self.assertRaises(ValueError):
            selection.verify(bad)

    def test_cli_and_invalid_input(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'log'
            path.write_text(issue_fixture(), encoding='utf-8')
            cmd = [sys.executable, '-B', selection.__file__, str(path), '--mode', 'legacy']
            result = subprocess.run(cmd, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(json.loads(result.stdout)['replay_matches'])
            path.write_text(issue_fixture().replace('R4ISSUE legacy', 'R4ISSUE ordered', 1), encoding='utf-8')
            result = subprocess.run(cmd, text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(result.stdout)

    def test_available_ga_captures(self):
        root = Path('E:/Build/r4-p2-ordered-32347e706')
        found = False
        for folder, mode in (('L64', 'legacy'), ('R64', 'ordered')):
            path = root / folder / 'game.log'
            if not path.is_file():
                continue
            found = True
            with path.open(encoding='utf-8') as stream:
                model = selection.reconstruct(stream, mode)
            expanded = selection.verify(model)
            views = [[slot['matrices'] for slot in row['slots'] if 'matrices' in slot]
                     for row in expanded if row['scope'][0] == 'opaque' and row['scope'][2] == 'static']
            self.assertEqual(len(views), 2)
            for name in ('P', 'Wold', 'Vold', 'Pold'):
                self.assertTrue(all(len({tuple(m[name]) for m in view}) == 1 for view in views))
            self.assertNotEqual(views[0][0]['P'], views[1][0]['P'])
            for name in ('Wold', 'Vold', 'Pold'):
                self.assertEqual(views[0][0][name], views[1][0][name])
            opaque = {s['leaf'] for row in model['selections'] if row['scope'][0] == 'opaque' for s in row['slots'] if 'leaf' in s}
            shadow = {s['leaf'] for row in model['selections'] if row['scope'][0] == 'shadow' for s in row['slots'] if 'leaf' in s}
            self.assertTrue(shadow - opaque)
        if not found:
            self.skipTest('GA captures unavailable')


if __name__ == '__main__':
    unittest.main()
