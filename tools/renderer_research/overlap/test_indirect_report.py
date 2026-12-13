import unittest
from indirect_report import verify_commands


class Commands(unittest.TestCase):
    def test_commands(self):
        draws = [dict(frame=20, ordinal=i, object=i+10, issue_args=dict(count=8, start=2, base=-1)) for i in range(2)]
        header = 'indirect draws=2 frame=20'
        a = 'indirect row=0 ordinal=0 leaf=10 visible=1 index_count=8 start=2 base=-1'
        b = 'indirect row=1 ordinal=1 leaf=11 visible=1 index_count=8 start=2 base=-1'
        omitted = b.replace('visible=1 index_count=8', 'visible=0 index_count=0')
        check = lambda lines, skip=False: verify_commands('\n'.join(lines), draws, skip)
        check([header, a, b])
        check([header, a, omitted], True)
        for lines in ([], [header, a], [header, b, a], [header, a, b, b],
                      [header, a, omitted], [header, a, b.replace('11','10')]):
            with self.assertRaises(ValueError):
                check(lines)
        with self.assertRaises(ValueError):
            check([header, a, b], True)
