"""Exercise the visual gates on short synthetic clips, optionally over a decoded GA frame."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scope_cases
import scope_route

try:
    import scope_video as video
    from scope_video import cv, np
except ModuleNotFoundError as e:
    if e.name not in ('cv2', 'numpy'):
        raise
    video = None


class Route(unittest.TestCase):
    def test_schedule(self):
        pair = {'host': 'host', 'scope': 'scope', 'runtime_host': 'target', 'enabled_hint': 'true'}
        fixture = scope_cases.scenario(pair, 'calibration')
        route = scope_route.route(fixture, True, True, True)
        self.assertIn('marker seg:increase\ncmd scope_wheel up', route)
        self.assertIn('marker seg:decrease\ncmd scope_wheel down', route)
        ticks = scope_route.schedule(route)
        self.assertEqual(len(ticks), 2501)
        self.assertEqual(ticks[800], ('forward', 'seg:forward', 'wpn_zoom+forward'))
        self.assertEqual(ticks[1200], ('increase', 'seg:increase', 'wpn_zoom'))
        self.assertEqual(ticks[-1], ('', '', ''))


@unittest.skipUnless(video, 'Install the optional video dependencies')
class Visual(unittest.TestCase):
    def test_tag(self):
        for tick in (0, 1, 1234, 65535):
            frame = np.zeros((8, 256, 3), np.uint8)
            for i in range(32):
                if (tick | ((~tick & 65535) << 16)) & (1 << i):
                    frame[:, 8 * i : 8 * i + 8] = 255
            self.assertEqual(video.decode_id(frame), tick)
            frame[:, :8] = 255 - frame[:, :8]
            self.assertIsNone(video.decode_id(frame))

    def test_defects(self):
        rng = np.random.default_rng(42)
        image = rng.integers(70, 210, size=(360, 640), dtype=np.uint8)
        cv.circle(image, (320, 180), 63, 20, 11)
        check_defects(self, image)

    def test_state(self):
        row = {'seg': 'walk', 'pip': 1, 'zoom': 1, 'fov': 42, 'pose': [0] * 5}
        for key, value in [('seg', 'stop'), ('pip', 0), ('zoom', 0.5), ('fov', 32), ('pose', [0.04, 0, 0, 0, 0])]:
            self.assertFalse(video.pose_matches(row, dict(row, **{key: value})))
        self.assertEqual(video.intervals([3, 5, 6, 9]), [[3, 3], [5, 6], [9, 9]])


def check_defects(test, image):
    # Identical textured background on both sides, with an explicit movable test reticle.
    left = {i: np.roll(image, i, axis=1) for i in range(8)}
    for frame in left.values():
        cv.drawMarker(frame, (320, 180), 0, cv.MARKER_CROSS, 31, 4)
        cv.rectangle(frame, (343, 155), (359, 173), 245, -1)
    rows = [
        {'seg': 'pan', 'pose': [0, 0, 0, i * 0.003, 0], 'pip': int(i > 0), 'zoom': 1, 'fov': 42, 'inputs': (1, 0)}
        for i in left
    ]
    clean = video.compare([rows, rows], [left, left], 57)
    test.assertEqual(clean['events'], {})
    test.assertEqual(clean['invalid'], {})
    right = {i: f.copy() for i, f in left.items()}
    altered = [r.copy() for r in rows]
    altered[1]['pip'] = 0
    right[2][:] = 0
    right[3][160:201, 300:341] = np.roll(right[3][160:201, 300:341], 10, axis=1)
    cv.circle(right[4], (324, 180), 57, 0, 7)
    right[5][155:174, 343:360] = 40
    right[6] = right[5].copy()
    del right[7]
    result = video.compare([rows, altered], [left, right], 57)
    for t, reason in enumerate(['transition', 'flat_frame', 'reticle', 'edge', 'lens', 'freeze'], 1):
        test.assertIn(reason, result['events'].get(t, []), (t, result['events']))
    test.assertEqual(result['invalid'][7], 'capture')


if __name__ == '__main__':
    unittest.main()
