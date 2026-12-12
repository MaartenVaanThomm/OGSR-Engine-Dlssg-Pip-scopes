import unittest
from r4_log import parse_log, parse_record

ENABLED = 'R4CAP event reason=enabled frame=0 detail=8'
SUMMARY = 'R4CAP summary pending_estimate=0 dropped=0 invalid=0 errors=0 cancelled=0 skipped=0'


def sample(frame=1, view='main', invocation=1, base=0, frequency=1000):
    ticks = ' '.join(f't{i}={base + i * 10}' for i in range(8))
    return f'R4CAP sample frame={frame} view={view} invocation={invocation} frequency={frequency} {ticks}'


def copies(frame=1, view='main', invocation=1, error=0):
    count = 3 if view == 'main' else 1
    return (f'R4CAP copies frame={frame} view={view} invocation={invocation} observed={count} skipped=0 '
            f'issued={count} read_bytes=128 write_bytes=128 error={error} independent=unavailable')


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

    def test_marker_boundaries(self):
        for left, right in ((0, 1), (4, 5), (6, 7)):
            record = sample().replace(f't{right}={right * 10}', f't{right}={left * 10}')
            self.assertTrue(self.report(ENABLED, record, copies(), SUMMARY)['qualified'])
        for left, right in ((1, 2), (2, 3), (3, 4), (5, 6)):
            record = sample().replace(f't{right}={right * 10}', f't{right}={left * 10}')
            self.assertFalse(self.report(ENABLED, record, copies(), SUMMARY)['qualified'])

    def test_copy_contract(self):
        valid_skip = copies(view='pip').replace('observed=1 skipped=0 issued=1 read_bytes=128 write_bytes=128',
                                                'observed=0 skipped=1 issued=0 read_bytes=0 write_bytes=0')
        self.assertTrue(self.report(ENABLED, sample(view='pip'), valid_skip,
                                    sample(invocation=2, base=100), copies(invocation=2),
                                    SUMMARY.replace('skipped=0', 'skipped=1'))['qualified'])
        for old, new in (('observed=3', 'observed=1'), ('skipped=0', 'skipped=1'),
                         ('write_bytes=128', 'write_bytes=124'), ('read_bytes=128 write_bytes=128', 'read_bytes=0 write_bytes=0'),
                         ('read_bytes=128 write_bytes=128', 'read_bytes=3 write_bytes=3'),
                         ('read_bytes=128 write_bytes=128', f'read_bytes={3 * 16384**2 * 4 + 4} write_bytes={3 * 16384**2 * 4 + 4}')):
            with self.subTest(new=new):
                self.assertFalse(self.report(ENABLED, sample(), copies().replace(old, new), SUMMARY)['qualified'])

    def test_integer_widths(self):
        for record, field, bits in ((sample(), 'frame', 32), (ENABLED, 'detail', 32),
                                    (sample(), 't0', 64), (copies(), 'read_bytes', 64),
                                    (SUMMARY, 'dropped', 64)):
            original = next(x for x in record.split() if x.startswith(field + '='))
            for value, valid in ((2**bits - 1, True), (2**bits, False)):
                text = record.replace(original, f'{field}={value}').removeprefix('R4CAP ')
                with self.subTest(field=field, value=value):
                    if valid:
                        parse_record(text)
                    else:
                        with self.assertRaises(ValueError):
                            parse_record(text)

    def test_pip_window(self):
        records = [ENABLED, sample(1, 'pip', 100), copies(1, 'pip', 100)]
        for frame in range(1, 257):
            records.extend((sample(frame, 'main', 100 + frame, frame * 100),
                            copies(frame, 'main', 100 + frame)))
        records.append(SUMMARY)
        def check(items):
            return parse_log(items, pip_window=True)['qualified']
        self.assertTrue(check(records))
        self.assertTrue(check([records[0], *reversed(records[1:-1]), records[-1]]))
        self.assertFalse(check(records[:-3] + [SUMMARY]))
        self.assertFalse(check([records[0], *records[3:]]))
        self.assertFalse(check([r.replace('invocation=356', 'invocation=357') for r in records]))
        self.assertTrue(parse_log([ENABLED, sample(), copies(), SUMMARY])['qualified'])


if __name__ == '__main__':
    unittest.main()
