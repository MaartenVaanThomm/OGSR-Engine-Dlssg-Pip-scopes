import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import motion
from test_freeze import archive
from test_issue import issue_fixture


def fixture():
    first = issue_fixture()
    second = first.replace('begin 42', 'begin 43').replace('end 42', 'end 43')
    second = second.replace('R4SNAP matrix V 3f800000', 'R4SNAP matrix V 40000000')
    first = first.replace('R4SNAP matrix P 3f800000', 'R4SNAP matrix P 40400000', 2)
    records = lambda f: f'R4FREEZE ok {f} 0 0 0 0 6\nR4FREEZE ok {f} 1 0 0 0 6\n'
    return ('R4MOTION begin 42\n' + records(42) + first + records(43)
            + second + 'R4MOTION end 43\n')


def archives():
    return [archive(frame=f, view=v) for f in (42, 43) for v in (0, 1)]


class MotionTests(unittest.TestCase):
    def test_valid_history(self):
        result = motion.analyze(fixture().splitlines(), archives())
        self.assertEqual(result['frames'], [42, 43])
        for history in result['history'].values():
            self.assertTrue(history['Wold_matches_prior_W'])
            self.assertTrue(history['Vold_matches_prior_V'])
            self.assertFalse(history['Pold_matches_prior_pip_P'])
            self.assertTrue(history['Pold_matches_prior_main_P'])

    def test_projection_history_comparisons_are_independent(self):
        text = fixture().replace('R4SNAP matrix Pold 3f800000',
                                 'R4SNAP matrix Pold 40400000')
        for history in motion.analyze(text.splitlines(), archives())['history'].values():
            self.assertTrue(history['Pold_matches_prior_pip_P'])
            self.assertFalse(history['Pold_matches_prior_main_P'])

    def test_history_mismatch_is_reported(self):
        text = fixture().replace('R4SNAP matrix Wold 3f800000', 'R4SNAP matrix Wold 40000000')
        text = text.replace('R4SNAP matrix Vold 3f800000', 'R4SNAP matrix Vold 40000000')
        self.assertFalse(motion.analyze(text.splitlines(), archives())['history']['pip']['Wold_matches_prior_W'])
        self.assertFalse(motion.analyze(text.splitlines(), archives())['history']['main']['Vold_matches_prior_V'])

    def test_rejections(self):
        good = fixture()
        cases = [good.replace('R4MOTION end 43', 'R4MOTION end 44'),
                 good.replace('R4MOTION begin 42\n', ''),
                 good + 'R4MOTION end 43\n',
                 good.replace('R4FREEZE ok 42 0', 'R4FREEZE ok 42 1', 1),
                 good.replace('R4FREEZE ok 43 1 0', 'R4FREEZE ok 43 1 1'),
                 good.replace('R4MOTION end 43\n', '').replace('* R4DRAW begin 43', 'R4MOTION end 43\n* R4DRAW begin 43'),
                 good.replace('R4MOTION end 43\n', '').replace('R4CAST end 43 6', 'R4MOTION end 43\nR4CAST end 43 6'),
                 good.replace('R4MOTION end 43\n', '').replace('R4CAST end 43 6', 'R4CAST end 43 6 R4MOTION end 43'),
                 good.replace('R4CAST end 42 6', 'R4CAST end 41 6'),
                 good.replace('R4SNAP matrix W 3f800000', 'R4SNAP matrix W 40000000', 1),
                 good.replace('R4SNAP matrix V 40000000', 'R4SNAP matrix V 3f800000')]
        for text in cases:
            with self.subTest(case=text[-120:]), self.assertRaises(ValueError):
                motion.analyze(text.splitlines(), archives())
        for data in (archives()[:3], archives()[::-1], [b'bad'] + archives()[1:]):
            with self.assertRaises(ValueError):
                motion.analyze(good.splitlines(), data)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            log, base = root / 'game.log', root / 'base.bin'
            log.write_text(fixture(), encoding='utf-8')
            for suffix, data in zip(('.0.pip', '.0.main', '.1.pip', '.1.main'), archives()):
                Path(str(base) + suffix).write_bytes(data)
            cmd = [sys.executable, '-B', motion.__file__, str(log), str(base)]
            run = subprocess.run(cmd, text=True, capture_output=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(json.loads(run.stdout)['ordinal'], 0)
            Path(str(base) + '.1.main').unlink()
            run = subprocess.run(cmd, text=True, capture_output=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertFalse(run.stdout)


if __name__ == '__main__':
    unittest.main()
