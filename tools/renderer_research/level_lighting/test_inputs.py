#!/usr/bin/env python3
"""Synthetic CPU-only tests for inputs.py.

Author: DeepSeek V4.1 Flash (T3 Code)

Every fixture is generated in memory and written to a temporary directory; the
repository holds no sample logs. The receipt words are built from the frozen
layout (58 + 16 * count) so a valid fixture exercises the real decoder, and each
negative case either keeps the FNV digest correct after the corruption or
corrupts structure, order, generation, camera or chunking deliberately.

Run with:
  py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_inputs.py"
"""
from __future__ import annotations

import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import inputs  # noqa: E402

U32_MAX = 0xFFFFFFFF
EMPTY_DIGEST = "cbf29ce484222325"
GEN = 1
VIEW_MATRIX = [1.0, 0.0, 0.0, 0.0,
               0.0, 1.0, 0.0, 0.0,
               0.0, 0.0, 1.0, 0.0,
               1.5, -2.0, 3.0, 1.0]
PROJECTION = [1.6, 0.0, 0.0, 0.0,
              0.0, 2.0, 0.0, 0.0,
              0.0, 0.0, 1.02, 1.0,
              0.0, 0.0, -0.02, 0.0]
BOOT_VP = [1.0, 0.0, 0.0, 0.0,
           0.0, 1.0, 0.0, 0.0,
           0.0, 0.0, 1.0, 0.0,
           0.0, 0.0, 0.0, 1.0]
UNIT_DIR = (0.0, -0.6, -0.8)
FRAMES = [1, 2]


def word(value):
    return struct.unpack("<I", struct.pack("<f", float(value)))[0]


def hexwords(words):
    return " ".join(f"{int(item):08x}" for item in words)


def vp_words(view=VIEW_MATRIX, projection=PROJECTION):
    out = []
    for i in range(4):
        for j in range(4):
            total = sum(view[4 * i + k] * projection[4 * k + j] for k in range(4))
            out.append(word(total))
    return out


VP_WORDS = vp_words()
BOOT_WORDS = [word(value) for value in BOOT_VP]


def inv_range2(rng):
    scaled = inputs.f32(0.95 * inputs.f32(rng))
    return inputs.f32(1.0 / inputs.f32(scaled * scaled))


def light(kind, shadow, rng, color=(1.0, 0.8, 0.6), specular=0.25, lod=None,
          direction=(0.0, 0.0, 0.0), cos_half=0.0, position=(1.0, -2.0, 3.5)):
    if lod is None:
        lod = 1.0 if kind == 1 else 0.75
    rows = [word(position[0]), word(position[1]), word(position[2]), word(inv_range2(rng))]
    rows += [word(direction[0]), word(direction[1]), word(direction[2]), word(cos_half)]
    rows += [word(color[0]), word(color[1]), word(color[2]), word(specular)]
    rows += [kind, shadow, word(rng), word(lod)]
    return rows


def std_lights():
    return [
        light(3, 1, 30.0, lod=0.5, direction=UNIT_DIR, cos_half=1.0),
        light(1, 0, 20.0),
        light(1, 0, 10.0),
        light(2, 0, 5.0, lod=0.75, direction=UNIT_DIR, cos_half=0.9),
    ]


def receipt(lights=None, generation=GEN, sun_active=1, rain=0.0, wetness=0.0,
            fog_density=0.001, view=VIEW_MATRIX, projection=PROJECTION):
    if lights is None:
        lights = std_lights()
    words = [generation, len(lights)]
    words += [word(value) for value in view]
    words += [word(value) for value in projection]
    words += [word(value) for value in (0.30, 0.32, 0.36, 0.0)]
    words += [word(value) for value in (0.20, 0.22, 0.26, 0.5)]
    words += [word(value) for value in (1.00, 0.95, 0.85, 0.0)]
    words += [word(value) for value in (*UNIT_DIR, 0.0)]
    words += [word(value) for value in (0.05, 0.06, 0.07, 0.0)]
    words += [word(rain), word(wetness), word(fog_density), sun_active]
    for rows in lights:
        assert len(rows) == 16
        words.extend(rows)
    return words


def groups_of(words):
    groups = {"shadowed": 0, "point": 0, "spot": 0}
    for index in range(words[1]):
        rows = words[58 + 16 * index:58 + 16 * (index + 1)]
        kind, shadow = rows[12], rows[13]
        if shadow == 1:
            groups["shadowed"] += 1
        elif kind == 1:
            groups["point"] += 1
        else:
            groups["spot"] += 1
    return groups


def digest_hex(words):
    return f"{inputs.fnv1a64_words(words):016x}"


def default_chunks(words):
    return [(offset, words[offset:offset + 16]) for offset in range(0, len(words), 16)]


def skin_line(dev, view):
    return f"LEVELSKIN {dev} {view} 0 0 {EMPTY_DIGEST} {EMPTY_DIGEST}"


def hands_line(dev):
    return (f"LEVELHANDS {dev} main 0 0 {EMPTY_DIGEST} {EMPTY_DIGEST} "
            + hexwords([0] * 16))


def build_light_lines(block, frames):
    dev = block["dev"]
    play = block["play"]
    view = block.get("view", "main")
    words = block.get("words")
    if words is None:
        words = receipt(block.get("lights"), generation=block.get("word_generation", GEN),
                        sun_active=block.get("sun_active", 1))
    lines = []
    if block.get("boot"):
        for _ in range(block.get("boot_rows", 1)):
            lines.append(f"LEVELLIGHTBOOT {dev} main")
    elif not block.get("skip_light"):
        summary = block.get("summary")
        if summary is None:
            groups = groups_of(words)
            summary = (groups["point"], groups["spot"], groups["shadowed"])
        digest = block.get("digest", digest_hex(words))
        lines.append(f"LEVELLIGHT {dev} {view} {summary[0]} {summary[1]} "
                     f"{summary[2]} {digest}")
    if block.get("light_after_boot"):
        groups = groups_of(words)
        lines.append(f"LEVELLIGHT {dev} {view} {groups['point']} {groups['spot']} "
                     f"{groups['shadowed']} {digest_hex(words)}")
    chunks = block.get("chunks", "auto")
    if chunks == "auto":
        chunks = default_chunks(words) if play in frames and not block.get("boot") else None
    if chunks:
        for offset, rows in chunks:
            lines.append(f"LEVELLIGHTDATA {dev} {view} {offset} {hexwords(rows)}")
    return lines


def render_blocks(blocks, frames=FRAMES, extra_lines=(), prefix=True):
    lines = list(extra_lines)
    for block in blocks:
        dev = block["dev"]
        play = block["play"]
        view = block.get("view", "main")
        sector = block.get("sector", -1 if play == U32_MAX else 15)
        generation = block.get("generation", GEN)
        vp = block.get("vp", BOOT_WORDS if block.get("boot") else VP_WORDS)
        lines.append(f"LEVELIVE view {dev} {play} {view} {sector} {generation} "
                     f"2560 1440 0 {EMPTY_DIGEST} {hexwords(vp)}")
        skin = [skin_line(dev, view)] if block.get("skin", True) else []
        hands = [hands_line(dev)] if view == "main" and block.get("hands", True) else []
        lighting = build_light_lines(block, frames)
        if block.get("light_before_skin"):
            lines += lighting + skin + hands
        else:
            lines += skin + hands + lighting
        if block.get("present", True):
            lines.append(f"LEVELIVE present {dev} {play} 0 {EMPTY_DIGEST} 0 - import=0")
    if prefix:
        lines = [f"[14.12.26 00:00:00.000] [1234] {line}" for line in lines]
    return "\r\n".join(lines) + "\r\n"


def standard_blocks(boot=True):
    return [
        {"dev": 29, "play": U32_MAX, "sector": -1, "boot": boot},
        {"dev": 30, "play": 0},
        {"dev": 31, "play": 1, "view": "pip", "hands": False},
        {"dev": 31, "play": 1},
        {"dev": 32, "play": 2},
    ]


def set_light_word(words, index, field, value):
    words[58 + 16 * index + field] = value


def insert_after(text, needle, line, prefix="[14.12.26 00:00:00.000] [1234] "):
    lines = text.split("\r\n")
    for index, existing in enumerate(lines):
        if needle in existing:
            lines.insert(index + 1, prefix + line)
            return "\r\n".join(lines)
    raise AssertionError(f"needle {needle!r} not in fixture")


def recolor(words, index, delta=1):
    out = list(words)
    out[58 + 16 * index + 8] = (out[58 + 16 * index + 8] + delta) & U32_MAX
    return out


class Harness(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def write(self, name, text):
        path = self.dir / name
        path.write_text(text, encoding="utf-8", newline="")
        return path

    def run_pair(self, native_blocks, control_blocks=None, frames=FRAMES, last=2,
                 native_text=None, control_text=None, extra=()):
        if control_blocks is None:
            control_blocks = native_blocks
        native = native_text if native_text is not None else render_blocks(
            native_blocks, frames=frames, extra_lines=extra)
        control = control_text if control_text is not None else render_blocks(
            control_blocks, frames=frames, extra_lines=extra)
        native_path = self.write("native.log", native)
        control_path = self.write("control.log", control)
        output = self.dir / "report.json"
        argv = ["--log", str(native_path), "--other-log", str(control_path),
                "--frames", ",".join(str(frame) for frame in frames),
                "--output", str(output)]
        if last is not None:
            argv += ["--last", str(last)]
        with contextlib.redirect_stderr(io.StringIO()):
            code = inputs.main(argv)
        report = json.loads(output.read_text(encoding="utf-8"))
        return code, report

    def assert_passes(self, *args, **kwargs):
        code, report = self.run_pair(*args, **kwargs)
        self.assertEqual(code, 0, report["failures"])
        self.assertEqual(report["status"], "valid")
        return report

    def assert_fails(self, expected, *args, **kwargs):
        code, report = self.run_pair(*args, **kwargs)
        self.assertEqual(code, 1, report)
        self.assertEqual(report["status"], "invalid")
        codes = [failure["code"] for failure in report["failures"]]
        self.assertIn(expected, codes, report["failures"])
        return report

    def corrupt_receipt(self, mutate, view_block=None, **block_overrides):
        """Standard logs whose sampled main view carries mutated, rehashed words."""
        blocks = standard_blocks()
        target = view_block if view_block is not None else blocks[3]
        words = list(receipt())
        mutate(words)
        target["words"] = words
        target.update(block_overrides)
        return blocks


# --------------------------------------------------------------------------- positive
class PositiveTests(Harness):
    def test_valid_pair_passes(self):
        report = self.assert_passes(standard_blocks())
        self.assertTrue(report["boot"]["agreement"])
        self.assertEqual(report["requirements"]["sampled_views"], 3)
        self.assertGreater(report["requirements"]["lights_total"], 0)
        self.assertEqual(report["pair"]["word_sets_compared"], 3)
        self.assertEqual(report["pair"]["word_sets_matched"], 3)
        self.assertEqual(report["pair"]["active_views"], 4)
        self.assertEqual(report["pair"]["summaries_matched"], 4)
        sample = report["samples"][0]
        self.assertEqual(sample["groups"], {"shadowed": 1, "point": 2, "spot": 1})
        self.assertEqual(sample["summary"]["point"], 2)
        self.assertEqual(sample["weather"]["fog_density"], 0.001)
        self.assertEqual(sample["key_ranges"]["all"], {"min": 5.0, "max": 30.0})
        self.assertEqual(sample["key_ranges"]["point"], {"min": 10.0, "max": 20.0})
        self.assertTrue(sample["ok"])
        self.assertTrue(sample["pair_words"])

    def test_no_boot_exception_needed_when_first_view_is_perspective(self):
        blocks = standard_blocks(boot=False)
        report = self.assert_passes(blocks)
        self.assertIsNone(report["boot"]["native"])
        self.assertIsNone(report["boot"]["control"])
        self.assertFalse(report["boot"]["agreement"])

    def test_issue_success_rows_are_ignored(self):
        extra = [
            "LEVELSKINISSUE 30 main 0 cbf29ce484222325",
            "LEVELHANDSISSUE 30 main 0 cbf29ce484222325 " + hexwords([0] * 16),
            "LEVELSKINISSUE 31 pip 90 abcdef0123456789",
        ]
        self.assert_passes(standard_blocks(), extra=extra)

    def test_negative_zero_boot_tail_is_numeric_zero(self):
        blocks = standard_blocks()
        vp = list(BOOT_WORDS)
        vp[3] = 0x80000000
        blocks[0]["vp"] = vp
        self.assert_passes(blocks)

    def test_unsampled_views_need_no_data(self):
        report = self.assert_passes(standard_blocks())
        self.assertEqual(len(report["samples"]), 3)
        self.assertEqual(report["streams"]["native"]["edge_views"], 1)


# --------------------------------------------------------------------------- boot exception
class BootTests(Harness):
    def test_boot_on_second_view_rejected(self):
        blocks = standard_blocks(boot=False)
        blocks[1]["boot"] = True
        self.assert_fails("boot_not_first", blocks)

    def test_boot_on_real_play_rejected(self):
        blocks = standard_blocks(boot=False)
        blocks[0]["play"] = 0
        blocks[0]["boot"] = True
        blocks[0]["sector"] = 15
        self.assert_fails("boot_play", blocks, last=2)

    def test_boot_with_real_sector_rejected(self):
        blocks = standard_blocks()
        blocks[0]["sector"] = 15
        self.assert_fails("boot_sector", blocks)

    def test_boot_with_perspective_vp_rejected(self):
        blocks = standard_blocks()
        blocks[0]["vp"] = VP_WORDS
        self.assert_fails("boot_vp_tail", blocks)

    def test_boot_with_data_chunks_rejected(self):
        blocks = standard_blocks()
        words = receipt()
        blocks[0]["words"] = words
        blocks[0]["chunks"] = default_chunks(words)
        self.assert_fails("data_for_boot", blocks)

    def test_boot_row_on_pip_view_rejected(self):
        blocks = standard_blocks(boot=False)
        blocks[0]["boot"] = True
        blocks[0]["view"] = "pip"
        blocks[0]["sector"] = -1
        self.assert_fails("boot_view", blocks)

    def test_boot_pip_token_is_malformed(self):
        blocks = standard_blocks()
        text = render_blocks(blocks).replace("LEVELLIGHTBOOT 29 main",
                                             "LEVELLIGHTBOOT 29 pip")
        self.assert_fails("line_malformed", None, native_text=text,
                          control_text=text, last=2)

    def test_boot_and_light_on_one_view_rejected(self):
        blocks = standard_blocks()
        blocks[0]["light_after_boot"] = True
        self.assert_fails("boot_and_light", blocks)

    def test_duplicate_boot_rejected(self):
        blocks = standard_blocks()
        blocks[0]["boot_rows"] = 2
        self.assert_fails("light_duplicate", blocks)

    def test_boot_only_on_one_side_rejected(self):
        control = standard_blocks(boot=False)
        blocks = standard_blocks()
        self.assert_fails("boot_agreement", blocks, control_blocks=control)

    def test_boot_error_row_rejected(self):
        self.assert_fails("marker_error", standard_blocks(),
                          extra=["LEVELLIGHTBOOT error token"])


# --------------------------------------------------------------------------- summaries
class SummaryTests(Harness):
    def test_missing_summary_rejected(self):
        blocks = standard_blocks()
        blocks[2]["skip_light"] = True
        self.assert_fails("light_missing", blocks)

    def test_duplicate_summary_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        blocks.append({"dev": 33, "play": 3, "skip_light": False})
        text = render_blocks(blocks)
        # Duplicate the sampled main summary of dev 32 as a second row.
        row = ("LEVELLIGHT 32 main 2 1 1 "
               f"{digest_hex(receipt())}")
        text = text.replace(row, row + "\r\n[14.12.26 00:00:00.000] [1234] " + row, 1)
        self.assert_fails("light_duplicate", None, native_text=text, control_text=text,
                          last=3)

    def test_summary_before_skin_rejected(self):
        blocks = standard_blocks()
        blocks[3]["light_before_skin"] = True
        self.assert_fails("row_out_of_order", blocks)

    def test_wrong_group_counts_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None, summary=(3, 1, 1))
        self.assert_fails("group_count_mismatch", blocks)

    def test_wrong_digest_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None, digest=EMPTY_DIGEST)
        self.assert_fails("digest_mismatch", blocks)

    def test_light_error_row_rejected(self):
        self.assert_fails("marker_error", standard_blocks(),
                          extra=["LEVELLIGHT error digest"])

    def test_malformed_summary_rejected(self):
        blocks = standard_blocks(boot=False)
        text = render_blocks(blocks)
        text = insert_after(text, "LEVELIVE view 30 0 main", "LEVELLIGHT 30 main 1 2")
        self.assert_fails("line_malformed", None, native_text=text,
                          control_text=text, last=2)

    def test_summary_key_mismatch_rejected(self):
        blocks = standard_blocks(boot=False)
        text = render_blocks(blocks)
        text = insert_after(text, "LEVELIVE view 30 0 main",
                            "LEVELLIGHT 31 main 0 0 0 cbf29ce484222325")
        self.assert_fails("summary_key_mismatch", None, native_text=text,
                          control_text=text, last=2)


# --------------------------------------------------------------------------- stream rules
class StreamTests(Harness):
    def test_nonunit_direction_rehashed_rejected(self):
        def mutate(words):
            set_light_word(words, 3, 4, word(2.0))
        blocks = self.corrupt_receipt(mutate)
        report = self.assert_fails("stream_invalid", blocks)
        self.assertTrue(any("light_direction_not_unit" in failure["detail"]
                            for failure in report["failures"]))

    def test_group_order_rehashed_rejected(self):
        def mutate(words):
            words[58:122] = words[74:90] + words[58:74] + words[90:122]
        blocks = self.corrupt_receipt(mutate)
        report = self.assert_fails("stream_invalid", blocks)
        self.assertTrue(any("light_groups_out_of_order" in failure["detail"]
                            for failure in report["failures"]))

    def test_range_increase_rehashed_rejected(self):
        def mutate(words):
            words[74:90], words[90:106] = words[90:106], words[74:90]
        blocks = self.corrupt_receipt(mutate)
        report = self.assert_fails("stream_invalid", blocks)
        self.assertTrue(any("light_range_increases_in_group" in failure["detail"]
                            for failure in report["failures"]))

    def test_inv_range2_rehashed_rejected(self):
        def mutate(words):
            set_light_word(words, 1, 3, word(inputs.f32(0.01)))
        blocks = self.corrupt_receipt(mutate)
        report = self.assert_fails("stream_invalid", blocks)
        self.assertTrue(any("inv_range2_formula_mismatch" in failure["detail"]
                            for failure in report["failures"]))

    def test_stale_generation_rehashed_rejected(self):
        blocks = standard_blocks()
        words = list(receipt(generation=2))
        blocks[3]["words"] = words
        self.assert_fails("generation_mismatch", blocks)

    def test_camera_mismatch_rejected(self):
        blocks = standard_blocks()
        rotated = [0.978, 0.0, -0.208, 0.0,
                   0.0, 1.0, 0.0, 0.0,
                   0.208, 0.0, 0.978, 0.0,
                   1.5, -2.0, 3.0, 1.0]
        blocks[3]["vp"] = vp_words(rotated, PROJECTION)
        self.assert_fails("view_projection_mismatch", blocks)

    def test_transposed_project_side_rejected(self):
        # The stream carries view and projection swapped relative to the VP
        # product; the product check must reject it even though the digest and
        # counts stay consistent.
        blocks = standard_blocks()
        words = list(receipt(view=PROJECTION, projection=VIEW_MATRIX))
        summary = groups_of(words)
        blocks[3]["words"] = words
        self.assert_fails("stream_invalid", blocks)

    def test_sun_direction_not_unit_rejected(self):
        def mutate(words):
            words[46:50] = [word(0.0), word(-2.0), word(0.0), word(0.0)]
        blocks = self.corrupt_receipt(mutate)
        report = self.assert_fails("stream_invalid", blocks)
        self.assertTrue(any("sun_direction_not_unit" in failure["detail"]
                            for failure in report["failures"]))

    def test_point_lod_not_one_rejected(self):
        def mutate(words):
            set_light_word(words, 1, 15, word(0.5))
        blocks = self.corrupt_receipt(mutate)
        report = self.assert_fails("stream_invalid", blocks)
        self.assertTrue(any("point_lod_not_one" in failure["detail"]
                            for failure in report["failures"]))

    def test_wrong_view_tail_rejected(self):
        def mutate(words):
            words[2 + 15] = word(2.0)
        blocks = self.corrupt_receipt(mutate)
        report = self.assert_fails("stream_invalid", blocks)
        self.assertTrue(any("view_not_affine" in failure["detail"]
                            for failure in report["failures"]))

    def test_oversized_count_rejected_before_allocation(self):
        blocks = standard_blocks()
        words = receipt()[:58]
        words[1] = 5000
        blocks[3]["words"] = words
        blocks[3]["summary"] = (2, 1, 1)
        blocks[3]["digest"] = digest_hex(words)
        blocks[3]["chunks"] = [(0, words[0:16]), (16, words[16:32])]
        report = self.assert_fails("light_count_exceeds_limit", blocks)
        self.assertNotIn((1, "main"),
                         [(sample["play"], sample["view"]) for sample in report["samples"]])


# --------------------------------------------------------------------------- chunks
class ChunkTests(Harness):
    def test_missing_last_chunk_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        blocks[3]["chunks"] = default_chunks(words)[:-1]
        self.assert_fails("data_total_mismatch", blocks)

    def test_missing_all_chunks_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        blocks[3]["chunks"] = []
        self.assert_fails("data_missing", blocks)

    def test_chunks_on_unsampled_view_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = receipt()
        blocks[1]["chunks"] = default_chunks(words)
        self.assert_fails("data_unexpected", blocks)

    def test_wrong_offset_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        chunks = default_chunks(words)
        chunks[1] = (32, chunks[1][1])
        blocks[3]["chunks"] = chunks
        self.assert_fails("data_offset", blocks)

    def test_duplicate_chunk_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        chunks = default_chunks(words)
        chunks.insert(1, chunks[0])
        blocks[3]["chunks"] = chunks
        self.assert_fails("data_offset", blocks)

    def test_short_mid_chunk_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        chunks = default_chunks(words)
        chunks[0] = (0, words[0:15])
        chunks[1] = (15, words[15:31])
        blocks[3]["chunks"] = chunks
        self.assert_fails("data_short_not_last", blocks)

    def test_trailing_chunk_after_short_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        chunks = default_chunks(words)
        chunks.append((len(words), words[0:4]))
        blocks[3]["chunks"] = chunks
        self.assert_fails("data_short_not_last", blocks)

    def test_chunk_key_mismatch_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        blocks[3]["chunks"] = [(offset, rows) for offset, rows in
                               default_chunks(words)[:1]]
        text = render_blocks(blocks).replace(
            f"LEVELLIGHTDATA 32 main 16", "LEVELLIGHTDATA 99 main 16")
        self.assert_fails("data_key_mismatch", None, native_text=text,
                          control_text=text, last=2)

    def test_seventeen_word_chunk_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        blocks[3]["chunks"] = [(0, words[0:17])]
        self.assert_fails("line_malformed", blocks)

    def test_chunk_before_summary_rejected(self):
        blocks = self.corrupt_receipt(lambda words: None)
        words = blocks[3]["words"]
        blocks[3]["light_before_skin"] = True
        text = render_blocks(blocks)
        row = next(line for line in text.split("\r\n") if "LEVELLIGHT 32 main" in line)
        data = next(line for line in text.split("\r\n")
                    if "LEVELLIGHTDATA 32 main 0" in line)
        text = text.replace(row + "\r\n" + data, data + "\r\n" + row, 1)
        self.assert_fails("data_before_summary", None, native_text=text,
                          control_text=text, last=2)


# --------------------------------------------------------------------------- pair
class PairTests(Harness):
    def test_rehashed_word_difference_between_runs_rejected(self):
        native = standard_blocks()
        control = standard_blocks()
        control[3]["words"] = recolor(receipt(), 1)
        report = self.assert_fails("pair_words_mismatch", native, control_blocks=control)
        self.assertTrue(all(sample["ok"] for sample in report["samples"]))

    def test_unsampled_summary_difference_between_runs_rejected(self):
        native = standard_blocks()
        control = standard_blocks()
        control[1]["digest"] = "0123456789abcdef"
        self.assert_fails("pair_summary_mismatch", native, control_blocks=control)

    def test_view_sequence_difference_rejected(self):
        native = standard_blocks()
        control = [block for block in standard_blocks() if block.get("view") != "pip"]
        self.assert_fails("pair_view_sequence", native, control_blocks=control)

    def test_main_play_gap_rejected(self):
        self.assert_fails("main_play_gap", standard_blocks(), last=3)

    def test_main_play_reorder_rejected(self):
        blocks = standard_blocks()
        blocks[4]["play"] = 1
        self.assert_fails("view_order", blocks)

    def test_trailing_pip_without_main_rejected(self):
        blocks = standard_blocks()[:3]
        self.assert_fails("view_order", blocks, last=None)


# --------------------------------------------------------------------------- requirements
class RequirementTests(Harness):
    def test_no_local_lights_rejected(self):
        blocks = [{"dev": 29, "play": U32_MAX, "sector": -1, "boot": True},
                  {"dev": 30, "play": 0, "lights": []},
                  {"dev": 31, "play": 1, "view": "pip", "lights": [], "hands": False},
                  {"dev": 31, "play": 1, "lights": []},
                  {"dev": 32, "play": 2, "lights": []}]
        self.assert_fails("no_local_lights", blocks)

    def test_no_active_sun_rejected(self):
        blocks = standard_blocks()
        for block in blocks:
            if not block.get("boot"):
                block["sun_active"] = 0
        self.assert_fails("no_active_sun", blocks)

    def test_zero_light_view_receipt_is_valid(self):
        blocks = standard_blocks()
        blocks[4]["lights"] = []
        report = self.assert_passes(blocks)
        self.assertEqual([sample["lights"] for sample in report["samples"]], [4, 4, 0])

    def test_issue_error_rows_rejected(self):
        self.assert_fails("marker_error", standard_blocks(),
                          extra=["LEVELHANDSISSUE error missing_main"])


# --------------------------------------------------------------------------- usage
class UsageTests(Harness):
    def run_argv(self, argv):
        with contextlib.redirect_stderr(io.StringIO()):
            return inputs.main(argv)

    def test_bad_frames_exit_two(self):
        log = self.write("a.log", render_blocks(standard_blocks()))
        for frames in ("", "1,1", "1,x", "4294967295", "1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17"):
            code = self.run_argv(["--log", str(log), "--other-log", str(log),
                                  "--frames", frames])
            self.assertEqual(code, 2, frames)

    def test_bad_last_exit_two(self):
        log = self.write("a.log", render_blocks(standard_blocks()))
        for last in ("-1", "x", "4294967295"):
            code = self.run_argv(["--log", str(log), "--other-log", str(log),
                                  "--frames", "1,2", "--last", last])
            self.assertEqual(code, 2, last)

    def test_missing_other_log_exit_two(self):
        log = self.write("a.log", render_blocks(standard_blocks()))
        with self.assertRaises(SystemExit) as caught:
            with contextlib.redirect_stderr(io.StringIO()):
                inputs.main(["--log", str(log), "--frames", "1,2"])
        self.assertEqual(caught.exception.code, 2)

    def test_missing_log_is_a_failure(self):
        log = self.write("a.log", render_blocks(standard_blocks()))
        output = self.dir / "report.json"
        code = self.run_argv(["--log", str(self.dir / "absent.log"), "--other-log",
                              str(log), "--frames", "1,2", "--output", str(output)])
        self.assertEqual(code, 1)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertIn("log_unreadable", [failure["code"] for failure in report["failures"]])


if __name__ == "__main__":
    unittest.main()