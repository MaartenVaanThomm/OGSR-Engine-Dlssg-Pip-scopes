#!/usr/bin/env python3
"""Synthetic CPU tests for deferred.py. No private data, paths or shader text
is copied or named here; every dump/control pair is generated into a temp
directory and validated in-process against the real deferred.analyze.

Author: Nemotron 3 Ultra (T3 Code)
Fixture rewrite: GLM 5.3 Flash (Z.ai, T3 Code), aligned to the actual flat
f<play> layout (main.* plus pip.* files, main.hands on main only, no extra
receipt file), the documented failure codes and the gbuffer reference
encoders (the previous fixtures invented per-view folders, a .receipt file
and undocumented tokens).
"""

import json
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

import deferred
import gbuffer as gb

W, H = 4, 2
PIX = W * H

# IEEE-754 half bit patterns reused by the mutations.
H_ZERO = 0x0000
H_ONE = 0x3C00     # half 1.0
H_1_5 = 0x3E00     # half 1.5
H_NAN = 0x7E00     # half NaN

INV_GAMMA = 1.0 / 2.2
HANDS_ID = 0xE0000001
HANDS_PIXEL = PIX - 1  # last pixel of main carries the hand-flagged id
CTRL_RGB = 128         # constant input-only control display code

NORMALS = [(0, 0, 1), (1, 0, 0), (0, 1, 0), (-1, 0, 0),
           (0, -1, 0), (0, 0, -1), (-0.577, -0.577, -0.577), (0.577, 0.577, 0.577)]

DEFERRED_NAMES = ("position.raw", "albedo.raw", "accum.raw", "scene.raw")
WEATHER_NAMES = ("sky.raw", "weather.raw")
RECEIPT_NAMES = ("issued", "trees", "rigid", "skin")


# ----------------------------------------------------------------- plane builders
def scene_values(view, mult=1.0):
    """(PIX, 4) float64 scene; pixel 0 is sky, pixel 1 exceeds 1 before SDR."""
    rows = np.zeros((PIX, 4), dtype=np.float64)
    rows[0] = (0.06, 0.08, 0.12, 1.0)
    for i in range(1, PIX):
        r = 2.5 if i == 1 else 0.3 + 0.15 * (i % 5)
        rows[i] = (r * mult, 0.2 + 0.1 * (i % 3), 0.15, 1.0)
    return rows


def display_bytes(half_rows):
    """Display plane matching deferred.py's pow(saturate(scene),1/2.2) read."""
    v = half_rows.astype(np.float32).astype(np.float64)
    sat = np.clip(v[:, :3], 0.0, 1.0) ** INV_GAMMA * 255.0
    with np.errstate(invalid="ignore"):
        rgb = np.floor(sat + 0.5).astype(np.int32)
    rgb[~np.isfinite(v).all(axis=1)] = 0
    out = np.empty((PIX, 4), dtype=np.uint8)
    out[:, :3] = rgb
    out[:, 3] = 255
    return out.tobytes()


def id_bytes(view):
    ids = list(range(PIX))  # pixel 0 background, the rest foreground
    if view == "main":
        ids[HANDS_PIXEL] = HANDS_ID
    return struct.pack(f"<{PIX}I", *ids)


def depth_bytes(view):
    out = bytearray()
    for i in range(PIX):
        if i == 0:
            out += struct.pack("<f", 1.0)
        elif view == "main" and i == HANDS_PIXEL:
            out += struct.pack("<f", 0.01)  # hands stay within 0.02
        else:
            out += struct.pack("<f", 0.1 + 0.05 * ((i - 1) % 6))
    return bytes(out)


def position_bytes(view):
    out = bytearray()
    for i in range(PIX):
        if i == 0:
            out += bytes(8)
            continue
        ox, oy = gb.pack_oct_normal(NORMALS[i % len(NORMALS)])
        bits = gb.pack_hemi_mtl_bits((i * 31) % 256, (i * 7) % 32)
        out += struct.pack("<2e", ox, oy)
        out += struct.pack("<e", 0.5 + 0.05 * (i % 4))
        out += struct.pack("<H", gb.f32_bits_to_half_words(bits))
    return bytes(out)


def albedo_bytes(gloss):
    out = bytearray()
    for i in range(PIX):
        if i == 0:
            out += bytes(4)
        else:
            out += struct.pack("<4B", (i * 37) % 256, (i * 53) % 256,
                               (i * 97) % 256, gloss)  # A is gloss, not alpha
    return bytes(out)


def accum_bytes():
    out = bytearray()
    for i in range(PIX):
        if i == 0:
            out += bytes(8)
        else:
            out += struct.pack("<4e", 0.25 + 0.05 * (i % 4), 0.1, 0.3, 0.0)
    return bytes(out)


def receipt_bytes(empty):
    if empty:
        return {name: b"" for name in RECEIPT_NAMES}
    return {"issued": b"\x11\x22\x33", "trees": b"",
            "rigid": b"\x44" * 8, "skin": b"\x55\x66"}


def sky_rows():
    """(PIX, 4) float64 sky draw; uniform nonzero RGB, alpha exactly 0."""
    rows = np.zeros((PIX, 4), dtype=np.float64)
    rows[:, 0], rows[:, 1], rows[:, 2] = 0.35, 0.30, 0.25
    return rows


def weather_rows():
    """(PIX, 4) float64 post-cloud weather; clouds touch foreground pixels."""
    rows = sky_rows()
    rows[1, :3] += (0.20, 0.10, 0.00)  # foreground pixel 1 under cloud
    rows[2, :3] += (0.00, 0.15, 0.25)  # foreground pixel 2 under cloud
    rows[:, 3] = 0.5  # weather alpha is finite-only, not a fixed value
    return rows


def view_files(view, *, control, mult=1.0, gloss=128, empty_receipts=False,
               weather=False):
    """Exact file set of one view folder; control carries common files only."""
    scene = np.asarray(scene_values(view, mult), dtype=np.float16).reshape(PIX, 4)
    sky = wth = None
    if weather and not control:
        sky = np.asarray(sky_rows(), dtype=np.float16).reshape(PIX, 4)
        wth = np.asarray(weather_rows(), dtype=np.float16).reshape(PIX, 4)
        with np.errstate(invalid="ignore", over="ignore"):
            scene[0, :3] = (wth[0, :3].astype(np.float32).astype(np.float64)
                            ** 2.2)
    files = {f"{view}.id.raw": id_bytes(view),
             f"{view}.depth.raw": depth_bytes(view),
             f"{view}.color.raw": display_bytes(scene) if not control else
             bytes([CTRL_RGB, CTRL_RGB, CTRL_RGB, 255]) * PIX,
             f"{view}.position.raw": position_bytes(view),
             f"{view}.albedo.raw": albedo_bytes(gloss),
             f"{view}.accum.raw": accum_bytes(),
             f"{view}.scene.raw": scene.tobytes()}
    if sky is not None:
        files[f"{view}.sky.raw"] = sky.tobytes()
        files[f"{view}.weather.raw"] = wth.tobytes()
    for name, data in receipt_bytes(empty_receipts).items():
        files[f"{view}.{name}"] = data
    if view == "main":
        files["main.hands"] = b"" if empty_receipts else b"HND" * 2
    if control:
        files = {name: data for name, data in files.items()
                 if not name.endswith(DEFERRED_NAMES)}
    return files


def make_pair(root, pip=(2,), frames=(1, 2), mult=1.0, gloss=128,
              empty_receipts=False, weather=False):
    """Valid matched dump/control pair under root; returns (dump, control)."""
    dump, control = root / "dump", root / "control"
    for play in frames:
        views = ("main", "pip") if play in pip else ("main",)
        for sub in (dump, control):
            folder = sub / f"f{play}"
            folder.mkdir(parents=True)
            for view in views:
                files = view_files(view, control=sub is control, mult=mult,
                                   gloss=gloss, empty_receipts=empty_receipts,
                                   weather=weather)
                for name, data in files.items():
                    (folder / name).write_bytes(data)
    return dump, control


# ----------------------------------------------------------------- mutation helpers
def poke(root, play, view, name, data):
    (root / f"f{play}" / f"{view}.{name}").write_bytes(data)


def poke_pair(dump, control, play, view, name, data):
    # id/depth are byte-compared against the control, so mutations hit both.
    poke(dump, play, view, name, data)
    poke(control, play, view, name, data)


def patch(path, offset, fmt, value):
    data = bytearray(path.read_bytes())
    struct.pack_into(fmt, data, offset, value)
    path.write_bytes(bytes(data))


def patch_pair(dump, control, rel, offset, fmt, value):
    for root in (dump, control):
        patch(root / rel, offset, fmt, value)


def set_scene(dump, play, view, rows):
    """Rewrite one view's scene plane and its matching display plane."""
    half = np.asarray(rows, dtype=np.float16).reshape(PIX, 4)
    poke(dump, play, view, "scene.raw", half.tobytes())
    poke(dump, play, view, "color.raw", display_bytes(half))


def all_background(dump, control):
    for root in (dump, control):
        for folder in sorted(root.iterdir()):
            for path in folder.iterdir():
                if path.name.endswith(".id.raw"):
                    path.write_bytes(bytes(PIX * 4))
                elif path.name.endswith(".depth.raw"):
                    path.write_bytes(struct.pack(f"<{PIX}f", *([1.0] * PIX)))
    for folder in sorted(dump.iterdir()):
        for path in folder.iterdir():
            if path.name.endswith((".position.raw", ".accum.raw")):
                path.write_bytes(bytes(PIX * 8))
            elif path.name.endswith(".albedo.raw"):
                path.write_bytes(bytes(PIX * 4))


def copy_display_to_control(dump, control):
    for folder in sorted(control.iterdir()):
        for path in folder.iterdir():
            if path.name.endswith(".color.raw"):
                path.write_bytes((dump / folder.name / path.name).read_bytes())


def analyze(mutate=None, frames=(1, 2), run_pip=(2,), build_pip=(2,),
            size=(W, H), mult=1.0, gloss=128, empty_receipts=False,
            weather=False):
    with tempfile.TemporaryDirectory() as td:
        dump, control = make_pair(Path(td), pip=build_pip, mult=mult,
                                  gloss=gloss, empty_receipts=empty_receipts,
                                  weather=weather)
        if mutate is not None:
            mutate(dump, control)
        return deferred.analyze(str(dump), str(control), list(frames),
                                list(run_pip), size, weather)


def read_half(path):
    return np.frombuffer(path.read_bytes(), dtype="<f2").reshape(PIX, 4).copy()


def write_half(path, rows):
    path.write_bytes(np.asarray(rows, dtype=np.float16).reshape(PIX, 4)
                     .tobytes())


def retarget_scene_to_weather(dump, play, view):
    """Rewrite one view's sky pixel from its weather plane, display matched."""
    folder = dump / f"f{play}"
    wth = read_half(folder / f"{view}.weather.raw")
    scn = read_half(folder / f"{view}.scene.raw")
    with np.errstate(invalid="ignore", over="ignore"):
        scn[0, :3] = (wth[0, :3].astype(np.float32).astype(np.float64) ** 2.2)
    write_half(folder / f"{view}.scene.raw", scn)
    full = np.asarray(scn, dtype=np.float16).reshape(PIX, 4)
    (folder / f"{view}.color.raw").write_bytes(display_bytes(full))


def foregroundize(dump, control, play, view):
    """Turn pixel 0 of one view into foreground on both roots (dump planes
    made consistent); the run keeps sky pixels on the other views."""
    patch_pair(dump, control, f"f{play}/{view}.id.raw", 0 * 4, "<I", 7)
    patch_pair(dump, control, f"f{play}/{view}.depth.raw", 0 * 4, "<f", 0.3)
    folder = dump / f"f{play}"
    ox, oy = gb.pack_oct_normal(NORMALS[0])
    bits = gb.pack_hemi_mtl_bits(11, 3)
    patch(folder / f"{view}.position.raw", 0 * 8 + 0, "<e", ox)
    patch(folder / f"{view}.position.raw", 0 * 8 + 2, "<e", oy)
    patch(folder / f"{view}.position.raw", 0 * 8 + 4, "<e", 0.5)
    patch(folder / f"{view}.position.raw", 0 * 8 + 6, "<H",
          gb.f32_bits_to_half_words(bits))
    patch(folder / f"{view}.accum.raw", 0 * 8, "<e", 1.0)


def codes(rep):
    return [entry["code"] for entry in rep["failures"]]


# ----------------------------------------------------------------- fixture sanity
class PackedWordFixtureTests(unittest.TestCase):
    def test_packed_w_half_roundtrip(self):
        for mtl in (0, 7, 16, 17, 31):
            bits = gb.pack_hemi_mtl_bits(200, mtl)
            half = gb.f32_bits_to_half_words(bits)
            widened = (np.frombuffer(struct.pack("<H", half), dtype="<f2")
                       .astype("<f4").view("<u4"))
            self.assertEqual(int(widened[0]), bits)


# ----------------------------------------------------------------- tests
class DeferredTests(unittest.TestCase):
    def assert_valid(self, rep):
        self.assertEqual(rep["status"], "valid", rep["failures"])

    def assert_failed(self, rep, code, exact=True):
        self.assertEqual(rep["status"], "invalid", rep["failures"])
        if exact:
            self.assertEqual(set(codes(rep)), {code}, rep["failures"])
        else:
            self.assertIn(code, codes(rep), rep["failures"])

    # ------------------------------------------------------------------ positive
    def test_base_pair_valid(self):
        rep = analyze()
        self.assert_valid(rep)
        self.assertEqual(rep["parity_claimed"], False)
        totals = rep["totals"]
        self.assertEqual(totals["views"], 3)
        self.assertEqual(totals["foreground_pixels"], 21)
        self.assertEqual(totals["background_pixels"], 3)
        self.assertGreater(totals["changed_rgb_pixels"], 0)
        self.assertEqual(totals["accum_nonzero_pixels"], 21)
        self.assertEqual(totals["transfer_max_byte_diff"], 0)
        self.assertTrue(all(view["complete"] for view in rep["views"]))
        self.assertTrue(any(view["play"] == 2 and view["view"] == "pip"
                            for view in rep["views"]))
        self.assertTrue(any(view["scene"]["rgb_max"] > 1.0 for view in rep["views"]))

    def test_scene_rgb_above_one_accepted(self):
        rep = analyze(mult=3.0)
        self.assert_valid(rep)
        self.assertTrue(all(view["scene"]["rgb_max"] > 3.0 for view in rep["views"]))

    def test_all_receipts_empty_accepted(self):
        self.assert_valid(analyze(empty_receipts=True))

    def test_albedo_alpha_is_gloss_not_alpha(self):
        # A gloss byte of 0 is a legal foreground albedo; no alpha rule exists.
        self.assert_valid(analyze(gloss=0))

    # ------------------------------------------------------------------ structure
    def test_missing_dump_frame_dir(self):
        def mutate(dump, control):
            shutil.rmtree(dump / "f2")
        self.assert_failed(analyze(mutate=mutate), "frame_dir_missing")

    def test_extra_dump_frame_dir(self):
        def mutate(dump, control):
            (dump / "f3").mkdir()
        self.assert_failed(analyze(mutate=mutate), "extra_frame")

    def test_missing_control_frame_dir(self):
        # The root scan reports control_frame_missing while the per-play
        # folder probe reports frame_dir_missing for the control side too.
        def mutate(dump, control):
            shutil.rmtree(control / "f2")
        rep = analyze(mutate=mutate)
        self.assertEqual(set(codes(rep)),
                         {"control_frame_missing", "frame_dir_missing"},
                         rep["failures"])

    def test_extra_control_frame_dir(self):
        def mutate(dump, control):
            (control / "f3").mkdir()
        self.assert_failed(analyze(mutate=mutate), "control_extra_frame")

    def test_missing_dump_plane(self):
        def mutate(dump, control):
            (dump / "f2" / "pip.scene.raw").unlink()
        self.assert_failed(analyze(mutate=mutate), "missing_file")

    def test_missing_control_plane(self):
        # The control carries common files only; a missing common file on the
        # control side is the same exact-set failure as on the dump side.
        def mutate(dump, control):
            (control / "f2" / "pip.color.raw").unlink()
        self.assert_failed(analyze(mutate=mutate), "missing_file")

    def test_extra_receipt_file_rejected(self):
        def mutate(dump, control):
            (dump / "f1" / "main.receipt").write_bytes(b"bogus")
        self.assert_failed(analyze(mutate=mutate), "extra_file")

    def test_hands_file_on_pip_rejected(self):
        def mutate(dump, control):
            (dump / "f2" / "pip.hands").write_bytes(b"HND")
        self.assert_failed(analyze(mutate=mutate), "extra_file")

    def test_truncated_dump_plane(self):
        def mutate(dump, control):
            path = dump / "f1" / "main.accum.raw"
            path.write_bytes(path.read_bytes()[:-2])
        self.assert_failed(analyze(mutate=mutate), "raw_size_mismatch")

    def test_truncated_control_plane(self):
        def mutate(dump, control):
            path = control / "f1" / "main.depth.raw"
            path.write_bytes(path.read_bytes()[:-4])
        self.assert_failed(analyze(mutate=mutate), "raw_size_mismatch")

    def test_grown_dump_plane(self):
        def mutate(dump, control):
            path = dump / "f1" / "main.albedo.raw"
            path.write_bytes(path.read_bytes() + bytes(8))
        self.assert_failed(analyze(mutate=mutate), "raw_size_mismatch")

    # ------------------------------------------------------------------ common pair
    def test_id_plane_control_mismatch(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.id.raw", 1 * 4, "<I", 0x7FFFFFFF)
        self.assert_failed(analyze(mutate=mutate), "common_byte_mismatch")

    def test_depth_plane_control_mismatch(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.depth.raw", 2 * 4, "<f", 0.9)
        self.assert_failed(analyze(mutate=mutate), "common_byte_mismatch")

    def test_receipt_content_mismatch(self):
        def mutate(dump, control):
            poke(dump, 1, "main", "issued", b"\x11\x22\x34")
        self.assert_failed(analyze(mutate=mutate), "receipt_byte_mismatch")

    def test_receipt_size_mismatch(self):
        def mutate(dump, control):
            poke(control, 1, "main", "rigid", b"\x44" * 9)
        self.assert_failed(analyze(mutate=mutate), "receipt_byte_mismatch")

    def test_hands_receipt_mismatch(self):
        def mutate(dump, control):
            poke(dump, 1, "main", "hands", b"HNT" * 2)
        self.assert_failed(analyze(mutate=mutate), "receipt_byte_mismatch")

    def test_identical_display_rejected(self):
        self.assert_failed(analyze(mutate=copy_display_to_control),
                           "no_changed_rgb")

    # ------------------------------------------------------------------ pixels
    def test_background_depth_not_one(self):
        def mutate(dump, control):
            patch_pair(dump, control, "f1/main.depth.raw", 0, "<f", 0.5)
        self.assert_failed(analyze(mutate=mutate), "bg_depth_not_one")

    def test_foreground_depth_at_one(self):
        def mutate(dump, control):
            patch_pair(dump, control, "f1/main.depth.raw", 1 * 4, "<f", 1.0)
        self.assert_failed(analyze(mutate=mutate), "fg_depth_out_of_range")

    def test_depth_nan(self):
        def mutate(dump, control):
            patch_pair(dump, control, "f1/main.depth.raw", 1 * 4, "<f", np.nan)
        self.assert_failed(analyze(mutate=mutate), "nonfinite_depth", exact=False)

    def test_hands_id_on_pip(self):
        def mutate(dump, control):
            patch_pair(dump, control, "f2/pip.id.raw", 1 * 4, "<I", 0xE0000002)
        self.assert_failed(analyze(mutate=mutate), "hands_in_pip")

    def test_hands_depth_above_limit(self):
        def mutate(dump, control):
            patch_pair(dump, control, "f1/main.depth.raw",
                       HANDS_PIXEL * 4, "<f", 0.5)
        self.assert_failed(analyze(mutate=mutate), "hands_depth_out_of_range")

    def test_position_z_nan(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.position.raw", 1 * 8 + 4, "<H", H_NAN)
        self.assert_failed(analyze(mutate=mutate), "nonfinite_position",
                           exact=False)

    def test_oct_component_above_one(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.position.raw", 1 * 8, "<H", H_1_5)
        self.assert_failed(analyze(mutate=mutate), "oct_out_of_range")

    def test_foreground_view_depth_zero(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.position.raw", 1 * 8 + 4, "<H", H_ZERO)
        self.assert_failed(analyze(mutate=mutate), "view_depth_nonpositive")

    def test_background_position_word_not_zero(self):
        # A correctly half-encoded packed word is still illegal on background.
        def mutate(dump, control):
            patch(dump / "f1" / "main.position.raw", 0 * 8 + 6, "<H", H_ONE)
        self.assert_failed(analyze(mutate=mutate), "bg_plane_not_zero")

    def test_foreground_packed_word_zero(self):
        # half 0 widens to 0x00000000: must-be-set and guard bits both clear.
        def mutate(dump, control):
            patch(dump / "f1" / "main.position.raw", 1 * 8 + 6, "<H", H_ZERO)
        self.assert_failed(analyze(mutate=mutate), "packed_word_structure")

    def test_background_albedo_not_zero(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.albedo.raw", 0 * 4 + 3, "<B", 9)
        self.assert_failed(analyze(mutate=mutate), "bg_plane_not_zero")

    def test_background_accum_not_zero(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.accum.raw", 0 * 8, "<e", 1.0)
        self.assert_failed(analyze(mutate=mutate), "bg_plane_not_zero")

    def test_accum_nan(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.accum.raw", 1 * 8 + 6, "<H", H_NAN)
        self.assert_failed(analyze(mutate=mutate), "nonfinite_accum")

    def test_accum_negative(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.accum.raw", 1 * 8, "<e", -0.5)
        self.assert_failed(analyze(mutate=mutate), "negative_accum")

    def test_scene_rgb_nan(self):
        def mutate(dump, control):
            rows = scene_values("main")
            rows[1, 0] = np.nan
            set_scene(dump, 1, "main", rows)
        self.assert_failed(analyze(mutate=mutate), "nonfinite_scene")

    def test_scene_rgb_negative(self):
        def mutate(dump, control):
            rows = scene_values("main")
            rows[1, 2] = -0.25
            set_scene(dump, 1, "main", rows)
        self.assert_failed(analyze(mutate=mutate), "negative_scene")

    def test_scene_alpha_not_one(self):
        def mutate(dump, control):
            rows = scene_values("main")
            rows[1, 3] = 0.5
            set_scene(dump, 1, "main", rows)
        self.assert_failed(analyze(mutate=mutate), "scene_alpha_not_one")

    def test_display_alpha_not_255(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.color.raw", 1 * 4 + 3, "<B", 128)
        self.assert_failed(analyze(mutate=mutate), "display_alpha_not_255")

    def test_display_transfer_mismatch(self):
        def mutate(dump, control):
            path = dump / "f1" / "main.color.raw"
            data = bytearray(path.read_bytes())
            data[1 * 4] = (data[1 * 4] + 8) % 256  # always > 1 code away
            path.write_bytes(bytes(data))
        self.assert_failed(analyze(mutate=mutate), "transfer_mismatch")

    # ------------------------------------------------------------------ pip and coverage
    def test_pip_files_without_pip_request(self):
        self.assert_failed(analyze(run_pip=()), "extra_file", exact=False)

    def test_pip_request_without_pip_files(self):
        self.assert_failed(analyze(build_pip=()), "missing_file", exact=False)

    def test_no_foreground(self):
        self.assert_failed(analyze(mutate=all_background), "no_foreground",
                           exact=False)

    def test_no_accumulation(self):
        def mutate(dump, control):
            for folder in sorted(dump.iterdir()):
                for path in folder.iterdir():
                    if path.name.endswith(".accum.raw"):
                        path.write_bytes(bytes(PIX * 8))
        self.assert_failed(analyze(mutate=mutate), "no_accumulation")


# ------------------------------------------------------------------ weather gate
class WeatherTests(unittest.TestCase):
    def assert_valid(self, rep):
        self.assertEqual(rep["status"], "valid", rep["failures"])

    def assert_failed(self, rep, code, exact=True):
        self.assertEqual(rep["status"], "invalid", rep["failures"])
        if exact:
            self.assertEqual(set(codes(rep)), {code}, rep["failures"])
        else:
            self.assertIn(code, codes(rep), rep["failures"])

    def analyze(self, **kwargs):
        kwargs.setdefault("weather", True)
        return analyze(**kwargs)

    # ------------------------------------------------------------------ positive
    def test_weather_valid(self):
        rep = self.analyze()
        self.assert_valid(rep)
        self.assertTrue(rep["weather"])
        totals = rep["totals"]
        self.assertEqual(totals["sky_pixels"], 3)
        self.assertGreater(totals["cloud_changed_rgb_pixels"], 0)
        self.assertIsNotNone(totals["conversion_max_abs_error"])
        self.assertGreater(totals["sky_rgb_max"], 0.0)
        self.assertGreater(totals["weather_rgb_max"], 0.0)
        for view in rep["views"]:
            self.assertIn("weather", view)
            self.assertEqual(view["weather"]["sky_pixels"], 1)
            self.assertGreater(view["weather"]["cloud_changed_rgb_pixels"], 0)
            for suffix in WEATHER_NAMES:
                entry = view["files"][f"{view['view']}.{suffix}"]
                self.assertEqual(entry["bytes"], PIX * 8)
                self.assertEqual(len(entry["sha256"]), 64)

    def test_weather_above_one_accepted(self):
        def mutate(dump, control):
            wth = weather_rows()
            wth[0, :3] = 2.0
            for play in (1, 2):
                for view in ("main",) if play == 1 else ("main", "pip"):
                    folder = dump / f"f{play}"
                    write_half(folder / f"{view}.weather.raw",
                               np.asarray(wth, dtype=np.float16))
                    retarget_scene_to_weather(dump, play, view)
        rep = self.analyze(mutate=mutate)
        self.assert_valid(rep)
        self.assertGreater(rep["totals"]["weather_rgb_max"], 1.0)

    def test_foreground_untouched_by_conversion(self):
        # Break the scene/weather relation on a foreground pixel only, with
        # the display still matched: the sky-only gate must stay silent.
        def mutate(dump, control):
            folder = dump / "f1"
            scn = read_half(folder / "main.scene.raw")
            scn[1, :3] = (9.0, 9.0, 9.0)
            write_half(folder / "main.scene.raw", scn)
            (folder / "main.color.raw").write_bytes(
                display_bytes(np.asarray(scn, dtype=np.float16)))
            wth = read_half(folder / "main.weather.raw")
            wth[1, :3] = (0.01, 0.01, 0.01)
            write_half(folder / "main.weather.raw", wth)
        self.assert_valid(self.analyze(mutate=mutate))

    def test_empty_background_view_accepted(self):
        def mutate(dump, control):
            foregroundize(dump, control, 2, "pip")
        rep = self.analyze(mutate=mutate)
        self.assert_valid(rep)
        pip = next(view for view in rep["views"]
                   if view["play"] == 2 and view["view"] == "pip")
        self.assertEqual(pip["weather"]["sky_pixels"], 0)
        self.assertGreater(rep["totals"]["sky_pixels"], 0)

    def test_transfer_nan_silenced(self):
        # A non-finite scene still fails, but must not raise RuntimeWarning
        # at the display transfer rounding.
        import warnings
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            def mutate(dump, control):
                # NaN on a foreground half only; the sky pixel keeps its
                # weather retarget and the transfer masks this row.
                patch(dump / "f1" / "main.scene.raw", 1 * 8, "<e",
                      float("nan"))
            rep = self.analyze(mutate=mutate)
        self.assert_failed(rep, "nonfinite_scene")

    # ------------------------------------------------------------------ structure
    def test_weather_planes_require_flag(self):
        # A weather pair analysed without the flag keeps the strict old
        # inventory: the extra planes are rejected.
        with tempfile.TemporaryDirectory() as td:
            dump, control = make_pair(Path(td), weather=True)
            rep = deferred.analyze(str(dump), str(control), [1, 2], [2],
                                   (W, H), False)
        self.assert_failed(rep, "extra_file", exact=False)

    def test_control_weather_extra_rejected(self):
        def mutate(dump, control):
            sky = np.asarray(sky_rows(), dtype=np.float16).tobytes()
            (control / "f1" / "main.sky.raw").write_bytes(sky)
        self.assert_failed(self.analyze(mutate=mutate), "extra_file")

    def test_missing_sky_plane(self):
        def mutate(dump, control):
            (dump / "f1" / "main.sky.raw").unlink()
        self.assert_failed(self.analyze(mutate=mutate), "missing_file")

    def test_missing_weather_plane(self):
        def mutate(dump, control):
            (dump / "f2" / "pip.weather.raw").unlink()
        self.assert_failed(self.analyze(mutate=mutate), "missing_file")

    def test_truncated_sky_plane(self):
        def mutate(dump, control):
            path = dump / "f1" / "main.sky.raw"
            path.write_bytes(path.read_bytes()[:-2])
        self.assert_failed(self.analyze(mutate=mutate), "raw_size_mismatch")

    def test_grown_weather_plane(self):
        def mutate(dump, control):
            path = dump / "f1" / "main.weather.raw"
            path.write_bytes(path.read_bytes() + bytes(8))
        self.assert_failed(self.analyze(mutate=mutate), "raw_size_mismatch")

    # ------------------------------------------------------------------ pixels
    def test_sky_nan(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.sky.raw", 1 * 8, "<H", H_NAN)
        self.assert_failed(self.analyze(mutate=mutate), "nonfinite_sky")

    def test_weather_nan(self):
        def mutate(dump, control):
            patch(dump / "f2" / "pip.weather.raw", 2 * 8 + 4, "<H", H_NAN)
        self.assert_failed(self.analyze(mutate=mutate), "nonfinite_weather")

    def test_sky_rgb_negative(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.sky.raw", 0 * 8, "<e", -0.5)
        self.assert_failed(self.analyze(mutate=mutate), "negative_sky_rgb")

    def test_weather_rgb_negative(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.weather.raw", 3 * 8 + 2, "<e", -0.25)
        self.assert_failed(self.analyze(mutate=mutate), "negative_weather_rgb")

    def test_sky_alpha_not_zero(self):
        def mutate(dump, control):
            patch(dump / "f1" / "main.sky.raw", 0 * 8 + 6, "<e", 1.0)
        self.assert_failed(self.analyze(mutate=mutate), "sky_alpha_not_zero")

    def test_no_cloud_change(self):
        def mutate(dump, control):
            for folder in sorted(dump.iterdir()):
                for path in folder.iterdir():
                    if path.name.endswith(".weather.raw"):
                        sky = read_half(path.parent /
                                        path.name.replace("weather", "sky"))
                        sky[:, 3] = 0.5
                        write_half(path, sky)
                        view = path.name.split(".")[0]
                        retarget_scene_to_weather(
                            dump, int(folder.name[1:]), view)
        self.assert_failed(self.analyze(mutate=mutate), "no_cloud_change")

    def test_missing_sky_light(self):
        def mutate(dump, control):
            for folder in sorted(dump.iterdir()):
                for path in folder.iterdir():
                    if path.name.endswith((".sky.raw", ".weather.raw")):
                        write_half(path, np.zeros((PIX, 4)))
            for play in (1, 2):
                for view in ("main",) if play == 1 else ("main", "pip"):
                    retarget_scene_to_weather(dump, play, view)
        rep = self.analyze(mutate=mutate)
        self.assertIn("no_sky_light", codes(rep), rep["failures"])

    def test_no_sky_pixels(self):
        def mutate(dump, control):
            for play in (1, 2):
                for view in ("main",) if play == 1 else ("main", "pip"):
                    foregroundize(dump, control, play, view)
        rep = self.analyze(mutate=mutate)
        self.assertIn("no_sky_pixels", codes(rep), rep["failures"])

    def test_conversion_mismatch_despite_display_match(self):
        # The display still matches the (wrong) scene, so only the weather
        # conversion gate may fire.
        def mutate(dump, control):
            folder = dump / "f1"
            scn = read_half(folder / "main.scene.raw")
            scn[0, 0] *= 1.5
            write_half(folder / "main.scene.raw", scn)
            (folder / "main.color.raw").write_bytes(
                display_bytes(np.asarray(scn, dtype=np.float16)))
        rep = self.analyze(mutate=mutate)
        self.assert_failed(rep, "weather_conversion_mismatch")


# ----------------------------------------------------------------- CLI exit codes
def _cli(*args):
    script = Path(__file__).with_name("deferred.py")
    return subprocess.run([sys.executable, "-B", str(script), *args],
                          capture_output=True, text=True, timeout=120)


class CliTests(unittest.TestCase):
    def test_exit_2_bad_size(self):
        result = _cli("--dump", "no-such-root", "--control", "no-such-root",
                      "--frames", "1", "--size", "0x2")
        self.assertEqual(result.returncode, 2)
        self.assertTrue(result.stderr.startswith("error:"))
        self.assertEqual(result.stdout, "")

    def test_exit_2_bad_frames(self):
        result = _cli("--dump", "no-such-root", "--control", "no-such-root",
                      "--frames", "1,x", "--size", f"{W}x{H}")
        self.assertEqual(result.returncode, 2)
        self.assertTrue(result.stderr.startswith("error:"))
        self.assertEqual(result.stdout, "")

    def test_exit_2_duplicate_frames(self):
        result = _cli("--dump", "no-such-root", "--control", "no-such-root",
                      "--frames", "1,1", "--size", f"{W}x{H}")
        self.assertEqual(result.returncode, 2)
        self.assertTrue(result.stderr.startswith("error:"))
        self.assertEqual(result.stdout, "")

    def test_exit_2_pip_not_subset(self):
        result = _cli("--dump", "no-such-root", "--control", "no-such-root",
                      "--frames", "1,2", "--pip", "3", "--size", f"{W}x{H}")
        self.assertEqual(result.returncode, 2)
        self.assertTrue(result.stderr.startswith("error:"))
        self.assertEqual(result.stdout, "")

    def test_exit_0_1_and_json_report(self):
        with tempfile.TemporaryDirectory() as td:
            dump, control = make_pair(Path(td))
            out = Path(td) / "report.json"
            argv = ("--dump", str(dump), "--control", str(control),
                    "--frames", "1,2", "--pip", "2", "--size", f"{W}x{H}",
                    "--output", str(out))
            self.assertEqual(_cli(*argv).returncode, 0)
            self.assertEqual(json.loads(out.read_text(encoding="utf-8"))["status"],
                             "valid")
            shutil.rmtree(dump / "f2")
            self.assertEqual(_cli(*argv).returncode, 1)
            self.assertEqual(json.loads(out.read_text(encoding="utf-8"))["status"],
                             "invalid")

    def test_weather_flag_exit_0_and_json_report(self):
        with tempfile.TemporaryDirectory() as td:
            dump, control = make_pair(Path(td), weather=True)
            out = Path(td) / "report.json"
            base = ("--dump", str(dump), "--control", str(control),
                    "--frames", "1,2", "--pip", "2", "--size", f"{W}x{H}",
                    "--output", str(out))
            self.assertEqual(_cli(*base, "--weather").returncode, 0)
            rep = json.loads(out.read_text(encoding="utf-8"))
            self.assertEqual(rep["status"], "valid")
            self.assertTrue(rep["weather"])
            self.assertEqual(_cli(*base).returncode, 1)
            rep = json.loads(out.read_text(encoding="utf-8"))
            self.assertEqual(rep["status"], "invalid")
            self.assertFalse(rep["weather"])


if __name__ == "__main__":
    unittest.main()
