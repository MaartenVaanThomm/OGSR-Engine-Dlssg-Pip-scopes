import unittest

import frustum

IDENTITY = [1.0, 0.0, 0.0, 0.0,
            0.0, 1.0, 0.0, 0.0,
            0.0, 0.0, 1.0, 0.0,
            0.0, 0.0, 0.0, 1.0]


def translation(tx, ty, tz):
    matrix = list(IDENTITY)
    matrix[12] = float(tx)
    matrix[13] = float(ty)
    matrix[14] = float(tz)
    return matrix


def perspective_fov_lh(znear=1.0, zfar=2.0):
    """D3D LH perspective with unit x/y scale: Q = zfar / (zfar - znear)."""
    q = zfar / (zfar - znear)
    return [1.0, 0.0, 0.0, 0.0,
            0.0, 1.0, 0.0, 0.0,
            0.0, 0.0, q, 1.0,
            0.0, 0.0, -q * znear, 0.0]


class FrustumTests(unittest.TestCase):
    def test_identity_inside(self):
        self.assertTrue(frustum.visible([-0.5, -0.5, 0.25, 0.5, 0.5, 0.75],
                                        IDENTITY, IDENTITY))
        self.assertTrue(frustum.visible([-1.0, -1.0, 0.0, 1.0, 1.0, 1.0],
                                        IDENTITY, IDENTITY))

    def test_each_plane_culls(self):
        cases = {
            'left': [-3.0, -0.5, 0.25, -2.0, 0.5, 0.75],
            'right': [2.0, -0.5, 0.25, 3.0, 0.5, 0.75],
            'bottom': [-0.5, -3.0, 0.25, 0.5, -2.0, 0.75],
            'top': [-0.5, 2.0, 0.25, 0.5, 3.0, 0.75],
            'near': [-0.5, -0.5, -3.0, 0.5, 0.5, -2.0],
            'far': [-0.5, -0.5, 2.0, 0.5, 0.5, 3.0],
        }
        for name, bounds in cases.items():
            with self.subTest(plane=name):
                self.assertFalse(frustum.visible(bounds, IDENTITY, IDENTITY))

    def test_each_plane_straddle_visible(self):
        cases = {
            'left': [-3.0, -0.5, 0.25, 0.0, 0.5, 0.75],
            'right': [0.0, -0.5, 0.25, 3.0, 0.5, 0.75],
            'bottom': [-0.5, -3.0, 0.25, 0.5, 0.0, 0.75],
            'top': [-0.5, 0.0, 0.25, 0.5, 3.0, 0.75],
            'near': [-0.5, -0.5, -1.0, 0.5, 0.5, 0.5],
            'far': [-0.5, -0.5, 0.5, 0.5, 0.5, 3.0],
        }
        for name, bounds in cases.items():
            with self.subTest(plane=name):
                self.assertTrue(frustum.visible(bounds, IDENTITY, IDENTITY))

    def test_translated_camera(self):
        # Row-vector convention: camera at x=10 means view translates by -10
        # via elements 12-14. A column-vector reading would leave the
        # origin box visible, so this pins the convention.
        view = translation(-10.0, 0.0, 0.0)
        self.assertFalse(frustum.visible([-0.5, -0.5, 0.25, 0.5, 0.5, 0.75],
                                         view, IDENTITY))
        self.assertTrue(frustum.visible([9.5, -0.5, 0.25, 10.5, 0.5, 0.75],
                                        view, IDENTITY))

    def test_view_then_projection_order(self):
        view = list(IDENTITY)
        view[0] = 2.0  # scale x by 2 in view space
        projection = translation(5.0, 0.0, 0.0)
        bounds = [-2.0, -0.5, 0.25, -2.0, 0.5, 0.75]
        # View-then-projection: 2 * -2 + 5 = 1, on the right plane.
        self.assertTrue(frustum.visible(bounds, view, projection))
        # Swapped order gives (-2 + 5) * 2 = 6, outside.
        self.assertFalse(frustum.visible(bounds, projection, view))

    def test_perspective(self):
        projection = perspective_fov_lh()
        inside = [-0.5, -0.5, 1.5, 0.5, 0.5, 2.0]
        self.assertTrue(frustum.visible(inside, IDENTITY, projection))
        behind = [-0.5, -0.5, -3.0, 0.5, 0.5, -2.0]
        self.assertFalse(frustum.visible(behind, IDENTITY, projection))
        beyond_far = [-0.5, -0.5, 3.0, 0.5, 0.5, 4.0]
        self.assertFalse(frustum.visible(beyond_far, IDENTITY, projection))
        straddle_near = [-0.5, -0.5, 0.5, 0.5, 0.5, 1.5]
        self.assertTrue(frustum.visible(straddle_near, IDENTITY, projection))

    def test_perspective_with_translated_camera(self):
        projection = perspective_fov_lh()
        view = translation(0.0, 0.0, -1.0)  # camera at z=1
        # World z=2.5 -> view z=1.5, inside the [1, 2] depth range.
        self.assertTrue(frustum.visible([-0.5, -0.5, 2.0, 0.5, 0.5, 2.5],
                                        view, projection))
        # World z=0.5 -> view z=-0.5, behind the camera.
        self.assertFalse(frustum.visible([-0.5, -0.5, 0.0, 0.5, 0.5, 0.5],
                                         view, projection))

    def test_grazing_within_tolerance_visible(self):
        boxes = [
            [1.00005, -0.5, 0.25, 1.0001, 0.5, 0.75],    # right, -5e-05
            [-0.5, -0.5, -0.00005, 0.5, 0.5, -0.00005],   # near, -5e-05
            [-0.5, -0.5, 1.00005, 0.5, 0.5, 1.0001],      # far, -5e-05
        ]
        for bounds in boxes:
            with self.subTest(bounds=bounds):
                self.assertTrue(frustum.visible(bounds, IDENTITY, IDENTITY))

    def test_grazing_beyond_tolerance_culled(self):
        boxes = [
            [1.0002, -0.5, 0.25, 1.0003, 0.5, 0.75],
            [-0.5, -0.5, -0.0003, 0.5, 0.5, -0.0002],
            [-0.5, -0.5, 1.0002, 0.5, 0.5, 1.0003],
        ]
        for bounds in boxes:
            with self.subTest(bounds=bounds):
                self.assertFalse(frustum.visible(bounds, IDENTITY, IDENTITY))

    def test_enclosing_box_visible(self):
        self.assertTrue(frustum.visible([-10.0, -10.0, -10.0, 10.0, 10.0, 10.0],
                                        IDENTITY, IDENTITY))

    def test_degenerate_bounds(self):
        self.assertTrue(frustum.visible([0.5, 0.5, 0.5, 0.5, 0.5, 0.5],
                                        IDENTITY, IDENTITY))
        self.assertFalse(frustum.visible([5.0, 5.0, 5.0, 5.0, 5.0, 5.0],
                                         IDENTITY, IDENTITY))
        # Flat slab exactly on the right plane counts as touching.
        self.assertTrue(frustum.visible([1.0, -0.5, 0.25, 1.0, 0.5, 0.75],
                                        IDENTITY, IDENTITY))

    def test_invalid(self):
        good_bounds = [-0.5, -0.5, 0.25, 0.5, 0.5, 0.75]
        bad_bounds = [
            [0.0, 0.0, 0.0, 1.0, 1.0],          # too short
            [0.0] * 7,                          # too long
            [float('nan')] + [0.0] * 5,          # NaN
            [float('inf')] + [0.0] * 5,          # infinite
            [1e300] + [0.0] * 4 + [1.0],        # outside float32 range
            [1.0, -0.5, 0.25, 0.5, 0.5, 0.75],  # min x exceeds max x
            [-0.5, 0.5, 0.25, 0.5, -0.5, 0.75], # min y exceeds max y
            [-0.5, -0.5, 0.75, 0.5, 0.5, 0.25], # min z exceeds max z
            ['1', 0.0, 0.0, 1.0, 1.0, 1.0],     # non-numeric
            [[0.0], 0.0, 0.0, 1.0, 1.0, 1.0],   # nested
            [True, 0.0, 0.0, 1.0, 1.0, 1.0],    # boolean
            None,
            5.0,
        ]
        for bounds in bad_bounds:
            with self.subTest(bounds=bounds), self.assertRaises(ValueError):
                frustum.visible(bounds, IDENTITY, IDENTITY)
        bad_matrices = [
            [0.0] * 15,
            [0.0] * 17,
            [float('nan')] + IDENTITY[1:],
            [float('inf')] + IDENTITY[1:],
            [1e300] + IDENTITY[1:],
            'not a matrix',
            None,
        ]
        for matrix in bad_matrices:
            with self.subTest(matrix=matrix), self.assertRaises(ValueError):
                frustum.visible(good_bounds, matrix, IDENTITY)
            with self.subTest(matrix=matrix), self.assertRaises(ValueError):
                frustum.visible(good_bounds, IDENTITY, matrix)

    def test_accepts_tuples_and_ints(self):
        bounds = (-1, -1, 0, 1, 1, 1)
        view = tuple(IDENTITY)
        projection = tuple(IDENTITY)
        self.assertTrue(frustum.visible(bounds, view, projection))
        self.assertFalse(frustum.visible((2, 0, 0, 3, 1, 1), view, projection))

    def test_double_precision_computation(self):
        # Corner arithmetic must stay in double precision: with the camera
        # 2**24 out, the world corner below rounds to 16777218.0 in float32
        # (view x 2.0, culled) while double precision keeps view x 1.00005,
        # within tolerance of the right plane (visible). The struct check
        # locks the premise so this cannot pass vacuously.
        import struct
        corner = 16777217.00005
        rounded = struct.unpack('f', struct.pack('f', corner))[0]
        self.assertEqual(rounded, 16777218.0)
        view = translation(-16777216.0, 0.0, 0.0)
        bounds = [corner, -0.5, 0.25, corner, 0.5, 0.75]
        self.assertTrue(frustum.visible(bounds, view, IDENTITY))


if __name__ == '__main__':
    unittest.main()
