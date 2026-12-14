"""N4.4 atmosphere-cordon checker synthetic positive/negative controls.

Mistral Large 4 (mistral-large-4-0), December 2026. CPU only, no private
captures: all fixtures are synthetic and in-memory.
"""

import struct
import unittest

import numpy as np

import check_atmosphere_cordon as ac
from check_atmosphere_cordon import (
    SKY_RE,
    VP_RE,
    sky_probe,
    sky_rows,
    sky_vals,
    vp_matrix,
    vp_rows,
)
from check_surface_cordon import MAGENTA, check_color
import level_texture


def f32_hex(v):
    return struct.pack(">f", v).hex()


SKY_WORDS = tuple(
    f32_hex(v) for v in
    (0.5, 0.6, 0.7, 0.1, 0.8, 0.8, 0.8, 100.0, 1.0, 1.0, 0.9, 0.0, 0.0, 1.0, 0.2, 0.2, 0.2)
)
IDENTITY_WORDS = tuple(
    "3f800000" if i % 5 == 0 else "00000000" for i in range(16)
)
NAN_WORDS = tuple("7fc00000" if i == 0 else "00000000" for i in range(16))


def log_with(devs, marker, words, prefix=""):
    return "".join(f"{prefix}{marker} {d} main {' '.join(words)}\n" for d in devs)


class MarkerRows(unittest.TestCase):
    def setUp(self):
        self.devs = list(range(1901))

    def test_sky_positive_with_prefixes(self):
        rows = sky_rows(log_with(self.devs, "LEVELSKY", SKY_WORDS, prefix="2026-12-14 00:00:00 "),
                        "vk", self.devs)
        self.assertEqual(len(rows), 1901)
        self.assertEqual(rows[7]["dev"], 7)
        self.assertEqual(rows[0]["words"], SKY_WORDS)

    def test_vp_positive(self):
        rows = vp_rows(log_with(self.devs, "CORDONVP", IDENTITY_WORDS), "r4", self.devs)
        self.assertEqual(len(rows), 1901)
        self.assertEqual(len(rows[0]["words"]), 16)

    def test_malformed_marker_rejected(self):
        with self.assertRaisesRegex(ValueError, "malformed LEVELSKY"):
            sky_rows(log_with(self.devs, "LEVELSKY", SKY_WORDS) + "LEVELSKY error boom\n",
                     "vk", self.devs)

    def test_vp_malformed_marker_rejected(self):
        with self.assertRaisesRegex(ValueError, "malformed CORDONVP"):
            vp_rows(log_with(self.devs, "CORDONVP", IDENTITY_WORDS) + "CORDONVPX 0 main\n",
                    "r4", self.devs)

    def test_wrong_word_count_rejected(self):
        with self.assertRaisesRegex(ValueError, "malformed LEVELSKY"):
            sky_rows(log_with(self.devs, "LEVELSKY", SKY_WORDS[:16]), "vk", self.devs)
        with self.assertRaisesRegex(ValueError, "malformed CORDONVP"):
            vp_rows(log_with(self.devs, "CORDONVP", IDENTITY_WORDS[:15]), "vk", self.devs)

    def test_uppercase_hex_rejected(self):
        bad = tuple(w.upper() for w in SKY_WORDS)
        with self.assertRaisesRegex(ValueError, "malformed LEVELSKY"):
            sky_rows(log_with(self.devs, "LEVELSKY", bad), "vk", self.devs)

    def test_pip_view_rejected(self):
        text = "".join(f"LEVELSKY {d} pip {' '.join(SKY_WORDS)}\n" for d in self.devs)
        with self.assertRaisesRegex(ValueError, "malformed LEVELSKY"):
            sky_rows(text, "vk", self.devs)

    def test_extra_row_rejected(self):
        with self.assertRaisesRegex(ValueError, "stream length"):
            sky_rows(log_with(self.devs, "LEVELSKY", SKY_WORDS)
                     + f"LEVELSKY 1901 main {' '.join(SKY_WORDS)}\n", "vk", self.devs)

    def test_duplicate_dev_rejected(self):
        text = log_with(self.devs, "CORDONVP", IDENTITY_WORDS).replace(
            "CORDONVP 5 main", "CORDONVP 4 main", 1)
        with self.assertRaisesRegex(ValueError, "dev/order"):
            vp_rows(text, "vk", self.devs)

    def test_reordered_rejected(self):
        lines = log_with(self.devs, "LEVELSKY", SKY_WORDS).splitlines(keepends=True)
        lines[3], lines[4] = lines[4], lines[3]
        with self.assertRaisesRegex(ValueError, "dev/order"):
            sky_rows("".join(lines), "r4", self.devs)

    def test_leading_zero_dev_rejected(self):
        text = log_with(self.devs, "LEVELSKY", SKY_WORDS).replace(
            "LEVELSKY 397 main", "LEVELSKY 0397 main", 1)
        with self.assertRaisesRegex(ValueError, "leading zero"):
            sky_rows(text, "vk", self.devs)

    def test_suffix_rejected(self):
        text = log_with(self.devs, "CORDONVP", IDENTITY_WORDS).replace(
            "CORDONVP 397 main " + " ".join(IDENTITY_WORDS),
            "CORDONVP 397 main " + " ".join(IDENTITY_WORDS) + " extra", 1)
        with self.assertRaisesRegex(ValueError, "malformed CORDONVP"):
            vp_rows(text, "vk", self.devs)

    def test_double_marker_rejected(self):
        text = log_with(self.devs, "LEVELSKY", SKY_WORDS).replace(
            "LEVELSKY 397 main", "LEVELSKYX LEVELSKY 397 main", 1)
        with self.assertRaisesRegex(ValueError, "multiple LEVELSKY markers"):
            sky_rows(text, "vk", self.devs)

    def test_regexes(self):
        self.assertEqual(SKY_RE.fullmatch(f"LEVELSKY 7 main {' '.join(SKY_WORDS)}").group(2).split(),
                         list(SKY_WORDS))
        self.assertEqual(VP_RE.fullmatch(f"CORDONVP 7 main {' '.join(IDENTITY_WORDS)}").group(1), "7")


class EnvAndVp(unittest.TestCase):
    def test_sky_vals_positive(self):
        vals = sky_vals(dict(dev=0, words=SKY_WORDS), "vk", 0)
        self.assertEqual(vals.shape, (17,))

    def test_sky_env_invalid_rejected(self):
        bad = list(SKY_WORDS)
        bad[7] = f32_hex(0.05)  # fogFar <= fogNear
        with self.assertRaisesRegex(ValueError, "LEVELSKY"):
            sky_vals(dict(dev=0, words=tuple(bad)), "r4", 3)

    def test_sky_nonfinite_rejected(self):
        bad = tuple("7f800000" if i == 0 else SKY_WORDS[i] for i in range(17))
        with self.assertRaisesRegex(ValueError, "LEVELSKY"):
            sky_vals(dict(dev=0, words=bad), "vk", 0)

    def test_vp_identity_finite_positive(self):
        m = vp_matrix(dict(dev=0, words=IDENTITY_WORDS), "r4", 0)
        np.testing.assert_array_equal(np.asarray(m), np.eye(4, dtype=np.float32))

    def test_vp_nan_rejected(self):
        with self.assertRaisesRegex(ValueError, "nonfinite"):
            vp_matrix(dict(dev=0, words=NAN_WORDS), "vk", 1)


def _sky_frame(vp, vals, width, height):
    """All-sky synthetic frame: id 0 everywhere, color from the oracle."""
    id_arr = np.zeros(width * height, dtype="<u4")
    color = np.zeros((width * height, 4), dtype=np.uint8)
    for py in range(0, height, ac.SKY_GRID_STRIDE):
        for px in range(0, width, ac.SKY_GRID_STRIDE):
            r, g, b, a, _ = ac.sky_pixel_rgba(vp, vals, px, py, width, height)
            color[py * width + px] = (r, g, b, a)
    return color.tobytes(), id_arr


class SkyProbe(unittest.TestCase):
    def setUp(self):
        self._w, self._h = ac.WIDTH, ac.HEIGHT
        ac.WIDTH = ac.HEIGHT = 64
        self.vals = sky_vals(dict(dev=0, words=SKY_WORDS), "t", 0)
        self.vp = vp_matrix(dict(dev=0, words=IDENTITY_WORDS), "t", 0)

    def tearDown(self):
        ac.WIDTH, ac.HEIGHT = self._w, self._h

    def test_positive(self):
        color, id_arr = _sky_frame(self.vp, self.vals, 64, 64)
        probe = sky_probe(color, id_arr, self.vp, self.vals, "play 50")
        self.assertEqual(probe["max_rgb_delta"], 0)
        self.assertEqual(probe["checked"], 4)
        self.assertEqual(probe["sky_pixels"], 64 * 64)

    def test_corrupt_sky_pixel_rejected(self):
        color, id_arr = _sky_frame(self.vp, self.vals, 64, 64)
        buf = bytearray(color)
        buf[0] = min(buf[0] + 5, 255)
        with self.assertRaisesRegex(ValueError, "sky oracle max RGB code diff"):
            sky_probe(bytes(buf), id_arr, self.vp, self.vals, "play 50")

    def test_one_code_tolerated(self):
        color, id_arr = _sky_frame(self.vp, self.vals, 64, 64)
        buf = bytearray(color)
        buf[0] = min(buf[0] + 1, 255)
        probe = sky_probe(bytes(buf), id_arr, self.vp, self.vals, "play 50")
        self.assertEqual(probe["max_rgb_delta"], 1)

    def test_rim_excluded_from_tolerance(self):
        color, id_arr = _sky_frame(self.vp, self.vals, 64, 64)
        buf = bytearray(color)
        buf[0] = min(buf[0] + 200, 255)  # corrupt the first grid pixel
        real = ac.sky_pixel_rgba
        ac.sky_pixel_rgba = lambda vp, vals, x, y, w, h: (0, 0, 0, 255, 0.99999) \
            if (x, y) == (0, 0) else real(vp, vals, x, y, w, h)
        try:
            probe = sky_probe(bytes(buf), id_arr, self.vp, self.vals, "play 50")
        finally:
            ac.sky_pixel_rgba = real
        self.assertEqual(probe["rim_excluded"], 1)
        self.assertEqual(probe["checked"], 3)
        self.assertEqual(probe["max_rgb_delta"], 0)

    def test_foreground_pixels_skipped(self):
        color, id_arr = _sky_frame(self.vp, self.vals, 64, 64)
        id_arr[0] = 5  # foreground pixel on the grid: not probed
        probe = sky_probe(color, id_arr, self.vp, self.vals, "play 50")
        self.assertEqual(probe["checked"], 3)
        self.assertEqual(probe["sky_pixels"], 64 * 64 - 1)


def _color_plane(pixels):
    return np.array(pixels, dtype=np.uint8).tobytes()


class AtmosphereColor(unittest.TestCase):
    """check_color with atmosphere=True: sky background opaque, diagnostic
    magenta still enforced, and the N4.2 default unchanged (control)."""

    def setUp(self):
        # 2x2: pixel 0 foreground diagnostic (id 1), rest background.
        self.id_arr = np.array([1, 0, 0, 0], dtype="<u4")
        self.rows = [(0, 0, 3)]  # visual 0 -> material 3 (kind 0 diagnostic)
        self.kinds = {3: level_texture.KIND_DIAGNOSTIC}

    def test_sky_background_opaque_positive(self):
        color = _color_plane([[255, 0, 255, 255], [10, 20, 30, 255], [1, 2, 3, 255], [0, 0, 0, 255]])
        m = check_color(color, self.id_arr, self.rows, self.kinds, "t", atmosphere=True)
        self.assertEqual(m["foreground_pixels"], 1)
        self.assertEqual(m["diagnostic_pixels"], 1)

    def test_sky_background_transparent_rejected(self):
        color = _color_plane([[255, 0, 255, 255], [0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0]])
        with self.assertRaisesRegex(ValueError, "sky background alpha"):
            check_color(color, self.id_arr, self.rows, self.kinds, "t", atmosphere=True)

    def test_diagnostic_not_magenta_rejected_with_sky(self):
        color = _color_plane([[255, 0, 254, 255], [10, 20, 30, 255], [1, 2, 3, 255], [0, 0, 0, 255]])
        with self.assertRaisesRegex(ValueError, "not magenta"):
            check_color(color, self.id_arr, self.rows, self.kinds, "t", atmosphere=True)

    def test_foreground_alpha_rejected_with_sky(self):
        color = _color_plane([[255, 0, 255, 254], [10, 20, 30, 255], [1, 2, 3, 255], [0, 0, 0, 255]])
        with self.assertRaisesRegex(ValueError, "foreground alpha"):
            check_color(color, self.id_arr, self.rows, self.kinds, "t", atmosphere=True)

    def test_control_default_unchanged(self):
        # N4.2 default: transparent black background still required, opaque
        # background rejected — the atmosphere flag must not leak.
        color = _color_plane([[255, 0, 255, 255], [0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0]])
        check_color(color, self.id_arr, self.rows, self.kinds, "t")
        opaque = _color_plane([[255, 0, 255, 255], [10, 20, 30, 255], [1, 2, 3, 255], [0, 0, 0, 255]])
        with self.assertRaisesRegex(ValueError, "transparent black"):
            check_color(opaque, self.id_arr, self.rows, self.kinds, "t")

    def test_magenta_constant(self):
        self.assertEqual(MAGENTA, (255, 0, 255, 255))


if __name__ == "__main__":
    unittest.main()
