import unittest

import candidates
import indirect_slots
from test_candidates import fixture


class IndirectSlotsTest(unittest.TestCase):
    def setUp(self):
        self.data, self.ref = candidates.freeze(fixture())
        self.rows = [dict(frame=self.data['frame'], view=0, ordinal=i, object=1)
                     for i in range(2)]

    def test_same_leaf_different_original_slots(self):
        lines = indirect_slots.encode(self.data, self.ref, self.rows, 'pip').splitlines()
        self.assertEqual(lines[3:], [b'0 1 0 0 0 1 1 1', b'1 1 0 0 0 1 1 1'])

    def test_reject_mismatch(self):
        for change in (dict(frame=-1), dict(view=1), dict(object=2), dict(ordinal=0)):
            with self.assertRaises(ValueError):
                indirect_slots.encode(self.data, self.ref,
                                      [self.rows[0], self.rows[1] | change], 'pip')
        with self.assertRaises(ValueError):
            indirect_slots.encode(self.data, self.ref, [self.rows[0] | dict(ordinal=2)], 'pip')
        self.ref['pip']['visible'].clear()
        with self.assertRaises(ValueError):
            indirect_slots.encode(self.data, self.ref, self.rows, 'pip')
