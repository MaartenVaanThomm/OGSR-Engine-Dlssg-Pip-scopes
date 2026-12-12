import unittest
from survey import ranges


class SurveyTests(unittest.TestCase):
    def setUp(self):
        slots = [{} for _ in range(16)]
        slots[2] = {'fallback': 'unsupported'}
        self.model = dict(frame=44, original=[dict(scope=['opaque', 'pip', 'static'], slots=slots)])
        self.rows = [['44', '0', str(i), str(i if i != 5 else 0)] for i in range(16) if i != 2]
        self.rows.append(['end', '15'])

    def test_runs(self):
        result = ranges(self.model, 'pip', self.rows)
        self.assertEqual((result['eligible'], result['visible'], result['longest']), (15, 13, 10))
        self.assertEqual([x['first'] for x in result['candidates']], [8, 7, 6])
        for row in self.rows[5:-1]:
            row[3] = '0'
        self.assertEqual(ranges(self.model, 'pip', self.rows)['longest'], 2)

    def test_bad_rows(self):
        for bad in (self.rows[:-1], self.rows[1:], self.rows[::-1], self.rows + self.rows):
            with self.assertRaises(ValueError):
                ranges(self.model, 'pip', bad)
        for index, value in enumerate(('45', '1', '2', str(2**64))):
            rows = [r[:] for r in self.rows]
            rows[0][index] = value
            with self.assertRaises(ValueError):
                ranges(self.model, 'pip', rows)
