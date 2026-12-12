import csv
import io
import unittest
import occupancy as o


class OccupancyTests(unittest.TestCase):
    def test_coverage_and_context(self):
        runs = [(0, 10, 7), (10, 15, 8), (17, 30, 7)]
        result = o.report([('pip', 1, 21), ('main', 1, 21)], runs)['0']['pip']
        self.assertEqual((result['any_ticks'], result['same_context_ticks']), (18, 13))
        self.assertEqual(result['any_wholly_covered'], 0)
        idle = o.report([('pip', 16, 20), ('main', 16, 20)], runs)['0']['pip']
        self.assertEqual(idle['same_context_ticks'], 0)

    def test_pair_validation(self):
        valid = [(0, 1, 1), (10, 1, 0), (10, 2, 1), (30, 2, 0)]
        self.assertEqual(len(o.intervals(valid, 5, 25)), 2)
        for rows in ([(0, 1, 1), (4, 2, 1), (30, 2, 0)],
                     [(0, 1, 1), (30, 2, 0)],
                     [(10, 1, 1), (30, 1, 0)],
                     [(0, 1, 1), (20, 1, 0)],
                     [(0, 1, 1), (10, 1, 2), (30, 1, 0)]):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                o.intervals(rows, 5, 25)

    def test_leading_idle(self):
        runs = [(2, 1, 1), (30, 1, 0)]
        self.assertEqual(o.intervals([(0, 1, 0)] + runs, 5, 25), [(2, 30, 1)])
        with self.assertRaisesRegex(ValueError, 'idle without preceding running'):
            o.intervals([(0, 1, 0), (1, 1, 0)] + runs, 5, 25)

    def test_schedule_validation(self):
        def data(times, adapters=None):
            stream = io.StringIO(newline='')
            writer = csv.writer(stream)
            writer.writerow(o.FIELDS)
            for i, t in enumerate(times):
                row = dict.fromkeys(o.FIELDS, 0)
                row.update(adapter=(adapters or [1] * len(times))[i], gpu_timestamp=t, state=i % 2)
                writer.writerow([row[k] for k in o.FIELDS])
            stream.seek(0)
            return stream
        self.assertEqual(len(o.read_schedule(data([50, 2, 3, 60]), 1, 4)), 2)
        with self.assertRaises(ValueError):
            o.read_schedule(data([3, 2]), 1, 4)
        with self.assertRaises(ValueError):
            o.read_schedule(data([2, 3], [1, 2]), 1, 4)

    def test_spans_and_missing(self):
        lines = []
        for frame in range(256):
            for j, view in enumerate(('pip', 'main')):
                base = 100000 + (frame * 2 + j) * 100
                fields = f'frame={frame} view={view} invocation={frame*2+j} frequency=1000000000 '
                fields += ' '.join(f't{i}={base + i*10}' for i in range(8))
                lines.append('R4CAP sample ' + fields)
                lines.append(f'R4GAP {frame} {view} {frame*2+j} ' + ' '.join(str(base + x) for x in (20,21,22,23,24,25,30)))
        self.assertEqual(len(o.read_spans(lines)), 512)
        for changed in (lines[:-1], lines + [lines[-1]], [s.replace('frequency=1000000000', 'frequency=1', 1) if i == 0 else s for i, s in enumerate(lines)]):
            with self.assertRaises(ValueError):
                o.read_spans(changed)


if __name__ == '__main__':
    unittest.main()
