"""Ground-colour regression checks by GPT-6.3 Astra (Codex)."""

import unittest

import numpy as np

from check_bunker import compare_ground


class GroundTests(unittest.TestCase):
    def setUp(self):
        self.rgb = np.full((4, 8, 3), 80, dtype=np.uint8)
        self.rgb[:, 1::2, 1] = 88
        self.mask = np.ones((4, 8), dtype=bool)

    def test_mask_and_signed_byte_differences(self):
        other = self.rgb + 5
        self.mask[:, 4:] = False
        other[:, 4:] = 0
        result = compare_ground(self.rgb, other, self.mask, 100)
        self.assertEqual(result["pixels"], 16)
        self.assertEqual(result["within5"], 1)
        self.assertEqual(result["native_contrast"], 1)

    def test_flat_native_with_correct_mean_colour(self):
        other = self.rgb.copy()
        other[:, :, 1] = 84
        with self.assertRaisesRegex(ValueError, "terrain contrast"):
            compare_ground(self.rgb, other, self.mask, 100)

    def test_both_flat_cannot_validate_each_other(self):
        self.rgb.fill(80)
        with self.assertRaisesRegex(ValueError, "terrain contrast"):
            compare_ground(self.rgb, self.rgb, self.mask, 100)

    def test_wrong_colour_with_correct_contrast(self):
        with self.assertRaisesRegex(ValueError, "terrain RGB"):
            compare_ground(self.rgb, self.rgb + 6, self.mask, 100)

    def test_only_edges_to_other_materials(self):
        self.mask[:, 1::2] = False
        with self.assertRaisesRegex(ValueError, "no terrain neighbours"):
            compare_ground(self.rgb, self.rgb, self.mask, 100)
