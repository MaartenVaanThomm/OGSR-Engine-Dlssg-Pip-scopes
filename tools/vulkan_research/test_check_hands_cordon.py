"""Synthetic unit tests for check_hands_cordon.py (N6.3 hands Cordon pairs).

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code), December 2026; completed and verified by Gemini 4 Hydrogen Medium. CPU only.

Prior credits, preserved: the N6.2 fixture style and receipt row builders
follow test_check_skin_cordon.py by MiMo-V2.6-Pro. Focused synthetic
positives and negative regressions for the new N6.3 gates only - hands
marker grammar and marker order, the level_hands.h HUD projection rules
against CORDONVP, the main.hands receipt reconciliation, arm slot and pair
lifetimes, the hands-first id decode with no aliasing into the older
rigid/skin/static ranges, hands history continuity and the run coverage
gates - plus the minimal helper keyword extensions (load_capture hands=,
check_run_skin/check_skin_samples hands=) and the unchanged stock
level_action verifier integration. The N6.2 and older test suites are
preserved unchanged and must keep passing alongside this file. All fixtures
are generated in memory or in disposable temp dirs; no captured data.

Usage:

    py -3.11 -B -m unittest test_check_hands_cordon -v
"""

import contextlib
import csv
import io
import json
import re
import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np

import check_hands_cordon as hands
import check_skin_cordon as skin
import check_surface_cordon as surface


# ---------------------------------------------------------------------------
# Fixture builders (synthetic hands rows, markers, projections, captures).
# ---------------------------------------------------------------------------

def _f32_bits(value):
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _hex8(value):
    return "%08x" % _f32_bits(value)


def _matrix_bits(tx=0.0):
    """Row-major affine matrix bits: identity rotation, translation tx,
    [3,7,11,15] = 0,0,0,1 as required by the frozen level_skin grammar."""
    m = [0] * 16
    m[0] = m[5] = m[10] = m[15] = 0x3F800000
    m[12] = _f32_bits(tx)
    return m


def _palette_bits(bone_count, seed=0.0):
    """bone_count*12 finite palette words with distinct numeric values."""
    out = []
    for b in range(bone_count):
        for r in range(12):
            out.append(_f32_bits(seed + float(b * 12 + r + 1)))
    return out


def _hands_draw(idx, *, obj=1, lifetime=3, model=0x123456789ABCDEF0, child=1,
                mesh=0x0FEDCBA987654321, first=0, count=3, vertices=3,
                influences=2, bone_count=2, history=0, generation=1,
                world=None, previous=None, palette=None, prev_palette=None):
    """One synthetic .hands draw row in the frozen level_skin::receipt
    framing: 47 + 24*boneCount words."""
    world = _matrix_bits(float(idx)) if world is None else list(world)
    previous = list(world) if previous is None else list(previous)
    palette = _palette_bits(bone_count) if palette is None else list(palette)
    prev_palette = (list(palette) if prev_palette is None
                    else list(prev_palette))
    assert len(palette) == bone_count * 12 == len(prev_palette)
    return (idx, obj, lifetime, model & 0xFFFFFFFF, model >> 32, child,
            mesh & 0xFFFFFFFF, mesh >> 32, first, count, vertices, influences,
            bone_count, history, generation) + tuple(world) + tuple(previous) \
        + tuple(palette) + tuple(prev_palette)


_skin_draw = _hands_draw  # identical frozen row layout


def _pack(rows):
    return b"".join(struct.pack(f"<{len(row)}I", *row) for row in rows)


def _proj_words():
    """16 valid handsProjection words: perspective axis (1,0,0) unit length,
    origin row [12,13,15] numeric zero, word [14] = -0.005, distinct from
    any world VP."""
    m = [0.0] * 16
    m[0] = m[5] = m[10] = 1.0
    m[3] = 1.0  # axis x; words [7] [11] stay 0 -> unit length 1
    m[14] = -0.005
    return tuple(_hex8(v) for v in m)


def _world_vp_words():
    """16 CORDONVP world viewProjection words (identity-like, never equal to
    the HUD projection)."""
    m = [0.0] * 16
    m[0] = m[5] = m[10] = m[15] = 1.0
    return tuple(_hex8(v) for v in m)


def _hands_marker(dev, rows, proj=_proj_words()):
    return dict(dev=dev, selected=len(rows),
                history=sum(1 for r in rows if r[13] == 1),
                digest=skin.fnv_words(rows),
                key_digest=skin.skin_key_hash(rows),
                proj=tuple(proj))


def _hands_line(dev, rows, proj=_proj_words()):
    m = _hands_marker(dev, rows, proj)
    return (f"LEVELHANDS {dev} main {m['selected']} {m['history']} "
            f"{m['digest']} {m['key_digest']} {' '.join(m['proj'])}")


def _hands_issue_line(dev, rows, proj=_proj_words(), count=None, key16=None):
    m = _hands_marker(dev, rows, proj)
    count = m["selected"] if count is None else count
    key16 = m["key_digest"] if key16 is None else key16
    return f"LEVELHANDSISSUE {dev} main {count} {key16} {' '.join(proj)}"


def _skin_line(dev, rows):
    return (f"LEVELSKIN {dev} main {len(rows)} "
            f"{sum(1 for r in rows if r[13] == 1)} "
            f"{skin.fnv_words(rows)} {skin.skin_key_hash(rows)}")


def _skin_stub_rows(dev):
    """One valid skin stub draw per dev for the accepted-view order check."""
    return [_skin_draw(0, obj=7, lifetime=9,
                       world=_matrix_bits(float(dev % 7)))]


def _marker_log(devs, hands_rows, proj=_proj_words(), *, control=False,
                issue_kwargs=None, prefix=""):
    """One game.log fragment: per dev a LEVELSKIN row directly followed by
    its LEVELHANDS row (the required accepted-view marker order), plus
    LEVELHANDSISSUE rows after the pair when control=True."""
    issue_kwargs = issue_kwargs or {}
    lines = []
    for k, dev in enumerate(devs):
        rows = hands_rows[k]
        lines.append(_skin_line(dev, _skin_stub_rows(dev)))
        lines.append(_hands_line(dev, rows, proj))
        if control:
            lines.append(_hands_issue_line(dev, rows, proj,
                                           **issue_kwargs.get(k, {})))
    return "".join(f"{prefix}{line}\n" for line in lines)


def _vp_rows(devs, words=None):
    words = _world_vp_words() if words is None else words
    return [dict(dev=dev, words=tuple(words)) for dev in devs]


def _write_hands_capture(cap, draw_rows, id_values, *, width=4, height=4,
                         trees=0, skin_rows=(), rigid_rows=(), hands_depth=0.01,
                         alpha=255):
    """One synthetic sampled capture with all eight files. Hands-flagged id
    pixels get rmNear depth by default; other foreground pixels 0.5."""
    cap.mkdir(parents=True, exist_ok=True)
    (cap / "main.issued").write_bytes(b"0 0 0 0 0 32 0 100 0 30\n")
    n = width * height
    id_arr = np.zeros(n, dtype="<u4")
    for pos, val in enumerate(id_values):
        id_arr[pos] = val
    depth = np.ones(n, dtype="<f4")
    fg = id_arr != 0
    depth[fg] = 0.5
    depth[id_arr >= hands.HANDS_ID_FLAG] = hands_depth
    color = np.zeros((n, 4), dtype=np.uint8)
    color[:, 3] = alpha
    color[fg, :3] = (10, 20, 30)
    (cap / "main.id.raw").write_bytes(id_arr.tobytes())
    (cap / "main.depth.raw").write_bytes(depth.tobytes())
    (cap / "main.color.raw").write_bytes(color.tobytes())
    (cap / "main.trees").write_bytes(struct.pack("<I", trees)
                                     + b"\xff\xff\xff\xff" * trees)
    (cap / "main.rigid").write_bytes(_pack(rigid_rows))
    (cap / "main.skin").write_bytes(_pack(skin_rows))
    (cap / "main.hands").write_bytes(_pack(draw_rows))


def _hands_marker_list(n_frames, frames):
    """Marker rows indexed by play for check_run_hands."""
    rows = [dict(dev=0, selected=0, history=0,
                 digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64,
                 proj=_proj_words()) for _ in range(n_frames)]
    for f in frames:
        rows[f["play"]] = _hands_marker(f["dev"], f["draws"], f.get("proj",
                                                                    _proj_words()))
    return rows


def _build_hands_pair(root, frames, width=4, height=4):
    """Write both run folders for the given sampled frames and return
    (r4, vk, hands_rows) with marker rows indexed by play. frames: dicts
    with play, dev, draws (47+24*boneCount-word rows) and ids (pixel
    values)."""
    n_frames = max(f["play"] for f in frames) + 1
    marker_rows = _hands_marker_list(n_frames, frames)
    for f in frames:
        for tag in ("r4", "vk"):
            _write_hands_capture(root / tag / "world" / f"f{f['play']}",
                                 f["draws"], f.get("ids", ()),
                                 skin_rows=f.get("skin_rows", ()),
                                 rigid_rows=f.get("rigid_rows", ()),
                                 width=width, height=height)
    return (root / "r4", root / "vk", marker_rows)


def _base_hands_frames():
    """Two dev-adjacent sampled frames, both arm slots, persistent keys with
    history=1 reusing the previous world and palette bit-for-bit, palette
    motion visible in both slots."""
    w_a = [_matrix_bits(1.0), _matrix_bits(2.0)]
    w_b = [_matrix_bits(3.0), _matrix_bits(4.0)]
    pal_a = [_palette_bits(2, 0.0), _palette_bits(2, 1.0)]
    pal_b = [_palette_bits(2, 10.0), _palette_bits(2, 11.0)]
    rows_a = [_hands_draw(0, obj=1, lifetime=5, world=w_a[0],
                          palette=pal_a[0]),
              _hands_draw(1, obj=2, lifetime=5, world=w_a[1],
                          palette=pal_a[1])]
    rows_b = [_hands_draw(0, obj=1, lifetime=5, world=w_b[0], previous=w_a[0],
                          palette=pal_b[0], prev_palette=pal_a[0], history=1),
              _hands_draw(1, obj=2, lifetime=5, world=w_b[1], previous=w_a[1],
                          palette=pal_b[1], prev_palette=pal_a[1], history=1)]
    return [
        dict(play=1, dev=100, draws=rows_a,
             ids=(hands.HANDS_ID_FLAG | 0, hands.HANDS_ID_FLAG | 1, 1)),
        dict(play=2, dev=101, draws=rows_b,
             ids=(hands.HANDS_ID_FLAG | 0, hands.HANDS_ID_FLAG | 1)),
    ]


class _PairMixin(unittest.TestCase):
    def _pair(self, frames, width=4, height=4):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        return _build_hands_pair(root, frames, width=width, height=height)


# ---------------------------------------------------------------------------
# Constants and hash reuse.
# ---------------------------------------------------------------------------

class TestHandsConstantsAndHash(_PairMixin):
    def test_namespace_and_sample_constants(self):
        self.assertEqual(hands.HANDS_ID_FLAG, 0xE0000000)
        self.assertEqual(hands.HANDS_ID_MASK, 0x1FFFFFFF)
        self.assertEqual(hands.HANDS_SLOTS, (1, 2))
        self.assertEqual(hands.HANDS_SAMPLES,
                         (80, 250, 251, 439, 440, 441, 489, 490,
                          710, 712, 759, 760, 800, 1769, 2125, 2500))
        self.assertEqual(hands.FRAME_COUNT, 2551)
        self.assertEqual(hands.FLASH_FRAMES, 10)
        self.assertEqual(hands.COMPLETED_FRAMES, 2561)
        self.assertEqual(len(hands.CAPTURE_NAMES), 8)
        self.assertEqual(hands.CAPTURE_NAMES[-1], "main.hands")
        self.assertEqual(hands.CAPTURE_NAMES[:-1], skin.CAPTURE_NAMES)

    def test_receipt_row_word_count_is_47_plus_24_per_bone(self):
        for bones in (1, 2, 128):
            row = _hands_draw(0, bone_count=bones)
            self.assertEqual(len(row), 47 + 24 * bones)

    def test_digest_and_key_reuse_the_frozen_skin_hashes(self):
        rows = [r for r in _base_hands_frames()[0]["draws"]]
        self.assertEqual(hands.fnv_words(rows), skin.fnv_words(rows))
        self.assertEqual(skin.skin_key_hash(rows), skin.skin_key_hash(rows))
        self.assertEqual(hands.EMPTY_FNV64, skin.EMPTY_FNV64)


# ---------------------------------------------------------------------------
# HUD projection vs CORDONVP (level_hands.h detail::validProjection).
# ---------------------------------------------------------------------------

class TestHandsProjection(unittest.TestCase):
    def _mutate(self, words, index, value):
        out = list(words)
        out[index] = _hex8(value) if isinstance(value, float) else value
        return tuple(out)

    def test_valid_projection_has_no_problems(self):
        self.assertEqual(
            hands.hands_projection_problems(_proj_words(), _world_vp_words()), [])

    def test_signed_zero_origin_words_are_accepted(self):
        words = list(_proj_words())
        words[12] = _hex8(-0.0)
        words[13] = _hex8(-0.0)
        words[15] = _hex8(-0.0)
        self.assertEqual(
            hands.hands_projection_problems(tuple(words), _world_vp_words()), [])

    def test_nonfinite_word_rejects(self):
        for bad in ("7fc00000", "7f800000", "ff800000"):
            words = self._mutate(_proj_words(), 5, bad)
            with self.subTest(bad=bad):
                self.assertEqual(hands.hands_projection_problems(
                    words, _world_vp_words()),
                    ["hands_projection_non_finite"])

    def test_origin_words_must_be_numeric_zero(self):
        for index in (12, 13, 15):
            words = self._mutate(_proj_words(), index, 1e-30)
            with self.subTest(index=index):
                self.assertEqual(hands.hands_projection_problems(
                    words, _world_vp_words()),
                    ["hands_projection_zero_words"])

    def test_depth_word_sign_and_range(self):
        for value, name in ((0.005, "hands_projection_depth_sign"),
                            (-0.0, "hands_projection_depth_sign"),
                            (0.0, "hands_projection_depth_sign"),
                            (-0.006, "hands_projection_depth_range"),
                            (-0.004, "hands_projection_depth_range"),
                            (-0.00502, "hands_projection_depth_range")):
            words = self._mutate(_proj_words(), 14, value)
            with self.subTest(value=value):
                self.assertEqual(hands.hands_projection_problems(
                    words, _world_vp_words()), [name])
        for value in (-0.005, -0.0049900004, -0.00501):
            words = self._mutate(_proj_words(), 14, value)
            with self.subTest(value=value):
                self.assertEqual(hands.hands_projection_problems(
                    words, _world_vp_words()), [])
        # Float32(-0.00499) rounds to -0.0049899998..., whose abs is < 0.00499.
        self.assertEqual(hands.hands_projection_problems(
            self._mutate(_proj_words(), 14, -0.00499), _world_vp_words()),
            ["hands_projection_depth_range"])

    def test_axis_zero_and_length(self):
        zero = _proj_words()
        for index in (3, 7, 11):
            zero = self._mutate(zero, index, 0.0)
        self.assertEqual(hands.hands_projection_problems(
            zero, _world_vp_words()), ["hands_projection_axis_zero"])
        words = self._mutate(_proj_words(), 3, 2.0)
        self.assertEqual(hands.hands_projection_problems(
            words, _world_vp_words()), ["hands_projection_axis_length"])

    def test_projection_must_not_be_the_world_vp(self):
        words = _proj_words()
        self.assertEqual(hands.hands_projection_problems(words, words),
                         ["hands_projection_is_world_vp"])

    def test_malformed_word_count_rejects(self):
        self.assertEqual(hands.hands_projection_problems(
            _proj_words()[:15], _world_vp_words()),
            ["malformed_projection_words"])


# ---------------------------------------------------------------------------
# Marker streams, marker order and the R4 ISSUE equality.
# ---------------------------------------------------------------------------

class TestHandsMarkers(unittest.TestCase):
    def test_positive_stream_and_order(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        log = _marker_log(devs, rows, control=True)
        got, issues = hands.hands_marker_rows(log, "r4", devs, control=True)
        self.assertEqual(got, [_hands_marker(d, r) for d, r in zip(devs, rows)])
        self.assertEqual(len(issues), 2)
        self.assertEqual(issues[0]["count"], 2)
        self.assertEqual(issues[0]["proj"], _proj_words())

    def test_non_control_log_rejects_issue_rows(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        log = _marker_log(devs, rows, control=True)
        with self.assertRaisesRegex(
                ValueError, "LEVELHANDSISSUE rows in non-control log"):
            hands.hands_marker_rows(log, "vk", devs, control=False)

    def test_control_requires_every_issue_row(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        log = _marker_log(devs, rows, control=False)
        with self.assertRaisesRegex(ValueError,
                                    "LEVELHANDSISSUE stream length 0"):
            hands.hands_marker_rows(log, "r4", devs, control=True)

    def test_malformed_rows_reject(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        good = _hands_line(devs[0], rows[0])
        variants = (
            good.replace(" main ", " pip ", 1),
            good.replace("LEVELHANDS ", "LEVELHANDS 0", 1),
            good.replace("LEVELHANDS ", "LEVELHANDS 00", 1),
            good.rsplit(" ", 1)[0],  # 15 projection words
            good + " 00000000",  # 17 projection words
            good.replace(_proj_words()[0], _proj_words()[0].upper(), 1),
            good.replace(_proj_words()[0], "xyz", 1),
            good + " trailing",
        )
        for line in variants:
            log = _skin_line(devs[0], _skin_stub_rows(devs[0])) + "\n" + line + "\n"
            with self.subTest(line=line):
                with self.assertRaises(ValueError):
                    hands.hands_marker_rows(log, "r4", devs[:1], control=False)

    def test_error_lines_reject(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        for line in ("LEVELHANDS error backend_rejected_main",
                     "LEVELHANDS error",
                     "LEVELHANDSISSUE error 3 main leaf_open",
                     "LEVELSKIN error x"):
            log = (_skin_line(devs[0], _skin_stub_rows(devs[0])) + "\n"
                   + line + "\n")
            with self.subTest(line=line):
                with self.assertRaisesRegex(ValueError, "explicit"):
                    hands.hands_marker_rows(log, "r4", devs[:1], control=False)
        with self.assertRaisesRegex(ValueError, "LEVELIVE error"):
            hands.hands_marker_rows("LEVELIVE error boom\n", "r4", devs[:1],
                                    control=False)

    def test_hands_must_directly_follow_its_skin_row(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        s0 = _skin_line(devs[0], _skin_stub_rows(devs[0]))
        s1 = _skin_line(devs[1], _skin_stub_rows(devs[1]))
        h0 = _hands_line(devs[0], rows[0])
        h1 = _hands_line(devs[1], rows[1])
        for name, body in (
                ("hands_before_skin", f"{h0}\n{s0}\n{s1}\n{h1}\n"),
                ("two_skins_then_two_hands", f"{s0}\n{s1}\n{h0}\n{h1}\n"),
                ("swapped_hands", f"{s0}\n{h1}\n{s1}\n{h0}\n")):
            with self.subTest(name=name):
                with self.assertRaisesRegex(
                        ValueError, "directly follow their LEVELSKIN"):
                    hands.hands_marker_rows(body, "r4", devs, control=False)

    def test_stream_length_and_dev_order(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        log = _marker_log(devs[:1], rows[:1])
        with self.assertRaisesRegex(ValueError, "LEVELHANDS stream length 1"):
            hands.hands_marker_rows(log, "r4", devs, control=False)
        swapped = _marker_log(devs, rows).replace(
            f"LEVELHANDS {devs[0]}", "LEVELHANDS 999", 1)
        with self.assertRaisesRegex(ValueError, "LEVELHANDS dev/order mismatch"):
            hands.hands_marker_rows(swapped, "r4", devs, control=False)

    def test_marker_frame_invariants(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        vps = _vp_rows(devs)
        skins = [dict(dev=d) for d in devs]
        log = _marker_log(devs, rows, control=True)
        got, issues = hands.hands_marker_rows(log, "r4", devs, control=True)
        hands.check_hands_marker_frames(got, issues, skins, vps, "r4")
        zero = [dict(dev=devs[0], selected=0, history=0,
                     digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64,
                     proj=_proj_words()),
                dict(dev=devs[1], selected=4097, history=0,
                     digest="0" * 16, key_digest="0" * 16,
                     proj=_proj_words())]
        with self.assertRaisesRegex(ValueError,
                                    "levelhands_selected_exceeds_limit"):
            hands.check_hands_marker_frames(zero, [], skins, vps, "r4")
        big_history = [dict(zero[0], selected=1, history=2)]
        with self.assertRaisesRegex(ValueError,
                                    "levelhands_history_exceeds_selected"):
            hands.check_hands_marker_frames(big_history, [], skins[:1], vps[:1],
                                            "r4")
        nonzero_empty = [dict(dev=devs[0], selected=0, history=0,
                              digest="0" * 16, key_digest=skin.EMPTY_FNV64,
                              proj=_proj_words())]
        with self.assertRaisesRegex(ValueError,
                                    "levelhands_zero_selected_digest"):
            hands.check_hands_marker_frames(nonzero_empty, [], skins[:1],
                                            vps[:1], "r4")

    def test_marker_projection_validated_against_cordonvp(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        bad_proj = _proj_words()[:14] + (_hex8(0.005),) + _proj_words()[15:]
        log = _marker_log(devs, rows, proj=bad_proj)
        got, _ = hands.hands_marker_rows(log, "r4", devs, control=False)
        with self.assertRaisesRegex(ValueError, "levelhands_projection:.*"
                                                "hands_projection_depth_sign"):
            hands.check_hands_marker_frames(got, [], [dict(dev=d) for d in devs],
                                            _vp_rows(devs), "r4")

    def test_issue_rows_must_equal_the_producer_row_exactly(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        cases = (
            (dict(count=1), "levelhandsissue_count_mismatch"),
            (dict(key16="0" * 16), "levelhandsissue_key_digest_mismatch"),
        )
        for override, name in cases:
            log = _marker_log(devs, rows, control=True,
                              issue_kwargs={0: override})
            got, issues = hands.hands_marker_rows(log, "r4", devs,
                                                  control=True)
            with self.subTest(name=name):
                with self.assertRaisesRegex(ValueError, name):
                    hands.check_hands_marker_frames(
                        got, issues, [dict(dev=d) for d in devs],
                        _vp_rows(devs), "r4")
        other_proj = tuple(_hex8(float(i)) for i in range(16))
        log = _marker_log(devs, rows, control=True)
        got, issues = hands.hands_marker_rows(log, "r4", devs, control=True)
        issues[0]["proj"] = other_proj
        with self.assertRaisesRegex(ValueError,
                                    "levelhandsissue_projection_mismatch"):
            hands.check_hands_marker_frames(
                got, issues, [dict(dev=d) for d in devs], _vp_rows(devs), "r4")

    def test_pair_comparison_is_exact(self):
        frames = _base_hands_frames()
        devs = [f["dev"] for f in frames]
        rows = [f["draws"] for f in frames]
        a, _ = hands.hands_marker_rows(_marker_log(devs, rows), "r4", devs)
        b, _ = hands.hands_marker_rows(_marker_log(devs, rows), "vk", devs)
        hands.compare_hands_markers(a, b)
        changed = [dict(b[0], selected=b[0]["selected"] + 1), b[1]]
        with self.assertRaisesRegex(ValueError, "LEVELHANDS rows differ"):
            hands.compare_hands_markers(a, changed)


# ---------------------------------------------------------------------------
# main.hands receipts and the arm slot / pair lifetime rules.
# ---------------------------------------------------------------------------

class TestHandsReceiptAndSlots(_PairMixin):
    def test_receipt_reconciles_with_marker(self):
        rows = _base_hands_frames()[0]["draws"]
        hrow = _hands_marker(100, rows)
        got = hands.check_hands_receipt(_pack(rows), hrow, "play 1")
        self.assertEqual(got, [tuple(r) for r in rows])

    def test_active_empty_receipt(self):
        hrow = dict(dev=100, selected=0, history=0, digest=skin.EMPTY_FNV64,
                    key_digest=skin.EMPTY_FNV64, proj=_proj_words())
        self.assertEqual(hands.check_hands_receipt(b"", hrow, "play 1"), [])
        with self.assertRaisesRegex(ValueError, "skin_oversize|"
                                                "levelhands_selected_mismatch"):
            hands.check_hands_receipt(_pack(_base_hands_frames()[0]["draws"]),
                                     hrow, "play 1")

    def test_corrupt_receipt_rejects(self):
        frames = _base_hands_frames()
        rows = frames[0]["draws"]
        hrow = _hands_marker(100, rows)
        bad = _pack([rows[0][:8] + (rows[0][8] ^ 1,) + rows[0][9:],
                     rows[1]])
        with self.assertRaisesRegex(ValueError, "levelhands_digest_mismatch"):
            hands.check_hands_receipt(bad, hrow, "play 1")
        with self.assertRaisesRegex(ValueError,
                                    "levelhands_selected_mismatch"):
            hands.check_hands_receipt(_pack(rows[:1]), hrow, "play 1")
        wrong_history = dict(hrow, history=1)
        with self.assertRaisesRegex(ValueError,
                                    "levelhands_history_mismatch"):
            hands.check_hands_receipt(_pack(rows), wrong_history, "play 1")
        wrong_key = dict(hrow, key_digest="0" * 16)
        with self.assertRaisesRegex(ValueError,
                                    "levelhands_key_digest_mismatch"):
            hands.check_hands_receipt(_pack(rows), wrong_key, "play 1")

    def test_slot_namespace_and_pair_lifetime(self):
        rows = _base_hands_frames()[0]["draws"]
        self.assertEqual(hands.check_hands_slots(rows, "play 1"),
                         {1: 5, 2: 5})
        bad_obj = [_hands_draw(0, obj=3, lifetime=5),
                   _hands_draw(1, obj=2, lifetime=5)]
        with self.assertRaisesRegex(ValueError, "hands_slot_invalid"):
            hands.check_hands_slots(bad_obj, "play 1")
        bad_slot_life = [_hands_draw(0, obj=1, lifetime=5),
                         _hands_draw(1, obj=1, lifetime=6),
                         _hands_draw(2, obj=2, lifetime=5)]
        with self.assertRaisesRegex(ValueError,
                                    "hands_slot_lifetime_mismatch"):
            hands.check_hands_slots(bad_slot_life, "play 1")
        bad_pair_life = [_hands_draw(0, obj=1, lifetime=5),
                         _hands_draw(1, obj=2, lifetime=6)]
        with self.assertRaisesRegex(ValueError,
                                    "hands_pair_lifetime_mismatch"):
            hands.check_hands_slots(bad_pair_life, "play 1")
        one_slot = [_hands_draw(0, obj=2, lifetime=9)]
        self.assertEqual(hands.check_hands_slots(one_slot, "play 1"), {2: 9})
        self.assertEqual(hands.check_hands_slots([], "play 1"), {})


# ---------------------------------------------------------------------------
# Sampled captures: pair bytes, id decode, history, coverage.
# ---------------------------------------------------------------------------

class TestHandsSamples(_PairMixin):
    def test_positive_pair_with_report(self):
        r4, vk, rows = self._pair(_base_hands_frames())
        report = hands.check_hands_samples(r4, vk, rows, rows, samples=(1, 2),
                                           width=4, height=4)
        for run in ("r4", "vk"):
            totals = report["runs"][run]["totals"]
            self.assertEqual(totals["hands_pixels"], 4)
            self.assertEqual(totals["moving_draws"], 2)
            self.assertEqual(totals["palette_motion_draws"], 2)
            self.assertEqual(totals["visible_palette_motion_draws"], 2)
            self.assertEqual(totals["slot_pixels"], {1: 2, 2: 2})
            self.assertEqual(totals["slot_palette_motion_draws"], {1: 1, 2: 1})
            self.assertEqual(totals["slot_visible_palette_motion"], {1: 1, 2: 1})
            self.assertEqual(totals["adjacent_history_proofs"], 2)
            self.assertEqual(totals["adjacent_history_proofs_by_slot"],
                             {1: 1, 2: 1})
            self.assertEqual(report["runs"][run]["samples"][2]["slots"], [1, 2])
        self.assertEqual(report["paired_capture_files"], 16)
        skin.rigid.require_pathless(report)

    def test_active_empty_sample_is_valid(self):
        frames = _base_hands_frames()
        frames.append(dict(play=3, dev=102, draws=[], ids=()))
        r4, vk, rows = self._pair(frames)
        report = hands.check_hands_samples(r4, vk, rows, rows,
                                           samples=(1, 2, 3), width=4, height=4)
        self.assertEqual(report["runs"]["r4"]["samples"][3]["draws"], 0)
        self.assertEqual(report["runs"]["r4"]["samples"][3]["hands_pixels"], 0)

    def test_all_eight_files_must_match_the_pair(self):
        r4, vk, rows = self._pair(_base_hands_frames())
        for name in hands.CAPTURE_NAMES:
            with self.subTest(name=name):
                r4f = r4 / "world" / "f1" / name
                vkf = vk / "world" / "f1" / name
                data = bytearray(vkf.read_bytes())
                if data:
                    data[-1] = (data[-1] + 1) % 256
                else:
                    data += b"\x00"
                vkf.write_bytes(bytes(data))
                with self.assertRaisesRegex(
                        ValueError, f"play 1: {re.escape(name)} bytes differ"):
                    hands.check_hands_samples(r4, vk, rows, rows,
                                              samples=(1, 2), width=4,
                                              height=4)
                vkf.write_bytes(r4f.read_bytes())
        (vk / "world" / "f1" / "main.hands").unlink()
        with self.assertRaisesRegex(ValueError, "main.hands missing"):
            hands.check_hands_samples(r4, vk, rows, rows, samples=(1, 2),
                                      width=4, height=4)

    def test_hands_id_ordinal_must_resolve(self):
        frames = _base_hands_frames()
        frames[1]["ids"] = (hands.HANDS_ID_FLAG | 0, hands.HANDS_ID_FLAG | 5)
        r4, vk, rows = self._pair(frames)
        with self.assertRaisesRegex(ValueError,
                                    "hands_id_ordinal_out_of_range"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

        empty = [dict(play=1, dev=100, draws=[], ids=(hands.HANDS_ID_FLAG | 0,)),
                 dict(play=2, dev=101, draws=[], ids=())]
        r4, vk, rows = self._pair(empty)
        with self.assertRaisesRegex(ValueError,
                                    "hands_id_ordinal_out_of_range"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

    def test_hands_pixels_require_opaque_alpha(self):
        frames = _base_hands_frames()
        r4, vk, rows = self._pair(frames)
        for run in (r4, vk):
            color = np.frombuffer(
                (run / "world" / "f2" / "main.color.raw").read_bytes(),
                dtype=np.uint8).reshape(-1, 4).copy()
            color[0, 3] = 128
            (run / "world" / "f2" / "main.color.raw").write_bytes(
                color.tobytes())
        with self.assertRaisesRegex(ValueError, "hands_alpha_not_255"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

    def test_hands_pixels_require_rm_near_depth(self):
        for value, ok in ((0.0, True), (0.02, True), (0.5, False),
                          (0.021, False), (3.0, False), (-0.5, False)):
            frames = _base_hands_frames()
            tmp = tempfile.TemporaryDirectory()
            self.addCleanup(tmp.cleanup)
            root = Path(tmp.name)
            for f in frames:
                for tag in ("r4", "vk"):
                    _write_hands_capture(
                        root / tag / "world" / f"f{f['play']}",
                        f["draws"], f.get("ids", ()), width=4, height=4,
                        hands_depth=value)
            rows = _hands_marker_list(3, frames)
            with self.subTest(depth=value, ok=ok):
                if ok:
                    hands.check_run_hands(root / "r4", rows, samples=(1, 2),
                                          width=4, height=4)
                else:
                    with self.assertRaisesRegex(ValueError,
                                                "hands_depth_out_of_range"):
                        hands.check_run_hands(root / "r4", rows,
                                              samples=(1, 2), width=4,
                                              height=4)

    def test_run_coverage_gates(self):
        # No hands foreground at all.
        frames = [dict(play=1, dev=100, draws=_base_hands_frames()[0]["draws"],
                       ids=(1,)),
                  dict(play=2, dev=101, draws=_base_hands_frames()[1]["draws"],
                       ids=(1,))]
        r4, vk, rows = self._pair(frames)
        with self.assertRaisesRegex(ValueError,
                                    "no_hands_foreground_across_run"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

        # Slot 2 never reaches the output.
        frames = _base_hands_frames()
        frames[0]["ids"] = (hands.HANDS_ID_FLAG | 0, 1)
        frames[1]["ids"] = (hands.HANDS_ID_FLAG | 0,)
        r4, vk, rows = self._pair(frames)
        with self.assertRaisesRegex(ValueError,
                                    "no_visible_hands_slot2_across_run"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

        # No palette motion in either slot (identical palettes, world-only motion).
        frames = _base_hands_frames()
        pal0 = [list(r[47:47 + r[12] * 12]) for r in frames[0]["draws"]]
        fixed = []
        for f_idx, f in enumerate(frames):
            draws = []
            for d_idx, r in enumerate(f["draws"]):
                p = pal0[d_idx]
                draws.append(r[:47] + tuple(p) + tuple(p))
            fixed.append(dict(f, draws=draws))
        r4, vk, rows = self._pair(fixed)
        with self.assertRaisesRegex(ValueError,
                                    "no_moving_hands_slot1_across_run"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

        # Signed-zero palette flip (0.0 -> -0.0) is not numeric palette motion.
        frames = _base_hands_frames()
        sz_pal_a = [[_f32_bits(0.0)] * 24, [_f32_bits(0.0)] * 24]
        sz_pal_b = [[_f32_bits(-0.0)] * 24, [_f32_bits(-0.0)] * 24]
        for idx, (pa, pb) in enumerate(((sz_pal_a[0], sz_pal_a[0]),
                                        (sz_pal_b[0], sz_pal_a[0]))):
            frames[idx]["draws"] = [
                _hands_draw(0, obj=1, lifetime=5,
                            world=_matrix_bits(float(idx + 1)),
                            previous=_matrix_bits(1.0),
                            palette=pa, prev_palette=pb, history=idx),
                _hands_draw(1, obj=2, lifetime=5,
                            world=_matrix_bits(float(idx + 2)),
                            previous=_matrix_bits(2.0),
                            palette=pa, prev_palette=pb, history=idx),
            ]
        r4, vk, rows = self._pair(frames)
        with self.assertRaisesRegex(ValueError,
                                    "no_moving_hands_slot1_across_run"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

        # Slot 2 has palette motion in receipt, but only slot 1 is visible on
        # the moving frame (slot 2 visible only on the static frame 1).
        frames = _base_hands_frames()
        frames[1]["ids"] = (hands.HANDS_ID_FLAG | 0,)
        r4, vk, rows = self._pair(frames)
        with self.assertRaisesRegex(ValueError,
                                    "no_visible_moving_hands_slot2_across_run"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

        # Hands generation must match main.skin generation on the same frame.
        frames = _base_hands_frames()
        frames[0]["skin_rows"] = [_skin_draw(0, obj=7, lifetime=9, generation=2)]
        r4, vk, rows = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "hands_generation_mismatch"):
            hands.check_run_hands(r4, rows, samples=(1, 2), width=4, height=4)

        # No adjacent proof for slot 2 (slot 1 has adjacent proof at 100->101,
        # slot 2 only appears with motion across a dev gap 100->103).
        base = _base_hands_frames()
        gap_frames = [
            dict(play=1, dev=100, draws=[base[0]["draws"][0]],
                 ids=(hands.HANDS_ID_FLAG | 0,)),
            dict(play=2, dev=101, draws=[base[1]["draws"][0]],
                 ids=(hands.HANDS_ID_FLAG | 0,)),
            dict(play=3, dev=103, draws=[(0,) + base[1]["draws"][1][1:]],
                 ids=(hands.HANDS_ID_FLAG | 0,)),
        ]
        r4, vk, rows = self._pair(gap_frames)
        with self.assertRaisesRegex(ValueError,
                                    "no_adjacent_hands_proof_slot2_across_run"):
            hands.check_run_hands(r4, rows, samples=(1, 2, 3), width=4,
                                  height=4)

    def test_history_continuity_persistent_key_rules(self):
        w_a = [_matrix_bits(1.0), _matrix_bits(2.0)]
        w_b = [_matrix_bits(3.0), _matrix_bits(4.0)]
        pal_a = [_palette_bits(2, 0.0), _palette_bits(2, 1.0)]
        pal_b = [_palette_bits(2, 10.0), _palette_bits(2, 11.0)]

        def b_rows(previous_ok=True, history=1, child=1):
            prev0 = w_a[0] if previous_ok else _matrix_bits(9.0)
            return [_hands_draw(0, obj=1, lifetime=5, child=child,
                                world=w_b[0], previous=prev0,
                                palette=pal_b[0], prev_palette=pal_a[0],
                                history=history),
                    _hands_draw(1, obj=2, lifetime=5, child=child,
                                world=w_b[1],
                                previous=w_a[1] if previous_ok
                                else _matrix_bits(9.0),
                                palette=pal_b[1], prev_palette=pal_a[1],
                                history=history)]

        a = (1, 100, [tuple(r) for r in _base_hands_frames()[0]["draws"]])
        # Positive: proven per slot.
        total, by_slot = hands.check_hands_history_continuity(
            [a, (2, 101, b_rows())])
        self.assertEqual((total, by_slot), (2, {1: 1, 2: 1}))
        # Persistent key must claim history.
        with self.assertRaisesRegex(
                ValueError, "hands_history_missing_for_persistent_key"):
            hands.check_hands_history_continuity(
                [a, (2, 101, b_rows(history=0))])
        # New key must not claim history.
        with self.assertRaisesRegex(ValueError, "hands_history_on_new_key"):
            hands.check_hands_history_continuity(
                [a, (2, 101, b_rows(child=7))])
        # Previous world/palette must reproduce the prior frame bit for bit.
        with self.assertRaisesRegex(
                ValueError, "hands_history_without_adjacent_proof"):
            hands.check_hands_history_continuity(
                [a, (2, 101, b_rows(previous_ok=False))])
        # Generation regression rejects.
        old = [(1, 100, [tuple(r[:14]) + (2,) + tuple(r[15:])
                         for r in a[2]])]
        with self.assertRaisesRegex(ValueError, "hands_generation_regression"):
            hands.check_hands_history_continuity(
                old + [(2, 101, [tuple(r[:14]) + (1,) + tuple(r[15:])
                                 for r in b_rows(history=0)])])
        # A gap between sampled captures never compares (no proof, no error).
        total, by_slot = hands.check_hands_history_continuity(
            [a, (2, 150, b_rows(history=1))])
        self.assertEqual(total, 0)

    def test_hands_history_is_independent_of_skin_rows(self):
        """The hands continuity keys on the hands rows alone; skin rows in
        the same capture never enter the hands history."""
        frames = _base_hands_frames()
        frames[0]["skin_rows"] = [_skin_draw(0, obj=7, lifetime=9)]
        frames[1]["skin_rows"] = [_skin_draw(0, obj=7, lifetime=9, history=1)]
        r4, vk, rows = self._pair(frames)
        report = hands.check_run_hands(r4, rows, samples=(1, 2), width=4,
                                       height=4)
        self.assertEqual(
            report["totals"]["adjacent_history_proofs_by_slot"], {1: 1, 2: 1})


# ---------------------------------------------------------------------------
# Hands-first id decode: no aliasing, older gates unweakened.
# ---------------------------------------------------------------------------

class TestIdDecodeOrder(_PairMixin):
    def test_hands_ids_never_alias_into_the_skin_decode(self):
        frames = _base_hands_frames()
        for f in frames:
            f["skin_rows"] = [_skin_draw(0, obj=7, lifetime=9,
                                         world=_matrix_bits(float(f["play"])),
                                         previous=_matrix_bits(1.0),
                                         history=1 if f["play"] == 2 else 0)]
        r4, vk, rows = self._pair(frames)
        skins = [dict(dev=0, selected=0, history=0,
                      digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
                 for _ in range(3)]
        skins[1] = dict(dev=100, selected=1, history=0,
                        digest=skin.fnv_words(frames[0]["skin_rows"]),
                        key_digest=skin.skin_key_hash(frames[0]["skin_rows"]))
        skins[2] = dict(dev=101, selected=1, history=1,
                        digest=skin.fnv_words(frames[1]["skin_rows"]),
                        key_digest=skin.skin_key_hash(frames[1]["skin_rows"]))
        # hands=True: hands pixels decode first and never count as skin, so
        # the run fails only the (unweakened) skin foreground coverage gate.
        with self.assertRaisesRegex(ValueError,
                                    "no_skin_foreground_across_run"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4,
                                hands=True)

    def test_default_skin_decode_keeps_its_old_range_gate(self):
        """Without hands= the 0xe0000000 id still resolves through the skin
        ordinal range gate and rejects (the pre-N6.3 behaviour, never
        weakened)."""
        frames = _base_hands_frames()
        for f in frames:
            f["skin_rows"] = [_skin_draw(0, obj=7, lifetime=9)]
        r4, vk, rows = self._pair(frames)
        skins = [dict(dev=0, selected=0, history=0,
                      digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
                 for _ in range(3)]
        skins[1] = dict(dev=100, selected=1, history=0,
                        digest=skin.fnv_words(frames[0]["skin_rows"]),
                        key_digest=skin.skin_key_hash(frames[0]["skin_rows"]))
        skins[2] = dict(dev=101, selected=1, history=0,
                        digest=skin.fnv_words(frames[1]["skin_rows"]),
                        key_digest=skin.skin_key_hash(frames[1]["skin_rows"]))
        with self.assertRaisesRegex(ValueError,
                                    "skin_id_ordinal_out_of_range"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

    def test_skin_pixels_still_pass_with_hands_enabled(self):
        frames = _base_hands_frames()
        pal_s0 = _palette_bits(2, 0.0)
        pal_s1 = _palette_bits(2, 5.0)
        for f in frames:
            is_p2 = f["play"] == 2
            f["skin_rows"] = [_skin_draw(0, obj=7, lifetime=9,
                                         world=_matrix_bits(float(f["play"])),
                                         previous=_matrix_bits(1.0),
                                         palette=pal_s1 if is_p2 else pal_s0,
                                         prev_palette=pal_s0,
                                         history=1 if is_p2 else 0)]
            f["ids"] = tuple(f["ids"]) + (skin.SKIN_ID_FLAG | 0,)
        r4, vk, rows = self._pair(frames)
        skins = [dict(dev=0, selected=0, history=0,
                      digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
                 for _ in range(3)]
        for k, f in enumerate(frames, start=1):
            skins[k] = dict(dev=f["dev"], selected=1,
                            history=1 if f["play"] == 2 else 0,
                            digest=skin.fnv_words(f["skin_rows"]),
                            key_digest=skin.skin_key_hash(f["skin_rows"]))
        report = skin.check_run_skin(r4, skins, samples=(1, 2), width=4,
                                     height=4, hands=True)
        self.assertGreater(report["totals"]["skin_pixels"], 0)

    def test_static_range_gate_keeps_hands_out(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        cap = Path(tmp.name) / "f1"
        _write_hands_capture(cap, [], (hands.HANDS_ID_FLAG | 0, 1))
        (cap / "main.trees").unlink()
        (cap / "main.rigid").unlink()
        (cap / "main.skin").unlink()
        # Without the hands keyword the high-bit id is unbound static.
        (cap / "main.hands").unlink()
        with self.assertRaisesRegex(ValueError, "unbound id pixels"):
            surface.load_capture(cap, 4, 4)
        _write_hands_capture(cap, [], (hands.HANDS_ID_FLAG | 0, 1))
        (cap / "main.trees").unlink()
        (cap / "main.rigid").unlink()
        (cap / "main.skin").unlink()
        run, id_arr, _ = surface.load_capture(cap, 4, 4, hands=True)
        self.assertEqual(int((id_arr >= hands.HANDS_ID_FLAG).sum()), 1)


# ---------------------------------------------------------------------------
# Minimal helper keyword extensions (unweakened defaults).
# ---------------------------------------------------------------------------

class TestHelperKeywordExtensions(_PairMixin):
    def test_load_capture_hands_file_set(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        cap = Path(tmp.name) / "f1"
        _write_hands_capture(cap, [], (1,))
        (cap / "main.trees").unlink()
        (cap / "main.rigid").unlink()
        (cap / "main.skin").unlink()
        surface.load_capture(cap, 4, 4, hands=True)
        # Default keeps the N4.2 file set exact: main.hands is an extra.
        with self.assertRaisesRegex(ValueError, "capture file set"):
            surface.load_capture(cap, 4, 4)
        (cap / "main.hands").unlink()
        with self.assertRaisesRegex(ValueError, "capture file set"):
            surface.load_capture(cap, 4, 4, hands=True)

    def test_check_run_skin_hands_keyword_is_opt_in(self):
        frames = _base_hands_frames()
        for f in frames:
            f["skin_rows"] = [_skin_draw(0, obj=7, lifetime=9,
                                         world=_matrix_bits(float(f["play"])),
                                         previous=_matrix_bits(1.0),
                                         history=1 if f["play"] == 2 else 0)]
        r4, vk, rows = self._pair(frames)
        skins = [dict(dev=0, selected=0, history=0,
                      digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
                 for _ in range(3)]
        for k, f in enumerate(frames, start=1):
            skins[k] = dict(dev=f["dev"], selected=1,
                            history=1 if f["play"] == 2 else 0,
                            digest=skin.fnv_words(f["skin_rows"]),
                            key_digest=skin.skin_key_hash(f["skin_rows"]))
        # Both flag values parse the same receipts and digests; only the
        # hands namespace handling differs (covered above).
        with self.assertRaisesRegex(ValueError,
                                    "no_skin_foreground_across_run"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4,
                                hands=True)
        with self.assertRaisesRegex(ValueError,
                                    "skin_id_ordinal_out_of_range"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)


# ---------------------------------------------------------------------------
# Stock level_action verifier integration (unchanged, no skip gates).
# ---------------------------------------------------------------------------

EVENTS = {440: ("action", "down"), 442: ("action", "up"),
          490: ("switch", (0, 1)), 710: ("action", "down"),
          712: ("action", "up"), 760: ("switch", (1, 0))}
ACTOR, TORCH_ID = 0, 34246


def _route_rows():
    rows = []
    for dev in range(10):
        rows.append(dict(play_frame="-1", flash="1", marker="flash",
                         script_t_ms="-1", dev_frame=str(dev),
                         level="l01_escape"))
    for play in range(2551):
        rows.append(dict(play_frame=str(play), flash="0", marker="",
                         script_t_ms=str(play * 10), dev_frame=str(10 + play),
                         level="l01_escape"))
    return rows


def _action_log_lines():
    """The pinned fixture's marker rows in dev order: the torch rows of
    every play plus the exact action and switch rows."""
    lines = []
    state = 0
    for play in range(2551):
        dev = 10 + play
        event = EVENTS.get(play)
        if event is not None:
            kind, payload = event
            if kind == "action":
                lines.append(
                    f"LEVELACTION {dev} {play} {payload} {ACTOR} {TORCH_ID} "
                    f"{state}")
            else:
                on_before, on_after = payload
                lines.append(
                    f"LEVELSWITCH {dev} {ACTOR} {TORCH_ID} {on_before} "
                    f"{on_after} {on_after} {on_after}")
                state = on_after
        lines.append(f"LEVELTORCH {dev} {play} {ACTOR} {TORCH_ID} {state}")
    return lines


def _write_route(path, rows=None):
    rows = _route_rows() if rows is None else rows
    fields = ["play_frame", "flash", "marker", "script_t_ms", "dev_frame",
              "level"]
    with path.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)


def _write_action_pair(root, *, mutate_log=None, mutate_route=None,
                       decorate=False):
    logs = {}
    for tag in ("r4", "vk"):
        run = root / tag
        run.mkdir(parents=True, exist_ok=True)
        lines = _action_log_lines()
        if mutate_log is not None:
            lines = mutate_log(list(lines))
        prefix = "[01.01.26 12:00:00.000] [7] " if decorate else ""
        (run / "game.log").write_text(
            "".join(f"{prefix}{line}\n" for line in lines), encoding="utf-8")
        rows = _route_rows()
        if mutate_route is not None and tag == "vk":
            rows = mutate_route(rows)
        _write_route(run / "cordon-hands.route.csv", rows)
        logs[tag] = run
    return logs["r4"], logs["vk"]


class TestActionIntegration(unittest.TestCase):
    def _pair(self, **kwargs):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        return _write_action_pair(Path(tmp.name), **kwargs)

    def test_positive_pair_passes_all_stock_checks(self):
        r4, vk = self._pair(decorate=True)
        report = hands.check_action_pair(r4, vk)
        self.assertIs(report["ok"], True)
        self.assertEqual(report["summary"]["total"], 34)
        self.assertEqual([s["latency_frames"] for s in report["switches"]],
                         [50, 50])
        self.assertEqual([s["switch_play"] for s in report["switches"]],
                         [490, 760])
        skin.rigid.require_pathless(report)

    def test_premature_switch_rejects(self):
        def move_switch(lines):
            out = [line.replace("LEVELSWITCH 500 ", "LEVELSWITCH 499 ")
                   for line in lines]
            return out
        r4, vk = self._pair(mutate_log=move_switch)
        with self.assertRaisesRegex(ValueError,
                                    r"level_action failed: \['log.switch_timing'"):
            hands.check_action_pair(r4, vk)

    def test_mismatched_pair_logs_reject(self):
        def flip(lines):
            out = list(lines)
            for i, line in enumerate(out):
                if line.startswith("LEVELTORCH 10 0 "):
                    out[i] = line[:-1] + ("1" if line[-1] == "0" else "0")
                    break
            return out
        r4, vk = self._pair(mutate_log=flip)
        with self.assertRaisesRegex(ValueError, "level_action failed"):
            hands.check_action_pair(r4, vk)

    def test_torch_error_row_rejects(self):
        def err(lines):
            lines.append("LEVELTORCH error 10 0 0 absent")
            return lines
        r4, vk = self._pair(mutate_log=err)
        with self.assertRaisesRegex(ValueError, "level_action failed"):
            hands.check_action_pair(r4, vk)

    def test_route_bytes_must_match(self):
        def drift(rows):
            rows = [dict(r) for r in rows]
            rows[11]["marker"] = "seg:still"
            return rows
        r4, vk = self._pair(mutate_route=drift)
        with self.assertRaisesRegex(ValueError, "level_action failed"):
            hands.check_action_pair(r4, vk)

    def test_missing_sample_rejects(self):
        def drop(lines):
            return [line for line in lines
                    if not line.startswith("LEVELTORCH 10 0 ")]
        r4, vk = self._pair(mutate_log=drop)
        with self.assertRaisesRegex(ValueError, "level_action failed"):
            hands.check_action_pair(r4, vk)


# ---------------------------------------------------------------------------
# Pathless report and CLI contract (no flags, no skip gates).
# ---------------------------------------------------------------------------

class TestPathlessAndCli(unittest.TestCase):
    def test_require_pathless_accepts_and_rejects(self):
        check = hands.rigid.require_pathless
        check({"ok": True, "hands": {"1": {"sha256": {"main.hands": "0" * 8}}},
               "vals": [1, 2.5, None, skin.EMPTY_FNV64]})
        for bad in ({"detail": "world/f1"}, {"detail": "C:"}, ["a/b"],
                    {"nested": {"x": ["y\\z"]}}):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "report path string"):
                    check(bad)

    def test_scrub_paths_leaves_no_separators(self):
        out = hands.rigid.scrub_paths("failed at D:/runs/r4/world/f1 in x",
                                      "D:/runs/r4", "D:/runs/vk")
        self.assertIsNone(re.search(r"[\\/]", out))
        self.assertIn("@PATH@", out)

    def test_cli_returns_rc1_with_pathless_json_on_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            raw, r4, vk = root / "raw", root / "r4", root / "vk"
            for p in (raw, r4, vk):
                p.mkdir()
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), \
                    contextlib.redirect_stderr(err):
                rc = hands.main([str(raw), str(r4), str(vk)])
            self.assertEqual(rc, 1)
            payload = json.loads(out.getvalue())
            self.assertIs(payload["ok"], False)
            self.assertIn("error", payload)
            hands.rigid.require_pathless(payload)
            self.assertTrue(err.getvalue().startswith("FAIL:"))

    def test_cli_has_no_flags_or_skip_gates(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            paths = [str(root / name) for name in ("raw", "r4", "vk")]
            for extra in (["--actor"], ["--skip-action"], ["--hands"],
                          ["-h"]):
                with self.subTest(extra=extra):
                    with self.assertRaises(SystemExit) as ctx:
                        with contextlib.redirect_stderr(io.StringIO()):
                            hands.main(paths + extra
                                       if extra != ["-h"] else extra)
                    self.assertEqual(ctx.exception.code,
                                     0 if extra == ["-h"] else 2)
            with self.assertRaises(SystemExit) as ctx:
                with contextlib.redirect_stderr(io.StringIO()):
                    hands.main([])
            self.assertEqual(ctx.exception.code, 2)

    def test_verify_rejects_identical_run_folders(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            with self.assertRaisesRegex(ValueError,
                                        "two distinct run folders required"):
                hands.verify(root, root / "a", root / "a")


if __name__ == "__main__":
    unittest.main()
