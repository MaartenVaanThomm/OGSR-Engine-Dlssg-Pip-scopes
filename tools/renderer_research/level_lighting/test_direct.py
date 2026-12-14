#!/usr/bin/env python3
"""Synthetic CPU tests for direct.py. No private data, paths or shader text
is copied or named here; every log/dump pair is generated into a temp
directory and validated in-process against the real direct.analyze.

Author: Muse Code (Muse Spark, T3 Code)

Direct-light model after GPT-6.3 Astra (Codex) n7_direct71.py, generalized to
the logged LEVELBRDF response/sun.
"""

import math
import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np

import direct

W, H = 64, 32
PIX = W * H
FRAMES = (7, 8)
PIP = (8,)
PLAY_DEV = {7: 101, 8: 102}

RESP = [0.95, 0.5, 4.0, 1.0]
SUNU = [0.6, 0.27, 0.0001, 0.0]
SUN_COLOR = [0.9, 0.405, 0.00015, 0.7]
SUN_DIR = [0.0, 0.0, 1.0, 0.0]
# Packed surface-word half patterns: flora (|m-0.15|<=0.04) and metal.
FLORA_HALF = 0x2300  # mat 12/93
METAL_HALF = 0xA300  # mat 76/93

F32 = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]
W32 = lambda v: struct.unpack("<I", struct.pack("<f", v))[0]
HEX8 = lambda v: f"{W32(v):08x}"


def light_words(pos, color, spec, kind, shadow, direction, cos_half, lod, rng):
    scaled = F32(0.95 * F32(rng))
    inv = F32(1.0 / F32(scaled * scaled))
    return [W32(v) for v in pos] + [W32(inv)] + [W32(v) for v in direction] + \
        [W32(cos_half)] + [W32(v) for v in color] + [W32(spec), kind, shadow,
                                                    W32(rng), W32(lod)]


def receipt_words(lights, sun_color=SUN_COLOR, sun_dir=SUN_DIR, active=1):
    view = [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0,
            0.0, 0.0, 0.0, 1.0]
    proj = [2.0, 0.0, 0.0, 0.0, 0.0, 3.0, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0,
            0.5, -0.25, -0.5, 0.0]
    words = [1, len(lights)] + [W32(v) for v in view] + [W32(v) for v in proj]
    words += [W32(0.1)] * 4 + [W32(0.2)] * 4
    words += [W32(v) for v in sun_color] + [W32(v) for v in sun_dir]
    words += [W32(0.0)] * 4 + [W32(0.0), W32(0.0), W32(0.0), active]
    for light in lights:
        words += light
    return words


def view_lights(play, view):
    """One close point light per view, in front of the camera-facing surface;
    color scale varies per view so a stale plane from another view never
    replays clean. Predictions stay below 0.5 so half rounding keeps margin
    under the 0.001 gate."""
    factor = 1 + 0.25 * (play - 7) + (0.25 if view == "pip" else 0)
    color = [0.9 * factor, 0.6 * factor, 0.45 * factor]
    pos = [0.25 * play - 1.5, 1.0 if view == "pip" else 0.0, 1.0]
    return [light_words(pos, color, 0.3, 1, 0,
                        [0.0, 0.0, 0.0], 0.0, 1.0, 10.0)]


def view_words(play, view):
    return receipt_words(view_lights(play, view))


def fnv(words):
    state = 0xCBF29CE484222325
    for word in words:
        for shift in (0, 8, 16, 24):
            state ^= (word >> shift) & 0xFF
            state = (state * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return f"{state:016x}"


def brdf_line(dev, view, resp=RESP, sun=SUNU):
    words = [HEX8(v) for v in resp] + [HEX8(v) for v in sun]
    return f"LEVELBRDF {dev} {view} {' '.join(words)}"


def log_text(dev_plays=None, mutate=None):
    plays = dev_plays if dev_plays is not None else PLAY_DEV
    lines = []
    for play in FRAMES:
        dev = plays[play]
        views = ("pip", "main") if play in PIP else ("main",)
        for view in views:
            words = view_words(play, view)
            lines.append(f"LEVELIVE view {dev} {play} {view} 15 1 {W} {H} 9 "
                         f"{'0' * 16} {' '.join(['00000000'] * 16)}")
            lines.append(f"LEVELLIGHT {dev} {view} 1 0 0 {fnv(words)}")
            for off in range(0, len(words), 16):
                chunk = words[off:off + 16]
                lines.append(f"LEVELLIGHTDATA {dev} {view} {off} "
                             f"{' '.join(f'{w:08x}' for w in chunk)}")
            lines.append(brdf_line(dev, view))
    text = "\n".join(lines) + "\n"
    if mutate is not None:
        text = mutate(text)
    return text


def half_bits(bits):
    return np.float16(np.frombuffer(struct.pack("<H", bits), dtype="<f2")[0])


def plane_bytes(kind, words, mutate_plane=None):
    ids = np.zeros(PIX, dtype="<u4")
    ids[1:] = np.arange(1, PIX, dtype="<u4")
    ids[10] = np.uint32(0x80000001)
    pos = np.zeros((PIX, 4), dtype="<f2")
    # Oct-encoded normal faces the camera (N has -z), so both the sun from
    # -z and the close local light stay lit and specular stays alive.
    pos[1:, 0] = np.float16(0.875)
    pos[1:, 1] = np.float16(0.875)
    pos[1:, 2] = np.float16(2.0)
    pos[1, 3] = half_bits(FLORA_HALF)
    pos[68, 3] = half_bits(METAL_HALF)
    alb = np.zeros((PIX, 4), dtype=np.uint8)
    alb[1:, 0], alb[1:, 1], alb[1:, 2], alb[1:, 3] = 90, 60, 30, 128
    alb[68, 0], alb[68, 1], alb[68, 2] = 200, 100, 50
    fg = np.flatnonzero(ids)
    idx = np.unique(np.concatenate([fg[::67],
                                    np.flatnonzero(ids >= np.uint32(0x80000000))[::31]]))
    y, x = np.divmod(idx, W)
    gb = pos[idx].astype(np.float64)
    ab = alb[idx].astype(np.float64) / 255.0
    resp = np.array(RESP)
    sunu = np.array(SUNU)
    sun, local = direct._predict(x.astype(np.float64), y.astype(np.float64),
                                 gb, ab, np.asarray(words, dtype="<u4"),
                                 resp, sunu[:3].copy(), W, H)
    acc = np.zeros((PIX, 4), dtype="<f2")
    full = np.zeros((PIX, 4), dtype=np.float64)
    full[idx, :3] = sun + local
    acc[idx, :3] = full[idx, :3].astype("<f2")
    if mutate_plane is not None:
        mutate_plane(ids, pos, alb, acc)
    return {f"{kind}.id.raw": ids.tobytes(),
            f"{kind}.position.raw": pos.tobytes(),
            f"{kind}.albedo.raw": alb.tobytes(),
            f"{kind}.accum.raw": acc.tobytes()}


def make_pair(root, log_mutate=None, plane_mutate=None, frames=FRAMES,
              pip=PIP, raw_mutate=None):
    (root / "run.log").write_text(log_text(mutate=log_mutate))
    dump = root / "dump"
    for play in frames:
        folder = dump / f"f{play}"
        folder.mkdir(parents=True)
        views = ("pip", "main") if play in pip else ("main",)
        for view in views:
            words = view_words(play, view)
            for name, data in plane_bytes(view, words,
                                          mutate_plane=plane_mutate).items():
                (folder / name).write_bytes(data)
    if raw_mutate is not None:
        raw_mutate(root)
    return root / "run.log", dump


def analyze(mutate_log=None, mutate_plane=None, frames=FRAMES, pip=PIP,
            raw_mutate=None):
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        log, dump = make_pair(root, mutate_log, mutate_plane, frames, pip,
                              raw_mutate)
        return direct.analyze(str(log), str(dump), list(frames), list(pip),
                              (W, H))


def codes(rep):
    return [entry["code"] for entry in rep["failures"]]


class DirectTests(unittest.TestCase):
    def assert_valid(self, rep):
        self.assertEqual(rep["status"], "valid", rep["failures"])

    def assert_failed(self, rep, code):
        self.assertEqual(rep["status"], "invalid", rep["failures"])
        self.assertIn(code, codes(rep), rep["failures"])

    # ------------------------------------------------------------------ positive
    def test_positive_valid(self):
        rep = analyze()
        self.assert_valid(rep)
        self.assertEqual(rep["parity_claimed"], False)
        self.assertEqual(rep["totals"]["views"], 3)
        self.assertGreater(rep["totals"]["positions"], 0)
        self.assertGreater(rep["totals"]["foreground_pixels"], 0)
        self.assertEqual(rep["totals"]["over_001"], 0)
        self.assertEqual(rep["totals"]["over_01"], 0)
        for view in rep["views"]:
            self.assertTrue(view["complete"])
            self.assertIsNone(view["first_failure"])
            self.assertEqual(view["over_001"], 0)

    def test_positive_report_shape(self):
        rep = analyze()
        self.assert_valid(rep)
        self.assertEqual(rep["size"], {"width": W, "height": H,
                                       "pixels": W * H})
        for view in rep["views"]:
            self.assertEqual(set(view["bytes"]), set(direct.PLANE_BPP))
            for name, size in view["bytes"].items():
                self.assertEqual(size, W * H * direct.PLANE_BPP[name])

    # ------------------------------------------------------------------ log side
    def test_missing_brdf(self):
        def drop(text):
            lines = text.splitlines()
            for i, line in enumerate(lines):
                if line.startswith("LEVELBRDF 101 main"):
                    del lines[i]
                    break
            return "\n".join(lines) + "\n"
        self.assert_failed(analyze(mutate_log=drop), "brdf_missing")

    def test_changed_direct(self):
        def flip(text):
            return text.replace("3f733333 3f000000 40800000",
                                "00000000 3f000000 40800000", 1)
        rep = analyze(mutate_log=flip)
        self.assert_failed(rep, "direct_mismatch")
        bad = [v for v in rep["views"]
               if v["play"] == 7 and v["view"] == "main"][0]
        self.assertGreater(bad["over_001"], 0)
        self.assertIsNotNone(bad["first_failure"])

    def test_ordering_chunks_swapped(self):
        def swap(text):
            lines = text.splitlines()
            data = [i for i, line in enumerate(lines)
                    if line.startswith("LEVELLIGHTDATA 101 main 0 ")
                    or line.startswith("LEVELLIGHTDATA 101 main 16 ")]
            self.assertEqual(len(data), 2)
            lines[data[0]], lines[data[1]] = lines[data[1]], lines[data[0]]
            return "\n".join(lines) + "\n"
        self.assert_failed(analyze(mutate_log=swap), "data_offset")

    def test_malformed_brdf(self):
        def upper(text):
            return text.replace("LEVELBRDF 101 main 3f733333",
                                "LEVELBRDF 101 main 3F733333", 1)
        self.assert_failed(analyze(mutate_log=upper), "line_malformed")

    def test_digest_mismatch(self):
        words = view_words(7, "main")
        bad = f"{words[40]:08x}"
        good = f"{(words[40] ^ 0x1):08x}"

        def flip(text):
            self.assertIn(f" {bad} ", text)
            return text.replace(f" {bad} ", f" {good} ", 1)
        self.assert_failed(analyze(mutate_log=flip), "digest_mismatch")

    def test_summary_count_mismatch(self):
        def flip(text):
            return text.replace("LEVELLIGHT 101 main 1 0 0",
                                "LEVELLIGHT 101 main 0 1 0", 1)
        self.assert_failed(analyze(mutate_log=flip), "light_count_mismatch")

    def test_duplicate_brdf(self):
        def dup(text):
            lines = text.splitlines()
            for i, line in enumerate(lines):
                if line.startswith("LEVELBRDF 101 main"):
                    lines.insert(i + 1, line)
                    break
            return "\n".join(lines) + "\n"
        self.assert_failed(analyze(mutate_log=dup), "brdf_duplicate")

    def test_sampled_order_extra_view(self):
        rep = analyze(frames=(7, 8), pip=(7, 8))
        self.assert_failed(rep, "sampled_order")

    # ------------------------------------------------------------------ validateDirect
    def test_non_gray_metal_replay(self):
        # Pixel 68 carries a non-gray metal albedo (mat 76/93). The metal
        # diffuse tint must use the luminance recomputed AFTER the albedo
        # boost; the stale pre-boost luminance shifts this pixel by 2.1e-4,
        # so the golden pins the fix.
        golden = [0.10370995310815276, 0.008245275107890627,
                  0.00022449831989391057]
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            make_pair(root)
            words = view_words(7, "main")
            folder = root / "dump" / "f7"
            pos = np.frombuffer((folder / "main.position.raw").read_bytes(),
                                dtype="<f2").reshape(PIX, 4)
            alb = np.frombuffer((folder / "main.albedo.raw").read_bytes(),
                                dtype=np.uint8).reshape(PIX, 4)
            gb = pos[[68]].astype(np.float64)
            ab = alb[[68]].astype(np.float64) / 255.0
            sun, local = direct._predict(
                np.array([68 % W], dtype=np.float64),
                np.array([68 // W], dtype=np.float64), gb, ab,
                np.asarray(words, dtype="<u4"), np.array(RESP),
                np.array(SUNU)[:3].copy(), W, H)
            got = (sun + local).ravel().tolist()
            self.assertEqual(len(got), 3)
            for value, want in zip(got, golden):
                self.assertAlmostEqual(value, want, delta=1e-9)

    def test_direct_words_boundaries(self):
        good, inactive = direct.check_direct_words(
            [W32(v) for v in RESP] + [W32(v) for v in SUNU])
        self.assertTrue(good)
        self.assertFalse(inactive)
        bad_z, _ = direct.check_direct_words(
            [W32(11.0), W32(0.5), W32(4.0), W32(1.0)] + [W32(v) for v in SUNU])
        self.assertFalse(bad_z)
        bad_w, _ = direct.check_direct_words(
            [W32(v) for v in RESP] + [W32(0.6), W32(0.27), W32(0.0001), W32(1.0)])
        self.assertFalse(bad_w)
        ok, inactive = direct.check_direct_words([0] * 8)
        self.assertFalse(ok)
        self.assertTrue(inactive)
        nan_bits = struct.unpack("<I", struct.pack("<f", math.nan))[0]
        bad_nan, _ = direct.check_direct_words(
            [W32(v) for v in RESP] + [W32(0.6), W32(0.27), nan_bits, W32(0.0)])
        self.assertFalse(bad_nan)

    def test_inactive_brdf_rejected(self):
        def zero(text):
            return text.replace(brdf_line(101, "main"),
                                f"LEVELBRDF 101 main {' '.join(['00000000'] * 8)}",
                                1)
        self.assert_failed(analyze(mutate_log=zero), "direct_inactive")

    # ------------------------------------------------------------------ dump side
    def test_truncated_plane(self):
        def cut(root):
            path = root / "dump" / "f7" / "main.accum.raw"
            path.write_bytes(path.read_bytes()[:-8])
        self.assert_failed(analyze(raw_mutate=cut), "raw_size_mismatch")

    def test_missing_view(self):
        def drop(root):
            import shutil
            shutil.rmtree(root / "dump" / "f8")
        self.assert_failed(analyze(raw_mutate=drop), "frame_dir_missing")

    def test_zeroed_accum_fails(self):
        def zero(ids, pos, alb, acc):
            acc[:, :] = np.zeros_like(acc)
        rep = analyze(mutate_plane=zero)
        self.assert_failed(rep, "direct_mismatch")
        self.assertGreater(rep["totals"]["over_001"], 0)

    def test_view_drift_stale_plane(self):
        def stale(root):
            src = root / "dump" / "f8" / "main.accum.raw"
            dst = root / "dump" / "f7" / "main.accum.raw"
            dst.write_bytes(src.read_bytes())

        rep = analyze(raw_mutate=stale)
        self.assert_failed(rep, "direct_mismatch")
        bad = [v for v in rep["views"]
               if v.get("complete") and v["play"] == 7 and v["view"] == "main"]
        self.assertTrue(bad and bad[0]["over_001"] > 0)

    def test_all_background_no_foreground(self):
        def bg(ids, pos, alb, acc):
            ids[:] = np.zeros_like(ids)
            pos[:, :] = np.zeros_like(pos)
            alb[:, :] = np.zeros_like(alb)
            acc[:, :] = np.zeros_like(acc)
        self.assert_failed(analyze(mutate_plane=bg), "no_foreground")

    def test_accum_alpha_nonzero(self):
        def alpha(ids, pos, alb, acc):
            acc[5, 3] = np.float16(1.0)
        self.assert_failed(analyze(mutate_plane=alpha), "accum_alpha_nonzero")

    def test_nonfinite_accum(self):
        def nan(ids, pos, alb, acc):
            acc[6, 0] = np.float16(np.inf)
        self.assert_failed(analyze(mutate_plane=nan), "nonfinite_accum")

    def test_nonfinite_predicted_fails_closed(self):
        real = direct._predict

        def broken(*args, **kwargs):
            sun, local = real(*args, **kwargs)
            sun[:] = np.inf
            return sun, local

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = make_pair(root)
            direct._predict = broken
            try:
                rep = direct.analyze(str(log), str(dump), list(FRAMES),
                                     list(PIP), (W, H))
            finally:
                direct._predict = real
        self.assert_failed(rep, "nonfinite_predicted")

    def test_specular_pi_fails(self):
        words = view_words(7, "main")

        def scale(ids, pos, alb, acc):
            gb = pos.astype(np.float64)
            ab = alb.astype(np.float64) / 255.0
            fg = np.flatnonzero(ids)
            sidx = np.unique(np.concatenate(
                [fg[::67], np.flatnonzero(ids >= np.uint32(0x80000000))[::31]]))
            sy, sx = np.divmod(sidx, W)
            zero_ab = np.zeros_like(ab[sidx])
            _, spec_only = direct._predict(
                sx.astype(np.float64), sy.astype(np.float64), gb[sidx],
                zero_ab, np.asarray(words, dtype="<u4"),
                np.array(RESP), np.array(SUNU)[:3].copy(), W, H)
            base = acc[sidx, :3].astype(np.float64)
            acc[sidx, :3] = (base + (math.pi - 1.0) * spec_only).astype("<f2")
        rep = analyze(mutate_plane=scale)
        self.assert_failed(rep, "direct_mismatch")
        self.assertGreater(rep["totals"]["over_001"], 0)

    # ------------------------------------------------------------------ CLI
    def test_cli_exit_codes(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = make_pair(root)
            out = root / "report.json"
            self.assertEqual(direct.main(["--log", str(log), "--dump", str(dump),
                                          "--frames", "7,8", "--pip", "8",
                                          "--size", f"{W}x{H}",
                                          "--output", str(out)]), 0)
            self.assertTrue(out.exists())
            self.assertEqual(direct.main(["--log", str(log), "--dump", str(dump),
                                          "--frames", "7,8", "--pip", "8",
                                          "--size", "0x0"]), 2)
            (dump / "f8" / "pip.accum.raw").unlink()
            self.assertEqual(direct.main(["--log", str(log), "--dump", str(dump),
                                          "--frames", "7,8", "--pip", "8",
                                          "--size", f"{W}x{H}"]), 1)

    def test_pip_subset_usage(self):
        self.assertEqual(direct.main(["--log", "x", "--dump", "y",
                                      "--frames", "7", "--pip", "8",
                                      "--size", f"{W}x{H}"]), 2)


if __name__ == "__main__":
    unittest.main()
