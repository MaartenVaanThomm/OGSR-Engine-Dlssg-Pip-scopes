#!/usr/bin/env python3
"""Synthetic CPU-only tests for gloss.py.

Author: GLM 5.3 Flash (Z.ai, T3 Code)

Every fixture is generated in memory and written to a temporary directory;
the repository holds no sample logs or dumps. Visual ids, texture catalog
sizes, image names, device frames, draw counts, timestamps, light counts and
wetness values all come from a seeded generator, never from the real runs.
The log rows follow the frozen LEVELIVE/LEVELTEX/LEVELGBMAT/LEVELGBGLOSS
grammars and the deferred roots follow the flat f<play>/<view>.* layout of
the zero-gloss control pair. Each negative case breaks one rule, including
identical-wrong negatives where both sides carry the same bad value.

Run with:
  py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_gloss.py"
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
import gloss  # noqa: E402

W, H = 8, 4
PIX = W * H
VP16 = " ".join(["00000000"] * 16)
HEX16 = "0123456789abcdef"
UNUSED = 0xFFFFFFFF

MODE_FLAT, MODE_FOLIAGE, MODE_BUMP = 1, 2, 3
MODE_DETAIL, MODE_DETAILBUMP, MODE_TERRAIN, MODE_TERRAINFLAT = 4, 5, 6, 7
TEXTURED_MODES = (MODE_BUMP, MODE_DETAIL, MODE_DETAILBUMP, MODE_TERRAIN)


def f32bits(value):
    return struct.unpack("<I", struct.pack("<f", float(value)))[0]


def foliage_byte_independent(dry, wet, wetness):
    """The test's own UNORM8 computation of the foliage lerp byte."""
    value = float(np.float32(dry)) + float(np.float32(wetness)) * \
        (float(np.float32(wet)) - float(np.float32(dry)))
    value = min(max(value, 0.0), 1.0)
    return int(np.floor(value * 255.0 + 0.5))


def chunks(items, size):
    return [items[start:start + size] for start in range(0, len(items), size)] \
        if items else []


def hex_words(words):
    return " ".join(f"{word & 0xFFFFFFFF:08x}" for word in words)


def issued_bytes(rows):
    return "".join(" ".join(str(value) for value in row) + "\n" for row in rows) \
        .encode("ascii")


class Fixture:
    """One synthetic gloss run: log, deferred dump and zero-gloss control."""

    def __init__(self, root, seed=1, draws=6, catalog=8, lights=2, wetness=0.25,
                 modes=None, mutate=None):
        self.rng = random.Random(seed * 7919 + 104729)
        self.root = Path(root)
        self.draws = draws
        self.wetness = wetness
        self.catalog = catalog
        self.plays = sorted(self.rng.sample(range(1, 10000), 2))
        self.pip_play = self.plays[1]
        self.prefix = "[{:02d}.{:02d}.{:02d} {:02d}:{:02d}:{:02d}.{:03d}] [{}] ".format(
            self.rng.randrange(1, 29), self.rng.randrange(1, 13),
            self.rng.randrange(30, 40), self.rng.randrange(24),
            self.rng.randrange(60), self.rng.randrange(60),
            self.rng.randrange(1000), self.rng.randrange(4000, 60000))
        self.visuals = self.rng.sample(range(1, 1 << 30), draws)
        if modes is None:
            base = [MODE_FLAT, MODE_FOLIAGE, MODE_BUMP, MODE_DETAIL,
                    MODE_TERRAINFLAT, MODE_TERRAIN]
            modes = [base[index % len(base)] for index in range(draws)]
        self.modes = list(modes)
        self.high_id = self.rng.randrange(0x90000000, 0xE0000000)

        self.records = []
        for mode in self.modes:
            slots = gloss.STAGE_SLOTS[mode]
            images = [UNUSED] * 4
            for position in range(len(slots)):
                images[position] = self.rng.randrange(catalog)
            scale = 1.0 if mode not in (MODE_DETAIL, MODE_DETAILBUMP, MODE_TERRAIN) \
                else self.rng.uniform(0.125, 3.5)
            dry = wet = 0.0
            if mode == MODE_FOLIAGE:
                dry = self.rng.choice([0.0, 0.125, 0.25])
                wet = self.rng.choice([0.5, 0.75, 1.0])
            self.records.append({"mode": mode, "images": images, "scale": scale,
                                 "dry": dry, "wet": wet,
                                 "words": [mode, *images, f32bits(scale),
                                           f32bits(dry), f32bits(wet)]})

        self.rows = [(ordinal, visual, 100 + ordinal, 0, 1, 32, 0, 3, 3 * ordinal, 3)
                     for ordinal, visual in enumerate(self.visuals)]
        self.digest = gloss.fnv1a64_words(self.rows)

        names = ("wall", "detail", "mask", "bump", "grass", "stone", "bark",
                 "sand", "road", "roof", "dirt", "cliff")
        self.images = [{
            "id": index,
            "name": f"tex\\{names[index % len(names)]}_{index}_"
                    f"{self.rng.randrange(1 << 16)}",
            "format": self.rng.choice(["BC1", "BC3", "BC7"]),
            "width": self.rng.choice([64, 128, 256]),
            "height": self.rng.choice([64, 128, 256]),
            "mips": self.rng.randrange(4, 9),
            "bytes": self.rng.randrange(4096, 1 << 20),
        } for index in range(catalog)]
        for image in self.images:
            image["hash"] = f"{self.rng.getrandbits(64):016x}"
            image["ver"] = image["hash"]
        self.images[0]["name"] = f"tex\\wall floor_{self.rng.randrange(1 << 16)}"
        self.shaders = self.rng.randrange(100, 900)
        self.aniso = self.rng.choice([1, 4, 8, 16])
        self.bias = -self.rng.uniform(0.125, 0.75)

        self.light_words = [self.rng.randrange(1 << 32)
                            for _ in range(58 + 16 * lights)]
        self.light_words[55] = f32bits(wetness)
        self.material_words = [f32bits(0.5)] * draws
        self.devs = sorted(self.rng.sample(range(100, 90000), 3))

        self.ids = [0, self.high_id] + \
            [self.visuals[(index - 2) % draws] + 1 for index in range(2, PIX)]
        self.rgb = [bytes(self.rng.randrange(256) for _ in range(3))
                    for _ in range(PIX)]
        self.textured_alpha = self.rng.randrange(1, 255)
        self.scene_flip = [2, 5]  # static pixels whose scene RGB changes
        self.lines = []
        self._build_lines()
        self.write()
        self.dump = self.root / "dump"
        self.control = self.root / "control"
        if mutate is not None:
            mutate(self)
        self.reload()
        self.codes_list = [failure["code"] for failure in self.report["failures"]]

    # ---------------------------------------------------------------- building
    def expected_alpha(self, ordinal):
        record = self.records[ordinal]
        mode = record["mode"]
        if mode == MODE_FLAT:
            return 2
        if mode == MODE_TERRAINFLAT:
            return 0
        if mode == MODE_FOLIAGE:
            return foliage_byte_independent(record["dry"], record["wet"],
                                            self.wetness)
        return self.textured_alpha

    def static_pixels(self, ordinal):
        return [index for index in range(2, PIX)
                if (index - 2) % self.draws == ordinal]

    def view_plays(self):
        return [(self.plays[0], ["main"]), (self.pip_play, ["pip", "main"])]

    def _tex_lines(self):
        lines = [f"LEVELTEX begin native=1 shaders={self.shaders} "
                 f"textures={len(self.images)} aniso={self.aniso} "
                 f"bias={self.bias!r}"]
        for image in self.images:
            lines.append(f"LEVELTEX image {image['id']} {image['name']} "
                         f"{image['format']} {image['width']} {image['height']} "
                         f"{image['mips']} {image['bytes']} {image['hash']} "
                         f"{image['ver']}")
        lines.append(f"LEVELTEX ready {len(self.images)} "
                     f"{sum(item['mips'] for item in self.images)} "
                     f"{sum(item['bytes'] for item in self.images)}")
        return lines

    def _view_lines(self, dev, play, view):
        lines = [f"LEVELIVE view {dev} {play} {view} 15 7 {W} {H} "
                 f"{self.draws} {self.digest} {VP16}"]
        lines.append(f"LEVELLIGHT {dev} {view} 2 1 0 {HEX16}")
        for offset, chunk in enumerate(chunks(self.light_words, 16)):
            lines.append(f"LEVELLIGHTDATA {dev} {view} {offset * 16} "
                         + hex_words(chunk))
        for offset, chunk in enumerate(chunks(self.material_words, 16)):
            lines.append(f"LEVELGBMAT {dev} {view} {offset * 16} "
                         + hex_words(chunk))
        for offset, chunk in enumerate(chunks([record["words"]
                                               for record in self.records], 4)):
            lines.append(f"LEVELGBGLOSS {dev} {view} {offset * 4} "
                         + hex_words([word for record in chunk for word in record]))
        return lines

    def _build_lines(self):
        self.lines.extend(self._tex_lines())
        for (play, _), dev in zip(self.view_plays(), self.devs):
            if play == self.pip_play:
                self.lines.extend(self._view_lines(dev, play, "pip"))
            self.lines.extend(self._view_lines(dev, play, "main"))

    def log_text(self):
        return "".join(self.prefix + line + "\r\n" for line in self.lines)

    def write_log(self):
        (self.root / "run.log").write_bytes(self.log_text().encode("utf-8"))

    def rewrite_gloss_lines(self):
        """Re-render every LEVELGBGLOSS line from the current records."""
        chunked = chunks([record["words"] for record in self.records], 4)
        for index, line in enumerate(self.lines):
            if line.startswith("LEVELGBGLOSS "):
                parts = line.split()
                position = int(parts[3]) // 4
                flat = [word for record in chunked[position] for word in record]
                self.lines[index] = f"LEVELGBGLOSS {parts[1]} {parts[2]} " \
                    f"{parts[3]} " + hex_words(flat)
        self.write_log()

    def rebuild_view_lines(self):
        self.lines = [line for line in self.lines
                      if not line.startswith(("LEVELIVE", "LEVELLIGHT",
                                              "LEVELLIGHTDATA", "LEVELGBMAT",
                                              "LEVELGBGLOSS"))]
        for (play, _), dev in zip(self.view_plays(), self.devs):
            if play == self.pip_play:
                self.lines.extend(self._view_lines(dev, play, "pip"))
            self.lines.extend(self._view_lines(dev, play, "main"))
        self.write_log()

    def _albedo_alpha(self):
        return bytes(0 if index < 2 else self.expected_alpha((index - 2) % self.draws)
                     for index in range(PIX))

    def _scene(self, flip):
        scene = np.zeros((PIX, 4), dtype=np.float16)
        scene[:, 3] = np.float16(1.0)
        scene[:, 0] = np.float16(0.25)
        if flip:
            for pixel in self.scene_flip:
                scene[pixel, 0] = np.float16(0.5)
        return scene.tobytes()

    @staticmethod
    def _rgba(rgb, alpha):
        """Interleave a PIX*3 RGB buffer and a PIX alpha buffer into RGBA8."""
        out = bytearray(PIX * 4)
        out[0::4] = rgb[0::3]
        out[1::4] = rgb[1::3]
        out[2::4] = rgb[2::3]
        out[3::4] = alpha
        return bytes(out)

    def write(self):
        self.write_log()
        rgb = b"".join(self.rgb)
        alpha = self._albedo_alpha()
        color_alpha = bytes(self.rng.randrange(256) for _ in range(PIX))
        albedo_dump = self._rgba(rgb, alpha)
        albedo_control = self._rgba(rgb, bytes(PIX))
        color_data = self._rgba(rgb, color_alpha)
        scene_new = self._scene(flip=True)
        scene_control = self._scene(flip=False)
        receipt = issued_bytes(self.rows)
        id_data = struct.pack(f"<{PIX}I", *self.ids)
        rng_data = bytes(self.rng.randrange(256) for _ in range(PIX * 8))
        for play, views_in_play in self.view_plays():
            folder = self.root / "dump" / f"f{play}"
            control_folder = self.root / "control" / f"f{play}"
            folder.mkdir(parents=True)
            control_folder.mkdir(parents=True)
            for view in views_in_play:
                tag = f"{view}."
                self._put(folder, control_folder, f"{tag}id.raw", id_data)
                self._put(folder, control_folder, f"{tag}depth.raw", rng_data[:PIX * 4])
                self._put(folder, control_folder, f"{tag}position.raw", rng_data)
                self._put(folder, control_folder, f"{tag}accum.raw", rng_data)
                self._put(folder, control_folder, f"{tag}color.raw", color_data)
                self._put(folder, control_folder, f"{tag}albedo.raw",
                          albedo_dump, albedo_control)
                self._put(folder, control_folder, f"{tag}scene.raw",
                          scene_new, scene_control)
                self._put(folder, control_folder, f"{tag}issued", receipt)
                for suffix in ("trees", "rigid", "skin"):
                    blob = bytes(self.rng.randrange(256)
                                 for _ in range(self.rng.randrange(8, 64)))
                    self._put(folder, control_folder, f"{tag}{suffix}", blob)
                if view == "main":
                    blob = bytes(self.rng.randrange(256)
                                 for _ in range(self.rng.randrange(8, 64)))
                    self._put(folder, control_folder, "main.hands", blob)

    @staticmethod
    def _put(folder, control_folder, name, dump_data, control_data=None):
        (folder / name).write_bytes(dump_data)
        (control_folder / name).write_bytes(control_data if control_data is not None
                                            else dump_data)

    def write_albedo_alpha(self, alpha, control_alpha=None):
        rgb = b"".join(self.rgb)
        control_alpha = bytes(PIX) if control_alpha is None else bytes(control_alpha)
        dump = self._rgba(rgb, bytes(alpha))
        control = self._rgba(rgb, control_alpha)
        for play, views_in_play in self.view_plays():
            for view in views_in_play:
                (self.root / "dump" / f"f{play}" / f"{view}.albedo.raw") \
                    .write_bytes(dump)
                (self.root / "control" / f"f{play}" / f"{view}.albedo.raw") \
                    .write_bytes(control)

    def reload(self):
        self.report = gloss.analyze(str(self.root / "run.log"), str(self.root / "dump"),
                                    str(self.root / "control"), list(self.plays),
                                    [self.pip_play], W, H)


# ---------------------------------------------------------------- mutations
def m_tex_swap_ids(fix):
    fix.images[2]["id"], fix.images[3]["id"] = fix.images[3]["id"], fix.images[2]["id"]
    tex = fix._tex_lines()
    first_view = next(index for index, line in enumerate(fix.lines)
                      if line.startswith("LEVELIVE"))
    fix.lines[:first_view] = tex
    fix.write_log()


def m_tex_source_hash(fix):
    fix.images[1]["ver"] = f"{fix.rng.getrandbits(64):016x}"
    first_view = next(index for index, line in enumerate(fix.lines)
                      if line.startswith("LEVELIVE"))
    fix.lines[:first_view] = fix._tex_lines()
    fix.write_log()


def m_tex_ready_count(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELTEX ready "):
            parts = line.split()
            parts[2] = str(int(parts[2]) + 1)
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def m_tex_error(fix):
    fix.lines.append("LEVELTEX error boom")
    fix.write_log()


def m_tex_missing(fix):
    fix.lines = [line for line in fix.lines if not line.startswith("LEVELTEX")]
    fix.write_log()


def m_tex_after_view(fix):
    begin = fix.lines[0]
    images = [line for line in fix.lines if line.startswith("LEVELTEX image")]
    ready = next(line for line in fix.lines if line.startswith("LEVELTEX ready"))
    rest = [line for line in fix.lines
            if line is not begin and line is not ready and line not in images]
    first_view = next(index for index, line in enumerate(rest)
                      if line.startswith("LEVELIVE"))
    fix.lines = [begin, *images, *rest[:first_view + 1], ready, *rest[first_view + 1:]]
    fix.write_log()


def m_gloss_offset(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELGBGLOSS ") and line.split()[3] != "0":
            parts = line.split()
            parts[3] = "99"
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def m_gloss_drop_last(fix):
    last = max(index for index, line in enumerate(fix.lines)
               if line.startswith("LEVELGBGLOSS "))
    del fix.lines[last]
    fix.write_log()


def m_gloss_five_records(fix):
    index = next(index for index, line in enumerate(fix.lines)
                 if line.startswith("LEVELGBGLOSS "))
    parts = fix.lines[index].split()
    flat = [word for record in [record["words"] for record in fix.records[:5]]
            for word in record]
    fix.lines[index] = f"LEVELGBGLOSS {parts[1]} {parts[2]} 0 " + hex_words(flat)
    fix.write_log()


def m_gloss_uppercase(fix):
    for index, line in enumerate(fix.lines):
        if line.startswith("LEVELGBGLOSS "):
            parts = line.split()
            parts[4] = "DEADBEEF"
            fix.lines[index] = " ".join(parts)
            break
    fix.write_log()


def m_gloss_orphan(fix):
    first_view = next(index for index, line in enumerate(fix.lines)
                      if line.startswith("LEVELIVE"))
    fix.lines.insert(first_view, f"LEVELGBGLOSS 4242 main 0 "
                     + hex_words([1, UNUSED, UNUSED, UNUSED, UNUSED,
                                  f32bits(1.0), 0, 0]))
    fix.write_log()


def m_gloss_before_materials(fix):
    target = next(index for index, line in enumerate(fix.lines)
                  if line.startswith("LEVELGBMAT "))
    del fix.lines[target]
    fix.write_log()


def m_lightdata_after_gbmat(fix):
    data = [index for index, line in enumerate(fix.lines)
            if line.startswith("LEVELLIGHTDATA ")]
    last = data[-1]
    line = fix.lines.pop(last)
    key = line.split()[1:3]
    target = max(index for index, candidate in enumerate(fix.lines)
                 if candidate.startswith("LEVELGBMAT ")
                 and candidate.split()[1:3] == key)
    fix.lines.insert(target + 1, line)
    fix.write_log()


def m_mode_unknown(fix):
    fix.records[2]["words"][0] = 9
    fix.rewrite_gloss_lines()


def m_sentinel_used(fix):
    fix.records[2]["words"][1] = UNUSED  # Bump record slot 0 needs a catalog id
    fix.rewrite_gloss_lines()


def m_sentinel_unused(fix):
    fix.records[0]["words"][1] = 3  # Flat record slots must all be the sentinel
    fix.rewrite_gloss_lines()


def m_image_oob(fix):
    terrain = next(index for index, record in enumerate(fix.records)
                   if record["mode"] == MODE_TERRAIN)
    fix.records[terrain]["words"][1] = fix.catalog
    fix.rewrite_gloss_lines()


def m_scale_flat(fix):
    fix.records[0]["words"][5] = f32bits(2.0)
    fix.rewrite_gloss_lines()


def m_scale_terrain_zero(fix):
    terrain = next(index for index, record in enumerate(fix.records)
                   if record["mode"] == MODE_TERRAIN)
    fix.records[terrain]["words"][5] = f32bits(0.0)
    fix.rewrite_gloss_lines()


def m_dry_bump(fix):
    fix.records[2]["words"][6] = f32bits(0.5)
    fix.rewrite_gloss_lines()


def m_dry_range(fix):
    foliage = next(index for index, record in enumerate(fix.records)
                   if record["mode"] == MODE_FOLIAGE)
    fix.records[foliage]["words"][6] = f32bits(1.5)
    fix.rewrite_gloss_lines()


def m_control_alpha(fix):
    pixel = fix.static_pixels(2)[0]  # textured draw: its own alpha is free

    def value(index):
        return 5 if index == pixel else 0

    fix.write_albedo_alpha(
        bytes(5 if index == pixel else fix._albedo_alpha()[index]
              for index in range(PIX)),
        bytes(value(index) for index in range(PIX)))


def m_alpha_background(fix):
    base = fix._albedo_alpha()
    fix.write_albedo_alpha(bytes(7 if index == 0 else base[index]
                                 for index in range(PIX)),
                           bytes(7 if index == 0 else 0 for index in range(PIX)))


def m_rgb_diff(fix):
    pixel = fix.static_pixels(0)[0]
    for play, views_in_play in fix.view_plays():
        for view in views_in_play:
            path = fix.root / "dump" / f"f{play}" / f"{view}.albedo.raw"
            data = bytearray(path.read_bytes())
            data[pixel * 4] ^= 0xFF
            path.write_bytes(bytes(data))


def m_id_diff(fix):
    _flip_byte(fix, "id.raw")


def m_accum_diff(fix):
    _flip_byte(fix, "accum.raw")


def _flip_byte(fix, name):
    for play, views_in_play in fix.view_plays():
        for view in views_in_play:
            path = fix.root / "dump" / f"f{play}" / f"{view}.{name}"
            data = bytearray(path.read_bytes())
            data[-3] ^= 0xFF
            path.write_bytes(bytes(data))


def m_flat_byte(fix):
    pixel = fix.static_pixels(0)[0]
    base = fix._albedo_alpha()
    fix.write_albedo_alpha(bytes(3 if index == pixel else base[index]
                                 for index in range(PIX)))


def m_foliage_byte(fix):
    ordinal = next(index for index, record in enumerate(fix.records)
                   if record["mode"] == MODE_FOLIAGE)
    pixel = fix.static_pixels(ordinal)[0]
    expected = fix.expected_alpha(ordinal)
    base = fix._albedo_alpha()
    fix.write_albedo_alpha(bytes((expected + 5) % 256 if index == pixel
                                 else base[index] for index in range(PIX)))


def m_foliage_wetness_wrong(fix):
    ordinal = next(index for index, record in enumerate(fix.records)
                   if record["mode"] == MODE_FOLIAGE)
    record = fix.records[ordinal]
    wrong = foliage_byte_independent(record["dry"], record["wet"], 0.75)
    pixel = fix.static_pixels(ordinal)[0]
    base = fix._albedo_alpha()
    fix.write_albedo_alpha(bytes(wrong if index == pixel else base[index]
                                 for index in range(PIX)))


def m_scene_same(fix):
    for play, views_in_play in fix.view_plays():
        for view in views_in_play:
            control = fix.root / "control" / f"f{play}" / f"{view}.scene.raw"
            (fix.root / "dump" / f"f{play}" / f"{view}.scene.raw") \
                .write_bytes(control.read_bytes())


def m_textured_zero(fix):
    pixels = {pixel for ordinal, record in enumerate(fix.records)
              if record["mode"] in TEXTURED_MODES
              for pixel in fix.static_pixels(ordinal)}
    base = fix._albedo_alpha()
    fix.write_albedo_alpha(bytes(0 if index in pixels else base[index]
                                 for index in range(PIX)))


def m_digest_corrupt(fix):
    for play, views_in_play in fix.view_plays():
        for view in views_in_play:
            for side in ("dump", "control"):
                path = fix.root / side / f"f{play}" / f"{view}.issued"
                data = bytearray(path.read_bytes())
                data[5] ^= 0x01
                path.write_bytes(bytes(data))


def m_wetness_short(fix):
    fix.light_words = fix.light_words[:40]
    fix.rebuild_view_lines()


def m_receipt_extra_row(fix):
    fix.rows = list(fix.rows) + [(len(fix.rows), 999999, 200, 0, 1, 32, 0, 3, 99, 3)]
    receipt = issued_bytes(fix.rows)
    for play, views_in_play in fix.view_plays():
        for view in views_in_play:
            for side in ("dump", "control"):
                (fix.root / side / f"f{play}" / f"{view}.issued").write_bytes(receipt)
    fix.rebuild_view_lines()


# ---------------------------------------------------------------- tests
class GlossTest(unittest.TestCase):
    def build(self, **kwargs):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        return Fixture(temporary.name, **kwargs)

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
            self.assertEqual(view["draws"], 6)
            self.assertGreater(view["static_pixels"], 0)
            self.assertEqual(view["control_alpha_max"], 0)
            self.assertEqual(view["outside_static_alpha_max"], 0)
            self.assertTrue(view["albedo_rgb_identical"])
            self.assertEqual(view["bindings"]["records"], 6)
        self.assertEqual(fix.report["textures"]["images"], 8)
        self.assertTrue(fix.report["textures"]["source_verified_equal"])
        self.assertGreater(fix.report["totals"]["scene_changed_static_rgb"], 0)
        self.assertGreater(fix.report["totals"]["constant_positive"], 0)
        self.assertGreater(fix.report["totals"]["textured_nonzero"], 0)

    def test_valid_chunk_shapes(self):
        cases = ((2, 3, [MODE_FLAT, MODE_BUMP]), (7, 5, None), (10, 7, None),
                 (16, 9, None))
        for draws, seed, modes in cases:
            fix = self.build(seed=seed, draws=draws, modes=modes)
            self.assertEqual(fix.report["status"], "valid", fix.report["failures"])
            self.assertEqual(fix.report["views"][0]["bindings"]["records"], draws)

    def test_wetness_word_55_drives_foliage(self):
        for wetness in (0.0, 0.25, 1.0):
            fix = self.build(seed=13, wetness=wetness)
            self.assertEqual(fix.report["status"], "valid", fix.report["failures"])
            self.assertAlmostEqual(fix.report["views"][0]["wetness"], wetness,
                                   places=6)

    def test_cli_exit_zero_and_output_file(self):
        fix = self.build(seed=17)
        out = Path(fix.root) / "report.json"
        code = gloss.main(["--log", str(fix.root / "run.log"), "--dump", str(fix.dump),
                           "--control", str(fix.control), "--frames",
                           ",".join(str(play) for play in fix.plays),
                           "--pip", str(fix.pip_play), "--size", f"{W}x{H}",
                           "--output", str(out)])
        self.assertEqual(code, 0)
        report = json.loads(out.read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "valid")

    def test_cli_invalid_exit_one(self):
        fix = self.build(seed=19, mutate=m_flat_byte)
        code = gloss.main(["--log", str(fix.root / "run.log"), "--dump", str(fix.dump),
                           "--control", str(fix.control), "--frames",
                           ",".join(str(play) for play in fix.plays),
                           "--pip", str(fix.pip_play), "--size", f"{W}x{H}"])
        self.assertEqual(code, 1)

    def test_cli_bad_args_exit_two(self):
        fix = self.build(seed=23)
        base = ["--log", str(fix.root / "run.log"), "--dump", str(fix.dump),
                "--control", str(fix.control), "--size", f"{W}x{H}"]
        plays = ",".join(str(play) for play in fix.plays)
        self.assertEqual(gloss.main(base + ["--frames", "x"]), 2)
        self.assertEqual(gloss.main(base + ["--frames", plays, "--pip", "5"]), 2)
        self.assertEqual(gloss.main(base + ["--frames", "1,1"]), 2)
        self.assertEqual(gloss.main(base + ["--frames", plays, "--size", "0x4"]), 2)

    def test_tex_source_hash_mismatch(self):
        self.assert_invalid(self.build(seed=29, mutate=m_tex_source_hash),
                            "line_malformed")

    def test_tex_id_order(self):
        self.assert_invalid(self.build(seed=31, mutate=m_tex_swap_ids), "tex_id_order")

    def test_tex_error_row(self):
        self.assert_invalid(self.build(seed=37, mutate=m_tex_error), "marker_error")

    def test_tex_missing(self):
        self.assert_invalid(self.build(seed=41, mutate=m_tex_missing), "tex_missing")

    def test_tex_ready_count(self):
        self.assert_invalid(self.build(seed=43, mutate=m_tex_ready_count),
                            "tex_counts_mismatch")

    def test_tex_after_view(self):
        self.assert_invalid(self.build(seed=47, mutate=m_tex_after_view),
                            "tex_after_view")

    def test_gloss_offset(self):
        self.assert_invalid(self.build(seed=53, mutate=m_gloss_offset), "gloss_offset")

    def test_gloss_count(self):
        self.assert_invalid(self.build(seed=59, mutate=m_gloss_drop_last),
                            "gloss_count_mismatch")

    def test_gloss_five_records_rejected(self):
        self.assert_invalid(self.build(seed=61, mutate=m_gloss_five_records),
                            "line_malformed")

    def test_gloss_uppercase_rejected(self):
        self.assert_invalid(self.build(seed=67, mutate=m_gloss_uppercase),
                            "line_malformed")

    def test_gloss_orphan(self):
        self.assert_invalid(self.build(seed=71, mutate=m_gloss_orphan),
                            "row_out_of_order")

    def test_gloss_before_materials(self):
        self.assert_invalid(self.build(seed=73, mutate=m_gloss_before_materials),
                            "gloss_before_materials")

    def test_lightdata_after_gbmat(self):
        self.assert_invalid(self.build(seed=79, mutate=m_lightdata_after_gbmat),
                            "data_out_of_order")

    def test_mode_unknown(self):
        self.assert_invalid(self.build(seed=83, mutate=m_mode_unknown), "record_mode")

    def test_sentinel_used_slot_violated(self):
        self.assert_invalid(self.build(seed=89, mutate=m_sentinel_used),
                            "record_images")

    def test_sentinel_unused_slot_violated(self):
        self.assert_invalid(self.build(seed=97, mutate=m_sentinel_unused),
                            "record_images")

    def test_image_out_of_catalog(self):
        self.assert_invalid(self.build(seed=101, mutate=m_image_oob), "record_images")

    def test_scale_on_flat(self):
        self.assert_invalid(self.build(seed=103, mutate=m_scale_flat), "record_scale")

    def test_scale_zero_on_terrain(self):
        self.assert_invalid(self.build(seed=107, mutate=m_scale_terrain_zero),
                            "record_scale")

    def test_dry_on_bump(self):
        self.assert_invalid(self.build(seed=109, mutate=m_dry_bump), "record_dry_wet")

    def test_dry_out_of_range(self):
        self.assert_invalid(self.build(seed=113, mutate=m_dry_range),
                            "record_dry_wet")

    def test_control_alpha_identical_wrong(self):
        self.assert_invalid(self.build(seed=127, mutate=m_control_alpha),
                            "control_alpha_not_zero")

    def test_alpha_background_identical_wrong(self):
        fix = self.build(seed=131, mutate=m_alpha_background)
        self.assert_invalid(fix, "alpha_outside_static")
        self.assertIn("control_alpha_not_zero", fix.codes_list)

    def test_albedo_rgb_mismatch(self):
        self.assert_invalid(self.build(seed=137, mutate=m_rgb_diff),
                            "albedo_rgb_mismatch")

    def test_id_pair_mismatch(self):
        self.assert_invalid(self.build(seed=139, mutate=m_id_diff), "pair_byte_mismatch")

    def test_accum_pair_mismatch(self):
        self.assert_invalid(self.build(seed=149, mutate=m_accum_diff),
                            "pair_byte_mismatch")

    def test_flat_byte_wrong(self):
        self.assert_invalid(self.build(seed=151, mutate=m_flat_byte),
                            "flat_byte_mismatch")

    def test_foliage_byte_wrong(self):
        self.assert_invalid(self.build(seed=157, mutate=m_foliage_byte),
                            "foliage_byte_mismatch")

    def test_foliage_byte_from_wrong_wetness(self):
        self.assert_invalid(self.build(seed=163, mutate=m_foliage_wetness_wrong),
                            "foliage_byte_mismatch")

    def test_scene_unchanged(self):
        self.assert_invalid(self.build(seed=167, mutate=m_scene_same),
                            "static_scene_unchanged")

    def test_textured_all_zero(self):
        self.assert_invalid(self.build(seed=173, mutate=m_textured_zero),
                            "no_textured_gloss")

    def test_no_constant_positive(self):
        self.assert_invalid(self.build(seed=179, modes=[MODE_TERRAINFLAT, MODE_BUMP] * 3),
                            "no_positive_constant_gloss")

    def test_digest_corrupt_identical(self):
        self.assert_invalid(self.build(seed=181, mutate=m_digest_corrupt),
                            "digest_recompute_mismatch")

    def test_wetness_missing(self):
        self.assert_invalid(self.build(seed=191, mutate=m_wetness_short),
                            "wetness_missing")

    def test_receipt_extra_row(self):
        self.assert_invalid(self.build(seed=193, mutate=m_receipt_extra_row),
                            "receipt_count_mismatch")


if __name__ == "__main__":
    unittest.main()
