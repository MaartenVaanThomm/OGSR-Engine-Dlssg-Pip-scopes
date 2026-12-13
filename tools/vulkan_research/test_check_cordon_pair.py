"""Regression tests for the supplemental R4 attachment bounds. GPT-6.3 Astra (Codex)."""
import copy
from pathlib import Path
import tempfile
import unittest

from check_cordon_pair import restrict_exceptions


class AnimatedSlots(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.log = Path(directory.name) / 'log'
        self.log.write_text('DYNINV draw main 71 5 0 1 0 0 00000000 00000000 ab2e4fcf unknown 8485 fixture 0 0 0\n')
        self.spec = {'exceptions': {'draw/main/0/71': [8485, 'ab2e4fcf']}, 'limits': {'8485': {}}}
        slots = [{'object': 8485, 'view': 'main', 'cascade': 0, 'ordinal': i,
                  'words': [0], 'lodBits': '00000000'} for i in [71, 15]]
        self.a = {'matrices': {'draw': slots, 'cast': []}}
        self.b = copy.deepcopy(self.a)

    def verify(self):
        restrict_exceptions([self.log], {'first': self.a, 'second': self.b}, self.spec)

    def test_allowed_slot(self):
        self.b['matrices']['draw'][0]['words'][0] = 1
        self.verify()  # numeric checks are the upstream validator's job

    def test_sibling_has_no_allowance(self):
        for key, value in [('lodBits', '00000001'), ('words', [1])]:
            self.b = copy.deepcopy(self.a)
            self.b['matrices']['draw'][1][key] = value
            with self.assertRaisesRegex(ValueError, 'non-exempt'):
                self.verify()

    def test_model_changed(self):
        self.spec['exceptions']['draw/main/0/71'][1] = 'deadbeef'
        with self.assertRaisesRegex(ValueError, 'model or slot'):
            self.verify()

    def test_missing_slot(self):
        self.log.write_text('')
        with self.assertRaisesRegex(ValueError, 'model or slot'):
            self.verify()
