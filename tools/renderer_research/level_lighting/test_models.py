#!/usr/bin/env python3
"""Synthetic CPU-only tests for models.py.

Author: GLM 5.3 Flash (Z.ai, T3 Code)
Co-author: Muse Spark 1.3 (T3 Code harness)

Every fixture is generated in memory and written to a temporary directory;
the repository holds no sample logs or dumps. Geometry hashes, visual ids,
device frames, play numbers, bone counts, materials and byte planes all come
from a seeded generator, never from the real runs. The log rows follow the
frozen LEVELIVE/LEVELBRDF/LEVELMODELGEOM/LEVELMODEL grammars and both roots
follow the flat f<play>/<view>.* deferred layout of a matched neutral pair,
including optional sky/weather planes. Each negative case breaks one rule,
including identical-wrong negatives where both sides carry the same bad
value.

Run with:
  py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_models.py"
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
import gbuffer  # noqa: E402
import models  # noqa: E402

W, H = 8, 4
PIX = W * H
VP16 = " ".join(["00000000"] * 16)
DIGEST = "0123456789abcdef"
RIGID_TAG = 0x80000000
SKIN_TAG = 0xC0000000
HANDS_TAG = 0xE0000000
ZERO16 = "0000000000000000"

MODE_FLAT, MODE_AREF, MODE_BUMP = 1, 2, 3
MODE_CLASSIC, MODE_DETAIL_CLASSIC = 4, 5
MODE_HUD = 8
STAGES = {MODE_FLAT: 1, MODE_AREF: 1, MODE_BUMP: 2, MODE_CLASSIC: 3,
          MODE_DETAIL_CLASSIC: 6, MODE_HUD: 2}


def f32bits(value):
    return struct.unpack("<I", struct.pack("<f", float(value)))[0]


def hex_words(words):
    return " ".join(f"{word & 0xFFFFFFFF:08x}" for word in words)


def half_bytes(float32_bits):
    value = np.array([float32_bits & 0xFFFFFFFF], dtype="<u4").view("<f4")[0]
    return np.array([np.float16(value)], dtype="<f2").tobytes()


def position_word(hemi, code):
    return half_bytes(gbuffer.pack_hemi_mtl_bits(hemi, code))


def rigid_receipt(draws):
    """(vertices,) per draw -> 46-word little-endian uint32 rows."""
    out = bytearray()
    for ordinal, vertices in enumerate(draws):
        words = [ordinal, 10 + ordinal, 77, 1, 0, 5, 0, 0xDEAD, 0xBEEF,
                 0, 3, vertices, 0, 9]
        words += [f32bits(1.0)] * 16 + [f32bits(0.0)] * 16
        out += struct.pack(f"<{len(words)}I", *words)
    return bytes(out)


def skin_receipt(draws):
    """(vertices, bones) per draw -> 47 + 24 * bones word LE uint32 rows."""
    out = bytearray()
    for ordinal, (vertices, bones) in enumerate(draws):
        words = [ordinal, 20 + ordinal, 77, 2, 0, 6, 0xFEE, 0xBAA,
                 0, 3, vertices, 2, bones, 1, 9]
        words += [f32bits(0.5)] * 32 + [f32bits(0.25)] * (24 * bones)
        out += struct.pack(f"<{len(words)}I", *words)
    return bytes(out)


class Fixture:
    """One synthetic animated-surface run: log, textured dump, neutral control.

    With cutout=True the fixture instead models the deferred alpha-test
    profile: dump/ hold the postcut run, control/ the prior textured uncut
    run of the same frames, run.log the postcut log (LEVELMODEL rows plus
    LEVELMODELCUT rows) and prior.log the prior run's log.
    """

    def __init__(self, root, seed=1, mutate=None, cutout=False):
        self.rng = random.Random(seed * 104729 + 7919)
        self.cutout = cutout
        self.cut_pixels = (2, 3)
        self.root = Path(root)
        self.plays = sorted(self.rng.sample(range(100, 9999), 2))
        self.pip_play = self.plays[1]
        self.preplay = 3
        self.prefix = "[{:02d}.{:02d}.{:02d} {:02d}:{:02d}:{:02d}.{:03d}] [{}] ".format(
            self.rng.randrange(1, 29), self.rng.randrange(1, 13),
            self.rng.randrange(30, 40), self.rng.randrange(24),
            self.rng.randrange(60), self.rng.randrange(60),
            self.rng.randrange(1000), self.rng.randrange(4000, 60000))
        self.devs = sorted(self.rng.sample(range(100, 90000), 3))

        # Bindings: (kind, ordinal, mode, material, scale, parallax, geom, vertices).
        # rigid 0 is the profile's Mode::Aref (cutout) binding.
        self.bindings = [
            ("rigid", 0, MODE_AREF, 0.25, 0.0, 0.0, "r0", 4),
            ("rigid", 1, MODE_BUMP, 0.5, 0.0, 0.0, "r1", 4),
            ("skin", 0, MODE_CLASSIC, 0.75, 0.0, 0.1, "s0", 6),
            ("skin", 1, MODE_DETAIL_CLASSIC, 1.0, 1.5, 0.0, "s1", 3),
            ("hands", 0, MODE_HUD, 0.25, 0.0, 0.0, "h0", 3),
        ]
        self.geoms = {
            "r0": (f"{self.rng.getrandbits(64):016x}", 10, 2, 1),
            "r1": (f"{self.rng.getrandbits(64):016x}", 12, 0, 0),
            "s0": (f"{self.rng.getrandbits(64):016x}", 20, 1, 0),
            "s1": (f"{self.rng.getrandbits(64):016x}", 5, 0, 0),
            "h0": (f"{self.rng.getrandbits(64):016x}", 8, 3, 2),
        }
        # Same hash re-declared: rows must repeat, repairs may differ.
        self.redeclarations = [("s0", 20, 3, 1)]
        self.rigid_draws = [4, 4]
        self.skin_draws = [(6, 2), (3, 1)]
        self.hands_draws = [(3, 3)]

        # Pixel layout: 0 background, 1 static, 2..10 animated-draw pixels.
        self.animated_pixels = {2: ("rigid", 0), 3: ("rigid", 0), 5: ("skin", 0),
                                7: ("skin", 0), 8: ("hands", 0), 9: ("skin", 0),
                                10: ("skin", 0)}
        self.tagged_unchanged = {4: ("rigid", 1), 6: ("skin", 1)}
        self.static_pixel = 1
        self.display_pixel = 5        # animated pixel whose display RGB changes
        self.quiet_changed_pixel = 9  # albedo RGB changes, display does not
        self.alpha_only_pixel = 10    # tagged pixel, only the gloss alpha differs

        self.build_planes()
        self.build_lines()
        self.dump = self.root / "dump"
        self.control = self.root / "control"
        self.write()
        if mutate is not None:
            mutate(self)
        self.reload()
        self.codes_list = [failure["code"] for failure in self.report["failures"]]

    # ---------------------------------------------------------------- planes
    def tag_for(self, kind, ordinal):
        return {"rigid": RIGID_TAG, "skin": SKIN_TAG, "hands": HANDS_TAG}[kind] | \
            ordinal

    def binding_at(self, kind, ordinal):
        for entry in self.bindings:
            if entry[0] == kind and entry[1] == ordinal:
                return entry
        raise KeyError((kind, ordinal))

    def build_planes(self):
        # Hardware depth is finite within [0, 1); the cutout rules compare
        # against it, so the fixture never writes NaN or out-of-range words.
        self.depth = np.array(
            [self.rng.uniform(0.05, 0.95) for _ in range(PIX)], dtype="<f4") \
            .tobytes()
        rng_bytes = bytes(self.rng.randrange(256) for _ in range(PIX * 8))
        self.accum = rng_bytes
        scene = np.zeros((PIX, 4), dtype=np.float16)
        scene[:, 3] = np.float16(1.0)
        scene[:, :3] = np.float16(0.25)
        self.scene = scene.tobytes()
        self.issued = struct.pack("<10I", 0, 42, 1, 0, 0, 0, 0, 0, 0, 0)
        self.trees = bytes(self.rng.randrange(256) for _ in range(24))
        base_rgb = bytes(self.rng.randrange(256) for _ in range(PIX * 3))

        def rgba(rgb, alpha):
            out = bytearray(PIX * 4)
            out[0::4] = rgb[0::3]
            out[1::4] = rgb[1::3]
            out[2::4] = rgb[2::3]
            out[3::4] = alpha
            return bytes(out)

        def planes(view):
            ids = [0] * PIX
            ids[self.static_pixel] = 7
            for index, (kind, _) in self.tagged_unchanged.items():
                ids[index] = self.tag_for(kind, self.tagged_unchanged[index][1])
            for index, (kind, ordinal) in self.animated_pixels.items():
                if kind == "hands" and view == "pip":
                    continue
                ids[index] = self.tag_for(kind, ordinal)
            id_data = struct.pack(f"<{PIX}I", *ids)

            position = bytearray()
            for index in range(PIX):
                tagged = index in self.animated_pixels or \
                    index in self.tagged_unchanged
                if tagged:
                    kind, ordinal = self.animated_pixels.get(index) or \
                        self.tagged_unchanged[index]
                    code = CODES[self.binding_at(kind, ordinal)[3]]
                else:
                    code = 0
                position += struct.pack("<3e", 1.0, 0.5, 0.25)
                position += position_word(100, code)
            position = bytes(position)

            dump_rgb = bytearray(base_rgb)
            control_rgb = bytearray(base_rgb)
            dump_alpha = bytearray(PIX)
            control_alpha = bytearray(PIX)
            # Static pixel: identical bytes on both sides (gloss byte 2).
            dump_alpha[self.static_pixel] = 2
            control_alpha[self.static_pixel] = 2
            for index, (kind, _) in self.tagged_unchanged.items():
                alpha = 7 if kind == "rigid" else 9
                dump_alpha[index] = alpha
                control_alpha[index] = alpha
            for index, (kind, ordinal) in self.animated_pixels.items():
                if kind == "hands" and view == "pip":
                    continue  # background on pip: bytes must stay identical
                if index == self.alpha_only_pixel:
                    # Tagged pixel with unchanged RGB: only the gloss differs,
                    # which the calibration must tolerate inside animated draws.
                    dump_alpha[index] = 2
                    control_alpha[index] = 0
                    continue
                dump_rgb[index * 3:index * 3 + 3] = bytes(
                    self.rng.randrange(256) for _ in range(3))
                control_rgb[index * 3:index * 3 + 3] = bytes(
                    self.rng.randrange(256) for _ in range(3))
                if index == self.quiet_changed_pixel:
                    continue  # albedo RGB changes, the display stays equal
                dump_alpha[index] = 2 if self.binding_at(kind, ordinal)[2] in \
                    (MODE_FLAT, MODE_AREF) else self.rng.randrange(3, 250)
            albedo_dump = rgba(bytes(dump_rgb), bytes(dump_alpha))
            albedo_control = rgba(bytes(control_rgb), bytes(control_alpha))

            color_alpha = bytes(self.rng.randrange(1, 256) for _ in range(PIX))
            dump_color_rgb = bytearray(base_rgb)
            dump_color_rgb[self.display_pixel * 3:self.display_pixel * 3 + 3] = \
                bytes(self.rng.randrange(256) for _ in range(3))
            color = rgba(bytes(dump_color_rgb), color_alpha)
            control_color = rgba(base_rgb, color_alpha)
            return {"id.raw": id_data, "depth.raw": self.depth,
                    "position.raw": position, "accum.raw": self.accum,
                    "scene.raw": self.scene, "color.raw": color,
                    "control.color.raw": control_color,
                    "albedo.dump": albedo_dump, "albedo.control": albedo_control}

        self.plane_main = planes("main")
        self.plane_pip = planes("pip")

    # ---------------------------------------------------------------- log rows
    def geom_lines(self):
        lines = [f"LEVELMODELGEOM {self.geoms[key][0]} {self.geoms[key][1]} "
                 f"{self.geoms[key][2]} {self.geoms[key][3]}"
                 for key in sorted(self.geoms)]
        lines += [f"LEVELMODELGEOM {self.geoms[key][0]} {rows} {repaired} "
                  f"{nonfinite}"
                  for key, rows, repaired, nonfinite in self.redeclarations]
        return lines

    def model_lines(self, dev, view):
        lines = [f"LEVELBRDF {dev} {view} " + hex_words([f32bits(0.5)] * 8)]
        for kind, ordinal, entry in [(b[0], b[1], b) for b in self.bindings
                                     if not (b[0] == "hands" and view == "pip")]:
            _, _, mode, material, scale, parallax, geom_key, _ = entry
            stages = STAGES[mode]
            tex = [f"{self.rng.getrandbits(64):016x}" for _ in range(stages)] + \
                [ZERO16] * (6 - stages)
            floats = [f32bits(material), f32bits(scale), f32bits(parallax),
                      f32bits(0.5), f32bits(0.5), f32bits(0.5),
                      f32bits(0.25), f32bits(0.25), f32bits(0.25)]
            lines.append(f"LEVELMODEL {dev} {view} {kind} {ordinal} {mode} "
                         f"{self.geoms[geom_key][0]} " + hex_words(floats) +
                         " " + " ".join(tex))
        return lines

    def view_line(self, dev, play, view, draws):
        return f"LEVELIVE view {dev} {play} {view} 15 7 {W} {H} {draws} " \
            f"{DIGEST} {VP16}"

    def cut_lines(self, dev, view):
        """LEVELMODELCUT rows of one sampled view: rigid then skin Aref
        bindings in stream order with the pinned threshold word."""
        threshold = f32bits(0.78431)
        lines = []
        for kind in ("rigid", "skin"):
            for entry in self.bindings:
                if entry[0] == kind and entry[2] == MODE_AREF:
                    lines.append(f"LEVELMODELCUT {dev} {view} {kind} {entry[1]} "
                                 f"{threshold:08x}")
        return lines

    def build_lines(self):
        geoms = self.geom_lines()
        main_models = self.model_lines(self.devs[1], "main")
        pip_models = self.model_lines(self.devs[2], "pip")
        main2_models = self.model_lines(self.devs[2], "main")

        def compose(with_cuts):
            lines = list(geoms)
            lines.append(self.view_line(self.devs[0], self.preplay, "main", 0))
            lines.append(self.view_line(self.devs[1], self.plays[0], "main", 5))
            lines += main_models
            if with_cuts:
                lines += self.cut_lines(self.devs[1], "main")
            lines.append(self.view_line(self.devs[2], self.pip_play, "pip", 4))
            lines += pip_models
            if with_cuts:
                lines += self.cut_lines(self.devs[2], "pip")
            lines.append(self.view_line(self.devs[2], self.pip_play, "main", 5))
            lines += main2_models
            if with_cuts:
                lines += self.cut_lines(self.devs[2], "main")
            return lines

        self.lines_prior = compose(False)
        self.lines = compose(self.cutout)

    def log_text(self):
        return "".join(self.prefix + line + "\r\n" for line in self.lines)

    # ---------------------------------------------------------------- writing
    def view_plays(self):
        return ((self.plays[0], "main"), (self.pip_play, "pip"),
                (self.pip_play, "main"))

    def _receipts(self, view):
        files = {
            f"{view}.issued": self.issued,
            f"{view}.trees": self.trees,
            f"{view}.rigid": rigid_receipt(self.rigid_draws),
            f"{view}.skin": skin_receipt(self.skin_draws),
        }
        if view == "main":
            files["main.hands"] = skin_receipt(self.hands_draws)
        return files

    def write(self):
        self.write_log()
        if self.cutout:
            self.write_cutout_roots()
            return
        for play, view in self.view_plays():
            planes = self.plane_main if view == "main" else self.plane_pip
            folder = self.root / "dump" / f"f{play}"
            control_folder = self.root / "control" / f"f{play}"
            folder.mkdir(parents=True, exist_ok=True)
            control_folder.mkdir(parents=True, exist_ok=True)
            files = {f"{view}.{name}": data for name, data in planes.items()
                     if not name.startswith("albedo.") and
                     not name.startswith("control.")}
            files[f"{view}.albedo.raw"] = planes["albedo.dump"]
            files.update(self._receipts(view))
            control_files = dict(files)
            control_files[f"{view}.albedo.raw"] = planes["albedo.control"]
            control_files[f"{view}.color.raw"] = planes["control.color.raw"]
            for name, data in files.items():
                (folder / name).write_bytes(data)
            for name, data in control_files.items():
                (control_folder / name).write_bytes(data)

    # ---------------------------------------------------------------- cutout
    def cutout_pair(self, view, base):
        """Prior textured and postcut file sets of one view. Pixels
        cut_pixels[0] reveals background and cut_pixels[1] reveals skin
        ordinal 1; only those two id pixels change, with a legal new depth."""
        ids = list(struct.unpack(f"<{PIX}I", base["id.raw"]))
        depth = list(struct.unpack(f"<{PIX}I", base["depth.raw"]))
        albedo = bytearray(base["albedo.dump"])
        position = bytearray(base["position.raw"])
        color = bytearray(base["color.raw"])
        background_pixel, reveal_pixel = self.cut_pixels
        ids[background_pixel] = 0
        depth[background_pixel] = f32bits(1.0)
        start = background_pixel * 4
        albedo[start:start + 3] = bytes(self.rng.randrange(256) for _ in range(3))
        albedo[start + 3] = 0
        position[background_pixel * 8 + 6:background_pixel * 8 + 8] = \
            position_word(100, 0)
        color[start:start + 3] = bytes(self.rng.randrange(256) for _ in range(3))
        color[start + 3] = 0
        old_depth = struct.unpack("<f", struct.pack("<I", depth[reveal_pixel]))[0]
        ids[reveal_pixel] = SKIN_TAG | 1
        depth[reveal_pixel] = f32bits(min(float(old_depth) + 0.05, 0.97))
        start = reveal_pixel * 4
        albedo[start:start + 3] = bytes(self.rng.randrange(256) for _ in range(3))
        albedo[start + 3] = 5
        position[reveal_pixel * 8 + 6:reveal_pixel * 8 + 8] = \
            position_word(100, CODES[1.0])
        color[start:start + 3] = bytes(self.rng.randrange(256) for _ in range(3))
        common = {f"{view}.{name}": data for name, data in base.items()
                  if name not in ("id.raw", "depth.raw", "position.raw",
                                  "color.raw", "albedo.dump", "albedo.control",
                                  "control.color.raw")}
        prior = {f"{view}.id.raw": base["id.raw"],
                 f"{view}.depth.raw": base["depth.raw"],
                 f"{view}.position.raw": base["position.raw"],
                 f"{view}.albedo.raw": base["albedo.dump"],
                 f"{view}.color.raw": base["color.raw"]}
        post = {f"{view}.id.raw": struct.pack(f"<{PIX}I", *ids),
                f"{view}.depth.raw": struct.pack(f"<{PIX}I", *depth),
                f"{view}.position.raw": bytes(position),
                f"{view}.albedo.raw": bytes(albedo),
                f"{view}.color.raw": bytes(color)}
        for files in (prior, post):
            files.update(common)
            files.update(self._receipts(view))
        return prior, post

    def write_cutout_roots(self):
        for play, view in self.view_plays():
            base = self.plane_main if view == "main" else self.plane_pip
            prior, post = self.cutout_pair(view, base)
            for side, files in (("dump", post), ("control", prior)):
                folder = self.root / side / f"f{play}"
                folder.mkdir(parents=True, exist_ok=True)
                for name, data in files.items():
                    (folder / name).write_bytes(data)

    def rewrite_side(self, side, name, data):
        """Overwrite one file name in every sampled folder of one root."""
        for play, _view in self.view_plays():
            path = self.root / side / f"f{play}" / name
            if path.exists():
                path.write_bytes(data)

    def write_log(self):
        (self.root / "run.log").write_bytes(self.log_text().encode("utf-8"))
        if self.cutout:
            prior = "".join(self.prefix + line + "\r\n"
                            for line in self.lines_prior)
            (self.root / "prior.log").write_bytes(prior.encode("utf-8"))

    def rewrite_plane(self, suffix, dump_bytes, control_bytes=None):
        for play, view in self.view_plays():
            (self.root / "dump" / f"f{play}" / f"{view}.{suffix}") \
                .write_bytes(dump_bytes)
            if control_bytes is not None:
                (self.root / "control" / f"f{play}" / f"{view}.{suffix}") \
                    .write_bytes(control_bytes)

    def rewrite_receipt(self, name, blob):
        for play, view in self.view_plays():
            if name in self._receipts(view):
                for side in ("dump", "control"):
                    (self.root / side / f"f{play}" / name).write_bytes(blob)

    def rewrite_ids(self, view, ids):
        data = struct.pack(f"<{PIX}I", *ids)
        for play, name in self.view_plays():
            if name != view:
                continue
            for side in ("dump", "control"):
                (self.root / side / f"f{play}" / f"{view}.id.raw").write_bytes(data)

    def rewrite_albedo(self, dump_bytes, control_bytes):
        for play, view in self.view_plays():
            (self.root / "dump" / f"f{play}" / f"{view}.albedo.raw") \
                .write_bytes(dump_bytes)
            (self.root / "control" / f"f{play}" / f"{view}.albedo.raw") \
                .write_bytes(control_bytes)

    def rewrite_model_line(self, prefix, slot_map):
        for index, line in enumerate(self.lines):
            if line.startswith(prefix):
                parts = line.split()
                for slot, value in slot_map.items():
                    parts[slot] = value
                self.lines[index] = " ".join(parts)
                return
        raise AssertionError(f"no model line {prefix!r}")

    def reload(self):
        if self.cutout:
            self.report = models.analyze(
                str(self.root / "run.log"), str(self.dump), str(self.control),
                list(self.plays), [self.pip_play], W, H,
                cutout=True, control_log=str(self.root / "prior.log"))
        else:
            self.report = models.analyze(str(self.root / "run.log"), str(self.dump),
                                         str(self.control), list(self.plays),
                                         [self.pip_play], W, H)
        self.codes_list = [failure["code"] for failure in self.report["failures"]]


# Exact binary32 products: trunc(material * 23.25) & 31 is exact for these
# materials, so the test hardcodes them instead of reusing the implementation.
CODES = {0.25: 5, 0.5: 11, 0.75: 17, 1.0: 23}


# ---------------------------------------------------------------- mutations
def m_row_bad_hex(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODEL "):
            parts = line.split()
            parts[16] = parts[16].upper()
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def m_row_tokens(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODEL "):
            fix.lines[index] = " ".join(line.split()[:-1])
            break
    fix.write_log()


def m_model_before_brdf(fix):
    dev = str(fix.devs[1])
    brdf_index = next(index for index, line in enumerate(fix.lines)
                      if line.startswith(f"LEVELBRDF {dev} "))
    brdf = fix.lines.pop(brdf_index)
    model_indexes = [index for index, line in enumerate(fix.lines)
                     if line.startswith(f"LEVELMODEL {dev} ")]
    fix.lines.insert(model_indexes[-1] + 1, brdf)
    fix.write_log()


def m_model_key(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODEL "):
            parts = line.split()
            parts[1] = "424242"
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def m_drop_last_model(fix):
    dev = str(fix.devs[2])
    last = max(index for index, line in enumerate(fix.lines)
               if line.startswith(f"LEVELMODEL {dev} main hands "))
    del fix.lines[last]
    fix.write_log()


def m_ordinal_gap(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main rigid 1 ", {4: "5"})
    fix.write_log()


def m_kind_regress(fix):
    dev = str(fix.devs[1])
    rigid = [line for line in fix.lines
             if line.startswith(f"LEVELMODEL {dev} main rigid ")]
    kept = [line for line in fix.lines
            if not line.startswith(f"LEVELMODEL {dev} main rigid ")]
    last_skin = max(index for index, line in enumerate(kept)
                    if line.startswith(f"LEVELMODEL {dev} main skin "))
    fix.lines = kept[:last_skin + 1] + rigid + kept[last_skin + 1:]
    fix.write_log()


def m_geom_unknown(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODEL "):
            parts = line.split()
            parts[6] = f"{fix.rng.getrandbits(64):016x}"
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def m_use_before_decl(fix):
    key = fix.geoms["s1"][0]
    fix.lines = [line for line in fix.lines
                 if not line.startswith(f"LEVELMODELGEOM {key}")]
    fix.lines.append(f"LEVELMODELGEOM {key} 5 0 0")
    fix.write_log()


def m_geom_conflict(fix):
    hash16, rows, _, _ = fix.geoms["r0"]
    fix.lines.append(f"LEVELMODELGEOM {hash16} {rows + 1} 0 0")
    fix.write_log()


def m_geom_rows_range(fix):
    fix.lines[0] = f"LEVELMODELGEOM {fix.geoms['r0'][0]} 0 0 0"
    fix.write_log()


def m_geom_counts_order(fix):
    fix.lines[0] = f"LEVELMODELGEOM {fix.geoms['r0'][0]} 10 4 9"
    fix.write_log()


def m_geom_budget(fix):
    for _ in range(9):
        fix.lines.insert(0, f"LEVELMODELGEOM {fix.rng.getrandbits(64):016x} "
                            f"{models.GEOM_MAX_ROWS} 0 0")
    fix.write_log()


def m_decls_exceeded(fix):
    extra = models.MAX_GEOM_DECLARATIONS + 1 - len(fix.geoms) - \
        len(fix.redeclarations)
    fix.lines = [f"LEVELMODELGEOM {fix.rng.getrandbits(64):016x} 1 0 0"
                 for _ in range(extra)] + fix.lines
    fix.write_log()


def m_mode_unknown(fix):
    fix.rewrite_model_line("LEVELMODEL ", {5: "10"})
    fix.write_log()


def m_hud_on_rigid(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main rigid 0 ",
                           {5: "8", 17: f"{fix.rng.getrandbits(64):016x}"})
    fix.write_log()


def m_flat_on_hands(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main hands 0 ",
                           {5: "1", 17: ZERO16})
    fix.write_log()


def m_material_oob(fix):
    fix.rewrite_model_line("LEVELMODEL ", {7: f"{f32bits(1.5):08x}"})
    fix.write_log()


def m_neg_hemisphere(fix):
    fix.rewrite_model_line("LEVELMODEL ", {14: f"{f32bits(-0.5):08x}"})
    fix.write_log()


def m_scale_zero_detail(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main skin 1 ",
                           {8: f"{f32bits(0.0):08x}"})
    fix.write_log()


def m_scale_on_bump(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main rigid 1 ",
                           {8: f"{f32bits(2.0):08x}"})
    fix.write_log()


def m_parallax_oob(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main skin 0 ",
                           {9: f"{f32bits(0.75):08x}"})
    fix.write_log()


def m_parallax_on_bump(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main rigid 1 ",
                           {9: f"{f32bits(0.25):08x}"})
    fix.write_log()


def m_slot_zero(fix):
    fix.rewrite_model_line("LEVELMODEL ", {16: ZERO16})
    fix.write_log()


def m_slot_extra(fix):
    fix.rewrite_model_line(f"LEVELMODEL {fix.devs[1]} main rigid 0 ",
                           {17: f"{fix.rng.getrandbits(64):016x}"})
    fix.write_log()


def m_swapped_hash_roles(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODEL "):
            parts = line.split()
            parts[6], parts[16] = parts[16], parts[6]
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def m_skin_truncated(fix):
    fix.rewrite_receipt("main.skin", skin_receipt(fix.skin_draws)[:-4])
    fix.rewrite_receipt("pip.skin", skin_receipt(fix.skin_draws)[:-4])


def m_rigid_truncated(fix):
    fix.rewrite_receipt("main.rigid", rigid_receipt(fix.rigid_draws)[:-4])
    fix.rewrite_receipt("pip.rigid", rigid_receipt(fix.rigid_draws)[:-4])


def m_receipt_ordinal(fix):
    blob = rigid_receipt(fix.rigid_draws)
    words = list(struct.unpack(f"<{len(blob) // 4}I", blob))
    words[0] = 1
    blob = struct.pack(f"<{len(words)}I", *words)
    fix.rewrite_receipt("main.rigid", blob)
    fix.rewrite_receipt("pip.rigid", blob)


def m_receipt_bounds(fix):
    blob = skin_receipt(fix.skin_draws)
    words = list(struct.unpack(f"<{len(blob) // 4}I", blob))
    words[12] = 0  # boneCount of the first skin draw
    blob = struct.pack(f"<{len(words)}I", *words)
    fix.rewrite_receipt("main.skin", blob)
    fix.rewrite_receipt("pip.skin", blob)


def m_wrong_material_pixel(fix):
    pixel = 2
    position = bytearray(fix.plane_main["position.raw"])
    position[pixel * 8 + 6:pixel * 8 + 8] = position_word(100, CODES[0.25] + 1)
    fix.rewrite_plane("position.raw", bytes(position))


def m_wrong_gloss(fix):
    alb = bytearray(fix.plane_main["albedo.dump"])
    alb[2 * 4 + 3] = 3
    fix.rewrite_albedo(bytes(alb), fix.plane_main["albedo.control"])


def m_unchanged(fix):
    for play, view in fix.view_plays():
        planes = fix.plane_main if view == "main" else fix.plane_pip
        for side in ("dump", "control"):
            (fix.root / side / f"f{play}" / f"{view}.albedo.raw") \
                .write_bytes(planes["albedo.dump"])


def m_no_display_change(fix):
    fix.rewrite_plane("color.raw", fix.plane_main["control.color.raw"],
                      fix.plane_main["control.color.raw"])


def m_outside_change(fix):
    scene = bytearray(fix.scene)
    scene[20 * 8] ^= 0xFF
    fix.rewrite_plane("scene.raw", bytes(scene))


def m_static_change(fix):
    alb = bytearray(fix.plane_main["albedo.dump"])
    alb[fix.static_pixel * 4] ^= 0x55
    fix.rewrite_albedo(bytes(alb), fix.plane_main["albedo.control"])


def m_hands_in_pip(fix):
    ids = list(struct.unpack(f"<{PIX}I", fix.plane_pip["id.raw"]))
    ids[12] = HANDS_TAG | 0
    fix.rewrite_ids("pip", ids)


def m_unresolved_id(fix):
    ids = list(struct.unpack(f"<{PIX}I", fix.plane_main["id.raw"]))
    ids[2] = RIGID_TAG | 9
    fix.rewrite_ids("main", ids)


def add_weather(fix, both_sides=True, same_bytes=True):
    sky = bytes(fix.rng.randrange(256) for _ in range(PIX * 8))
    weather = bytes(fix.rng.randrange(256) for _ in range(PIX * 8))
    for play, view in fix.view_plays():
        for side in ("dump", "control"):
            if not both_sides and side == "control":
                continue
            folder = fix.root / side / f"f{play}"
            if same_bytes or side == "dump":
                (folder / f"{view}.sky.raw").write_bytes(sky)
            else:
                changed = bytearray(sky)
                changed[7] ^= 0x01
                (folder / f"{view}.sky.raw").write_bytes(bytes(changed))
            (folder / f"{view}.weather.raw").write_bytes(weather)


def m_cut_row_default(fix):
    fix.lines.append(f"LEVELMODELCUT {fix.devs[1]} main rigid 0 "
                     f"{f32bits(0.78431):08x}")
    fix.write_log()


# ---------------------------------------------------------------- cutout mutations
def c_side_bytes(fix, view, name):
    play = next(play for play, name_ in fix.view_plays() if name_ == view)
    return bytearray((fix.root / "dump" / f"f{play}" / name).read_bytes())


def c_write_side(fix, view, name, data):
    fix.rewrite_side("dump", name, bytes(data))


def c_missing_threshold(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODELCUT "):
            fix.lines[index] = " ".join(line.split()[:-1])
            break
    fix.write_log()


def c_wrong_threshold(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODELCUT "):
            parts = line.split()
            parts[5] = f"{f32bits(0.5):08x}"
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def c_old_threshold(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELMODELCUT "):
            parts = line.split()
            parts[5] = f"{f32bits(200.0 / 255.0):08x}"
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def c_missed_mode(fix):
    fix.lines = [line for line in fix.lines
                 if not line.startswith("LEVELMODELCUT ")]
    fix.write_log()


def c_foreign_pixel(fix):
    ids = list(struct.unpack(f"<{PIX}I", fix.plane_main["id.raw"]))
    ids[fix.static_pixel] = 8
    c_write_side(fix, "main", "main.id.raw", struct.pack(f"<{PIX}I", *ids))


def c_retained_depth(fix):
    words = c_side_bytes(fix, "main", "main.depth.raw")
    words[5 * 4] ^= 0x01
    c_write_side(fix, "main", "main.depth.raw", words)


def c_shallower(fix):
    prior = struct.unpack(f"<{PIX}I", fix.plane_main["depth.raw"])
    old = struct.unpack("<f", struct.pack("<I", prior[fix.cut_pixels[1]]))[0]
    words = c_side_bytes(fix, "main", "main.depth.raw")
    words[fix.cut_pixels[1] * 4:fix.cut_pixels[1] * 4 + 4] = \
        struct.pack("<I", f32bits(float(old) - 0.05))
    c_write_side(fix, "main", "main.depth.raw", words)


def c_depth_nonfinite(fix):
    words = c_side_bytes(fix, "main", "main.depth.raw")
    words[fix.cut_pixels[1] * 4:fix.cut_pixels[1] * 4 + 4] = \
        struct.pack("<I", 0x7FC00000)
    c_write_side(fix, "main", "main.depth.raw", words)


def c_background_depth(fix):
    words = c_side_bytes(fix, "main", "main.depth.raw")
    words[fix.cut_pixels[0] * 4:fix.cut_pixels[0] * 4 + 4] = \
        struct.pack("<I", f32bits(0.999))
    c_write_side(fix, "main", "main.depth.raw", words)


def c_no_change(fix):
    for play, view in fix.view_plays():
        base = fix.plane_main if view == "main" else fix.plane_pip
        folder = fix.root / "dump" / f"f{play}"
        for suffix, data in (("id.raw", base["id.raw"]),
                             ("depth.raw", base["depth.raw"]),
                             ("position.raw", base["position.raw"]),
                             ("albedo.raw", base["albedo.dump"]),
                             ("color.raw", base["color.raw"])):
            (folder / f"{view}.{suffix}").write_bytes(data)


def c_cut_rows_in_control(fix):
    fix.lines_prior += fix.cut_lines(fix.devs[1], "main")
    fix.write_log()


def c_control_model_rows(fix):
    for index, line in enumerate(fix.lines_prior):
        if line.startswith("LEVELMODEL "):
            parts = line.split()
            parts[16] = f"{fix.rng.getrandbits(64):016x}"
            fix.lines_prior[index] = " ".join(parts)
            break
    fix.write_log()


def c_revealed_material(fix):
    reveal = fix.cut_pixels[1]
    position = c_side_bytes(fix, "main", "main.position.raw")
    position[reveal * 8 + 6:reveal * 8 + 8] = position_word(100, CODES[0.5])
    c_write_side(fix, "main", "main.position.raw", position)


def c_retained_plane_change(fix):
    pixel = 4  # rigid 1 tag, id retained by the cut
    albedo = c_side_bytes(fix, "main", "main.albedo.raw")
    albedo[pixel * 4] ^= 0x55
    c_write_side(fix, "main", "main.albedo.raw", albedo)


# ---------------------------------------------------------------- tests
class ModelsTest(unittest.TestCase):
    def build(self, **kwargs):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        return Fixture(temporary.name, **kwargs)

    def build_cutout(self, **kwargs):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        return Fixture(temporary.name, cutout=True, **kwargs)

    def assert_invalid(self, fix, code):
        self.assertEqual(fix.report["status"], "invalid", fix.report["failures"])
        self.assertIn(code, fix.codes_list)

    def test_valid_pair_passes(self):
        fix = self.build(seed=11)
        self.assertEqual(fix.report["status"], "valid", fix.report["failures"])
        self.assertFalse(fix.report["parity_claimed"])
        self.assertEqual(len(fix.report["views"]), 3)
        for view in fix.report["views"]:
            self.assertTrue(view["complete"])
            self.assertEqual(view["material_code_mismatches"], 0)
            self.assertEqual(view["flat_gloss_mismatches"], 0)
            self.assertEqual(view["unresolved_rigid"], 0)
            self.assertEqual(view["unresolved_skin"], 0)
            self.assertEqual(view["unresolved_hands"], 0)
            self.assertEqual(view["outside_mismatch_position"], 0)
            self.assertEqual(view["outside_mismatch_albedo"], 0)
        main = fix.report["views"][0]
        self.assertEqual(main["models"]["hands"]["rows"], 1)
        self.assertEqual(main["models"]["hands"]["mode_histogram"], {"Hud": 1})
        self.assertEqual(main["receipts"], {"rigid": 2, "skin": 2, "hands": 1})
        self.assertGreater(main["visible_modes"].get("Aref", 0), 0)
        pip = fix.report["views"][1]
        self.assertNotIn("hands", pip["receipts"])
        self.assertEqual(pip["hands_visible"], 0)

    def test_declaration_accounting_counts_every_row(self):
        fix = self.build(seed=13)
        self.assertEqual(fix.report["status"], "valid", fix.report["failures"])
        geoms = fix.report["geoms"]
        rows = sum(entry[1] for entry in fix.geoms.values())
        rows += sum(rows_ for _, rows_, _, _ in fix.redeclarations)
        repaired = sum(entry[2] for entry in fix.geoms.values())
        repaired += sum(entry[2] for entry in fix.redeclarations)
        nonfinite = sum(entry[3] for entry in fix.geoms.values())
        nonfinite += sum(entry[3] for entry in fix.redeclarations)
        self.assertEqual(geoms["declarations"],
                         len(fix.geoms) + len(fix.redeclarations))
        self.assertEqual(geoms["distinct_hashes"], len(fix.geoms))
        self.assertEqual(geoms["rows"], rows)
        self.assertEqual(geoms["repaired"], repaired)
        self.assertEqual(geoms["nonfinite"], nonfinite)
        totals = fix.report["totals"]
        self.assertEqual(totals["geometry_declarations"], geoms["declarations"])
        self.assertEqual(totals["geometry_distinct_hashes"], geoms["distinct_hashes"])
        self.assertEqual(totals["geometry_rows"], rows)
        self.assertGreater(totals["albedo_rgb_changed_animated"], 0)
        self.assertGreater(totals["color_changed_animated"], 0)
        for kind in ("rigid", "skin", "hands"):
            self.assertGreater(totals[f"{kind}_visible"], 0)

    def test_quiet_and_alpha_only_pixels_stay_valid(self):
        fix = self.build(seed=17)
        main = fix.report["views"][0]
        self.assertTrue(main["complete"])
        self.assertGreaterEqual(main["animated_pixels"],
                                len(fix.animated_pixels) +
                                len(fix.tagged_unchanged))
        self.assertEqual(main["color_changed_animated"], 1)
        self.assertEqual(fix.report["status"], "valid", fix.report["failures"])

    def test_weather_pair_passes(self):
        fix = self.build(seed=19)
        add_weather(fix)
        fix.reload()
        self.assertEqual(fix.report["status"], "valid", fix.report["failures"])
        for view in fix.report["views"]:
            self.assertIn("sky.raw", view["identical"])
            self.assertIn("weather.raw", view["identical"])

    def test_weather_mismatch(self):
        fix = self.build(seed=23)
        add_weather(fix, same_bytes=False)
        fix.reload()
        self.assert_invalid(fix, "pair_byte_mismatch")

    def test_weather_one_side_only(self):
        fix = self.build(seed=29)
        add_weather(fix, both_sides=False)
        fix.reload()
        self.assert_invalid(fix, "missing_file")

    def test_cli_exit_zero_and_output_file(self):
        fix = self.build(seed=31)
        out = Path(fix.root) / "report.json"
        code = models.main(["--log", str(fix.root / "run.log"), "--dump",
                            str(fix.dump), "--control", str(fix.control),
                            "--frames", ",".join(str(play) for play in fix.plays),
                            "--pip", str(fix.pip_play), "--size", f"{W}x{H}",
                            "--output", str(out)])
        self.assertEqual(code, 0)
        report = json.loads(out.read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "valid")

    def test_cli_invalid_exit_one(self):
        fix = self.build(seed=37, mutate=m_slot_zero)
        code = models.main(["--log", str(fix.root / "run.log"), "--dump",
                            str(fix.dump), "--control", str(fix.control),
                            "--frames", ",".join(str(play) for play in fix.plays),
                            "--pip", str(fix.pip_play), "--size", f"{W}x{H}"])
        self.assertEqual(code, 1)

    def test_cli_bad_args_exit_two(self):
        fix = self.build(seed=41)
        base = ["--log", str(fix.root / "run.log"), "--dump", str(fix.dump),
                "--control", str(fix.control), "--size", f"{W}x{H}"]
        plays = ",".join(str(play) for play in fix.plays)
        self.assertEqual(models.main(base + ["--frames", "x"]), 2)
        self.assertEqual(models.main(base + ["--frames", plays, "--pip", "5"]), 2)
        self.assertEqual(models.main(base + ["--frames", "1,1"]), 2)
        self.assertEqual(models.main(base + ["--frames", plays, "--size", "0x4"]), 2)

    def test_row_malformed_hex(self):
        self.assert_invalid(self.build(seed=43, mutate=m_row_bad_hex),
                            "line_malformed")

    def test_row_token_count(self):
        self.assert_invalid(self.build(seed=47, mutate=m_row_tokens),
                            "line_malformed")

    def test_model_before_brdf(self):
        self.assert_invalid(self.build(seed=53, mutate=m_model_before_brdf),
                            "model_before_brdf")

    def test_model_key_mismatch(self):
        self.assert_invalid(self.build(seed=59, mutate=m_model_key),
                            "model_key_mismatch")

    def test_model_count_mismatch(self):
        self.assert_invalid(self.build(seed=61, mutate=m_drop_last_model),
                            "model_count_mismatch")

    def test_model_ordinal(self):
        self.assert_invalid(self.build(seed=67, mutate=m_ordinal_gap),
                            "model_ordinal")

    def test_model_kind_order(self):
        self.assert_invalid(self.build(seed=71, mutate=m_kind_regress),
                            "model_kind_order")

    def test_model_geom_unknown(self):
        self.assert_invalid(self.build(seed=73, mutate=m_geom_unknown),
                            "model_geom_unknown")

    def test_use_before_declaration(self):
        self.assert_invalid(self.build(seed=79, mutate=m_use_before_decl),
                            "model_geom_unknown")

    def test_geom_conflict(self):
        self.assert_invalid(self.build(seed=83, mutate=m_geom_conflict),
                            "geom_conflict")

    def test_geom_rows_range(self):
        self.assert_invalid(self.build(seed=89, mutate=m_geom_rows_range),
                            "geom_rows_range")

    def test_geom_counts_order(self):
        self.assert_invalid(self.build(seed=97, mutate=m_geom_counts_order),
                            "geom_counts_order")

    def test_geom_budget(self):
        self.assert_invalid(self.build(seed=101, mutate=m_geom_budget),
                            "geom_budget")

    def test_declarations_exceeded(self):
        self.assert_invalid(self.build(seed=103, mutate=m_decls_exceeded),
                            "geom_declarations_exceeded")

    def test_mode_unknown(self):
        self.assert_invalid(self.build(seed=107, mutate=m_mode_unknown),
                            "model_mode")

    def test_hud_on_rigid(self):
        self.assert_invalid(self.build(seed=109, mutate=m_hud_on_rigid),
                            "model_kind_mode")

    def test_flat_on_hands(self):
        self.assert_invalid(self.build(seed=113, mutate=m_flat_on_hands),
                            "model_kind_mode")

    def test_material_out_of_range(self):
        self.assert_invalid(self.build(seed=127, mutate=m_material_oob),
                            "model_material")

    def test_negative_hemisphere(self):
        self.assert_invalid(self.build(seed=131, mutate=m_neg_hemisphere),
                            "model_hemisphere")

    def test_scale_zero_on_detail(self):
        self.assert_invalid(self.build(seed=137, mutate=m_scale_zero_detail),
                            "model_scale")

    def test_scale_on_bump(self):
        self.assert_invalid(self.build(seed=139, mutate=m_scale_on_bump),
                            "model_scale")

    def test_parallax_out_of_range(self):
        self.assert_invalid(self.build(seed=149, mutate=m_parallax_oob),
                            "model_parallax")

    def test_parallax_on_bump(self):
        self.assert_invalid(self.build(seed=151, mutate=m_parallax_on_bump),
                            "model_parallax")

    def test_used_slot_zero(self):
        self.assert_invalid(self.build(seed=157, mutate=m_slot_zero),
                            "model_slots")

    def test_unused_slot_nonzero(self):
        self.assert_invalid(self.build(seed=163, mutate=m_slot_extra),
                            "model_slots")

    def test_swapped_hash_roles(self):
        self.assert_invalid(self.build(seed=167, mutate=m_swapped_hash_roles),
                            "model_geom_unknown")

    def test_skin_receipt_truncated(self):
        self.assert_invalid(self.build(seed=173, mutate=m_skin_truncated),
                            "receipt_truncated")

    def test_rigid_receipt_truncated(self):
        self.assert_invalid(self.build(seed=179, mutate=m_rigid_truncated),
                            "receipt_truncated")

    def test_receipt_ordinal(self):
        self.assert_invalid(self.build(seed=181, mutate=m_receipt_ordinal),
                            "receipt_ordinal")

    def test_receipt_bounds(self):
        self.assert_invalid(self.build(seed=191, mutate=m_receipt_bounds),
                            "receipt_bounds")

    def test_wrong_material_pixel(self):
        self.assert_invalid(self.build(seed=193, mutate=m_wrong_material_pixel),
                            "material_code_mismatch")

    def test_wrong_gloss_byte(self):
        self.assert_invalid(self.build(seed=197, mutate=m_wrong_gloss),
                            "flat_gloss_byte")

    def test_unchanged(self):
        self.assert_invalid(self.build(seed=199, mutate=m_unchanged),
                            "no_animated_change")

    def test_no_display_change(self):
        self.assert_invalid(self.build(seed=211, mutate=m_no_display_change),
                            "no_display_change")

    def test_outside_change(self):
        self.assert_invalid(self.build(seed=223, mutate=m_outside_change),
                            "outside_mismatch_scene")

    def test_static_change(self):
        self.assert_invalid(self.build(seed=227, mutate=m_static_change),
                            "outside_mismatch_albedo")

    def test_hands_in_pip(self):
        self.assert_invalid(self.build(seed=229, mutate=m_hands_in_pip),
                            "hands_tag_in_pip")

    def test_unresolved_id(self):
        self.assert_invalid(self.build(seed=233, mutate=m_unresolved_id),
                            "unresolved_animated_id")

    def test_cut_row_in_default(self):
        self.assert_invalid(self.build(seed=239, mutate=m_cut_row_default),
                            "cut_row_in_default")


# ---------------------------------------------------------------- cutout tests
class CutoutTest(unittest.TestCase):
    def build(self, **kwargs):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        return Fixture(temporary.name, cutout=True, **kwargs)

    def assert_invalid(self, fix, code):
        self.assertEqual(fix.report["status"], "invalid", fix.report["failures"])
        self.assertIn(code, fix.codes_list)

    def test_pinned_threshold_word(self):
        self.assertEqual(models.CUTOUT_THRESHOLD_BITS, f32bits(0.78431))
        self.assertEqual(models.CUTOUT_THRESHOLD_BITS, 0x3F48C88A)
        self.assertAlmostEqual(models.CUTOUT_THRESHOLD, 0.78431, places=7)
        self.assertEqual(models.CUTOUT_BACKGROUND_BITS, f32bits(1.0))

    def test_valid_cutout_pair_passes(self):
        fix = self.build(seed=241)
        self.assertEqual(fix.report["status"], "valid", fix.report["failures"])
        report = fix.report
        self.assertEqual(report["mode"], "cutout_against_prior_textured_control")
        self.assertEqual(report["inputs"]["control_log"],
                         str(fix.root / "prior.log"))
        self.assertEqual(report["cutout_ancestor"], models.CUTOUT_ANCESTOR)
        self.assertEqual(report["totals"]["cut_changed_pixels"], 6)
        for view in report["views"]:
            self.assertTrue(view["complete"])
            self.assertEqual(view["cut_changed_pixels"], 2)
            self.assertEqual(view["cut_foreign_pixels"], 0)
            self.assertEqual(view["cut_retained_depth_changes"], 0)
            self.assertEqual(view["cut_depth_invalid"], 0)
            self.assertEqual(view["cut_depth_shallower"], 0)
            self.assertEqual(view["cut_background_depth_mismatches"], 0)
            self.assertEqual(view["cut_new_id_classes"],
                             {"background": 1, "static": 0, "rigid": 0,
                              "skin": 1, "hands": 0})
            self.assertEqual(view["cut_albedo_rgb_changed"], 2)
            self.assertEqual(view["material_code_mismatches"], 0)
            self.assertEqual(view["flat_gloss_mismatches"], 0)
            self.assertEqual(view["control_unresolved_rigid"], 0)
            self.assertEqual(view["control_unresolved_skin"], 0)
            self.assertEqual(view["control_unresolved_hands"], 0)
            self.assertNotIn("id.raw", view["identical"])
            self.assertNotIn("depth.raw", view["identical"])
            self.assertEqual(view["outside_mismatch_albedo"], 0)
            self.assertEqual(view["outside_mismatch_position"], 0)
        revealed = fix.report["views"][0]["visible_modes"].get("DetailClassic", 0)
        self.assertGreaterEqual(revealed, 2)  # surviving plus revealed skin 1

    def test_cutout_cli_output(self):
        fix = self.build(seed=251)
        out = Path(fix.root) / "cutout.json"
        code = models.main(["--log", str(fix.root / "run.log"), "--dump",
                            str(fix.dump), "--control", str(fix.control),
                            "--control-log", str(fix.root / "prior.log"),
                            "--cutout", "--frames",
                            ",".join(str(play) for play in fix.plays),
                            "--pip", str(fix.pip_play), "--size", f"{W}x{H}",
                            "--output", str(out)])
        self.assertEqual(code, 0)
        report = json.loads(out.read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "valid")
        self.assertEqual(report["mode"], "cutout_against_prior_textured_control")

    def test_cutout_requires_control_log(self):
        fix = self.build(seed=257)
        base = ["--log", str(fix.root / "run.log"), "--dump", str(fix.dump),
                "--control", str(fix.control), "--frames",
                ",".join(str(play) for play in fix.plays), "--pip",
                str(fix.pip_play), "--size", f"{W}x{H}"]
        self.assertEqual(models.main(base + ["--cutout"]), 2)
        self.assertEqual(models.main(base + ["--control-log",
                                             str(fix.root / "prior.log")]), 2)

    def test_missing_threshold(self):
        self.assert_invalid(self.build(seed=263, mutate=c_missing_threshold),
                            "line_malformed")

    def test_wrong_threshold(self):
        self.assert_invalid(self.build(seed=269, mutate=c_wrong_threshold),
                            "cut_threshold")

    def test_old_200_255_threshold_rejected(self):
        self.assert_invalid(self.build(seed=270, mutate=c_old_threshold),
                            "cut_threshold")

    def test_missed_mode(self):
        self.assert_invalid(self.build(seed=271, mutate=c_missed_mode),
                            "cut_correspondence")

    def test_foreign_pixel(self):
        self.assert_invalid(self.build(seed=277, mutate=c_foreign_pixel),
                            "cut_foreign_pixel")

    def test_change_at_retained_id(self):
        self.assert_invalid(self.build(seed=281, mutate=c_retained_depth),
                            "retained_depth_change")

    def test_shallower(self):
        self.assert_invalid(self.build(seed=283, mutate=c_shallower),
                            "cut_depth_shallower")

    def test_depth_nonfinite(self):
        self.assert_invalid(self.build(seed=293, mutate=c_depth_nonfinite),
                            "cut_depth_invalid")

    def test_background_depth(self):
        self.assert_invalid(self.build(seed=307, mutate=c_background_depth),
                            "cut_background_depth")

    def test_no_change(self):
        self.assert_invalid(self.build(seed=311, mutate=c_no_change),
                            "no_cutout_change")

    def test_cut_rows_in_control_log(self):
        self.assert_invalid(self.build(seed=313, mutate=c_cut_rows_in_control),
                            "cut_row_in_control")

    def test_control_model_rows_differ(self):
        self.assert_invalid(self.build(seed=317, mutate=c_control_model_rows),
                            "control_model_rows")

    def test_revealed_material_code(self):
        self.assert_invalid(self.build(seed=331, mutate=c_revealed_material),
                            "material_code_mismatch")

    def test_retained_pixel_plane_change(self):
        self.assert_invalid(self.build(seed=337, mutate=c_retained_plane_change),
                            "outside_mismatch_albedo")


if __name__ == "__main__":
    unittest.main()
