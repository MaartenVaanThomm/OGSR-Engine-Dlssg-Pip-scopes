import unittest

import pressure


class PressureTest(unittest.TestCase):
    def test_graph_coverage(self):
        lines = [f'* R4DENSITY {i} {view} 2 5 1 2 3'
                 for i in range(900,1156) for view in ('pip','main')]
        self.assertEqual(pressure.counts(lines,900,2), [22]*256)
        for bad in (lines[1:], lines[::-1], lines+[lines[-1]],
                    [lines[0].replace('5 1','5 0'), *lines[1:]],
                    [lines[0].replace('5 1','5 4294967295'), *lines[1:]]):
            with self.assertRaises(ValueError):
                pressure.counts(bad,900,2)
        with self.assertRaises(ValueError):
            pressure.counts(lines,900,4)

    def test_targets(self):
        runs = {k:dict(p95_ms=100 if k[0]=='0' else 6 if k[1]=='a' else 8)
                for k in pressure.ORDER}
        result = pressure.summarize(runs)
        self.assertEqual(result['max_p95_ms'],7)
        self.assertAlmostEqual(result['stretch_p95_ms'],6.3)
        self.assertEqual(result['aa_spread_ms'],[-2]*5)
