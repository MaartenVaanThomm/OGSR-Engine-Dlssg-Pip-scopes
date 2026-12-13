import csv
import tempfile
import unittest
from pathlib import Path

import engine_timeline

ALIGN = 1000
QPC = 10000000
GPUF = 1000000


def make_rows(frames=256, align=ALIGN):
    rows = []
    for i in range(frames):
        rows.append({'play_frame': str(314 + i), 'engine_frame': str(align + 64 + i),
                     'seg_name': 'still', 'counted': '1', 'frame_ms': '2.5'})
    return rows


def make_lines(rows, qpc=QPC, gpuf=GPUF, align=ALIGN, step=10000):
    lines = ['[01.01.26 00:00:00.000] R4ALIGN start %d' % align,
             '[01.01.26 00:00:00.001] R5TIME begin %d' % qpc]
    tick = 5000000
    gpu = 7000000
    for index, row in enumerate(rows):
        cpu = [tick, tick + 1000, tick + 1200, tick + 2000, tick + 3000]
        tick += step
        lines.append('[01.01.26 00:00:01.000] R5TIME row %s %d %d %d %d %d %d %d %d' % (
            row['engine_frame'], *cpu, gpuf, gpu + index * 1000, gpu + index * 1000 + 500))
    lines.append('[01.01.26 00:00:02.000] R5TIME end 256')
    return lines


class EngineTimelineTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.log = self.root / 'game.log'
        self.csv = self.root / 'file.bench.csv'

    def write(self, lines, rows):
        self.log.write_text('\n'.join(lines), encoding='utf-8')
        with self.csv.open('w', encoding='utf-8', newline='') as stream:
            writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
            writer.writeheader()
            writer.writerows(rows)

    def test_happy_path(self):
        rows = make_rows()
        self.write(make_lines(rows), rows)
        result = engine_timeline.analyze(self.log, self.csv)
        self.assertTrue(result['qualified'])
        self.assertEqual(result['frames'], 256)
        self.assertEqual(set(result['metrics']), {'cpu_begin_before_wait_ms', 'swap_wait_ms',
                         'after_wait_before_present_ms', 'present_ms', 'cpu_total_ms', 'gpu_scene_ms', 'frame_ms'})
        for stats in result['metrics'].values():
            self.assertEqual(set(stats), {'mean_ms', 'p50_ms', 'p95_ms', 'p99_ms'})
        self.assertAlmostEqual(result['metrics']['swap_wait_ms']['mean_ms'], 200 * 1000 / QPC)
        self.assertAlmostEqual(result['metrics']['frame_ms']['mean_ms'], 2.5)
        self.assertNotIn('cpu_gpu_sum_ms', result['metrics'])

    def test_bad_inputs_fail(self):
        rows = make_rows()
        lines = make_lines(rows)
        cases = [
            lambda l, r: ([x for x in l if 'R4ALIGN' not in x], r),
            lambda l, r: (l + [l[0]], r),
            lambda l, r: (l, [{**row, 'seg_name': 'off'} if i == 3 else row for i, row in enumerate(r)]),
            lambda l, r: (['[t] R5TIME error boom', *l], r),
            lambda l, r: ([l[0], l[1].replace(str(QPC), '0'), *l[2:]], r),
            lambda l, r: ([*l[:-2]], r),
            lambda l, r: ([x.replace('R5TIME row %d' % (ALIGN + 64), 'R5TIME row %d' % (ALIGN + 65), 1) if 'R5TIME row' in x else x for x in l], r),
            lambda l, r: (['[t] R4ALIGN start %d' % ALIGN, '[t] R5TIME begin %d' % QPC,
                           '[t] R5TIME row %d 9 5 5 5 5 %d 1 2' % (ALIGN + 64, GPUF),
                           *['[t] R5TIME row %d 1 2 3 4 5 %d 1 2' % (ALIGN + 65 + i, GPUF) for i in range(255)],
                           '[t] R5TIME end 256'], r),
            lambda l, r: (['[t] R4ALIGN start %d' % ALIGN, '[t] R5TIME begin %d' % QPC,
                           *['[t] R5TIME row %d 100 100 100 100 100 %d %d %d' % (ALIGN + 64 + i, GPUF, 5000 + i * 1000, 5500 + i * 1000) for i in range(256)],
                           '[t] R5TIME end 256'], r),
            lambda l, r: (['[t] R4ALIGN start %d' % ALIGN, '[t] R5TIME begin %d' % QPC,
                           *['[t] R5TIME row %d %d %d %d %d %d %d 9000 9000' % (ALIGN + 64 + i, 1000 + i * 10000, 2000 + i * 10000, 2000 + i * 10000, 3000 + i * 10000, 4000 + i * 10000, GPUF) for i in range(256)],
                           '[t] R5TIME end 256'], r),
            lambda l, r: ([('[t] R5TIME row %d 100 200 200 300 400 %d 7000600 7000700' % (ALIGN + 65, GPUF)) if 'R5TIME row %d ' % (ALIGN + 65) in x else x for x in l], r),
            lambda l, r: ([('[t] R5TIME row %d 6000000 6000100 6000200 6000300 6000400 %d 1 501' % (ALIGN + 65, GPUF)) if 'R5TIME row %d ' % (ALIGN + 65) in x else x for x in l], r),
        ]
        for i, mutate in enumerate(cases):
            bad_lines, bad_rows = mutate(list(lines), [dict(row) for row in rows])
            self.write(bad_lines, bad_rows)
            with self.assertRaises(ValueError, msg=f'case {i}'):
                engine_timeline.analyze(self.log, self.csv)


if __name__ == '__main__':
    unittest.main()
