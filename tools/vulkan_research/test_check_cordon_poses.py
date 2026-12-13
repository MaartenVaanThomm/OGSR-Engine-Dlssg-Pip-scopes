"""Portable projection controls. GPT-6.3 Astra (Codex)."""
import unittest
import numpy as np

from check_cordon_poses import check_depth, shader_clip


class ProjectionTests(unittest.TestCase):
    def test_float32_accumulation_and_contraction(self):
        # Column 0 loses +1 at 2**24. Column 1 keeps the residual only if
        # the product of (1+e)*(1-e) is added before rounding to float32.
        e = 2.0 ** -23
        matrix = [[1, 1-e, 0, 0], [2**24, -1, 0, 0], [-2**24, 0, 1, 0], [0, 0, 0, 1]]
        xyz = [[1, 1, 1], [1+e, 1, 1]]
        actual = shader_clip(xyz, matrix)
        self.assertEqual(actual[0, 0], 0)
        self.assertEqual(actual[1, 1], -e*e)
        np.testing.assert_array_equal(actual[:, 3], [1, 1])

    def test_wrong_transform_and_corrupt_depth(self):
        points = [dict(x=0, y=0, depth=.5, shader_depth=.5)]
        depth = np.array([[.5]], dtype=np.float32)
        self.assertEqual(check_depth(points, depth)["max_shader_depth_error"], 0)
        for offset in (1/4096, -1/4096):
            with self.assertRaisesRegex(ValueError, "projection depth"):
                check_depth(points, depth, offset=offset)
        with self.assertRaisesRegex(ValueError, "projection depth"):
            check_depth(points, depth + 1.1e-5)
        with self.assertRaisesRegex(ValueError, "projection depth"):
            check_depth(points, depth * np.nan)


if __name__ == "__main__":
    unittest.main()
