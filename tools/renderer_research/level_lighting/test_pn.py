#!/usr/bin/env python3
"""Synthetic CPU-only tests for pn.py.

Author: GLM 5.3 Flash (Z.ai, T3 Code)

Every fixture is generated in memory and written to a temporary directory;
the repository holds no sample logs or dumps. Device frames, play numbers,
projections, lods, receipts and byte planes all come from a seeded generator,
never from the real runs. Each positive fixture models one post-PN deferred
cutout pair (dump/ plus its log against the matched pre-PN cutout pair)
whose only plane differences are the two PN pixels per view; each negative
breaks exactly one rule, including identical-wrong negatives where both logs
carry the same bad value.

Run with:
  py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_pn.py"
"""
from __future__ import annotations

import json
import random
import struct
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import models  # noqa: E402
import pn  # noqa: E402
import test_models  # noqa: E402  (receipt builders and hex word helpers)

W, H = 8, 4
PIX = W * H
DIGEST = "0123456789abcdef"
ZERO16 = "0000000000000000"
CUT_THRESHOLD = "3f48c88a"
MODE_AREF, MODE_BUMPPN, MODE_DETAILPN, MODE_CLASSIC, MODE_HUDPN = 2, 6, 7, 4, 9
# Row-major binary32 lighting view (translation row 3) and world projection;
# the LEVELHANDS VP is the zero-translation product with a one-LSB-scale
# perturbation inside the 1e-5/2e-6 tolerance.
VIEW = np.array([[0.936, 0.352, 0.0, 0.0],
                 [-0.352, 0.936, 0.0, 0.0],
                 [0.0, 0.0, 1.0, 0.0],
                 [0.5, 1.0, 2.0, 1.0]], dtype="<f4")
PROJ = np.array([[1.6, 0.0, 0.0, 0.0],
                 [0.0, 1.25, 0.0, 0.0],
                 [0.0, 0.0, 1.0, 1.0],
                 [0.0, 0.0, -0.5, 0.0]], dtype="<f4")
VP_WORLD = [test_models.f32bits(value) for row in (VIEW @ PROJ) for value in row]
VIEW_HUD = VIEW.copy()
VIEW_HUD[3, :3] = 0.0
_HANDS_VP = VIEW_HUD @ PROJ
_HANDS_VP[3, 3] = np.float32(float(_HANDS_VP[3, 3]) + 1e-8)
VP_HANDS = [test_models.f32bits(value) for row in _HANDS_VP for value in row]
VIEW_FLAT = [test_models.f32bits(value) for row in VIEW for value in row]
PROJ_FLAT = [test_models.f32bits(value) for row in PROJ for value in row]
LIGHT_WORDS = [0, 0] + VIEW_FLAT + PROJ_FLAT + [test_models.f32bits(0.5)] * 24
LIGHT_CHUNKS = ((0, 16), (16, 16), (32, 16), (48, 10))
# Per PN draw: (kind, ordinal) -> lod; factor = clamp(ceil(lod^5*8),1,7).
PN_DRAWS = {("rigid", 1): 0.5, ("skin", 0): 1.0, ("hands", 0): 0.875}


def factor_bits(lod):
    value = np.float32(lod)
    product = value * value * value * value * value * np.float32(8)
    return test_models.f32bits(min(7.0, max(1.0, float(np.ceil(product)))))


def rgba(rgb, alpha):
    out = bytearray(PIX * 4)
    out[0::4] = rgb[0::3]
    out[1::4] = rgb[1::3]
    out[2::4] = rgb[2::3]
    out[3::4] = alpha
    return bytes(out)


def kind_order(entry):
    return models.KINDS.index(entry[0])


class Fixture:
    """One synthetic post-PN pair: dump/ + run.log vs control/ + prior.log.

    Pixel map per view: 0 background (depth exactly 1.0), 1 static id 7,
    2 rigid 0 (Aref, cut, not PN), 3 rigid 1 (PN, uncovered by the post run),
    4 static pre and skin 0 (PN) post, 5 skin 1 (Classic, not PN), 6 hands 0
    (PN, main only, background on pip), 7 rigid 1 (PN, unchanged). Only
    pixels 3 and 4 change per view.
    """

    def __init__(self, root, seed=1, mutate=None, weather=False):
        self.rng = random.Random(seed * 15485863 + 7)
        self.root = Path(root)
        self.weather = weather
        self.plays = sorted(self.rng.sample(range(100, 9999), 2))
        self.pip_play = self.plays[1]
        self.preplay = 3
        self.devs = sorted(self.rng.sample(range(100, 90000), 3))
        self.prefix = "[01.02.03 04:05:06.007] [4242] "
        # (kind, ordinal, mode, material, scale, parallax, geom key)
        self.bindings = [
            ("rigid", 0, MODE_AREF, 0.25, 0.0, 0.0, "r0"),
            ("rigid", 1, MODE_BUMPPN, 0.5, 0.0, 0.0, "r1"),
            ("skin", 0, MODE_DETAILPN, 1.0, 1.5, 0.0, "s0"),
            ("skin", 1, MODE_CLASSIC, 0.75, 0.0, 0.2, "s1"),
            ("hands", 0, MODE_HUDPN, 0.25, 0.0, 0.0, "h0"),
        ]
        self.geoms = {"r0": (10, 2, 1), "r1": (12, 0, 0), "s0": (20, 1, 0),
                      "s1": (5, 0, 0), "h0": (8, 3, 2)}
        self.geom_hashes = {key: f"{self.rng.getrandbits(64):016x}"
                            for key in sorted(self.geoms)}
        self.tex_hashes = {  # fixed per binding so both logs share the rows
            (entry[0], entry[1]): [f"{self.rng.getrandbits(64):016x}"
                                   for _ in range(models.STAGE_COUNT[entry[2]])]
            for entry in self.bindings
        }
        self.rigid_draws = [4, 4]
        self.skin_draws = [(6, 2), (3, 1)]
        self.hands_draws = [(3, 3)]
        self.changed_pixels = (3, 4)
        self.build_ids()
        self.build_depth()
        self.build_base()
        self.lines_post = self.compose(True)
        self.lines_prior = self.compose(False)
        self.dump = self.root / "dump"
        self.control = self.root / "control"
        self.write_roots()
        if mutate is not None:
            mutate(self)
        self.reload()

    # ---------------------------------------------------------------- ids
    def tag(self, kind, ordinal):
        return {"rigid": test_models.RIGID_TAG, "skin": test_models.SKIN_TAG,
                "hands": test_models.HANDS_TAG}[kind] | ordinal

    def build_ids(self):
        self.ids_pre_main = {1: 7, 2: self.tag("rigid", 0),
                             3: self.tag("rigid", 1), 4: self.tag("rigid", 1),
                             5: self.tag("skin", 1), 6: self.tag("hands", 0),
                             7: self.tag("rigid", 1), 8: self.tag("rigid", 1),
                             10: 7}
        self.ids_post_main = dict(self.ids_pre_main)
        self.ids_post_main[3] = 0
        self.ids_post_main[4] = self.tag("skin", 0)
        self.ids_post_main[8] = self.tag("skin", 0)
        self.ids_post_main[10] = self.tag("skin", 0)
        self.ids_pre_pip = dict(self.ids_pre_main)
        self.ids_pre_pip[6] = 0
        self.ids_post_pip = dict(self.ids_post_main)
        self.ids_post_pip[6] = 0

    def build_depth(self):
        base = {index: round(self.rng.uniform(0.05, 0.95), 4)
                for index in range(PIX)}
        self.depth_pre_main = dict(base)
        self.depth_pre_main.update({3: 0.4, 4: 0.5, 6: 0.01, 8: 0.5, 10: 0.5})
        self.depth_pre_pip = dict(self.depth_pre_main)
        self.depth_post_main = dict(self.depth_pre_main)
        self.depth_post_main.update({4: 0.35, 8: 0.4, 10: 0.4})
        self.depth_post_pip = dict(self.depth_post_main)

    # ---------------------------------------------------------------- planes
    def build_base(self):
        self.trees = bytes(self.rng.randrange(256) for _ in range(24))
        self.rigid = test_models.rigid_receipt(self.rigid_draws)
        self.skin = test_models.skin_receipt(self.skin_draws)
        self.hands = test_models.skin_receipt(self.hands_draws)
        self.issued = struct.pack("<10I", 0, 42, 1, 0, 0, 0, 0, 0, 0, 0)
        self.base_depth = [round(self.rng.uniform(0.05, 0.95), 4)
                           for _ in range(PIX)]
        self.position = bytes(self.rng.randrange(256) for _ in range(PIX * 8))
        self.accum = bytes(self.rng.randrange(256) for _ in range(PIX * 8))
        self.scene = struct.pack("<4e", 0.25, 0.25, 0.25, 1.0) * PIX
        self.albedo_rgb = bytes(self.rng.randrange(256) for _ in range(PIX * 3))
        self.albedo_alpha = bytes(self.rng.randrange(1, 256) for _ in range(PIX))
        self.color_rgb = bytes(self.rng.randrange(256) for _ in range(PIX * 3))
        self.color_alpha = bytes(self.rng.randrange(1, 256) for _ in range(PIX))
        self.sky = bytes(self.rng.randrange(256) for _ in range(PIX * 8))
        self.weather = bytes(self.rng.randrange(256) for _ in range(PIX * 8))

    def id_bytes(self, ids):
        return struct.pack(f"<{PIX}I", *[ids.get(index, 0)
                                         for index in range(PIX)])

    def depth_bytes(self, ids, overrides):
        values = [1.0 if ids.get(index, 0) == 0
                  else overrides.get(index, self.base_depth[index])
                  for index in range(PIX)]
        return struct.pack(f"<{PIX}f", *values)

    def view_files(self, view):
        """(control files, dump files) of one view: only pixels 3 and 4 differ."""
        pre_ids = self.ids_pre_main if view == "main" else self.ids_pre_pip
        post_ids = self.ids_post_main if view == "main" else self.ids_post_pip
        pre_depth = self.depth_pre_main if view == "main" else self.depth_pre_pip
        post_depth = self.depth_post_main if view == "main" else \
            self.depth_post_pip
        control = {
            f"{view}.id.raw": self.id_bytes(pre_ids),
            f"{view}.depth.raw": self.depth_bytes(pre_ids, pre_depth),
            f"{view}.issued": self.issued,
            f"{view}.trees": self.trees,
            f"{view}.rigid": self.rigid,
            f"{view}.skin": self.skin,
        }
        dump = {
            f"{view}.id.raw": self.id_bytes(post_ids),
            f"{view}.depth.raw": self.depth_bytes(post_ids, post_depth),
            f"{view}.issued": self.issued,
            f"{view}.trees": self.trees,
            f"{view}.rigid": self.rigid,
            f"{view}.skin": self.skin,
        }
        if view == "main":
            control["main.hands"] = self.hands
            dump["main.hands"] = self.hands
        if self.weather:
            control[f"{view}.sky.raw"] = self.sky
            control[f"{view}.weather.raw"] = self.weather
            dump[f"{view}.sky.raw"] = self.sky
            dump[f"{view}.weather.raw"] = self.weather
        control_position = bytearray(self.position)
        dump_position = bytearray(self.position)
        control_accum = bytearray(self.accum)
        dump_accum = bytearray(self.accum)
        control_scene = bytearray(self.scene)
        dump_scene = bytearray(self.scene)
        control_albedo = bytearray(self.albedo_rgb)
        dump_albedo = bytearray(self.albedo_rgb)
        control_color = bytearray(self.color_rgb)
        dump_color = bytearray(self.color_rgb)
        for index in self.changed_pixels:
            dump_position[index * 8 + 7] ^= 0xA5
            dump_accum[index * 8:index * 8 + 8] = bytes(
                self.rng.randrange(256) for _ in range(8))
            dump_scene[index * 8:index * 8 + 6] = \
                struct.pack("<3e", 0.5, 0.5, 0.5)
            start = index * 3
            dump_albedo[start:start + 3] = bytes(
                self.rng.randrange(256) for _ in range(3))
            dump_color[start:start + 3] = bytes(
                self.rng.randrange(256) for _ in range(3))
        control[f"{view}.position.raw"] = bytes(control_position)
        dump[f"{view}.position.raw"] = bytes(dump_position)
        control[f"{view}.accum.raw"] = bytes(control_accum)
        dump[f"{view}.accum.raw"] = bytes(dump_accum)
        control[f"{view}.scene.raw"] = bytes(control_scene)
        dump[f"{view}.scene.raw"] = bytes(dump_scene)
        control[f"{view}.albedo.raw"] = rgba(bytes(control_albedo),
                                             self.albedo_alpha)
        dump[f"{view}.albedo.raw"] = rgba(bytes(dump_albedo),
                                          self.albedo_alpha)
        control[f"{view}.color.raw"] = rgba(bytes(control_color),
                                            self.color_alpha)
        dump[f"{view}.color.raw"] = rgba(bytes(dump_color), self.color_alpha)
        return control, dump

    # ---------------------------------------------------------------- log rows
    def view_line(self, dev, play, view, draws):
        return f"LEVELIVE view {dev} {play} {view} 15 7 {W} {H} {draws} " \
            f"{DIGEST} " + test_models.hex_words(VP_WORLD)

    def geom_lines(self):
        return [f"LEVELMODELGEOM {self.geom_hashes[key]} {rows} {repaired} "
                f"{nonfinite}"
                for key, (rows, repaired, nonfinite) in sorted(self.geoms.items())]

    def model_lines(self, dev, view):
        lines = []
        for kind, ordinal, mode, material, scale, parallax, geom in self.bindings:
            if kind == "hands" and view == "pip":
                continue
            stages = models.STAGE_COUNT[mode]
            tex = self.tex_hashes[(kind, ordinal)] + \
                [ZERO16] * (6 - stages)
            floats = [test_models.f32bits(material),
                      test_models.f32bits(scale),
                      test_models.f32bits(parallax),
                      test_models.f32bits(0.5), test_models.f32bits(0.5),
                      test_models.f32bits(0.5), test_models.f32bits(0.25),
                      test_models.f32bits(0.25), test_models.f32bits(0.25)]
            lines.append(f"LEVELMODEL {dev} {view} {kind} {ordinal} {mode} "
                         f"{self.geom_hashes[geom]} "
                         + test_models.hex_words(floats) + " "
                         + " ".join(tex))
        return lines

    def cut_lines(self, dev, view):
        return [f"LEVELMODELCUT {dev} {view} rigid 0 {CUT_THRESHOLD}"]

    def pn_line(self, dev, view, kind, ordinal):
        lod = PN_DRAWS[(kind, ordinal)]
        return f"LEVELMODELPN {dev} {view} {kind} {ordinal} " \
            f"{test_models.f32bits(lod):08x} {factor_bits(lod):08x} " \
            + test_models.hex_words(PROJ_FLAT)

    def pn_lines(self, dev, view):
        return [self.pn_line(dev, view, kind, ordinal)
                for entry in sorted(PN_DRAWS, key=kind_order)
                if not (entry[0] == "hands" and view == "pip")
                for kind, ordinal in (entry,)]

    def block_lines(self, dev, view, with_pn):
        lines = [f"LEVELSKIN {dev} {view} 0 0 {DIGEST} {DIGEST}"]
        if view == "main":
            lines.append(f"LEVELHANDS {dev} main 0 0 {DIGEST} {DIGEST} "
                         + test_models.hex_words(VP_HANDS))
        lines.append(f"LEVELLIGHT {dev} {view} 0 0 0 {DIGEST}")
        for offset, count in LIGHT_CHUNKS:
            lines.append(f"LEVELLIGHTDATA {dev} {view} {offset} "
                         + test_models.hex_words(
                             LIGHT_WORDS[offset:offset + count]))
        lines.append(f"LEVELBRDF {dev} {view} "
                     + test_models.hex_words(
                         [test_models.f32bits(0.5)] * 8))
        lines += self.model_lines(dev, view)
        lines += self.cut_lines(dev, view)
        if with_pn:
            lines += self.pn_lines(dev, view)
        return lines

    def compose(self, with_pn):
        lines = self.geom_lines()
        lines.append(self.view_line(self.devs[0], self.preplay, "main", 0))
        lines.append(self.view_line(self.devs[1], self.plays[0], "main", 5))
        lines += self.block_lines(self.devs[1], "main", with_pn)
        lines.append(self.view_line(self.devs[2], self.pip_play, "pip", 4))
        lines += self.block_lines(self.devs[2], "pip", with_pn)
        lines.append(self.view_line(self.devs[2], self.pip_play, "main", 5))
        lines += self.block_lines(self.devs[2], "main", with_pn)
        return lines

    # ---------------------------------------------------------------- writing
    def view_plays(self):
        return ((self.plays[0], "main"), (self.pip_play, "pip"),
                (self.pip_play, "main"))

    def write_roots(self):
        for play, view in self.view_plays():
            control_files, dump_files = self.view_files(view)
            for side, files in (("control", control_files), ("dump", dump_files)):
                folder = self.root / side / f"f{play}"
                folder.mkdir(parents=True, exist_ok=True)
                for name, data in files.items():
                    (folder / name).write_bytes(data)

    def write_log(self):
        for name, lines in (("run.log", self.lines_post),
                            ("prior.log", self.lines_prior)):
            (self.root / name).write_bytes(
                "".join(self.prefix + line + "\r\n" for line in lines)
                .encode("utf-8"))

    def rewrite_view_plane(self, view, suffix, mutate):
        """Apply mutate(bytearray) to one plane of both roots."""
        for play, folder_view in self.view_plays():
            if folder_view != view:
                continue
            for side in ("dump", "control"):
                path = self.root / side / f"f{play}" / f"{view}.{suffix}"
                data = bytearray(path.read_bytes())
                mutate(data)
                path.write_bytes(bytes(data))

    def rewrite_dump_plane(self, view, suffix, mutate):
        for play, folder_view in self.view_plays():
            if folder_view != view:
                continue
            path = self.root / "dump" / f"f{play}" / f"{view}.{suffix}"
            data = bytearray(path.read_bytes())
            mutate(data)
            path.write_bytes(bytes(data))

    def reload(self, width=W, height=H):
        self.write_log()
        self.report = pn.analyze(str(self.root / "run.log"),
                                 str(self.root / "prior.log"),
                                 str(self.dump), str(self.control),
                                 list(self.plays), [self.pip_play],
                                 width, height)
        self.codes = [failure["code"] for failure in self.report["failures"]]


# ---------------------------------------------------------------- mutations
def m_pn_in_control(fix):
    fix.lines_prior.append(fix.pn_line(fix.devs[1], "main", "rigid", 1))


def m_control_view_header(fix):
    for index, line in enumerate(fix.lines_prior):
        if line.startswith(f"LEVELIVE view {fix.devs[1]} "):
            parts = line.split()
            parts[9] = str(int(parts[9]) + 1)
            fix.lines_prior[index] = " ".join(parts)
            return


def m_control_brdf(fix):
    for index, line in enumerate(fix.lines_prior):
        if line.startswith(f"LEVELBRDF {fix.devs[1]} "):
            parts = line.split()
            parts[3] = "00000000"
            fix.lines_prior[index] = " ".join(parts)
            return


def m_control_model_rows(fix):
    for index, line in enumerate(fix.lines_prior):
        if line.startswith(f"LEVELMODEL {fix.devs[1]} main rigid 0 "):
            parts = line.split()
            parts[7] = f"{test_models.f32bits(0.9):08x}"
            fix.lines_prior[index] = " ".join(parts)
            return


def m_control_cut_rows(fix):
    for index, line in enumerate(fix.lines_prior):
        if line.startswith(f"LEVELMODELCUT {fix.devs[1]} main rigid 0 "):
            parts = line.split()
            parts[5] = "3f48c8c9"
            fix.lines_prior[index] = " ".join(parts)
            return


def m_control_light_words(fix):
    for index, line in enumerate(fix.lines_prior):
        if line.startswith(f"LEVELLIGHTDATA {fix.devs[1]} main 16 "):
            parts = line.split()
            parts[-1] = "ffffffff"
            fix.lines_prior[index] = " ".join(parts)
            return


def m_control_hands_row(fix):
    for index, line in enumerate(fix.lines_prior):
        if line.startswith(f"LEVELHANDS {fix.devs[1]} "):
            parts = line.split()
            parts[3] = "3"
            fix.lines_prior[index] = " ".join(parts)
            return


def m_drop_pip_view_prior(fix):
    start = next(i for i, line in enumerate(fix.lines_prior)
                 if line.startswith(
                     f"LEVELIVE view {fix.devs[2]} {fix.pip_play} pip "))
    end = next(i for i, line in enumerate(fix.lines_prior)
               if i > start and line.startswith("LEVELIVE view "))
    del fix.lines_prior[start:end]


def m_drop_model_both(fix):
    target = f"LEVELMODEL {fix.devs[1]} main skin 1 "
    fix.lines_post = [line for line in fix.lines_post
                      if not line.startswith(target)]
    fix.lines_prior = [line for line in fix.lines_prior
                       if not line.startswith(target)]


def m_pn_drop(fix):
    target = f"LEVELMODELPN {fix.devs[1]} main skin 0 "
    fix.lines_post = [line for line in fix.lines_post
                      if not line.startswith(target)]


def m_pn_extra(fix):
    index = next(i for i, line in enumerate(fix.lines_post)
                 if line.startswith(f"LEVELMODELPN {fix.devs[1]} main rigid 1 "))
    fix.lines_post.insert(index + 1,
                          f"LEVELMODELPN {fix.devs[1]} main rigid 2 "
                          f"{test_models.f32bits(0.5):08x} "
                          f"{factor_bits(0.5):08x} "
                          + test_models.hex_words(PROJ_FLAT))


def m_pn_none(fix):
    """No PN rows and no Mode 6/7/9 draws in either log."""
    fix.lines_post = [line for line in fix.lines_post
                      if not line.startswith("LEVELMODELPN ")]
    fix.lines_prior = [line for line in fix.lines_prior
                       if not line.startswith("LEVELMODELPN ")]
    for lines in (fix.lines_post, fix.lines_prior):
        for index, line in enumerate(lines):
            parts = line.split()
            if parts[0] == "LEVELMODEL" and int(parts[5]) in (6, 7, 9):
                parts[5] = {"6": "3", "7": "3", "9": "8"}[parts[5]]
                lines[index] = " ".join(parts)


def _rewrite_pn_word(fix, prefix, slot, value):
    for index, line in enumerate(fix.lines_post):
        if line.startswith(prefix):
            parts = line.split()
            parts[slot] = value
            fix.lines_post[index] = " ".join(parts)
            return
    raise AssertionError(f"no PN line {prefix!r}")


def m_pn_lod(fix):
    _rewrite_pn_word(fix, f"LEVELMODELPN {fix.devs[1]} main rigid 1 ",
                     5, f"{test_models.f32bits(0.05):08x}")


def m_pn_factor(fix):
    _rewrite_pn_word(fix, f"LEVELMODELPN {fix.devs[1]} main rigid 1 ",
                     6, f"{test_models.f32bits(4.0):08x}")


def m_pn_projection(fix):
    _rewrite_pn_word(fix, f"LEVELMODELPN {fix.devs[1]} main rigid 1 ",
                     7 + 11, "00000000")


def m_pn_projection_mismatch(fix):
    _rewrite_pn_word(fix, f"LEVELMODELPN {fix.devs[1]} main rigid 1 ",
                     7, f"{test_models.f32bits(1.7):08x}")


def m_pn_hands_vp(fix):
    _rewrite_pn_word(fix, f"LEVELMODELPN {fix.devs[1]} main hands 0 ",
                     7, f"{test_models.f32bits(2.4):08x}")


def m_pn_hands_pip(fix):
    last = max(i for i, line in enumerate(fix.lines_post)
               if line.startswith(f"LEVELMODELPN {fix.devs[2]} pip "))
    fix.lines_post.insert(last + 1,
                          fix.pn_line(fix.devs[2], "pip", "hands", 0))


def m_pn_unsampled(fix):
    index = next(i for i, line in enumerate(fix.lines_post)
                 if line.startswith(f"LEVELIVE view {fix.devs[0]} "))
    fix.lines_post.insert(index + 1,
                          fix.pn_line(fix.devs[0], "main", "rigid", 1))


def m_pn_before_model(fix):
    index = next(i for i, line in enumerate(fix.lines_post)
                 if line.startswith(f"LEVELIVE view {fix.devs[1]} "))
    fix.lines_post.insert(index + 1,
                          fix.pn_line(fix.devs[1], "main", "rigid", 1))


def m_pn_ordinal(fix):
    last = max(i for i, line in enumerate(fix.lines_post)
               if line.startswith(f"LEVELMODELPN {fix.devs[1]} main rigid "))
    fix.lines_post.insert(last + 1,
                          fix.pn_line(fix.devs[1], "main", "rigid", 1))


def m_albedo_outside(fix):
    def flip(data):
        data[1 * 4] ^= 0xFF
    fix.rewrite_dump_plane("main", "albedo.raw", flip)


def m_depth_nan(fix):
    def nan(data):
        struct.pack_into("<I", data, 1 * 4, 0x7FC00000)
    fix.rewrite_dump_plane("main", "depth.raw", nan)


def m_depth_background(fix):
    def near_one(data):
        struct.pack_into("<f", data, 3 * 4, 0.999999)
    fix.rewrite_dump_plane("main", "depth.raw", near_one)


def m_depth_nearer(fix):
    def set_static(data):
        struct.pack_into("<I", data, 3 * 4, 7)
    fix.rewrite_dump_plane("main", "id.raw", set_static)

    def nearer(data):
        struct.pack_into("<f", data, 3 * 4, 0.3)
    fix.rewrite_dump_plane("main", "depth.raw", nearer)


def m_depth_farther(fix):
    def farther(data):
        struct.pack_into("<f", data, 10 * 4, 0.6)
    fix.rewrite_dump_plane("main", "depth.raw", farther)


def m_depth_hands(fix):
    def over(data):
        struct.pack_into("<f", data, 6 * 4, 0.05)
    fix.rewrite_dump_plane("main", "depth.raw", over)


def m_unresolved_ordinal(fix):
    def tag(data):
        struct.pack_into("<I", data, 8 * 4, test_models.RIGID_TAG | 9)
    fix.rewrite_view_plane("main", "id.raw", tag)


def m_receipt_mismatch(fix):
    for play, view in fix.view_plays():
        path = fix.root / "dump" / f"f{play}" / f"{view}.rigid"
        data = bytearray(path.read_bytes())
        data[8] ^= 0xFF
        path.write_bytes(bytes(data))


def m_weather_mismatch(fix):
    for play, view in fix.view_plays():
        path = fix.root / "dump" / f"f{play}" / f"{view}.sky.raw"
        data = bytearray(path.read_bytes())
        data[3] ^= 0xFF
        path.write_bytes(bytes(data))


def m_no_new_pn(fix):
    """Every post id loses its PN tag; every stripped pixel stays in the old
    union, so only the run-level PN witness can fail."""
    pn_ids = {test_models.RIGID_TAG | 1, test_models.SKIN_TAG,
              test_models.HANDS_TAG}

    def revert_new_only(data):
        struct.pack_into("<I", data, 10 * 4, 7)
    fix.rewrite_dump_plane("main", "id.raw", revert_new_only)
    fix.rewrite_dump_plane("pip", "id.raw", revert_new_only)

    def revert_depth(data):
        struct.pack_into("<f", data, 10 * 4, 0.5)
    fix.rewrite_dump_plane("main", "depth.raw", revert_depth)
    fix.rewrite_dump_plane("pip", "depth.raw", revert_depth)

    for view in ("main", "pip"):
        stripped = []

        def remove_tags(data):
            words = list(struct.unpack(f"<{PIX}I", bytes(data)))
            for index, value in enumerate(words):
                if value in pn_ids:
                    words[index] = 0
                    stripped.append(index)
            struct.pack_into(f"<{PIX}I", data, 0, *words)

        def background_depth(data):
            for index in stripped:
                struct.pack_into("<f", data, index * 4, 1.0)

        fix.rewrite_dump_plane(view, "id.raw", remove_tags)
        fix.rewrite_dump_plane(view, "depth.raw", background_depth)


# ---------------------------------------------------------------- tests
class PnTest(unittest.TestCase):
    def build(self, seed=1, mutate=None, weather=False):
        self.cleanup = tempfile.TemporaryDirectory()
        self.addCleanup(self.cleanup.cleanup)
        return Fixture(self.cleanup.name, seed=seed, mutate=mutate,
                       weather=weather)

    def assert_invalid(self, fix, *codes):
        self.assertEqual(fix.report["status"], "invalid", fix.codes)
        for code in codes:
            self.assertIn(code, fix.codes)

    def assert_valid(self, fix):
        self.assertEqual(fix.report["status"], "valid", fix.codes)
        self.assertEqual(fix.report["failures"], [])

    # ---------------------------------------------------------------- positive
    def test_valid_pair(self):
        fix = self.build(seed=3)
        self.assert_valid(fix)
        totals = fix.report["totals"]
        self.assertEqual(totals["views"], 3)
        self.assertEqual(totals["pn_rows"], 8)
        self.assertEqual(totals["pn_rows_expected"], 8)
        self.assertEqual(totals["pn_prior_pixels"], 14)
        self.assertEqual(totals["pn_new_pixels"], 14)
        self.assertEqual(totals["pn_union_pixels"], 17)
        self.assertEqual(totals["changed_id.raw"], 12)
        self.assertEqual(totals["changed_depth.raw"], 12)
        for suffix in ("albedo.raw", "position.raw", "accum.raw",
                       "scene.raw", "color.raw"):
            self.assertEqual(totals[f"changed_{suffix}"], 6, suffix)
        for key in ("depth_invalid", "depth_background_mismatches",
                    "depth_hands_over", "depth_uncovered_nearer",
                    "depth_new_farther"):
            self.assertEqual(totals[key], 0, key)
        self.assertFalse(fix.report["parity_claimed"])
        self.assertEqual(fix.report["mode"], "pn_against_prior_cutout_control")
        self.assertEqual(fix.report["ancestor"], "702083117")

    def test_valid_pair_with_weather(self):
        fix = self.build(seed=5, weather=True)
        self.assert_valid(fix)
        self.assertEqual(fix.report["totals"]["views"], 3)

    def test_per_view_directions(self):
        fix = self.build(seed=7)
        view = fix.report["views"][0]
        self.assertEqual(view["pn_prior_pixels"], 5)
        self.assertEqual(view["pn_new_pixels"], 5)
        self.assertEqual(view["depth_uncovered_nearer"], 0)
        self.assertEqual(view["depth_new_farther"], 0)
        self.assertEqual(view["receipt_draws"], {"rigid": 2, "skin": 2,
                                                 "hands": 1})

    def test_cli_exit_zero_and_report_file(self):
        fix = self.build(seed=9)
        out = Path(fix.root) / "report.json"
        code = pn.main(["--log", str(fix.root / "run.log"),
                        "--control-log", str(fix.root / "prior.log"),
                        "--dump", str(fix.dump), "--control", str(fix.control),
                        "--frames", ",".join(str(play) for play in fix.plays),
                        "--pip", str(fix.pip_play), "--size", f"{W}x{H}",
                        "--output", str(out)])
        self.assertEqual(code, 0)
        report = json.loads(out.read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "valid")
        self.assertEqual(report["tool"], "level_lighting_pn")

    def test_cli_invalid_exit_one(self):
        fix = self.build(seed=11, mutate=m_pn_lod)
        code = pn.main(["--log", str(fix.root / "run.log"),
                        "--control-log", str(fix.root / "prior.log"),
                        "--dump", str(fix.dump), "--control", str(fix.control),
                        "--frames", ",".join(str(play) for play in fix.plays),
                        "--pip", str(fix.pip_play), "--size", f"{W}x{H}"])
        self.assertEqual(code, 1)

    def test_cli_bad_args_exit_two(self):
        fix = self.build(seed=13)
        base = ["--log", str(fix.root / "run.log"),
                "--control-log", str(fix.root / "prior.log"),
                "--dump", str(fix.dump), "--control", str(fix.control),
                "--size", f"{W}x{H}"]
        plays = ",".join(str(play) for play in fix.plays)
        self.assertEqual(pn.main(base + ["--frames", "x"]), 2)
        self.assertEqual(pn.main(base + ["--frames", plays, "--pip", "5"]), 2)
        self.assertEqual(pn.main(base + ["--frames", "1,1"]), 2)
        self.assertEqual(
            pn.main(base + ["--frames", plays, "--size", "0x4"]), 2)
        with self.assertRaises(SystemExit) as caught:
            pn.main(["--log", str(fix.root / "run.log"),
                     "--dump", str(fix.dump), "--control", str(fix.control),
                     "--frames", plays, "--size", f"{W}x{H}"])
        self.assertEqual(caught.exception.code, 2)

    def test_size_mismatch(self):
        fix = self.build(seed=15)
        fix.reload(width=W - 1)
        self.assert_invalid(fix, "size_mismatch")

    # ---------------------------------------------------------------- identity
    def test_pn_in_control(self):
        self.assert_invalid(self.build(seed=17, mutate=m_pn_in_control),
                            "pn_in_control")

    def test_control_view_header(self):
        self.assert_invalid(self.build(seed=19, mutate=m_control_view_header),
                            "control_view_header")

    def test_control_brdf(self):
        self.assert_invalid(self.build(seed=23, mutate=m_control_brdf),
                            "control_brdf")

    def test_control_model_rows(self):
        self.assert_invalid(self.build(seed=29, mutate=m_control_model_rows),
                            "control_model_rows")

    def test_control_cut_rows(self):
        self.assert_invalid(self.build(seed=31, mutate=m_control_cut_rows),
                            "control_cut_rows")

    def test_control_light_words(self):
        self.assert_invalid(self.build(seed=37, mutate=m_control_light_words),
                            "control_light_words")

    def test_control_hands_row(self):
        self.assert_invalid(self.build(seed=41, mutate=m_control_hands_row),
                            "control_hands_row")

    def test_drop_pip_view_in_prior(self):
        self.assert_invalid(self.build(seed=43, mutate=m_drop_pip_view_prior),
                            "pair_view_sequence")

    def test_drop_model_in_both_logs(self):
        self.assert_invalid(self.build(seed=47, mutate=m_drop_model_both),
                            "model_count_mismatch")

    # ---------------------------------------------------------------- PN rows
    def test_pn_correspondence_drop(self):
        self.assert_invalid(self.build(seed=53, mutate=m_pn_drop),
                            "pn_correspondence")

    def test_pn_correspondence_extra(self):
        self.assert_invalid(self.build(seed=59, mutate=m_pn_extra),
                            "pn_correspondence")

    def test_pn_none(self):
        self.assert_invalid(self.build(seed=61, mutate=m_pn_none), "pn_none")

    def test_pn_lod_range(self):
        self.assert_invalid(self.build(seed=67, mutate=m_pn_lod),
                            "pn_lod_range")

    def test_pn_factor(self):
        self.assert_invalid(self.build(seed=71, mutate=m_pn_factor),
                            "pn_factor")

    def test_pn_projection(self):
        self.assert_invalid(self.build(seed=73, mutate=m_pn_projection),
                            "pn_projection")

    def test_pn_projection_world_mismatch(self):
        self.assert_invalid(self.build(seed=79,
                                       mutate=m_pn_projection_mismatch),
                            "pn_projection_mismatch")

    def test_pn_hands_vp_mismatch(self):
        self.assert_invalid(self.build(seed=83, mutate=m_pn_hands_vp),
                            "pn_hands_vp_mismatch")

    def test_pn_hands_in_pip(self):
        self.assert_invalid(self.build(seed=89, mutate=m_pn_hands_pip),
                            "pn_hands_in_pip")

    def test_pn_unsampled(self):
        self.assert_invalid(self.build(seed=97, mutate=m_pn_unsampled),
                            "pn_unsampled")

    def test_pn_before_model(self):
        self.assert_invalid(self.build(seed=101, mutate=m_pn_before_model),
                            "pn_before_model")

    def test_pn_ordinal(self):
        self.assert_invalid(self.build(seed=103, mutate=m_pn_ordinal),
                            "pn_ordinal")

    # ---------------------------------------------------------------- planes
    def test_albedo_change_outside_union(self):
        self.assert_invalid(self.build(seed=107, mutate=m_albedo_outside),
                            "outside_mismatch_albedo")

    def test_depth_nan(self):
        self.assert_invalid(self.build(seed=109, mutate=m_depth_nan),
                            "depth_invalid")

    def test_depth_background_not_exact(self):
        self.assert_invalid(self.build(seed=113, mutate=m_depth_background),
                            "depth_background")

    def test_depth_uncovered_nearer(self):
        self.assert_invalid(self.build(seed=127, mutate=m_depth_nearer),
                            "depth_nearer")

    def test_depth_new_pn_farther(self):
        self.assert_invalid(self.build(seed=131, mutate=m_depth_farther),
                            "depth_farther")

    def test_depth_hands_over(self):
        self.assert_invalid(self.build(seed=137, mutate=m_depth_hands),
                            "depth_hands")

    def test_unresolved_animated_ordinal(self):
        self.assert_invalid(self.build(seed=139, mutate=m_unresolved_ordinal),
                            "unresolved_animated_id",
                            "control_unresolved_animated_id")

    def test_receipt_byte_mismatch(self):
        self.assert_invalid(self.build(seed=149, mutate=m_receipt_mismatch),
                            "receipt_byte_mismatch")

    def test_weather_byte_mismatch(self):
        self.assert_invalid(
            self.build(seed=151, mutate=m_weather_mismatch, weather=True),
            "pair_byte_mismatch")

    def test_no_new_pn_pixels(self):
        self.assert_invalid(self.build(seed=157, mutate=m_no_new_pn),
                            "no_pn_new_pixels")


if __name__ == "__main__":
    unittest.main()
