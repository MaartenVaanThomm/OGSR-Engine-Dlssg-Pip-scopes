import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import timing


class PairTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.a, self.b = (Path(temp.name) / side for side in 'AB')
        for folder, ms in [(self.a, 10), (self.b, 8)]:
            folder.mkdir()
            scenario = b'marker seg:walk\nwait 1000\nmarker seg_end\nquit\n'
            (folder/'scenario.imr').write_bytes(scenario)
            meta = dict(timing_only=True, exit_reason='done', install_warnings=[],
                        ffmpeg_command=None, save_sha256='same',
                        scenario_sha256=hashlib.sha256(scenario).hexdigest())
            (folder/'meta.json').write_text(json.dumps(meta))
            motion = ['frame,dt,actions,in_dx,in_dy']
            bench = ['replay_frame,play_frame,flash,marker,seg,seg_name,pip,aimed,pip_ran,snap_ok,counted,frame_ms,last_sample']
            for i in range(100):
                motion.append(f'{i},0.01,forward,0,0')
                marker = 'seg:walk' if i == 0 else ''
                bench.append(f'{i},{i},0,{marker},0,walk,1,1,1,1,1,{ms},0')
            motion.append('100,0.01,,0,0')
            bench.append('100,100,0,seg_end,-1,,1,0,0,1,0,999,1')
            (folder/'run.csv').write_text('\n'.join(motion))
            (folder/'run.bench.csv').write_text('\n'.join(bench))

    def test_pair(self):
        report = timing.compare(self.a, self.b)
        self.assertEqual(report['B']['groups']['all counted']['avg_fps'], 125)
        self.assertEqual(report['delta_B_minus_A'][0]['mean_ms'], -2)

    def test_no_scope_pass(self):
        path = self.b/'run.bench.csv'
        path.write_text(path.read_text().replace('walk,1,1,1', 'walk,1,0,0'))
        with self.assertRaisesRegex(ValueError, 'no counted aimed'):
            timing.compare(self.a, self.b)

    def test_invalid_runs(self):
        for file, before, after in [
            ('run.csv', 'forward', 'back'),
            ('run.bench.csv', 'seg:walk', ''),
            ('run.bench.csv', '999,1', '999,0'),
            ('run.bench.csv', 'walk,1,1,1', 'walk,1,1,0'),
            ('run.bench.csv', ',8,0', ',nan,0'),
            ('meta.json', 'true', 'false'),
            ('meta.json', 'same', 'other'),
        ]:
            with self.subTest(before=before):
                path = self.b/file
                original = path.read_text()
                path.write_text(original.replace(before, after, 1))
                with self.assertRaises(ValueError):
                    timing.compare(self.a, self.b)
                path.write_text(original)


if __name__ == '__main__':
    unittest.main()
