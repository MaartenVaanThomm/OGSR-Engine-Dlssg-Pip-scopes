import unittest
from r4_log import parse_log, parse_record

ENABLED = 'R4CAP event reason=enabled frame=0 detail=8'
SUMMARY = 'R4CAP summary pending_estimate=0 dropped=0 invalid=0 errors=0 cancelled=0 skipped=0'


def sample(frame=1, view='main', invocation=1, base=0, frequency=1000):
    ticks = ' '.join(f't{i}={base + i * 10}' for i in range(8))
    return f'R4CAP sample frame={frame} view={view} invocation={invocation} frequency={frequency} {ticks}'


def copies(frame=1, view='main', invocation=1, error=0):
    return (f'R4CAP copies frame={frame} view={view} invocation={invocation} observed=1 skipped=0 '
            f'issued=1 read_bytes=128 write_bytes=128 error={error} independent=unavailable')


class LogTests(unittest.TestCase):
    def report(self, *records):
        return parse_log(['game prefix ' + record + '\n' for record in records])

    def test_interleaved_pair_and_main(self):
        result = self.report(ENABLED, copies(1, 'pip', 1), copies(1, 'main', 2),
                             sample(2, 'main', 3, 200), sample(1, 'pip', 1),
                             copies(2, 'main', 3), sample(1, 'main', 2, 100), SUMMARY)
        self.assertTrue(result['qualified'], result)
        views = result['sessions'][0]['views']
        self.assertEqual(views['main']['count'], 2)
        self.assertEqual(views['pip']['read_bytes'], 128)
        self.assertEqual(views['pip']['spans_ms']['gap'], 10)

    def test_strict_grammar(self):
        for record in (sample() + ' extra=1', sample().replace('frame=1', 'frame=-1'),
                       sample() + ' frame=1', copies().replace('unavailable', 'yes'),
                       'R4CAP event reason=poll frame=0 detail=1 hr=xyz'):
            with self.subTest(record=record), self.assertRaises(ValueError):
                parse_record(record.removeprefix('R4CAP '))

    def test_incomplete_and_error(self):
        for records in ((ENABLED, copies(), SUMMARY), (ENABLED, sample(), copies()),
                        (ENABLED, sample(), copies(error=1), SUMMARY),
                        (ENABLED, sample(), copies(), SUMMARY.replace('dropped=0', 'dropped=1')),
                        (ENABLED, sample(), copies(), 'R4CAP event reason=cancelled frame=1 detail=0', SUMMARY),
                        (ENABLED, sample(), sample(), copies(), SUMMARY)):
            with self.subTest(records=records):
                self.assertFalse(self.report(*records)['qualified'])

    def test_invalid_frame_and_markers(self):
        for records in ((sample(view='pip'), copies(view='pip')),
                        (sample(view='pip'), copies(view='pip'), sample(view='main', invocation=2, base=50), copies(view='main', invocation=2)),
                        (sample(view='pip'), copies(view='pip'), sample(view='main', invocation=2, base=100, frequency=2000), copies(view='main', invocation=2)),
                        (sample().replace('t3=30', 't3=10'), copies())):
            with self.subTest(records=records):
                self.assertFalse(self.report(ENABLED, *records, SUMMARY)['qualified'])

    def test_sessions_and_orphans(self):
        self.assertFalse(self.report(sample(), ENABLED, sample(), copies(), SUMMARY)['qualified'])
        self.assertFalse(self.report(ENABLED, ENABLED, sample(), copies(), SUMMARY)['qualified'])
        self.assertTrue(self.report(ENABLED, sample(), copies(), SUMMARY,
                                    ENABLED, sample(), copies(), SUMMARY)['qualified'])

    def test_touching_boundaries(self):
        result = self.report(ENABLED, sample().replace('t3=30', 't3=20'), copies(), SUMMARY)
        self.assertTrue(result['qualified'], result)
        self.assertEqual(result['sessions'][0]['views']['main']['spans_ms']['gap'], 0)


if __name__ == '__main__':
    unittest.main()
