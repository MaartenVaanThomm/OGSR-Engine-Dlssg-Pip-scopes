import unittest
from copy import deepcopy

import stationary
from test_r4_log import ENABLED, SUMMARY, sample, copies


def fixture():
    rows = []
    for i in range(402):
        inside = i < 400
        rows.append(dict(seg='0' if inside else '-1', pip='1', frame_ms='10', aimed='1',
                         counted='1' if inside else '0', snap_ok='1', pip_ran='1',
                         replay_frame=str(i + 10), engine_frame=str(i + 1000),
                         seg_name='still' if inside else '', marker='seg:still' if i == 0 else 'seg_end' if i == 400 else '',
                         flash='0', zoomed='1', last_sample='1' if i == 401 else '0'))
    lines = ['immersion_replay: start c:\\test.imr csv=c:\\replay.csv',
             '[pip_bench] replay started tag=test fixed_dt=0.010000 csv=c:\\bench.csv',
             'immersion_replay: marker seg:still frame=10', 'R4ALIGN start 1000',
             'immersion_replay: marker seg_end frame=410',
             '[pip_bench] replay finished reason=replay_done completed=1 csv_ok=1 rows=402 counted=400 tag=test csv=c:\\bench.csv',
             'immersion_replay: done frames=402 csv=c:\\replay.csv']
    return lines, rows


def queries():
    lines = [ENABLED]
    for i in range(256):
        f = 1064 + i
        for view, invocation, base in (('pip', 2*i+1, 0), ('main', 2*i+2, 100)):
            lines.extend((sample(f, view, invocation, base), copies(f, view, invocation)))
    return lines + [SUMMARY]


def draw():
    return ['R4DRAW begin 1064', 'R4DRAW scope pip static 0', 'R4DRAW scope pip dynamic 0',
            'R4DRAW scope main static 0', 'R4DRAW scope main dynamic 0', 'R4DRAW end 1064 0']


class StationaryTests(unittest.TestCase):
    def check(self, lines, rows, mode='control'):
        return stationary.validate(lines, rows, mode, r'c:\bench.csv')

    def test_valid_modes(self):
        lines, rows = fixture()
        for mode, extra in [('control', []), ('queries', queries()), ('draw', draw())]:
            with self.subTest(mode=mode):
                report = self.check(lines + extra, rows, mode)
                self.assertEqual(report['counted'], 400)
                self.assertEqual(report['frame_ms_p95'], 10)

    def test_rows_rejected(self):
        lines, original = fixture()
        for field, value in [('aimed', '0'), ('snap_ok', '0'), ('pip', '0'), ('pip_ran', '0'),
                             ('zoomed', '0'), ('flash', '1'), ('counted', '0'), ('last_sample', '1'),
                             ('frame_ms', 'nan'), ('engine_frame', '7'), ('replay_frame', '7'), ('seg_name', 'other')]:
            rows = deepcopy(original)
            rows[5][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                self.check(lines, rows)
        for mutate in (lambda r: r.pop(5), lambda r: r[400].update(marker=''),
                       lambda r: r[400].update(counted='1'), lambda r: r[0].pop('engine_frame')):
            rows = deepcopy(original)
            mutate(rows)
            with self.assertRaises((ValueError, KeyError)):
                self.check(lines, rows)

    def test_log_rejected(self):
        lines, rows = fixture()
        cases = [lines + ['R4ALIGN start 1000'], [x for x in lines if not x.startswith('R4ALIGN')],
                 lines + ['R4ALIGN nope'], lines + ['immersion_replay: error bad'],
                 [x.replace('counted=400', 'counted=399') for x in lines],
                 [x.replace('frame=410', 'frame=409') for x in lines], lines + draw()]
        for case in cases:
            with self.subTest(case=case[-1]), self.assertRaises(ValueError):
                self.check(case, rows)

    def test_capture_rejected(self):
        lines, rows = fixture()
        for extra, mode in [(queries()[:-1], 'queries'), (queries() + queries(), 'queries'),
                            ([x.replace('frame=1064', 'frame=1063') for x in queries()], 'queries'),
                            (draw()[:-1], 'draw'), ([x.replace('1064', '1065') for x in draw()], 'draw'),
                            (draw() + draw(), 'draw'), (draw() + queries(), 'draw')]:
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                self.check(lines + extra, rows, mode)


if __name__ == '__main__':
    unittest.main()
