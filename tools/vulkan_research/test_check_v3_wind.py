# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
import unittest

import numpy as np

import check_v3_wind as c
import score_v3_r4 as s

H, W = 100, 300
LIMITS = {"bad_pixel": {"albedo_codes_255": 4, "depth_relative": 0.005, "normal_degrees": 3.0, "hemi_255": 4}}


def frame(scene=0.5):
    position = np.zeros((H, W, 4), "<f2")
    position[..., 0:3] = (0.5, 0.5, 10)
    scene_color = np.full((H, W, 4), scene, "<f2")
    scene_color[:, 200:] = 0.25  # unlit: the same with and without the sun
    return {"position": position, "color": np.full((H, W, 4), 100, "u1"), "scene_color": scene_color}


class Wind(unittest.TestCase):
    def evaluate(self, change=None):
        still, wind, sunless = frame(), frame(), frame(0.25)
        trees = np.zeros((H, W), bool)
        trees[:, :10] = True
        if change:
            change(wind)
        return c.evaluate(still, wind, trees, sunless, LIMITS)[0]

    def test_equal_frames_pass_and_both_plants_are_found(self):
        report = self.evaluate()
        self.assertEqual(report["status"], "passed")
        self.assertTrue(all(v["detected"] and v["side"] for v in report["planted"].values()))

    def test_far_difference_fails_and_near_one_does_not(self):
        def far(wind):
            wind["color"][:, 120:140] = 200

        def near(wind):
            wind["color"][:, 20:40] = 200

        self.assertFalse(self.evaluate(far)["tests"]["1 opaque"]["pass"])
        self.assertTrue(self.evaluate(near)["tests"]["1 opaque"]["pass"])
        self.assertFalse(self.evaluate(near)["tests"]["2 opaque"]["pass"])

    def test_largest_square(self):
        mask = np.zeros((20, 20), bool)
        mask[3:10, 5:12] = True
        self.assertEqual(c.square(mask, 200), (7, 5, 3))
        self.assertEqual(c.square(mask, 4), (4, 5, 3))
        self.assertEqual(c.square(np.zeros((4, 4), bool), 200)[0], 0)


if __name__ == "__main__":
    unittest.main()
