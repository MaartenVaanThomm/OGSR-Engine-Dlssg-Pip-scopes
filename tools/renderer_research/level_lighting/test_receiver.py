#!/usr/bin/env python3
"""Synthetic CPU tests for receiver.py (N7 M4 level receiver gate).

No assets, engine, GPU or live root: every log, pins file and dump is
generated into a temp directory and validated in-process through the real
receiver.analyze / receiver.main. Known-answer cases pin the D24 bilinear
PCF taps, the clamp and white-border rules, the inclusive depth compare,
the far fade and the cascade select.

Author: Claude Haiku 5.5 (claude-haiku-5-5, T3 Code test sub-agent)

Receipt words, BRDF rows, the FNV hash and the direct-light helpers come
from the sibling test_direct.py. The synthetic run uses frozen plays 80 and
250 only, because the pins must carry the full frozen 21-entry sun table.
"""
import contextlib
import io
import json
import os
import shutil
import tempfile
import unittest
from pathlib import Path

import numpy as np

import direct
import receiver as rc
import test_direct as td

W, H = td.W, td.H
PIX = td.PIX
SIZE = (W, H)
PLAYS = (80, 250)
FRAMES = [80, 250]
PIP = [250]
VIEWS_OF = {80: ("main",), 250: ("pip", "main")}
DEV = {80: 1080, 250: 1250}
D24 = rc.D24_MAX

# Cascade transforms (identity view, so volume == transform). Clip test:
# T_PASS yields clip = (0, 0, P.z, 1): inside for 0.7 <= P.z <= 1.
# T_FAIL yields clip z = 5 > w, so it never selects.
IDENT = [1.0 if i % 5 == 0 else 0.0 for i in range(16)]
T_PASS = [0.0] * 16
T_PASS[10] = T_PASS[15] = 1.0
T_FAIL = [0.0] * 16
T_FAIL[14], T_FAIL[15] = 5.0, 1.0
TRANSFORMS = (T_PASS, T_FAIL, IDENT)

# Shadow matrix: sh = (0.5, 0.5, 0.5, 1) for any pixel, so uv = (0.5, 0.5)
# and the compared depth is 0.5.
SHADOW_F = [0.0] * 16
SHADOW_F[12] = SHADOW_F[13] = SHADOW_F[14] = 0.5
SHADOW_F[15] = 1.0
PROJ = [2.0, 0.0, 0.0, 0.0, 0.0, 3.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 1.0, 0.5, -0.25, -0.5, 0.0]

MIXED = ("shadow", "lit", "lit")      # cascade 0 shadowed (z=0.8 band)
ALL_LIT = ("lit", "lit", "lit")
ALL_SHADOW = ("shadow", "shadow", "shadow")
SWAPPED = ("lit", "lit", "shadow")

_MAPS = {}


def setUpModule():
    folder = tempfile.mkdtemp(prefix="rcv_maps_")
    _MAPS["dir"] = folder
    for kind in ("lit", "shadow"):
        for casc in (0, 1, 2):
            edge = rc.DIMS[casc]
            path = Path(folder) / f"{kind}{edge}.raw"
            value = D24 if kind == "lit" else 0
            path.write_bytes(np.full(edge * edge, value, dtype="<u4").tobytes())
            _MAPS[(kind, edge)] = path


def tearDownModule():
    shutil.rmtree(_MAPS["dir"], ignore_errors=True)


def _words(values):
    return [td.HEX8(v) for v in values]


SHADOW_W = _words(SHADOW_F)


def view_words(play, view):
    pos = [0.1, 0.2 if view == "pip" else 0.0, 1.0]
    light = td.light_words(pos, [0.9, 0.6, 0.45], 0.3, 1, 0, [0.0, 0.0, 0.0],
                           0.0, 1.0, 10.0)
    return td.receipt_words([light])


def native_rows(play, view):
    dev = DEV[play]
    rows = [f"LEVELSUN {dev} {play} {view} {c} 1 2 3 4 5 "
            + " ".join(_words(TRANSFORMS[c])) for c in (0, 1, 2)]
    rows.append(f"LEVELSUNWIND {dev} {play} {view} 7 " + " ".join([td.HEX8(0.0)] * 9))
    for c in (0, 1, 2):
        rows.append(f"LEVELRECV {dev} {play} {view} {c} volume "
                    + " ".join(_words(TRANSFORMS[c])))
        rows.append(f"LEVELRECV {dev} {play} {view} {c} shadow " + " ".join(SHADOW_W))
    return rows


def _sun_triple(play, view, dev=None):
    """Cascade 0..2 LEVELSUN rows for an unsampled view (no pin check)."""
    if dev is None:
        dev = DEV.get(play, 9000 + play)
    return [f"LEVELSUN {dev} {play} {view} {c} 1 2 3 4 5 "
            + " ".join(_words(TRANSFORMS[c])) for c in (0, 1, 2)]


def _sun_positions(lines):
    return [i for i, line in enumerate(lines) if line.startswith("LEVELSUN ")]


def log_lines():
    lines = []
    for play in PLAYS:
        dev = DEV[play]
        for view in VIEWS_OF[play]:
            words = view_words(play, view)
            lines.append(f"LEVELIVE view {dev} {play} {view} 15 1 {W} {H} 9 "
                         f"{'0' * 16} {' '.join(['00000000'] * 16)}")
            lines.append(f"LEVELLIGHT {dev} {view} 1 0 0 {td.fnv(words)}")
            for off in range(0, len(words), 16):
                lines.append(f"LEVELLIGHTDATA {dev} {view} {off} "
                             + " ".join(f"{w:08x}" for w in words[off:off + 16]))
            lines.append(td.brdf_line(dev, view))
            lines.extend(native_rows(play, view))
    return lines


def pins_doc():
    maps = []
    for play, view, casc in rc.EXPECTED_SUN:
        maps.append({"play": play, "view": view, "cascade": casc,
                     "dev": DEV.get(play, 9000 + play), "shadow": list(SHADOW_W)})
    return {"R4": {"maps": maps}}


def _pin(doc, play, view, casc):
    for item in doc["R4"]["maps"]:
        if (item["play"], item["view"], item["cascade"]) == (play, view, casc):
            return item
    raise KeyError((play, view, casc))


def view_planes(play, view, accum):
    """Planes whose accum equals local + sun * vis**2.2 with vis picked by the
    pixel's cascade band: z 0.8 -> cascade 0, z 2.0 -> cascade 2."""
    ids = np.zeros(PIX, dtype="<u4")
    ids[1:] = np.arange(1, PIX, dtype="<u4")
    ids[10] = np.uint32(0x80000001)
    pos = np.zeros((PIX, 4), dtype="<f2")
    pos[1:, 0] = np.float16(0.875)
    pos[1:, 1] = np.float16(0.875)
    pos[1:, 2] = np.where(np.arange(1, PIX) % 2 == 0, 0.8, 2.0)
    pos[1, 3] = td.half_bits(td.FLORA_HALF)
    pos[68, 3] = td.half_bits(td.METAL_HALF)
    alb = np.zeros((PIX, 4), dtype=np.uint8)
    alb[1:, 0], alb[1:, 1], alb[1:, 2], alb[1:, 3] = 90, 60, 30, 128
    alb[68, 0], alb[68, 1], alb[68, 2] = 200, 100, 50
    fg = np.flatnonzero(ids)
    idx = np.unique(np.concatenate([fg[::67],
                                    np.flatnonzero(ids >= np.uint32(0x80000000))[::31]]))
    y, x = np.divmod(idx, W)
    gb = pos[idx].astype(np.float64)
    words = np.asarray(view_words(play, view), dtype="<u4")
    sun, local = direct._predict(x.astype(np.float64), y.astype(np.float64), gb,
                                 alb[idx].astype(np.float64) / 255.0, words,
                                 np.array(td.RESP), np.array(td.SUNU)[:3].copy(), W, H)
    near = gb[:, 2] < 1.0
    vis = np.where(near, float(accum[0] == "lit"), float(accum[2] == "lit"))
    acc = np.zeros((PIX, 4), dtype="<f2")
    acc[idx, :3] = (local + sun * (vis ** 2.2)[:, None]).astype("<f2")
    planes = {"id.raw": ids, "position.raw": pos, "albedo.raw": alb, "accum.raw": acc}
    return planes, np.ones(PIX, dtype="<f4")


def _link(src, dst):
    try:
        os.link(src, dst)  # hard link: the shared map files are never rewritten
    except OSError:
        shutil.copyfile(src, dst)


def _write(path, data):
    """Replace a file; unlink first so a hard-linked shared map is untouched."""
    if path.exists():
        path.unlink()
    path.write_bytes(data)


def write_run(root, accum=MIXED, maps=MIXED, log_edit=None, pins_edit=None,
              planes_edit=None, dump_edit=None):
    root = Path(root)
    lines = log_lines()
    if log_edit is not None:
        lines = log_edit(lines)
    log = root / "run.log"
    log.write_text("\n".join(lines) + "\n", encoding="utf-8")
    doc = pins_doc()
    if pins_edit is not None:
        pins_edit(doc)
    pins = root / "pins.json"
    pins.write_text(json.dumps(doc), encoding="utf-8")
    dump = root / "dump"
    for play in PLAYS:
        folder = dump / f"f{play}"
        folder.mkdir(parents=True)
        for view in VIEWS_OF[play]:
            planes, depth = view_planes(play, view, accum)
            if planes_edit is not None:
                planes_edit(play, view, planes)
            for suffix, arr in planes.items():
                (folder / f"{view}.{suffix}").write_bytes(arr.tobytes())
            (folder / f"{view}.depth.raw").write_bytes(depth.tobytes())
            for casc in (0, 1, 2):
                _link(_MAPS[(maps[casc], rc.DIMS[casc])],
                      folder / f"{view}.sun{casc}.raw")
    if dump_edit is not None:
        dump_edit(dump)
    return log, dump, pins


def run_case(size=SIZE, **kwargs):
    with tempfile.TemporaryDirectory() as tmp:
        log, dump, pins = write_run(Path(tmp), **kwargs)
        return rc.analyze(str(log), str(dump), str(pins), list(FRAMES), list(PIP), size)


def codes(report):
    return [entry["code"] for entry in report["failures"]]


def _index(lines, prefix):
    matches = [i for i, line in enumerate(lines) if line.startswith(prefix)]
    if len(matches) != 1:
        raise AssertionError(f"{prefix!r}: {len(matches)} matches")
    return matches[0]


PROJ_STREAM = {"projection": PROJ, "sun_direction": [0.0, 0.0, 1.0, 0.0],
               "sun_color": td.SUN_COLOR}


def _const_map(edge, code):
    return np.broadcast_to(np.int64(code), (edge, edge))


class PcfKnownAnswerTests(unittest.TestCase):
    def setUp(self):
        self.map = np.full((4, 4), D24, dtype=np.int64)
        self.map[0, 0] = 0

    def test_bilinear_known_answers(self):
        cases = [((0.5 / 4, 0.5 / 4), 0.0),   # fx = fy = 0: texel (0,0) only
                 ((1.0 / 4, 0.5 / 4), 0.5),   # tx = 0.5: half of (0,0) and (1,0)
                 ((1.5 / 4, 0.5 / 4), 1.0),   # tx = 0: texel (1,0) only
                 ((1.0 / 4, 1.0 / 4), 0.75)]  # 2x2 weights .25 each, 3 lit taps
        for uv, want in cases:
            with self.subTest(uv=uv):
                got = rc._pcf_visibility(self.map, np.array(uv), 0.5, 4)
                self.assertAlmostEqual(got, want, places=12)

    def test_near_border_clamps_to_edge(self):
        zero = np.zeros((4, 4), dtype=np.int64)
        uv = np.array([0.0, 0.5 / 4])  # fx = -0.5: tap column -1
        self.assertEqual(rc._pcf_visibility(zero, uv, 0.5, 4), 0.0)
        # Clamped tap reads column 0 (white); without the clamp numpy would
        # wrap index -1 to the zero column and return 0.5.
        white_col0 = np.zeros((4, 4), dtype=np.int64)
        white_col0[:, 0] = D24
        self.assertEqual(rc._pcf_visibility(white_col0, uv, 0.5, 4), 1.0)

    def test_far_border_is_white(self):
        zero = np.zeros((4, 4), dtype=np.int64)
        uv = np.array([0.0, 0.5 / 4])
        self.assertAlmostEqual(rc._pcf_visibility(zero, uv, 0.5, 4, far=True), 0.5,
                               places=12)

    def test_depth_compare_is_inclusive(self):
        code = D24 // 2
        flat = np.full((4, 4), code, dtype=np.int64)
        uv = np.array([0.5, 0.5])
        self.assertEqual(rc._pcf_visibility(flat, uv, code / D24, 4), 1.0)
        self.assertEqual(rc._pcf_visibility(flat, uv, code / D24 + 1e-9, 4), 0.0)

    def test_non_finite_uv_fails_closed(self):
        # uv * edge overflows to inf; math.floor(inf) would raise otherwise.
        uv = np.array([1e308, 0.5])
        self.assertEqual(rc._pcf_visibility(self.map, uv, 0.5, 4), 0.0)
        self.assertEqual(rc._pcf_visibility(self.map, uv, 0.5, 4, far=True), 0.0)

    def test_smoothstep_known_values(self):
        s = rc._smoothstep_unit
        self.assertEqual(s(-1.0), 0.0)
        self.assertEqual(s(0.0), 0.0)
        self.assertAlmostEqual(s(0.05), 0.5, places=12)
        self.assertEqual(s(0.1), 1.0)
        self.assertEqual(s(0.5), 1.0)


class ViewVisibilityTests(unittest.TestCase):
    """Direct calls to the replay helper with synthetic arrays."""

    def vis(self, maps, volume=(T_PASS, T_FAIL, IDENT), shadow=None, stream=None):
        gb = np.array([[0.875, 0.875, 0.8, 0.0], [0.875, 0.875, 2.0, 0.0]])
        shadow = shadow or (SHADOW_F, SHADOW_F, SHADOW_F)
        vol = [np.array(t, dtype=np.float64).reshape(4, 4) for t in volume]
        shd = [np.array(t, dtype=np.float64).reshape(4, 4) for t in shadow]
        return rc._view_visibility(np.array([0, 1]), gb, np.array([1.0, 2.0]),
                                   np.array([1.0, 1.0]), stream or PROJ_STREAM,
                                   vol, shd, maps, np.ones(2), W, H)

    def maps(self, c0, c1, c2):
        lo = {0: c0, 1: c1, 2: c2}
        return {c: _const_map(rc.DIMS[c], lo[c]) for c in (0, 1, 2)}

    def test_cascade_select_near_and_far(self):
        # z 0.8 selects cascade 0 (shadowed); z 2.0 falls through to cascade 2.
        got = self.vis(self.maps(0, D24, D24))
        np.testing.assert_array_equal(got, [0.0, 1.0])

    def test_cascade_one_selected_when_zero_fails(self):
        # Cascade 0 clip fails for z 0.8, cascade 1 passes: only map 1 matters.
        got = self.vis(self.maps(D24, 0, D24), volume=(T_FAIL, T_PASS, IDENT))
        np.testing.assert_array_equal(got, [0.0, 1.0])

    def test_cascade_two_used_when_both_clip_tests_fail(self):
        got = self.vis(self.maps(D24, D24, 0), volume=(T_FAIL, T_FAIL, IDENT))
        np.testing.assert_array_equal(got, [0.0, 0.0])

    def test_mask_gate_zeroes_back_facing_sun(self):
        stream = dict(PROJ_STREAM, sun_direction=[0.0, 0.0, -1.0, 0.0])
        got = self.vis(self.maps(D24, D24, D24), stream=stream)
        np.testing.assert_array_equal(got, [0.0, 0.0])

    def test_zero_w_fails_closed(self):
        broken = list(SHADOW_F)
        broken[15] = 0.0
        got = self.vis(self.maps(D24, D24, D24), shadow=(broken,) * 3)
        np.testing.assert_array_equal(got, [0.0, 0.0])

    def test_far_fade_at_edge(self):
        # u = 0.05: smoothstep(0, 0.1, 0.05) = 0.5, taps in range shadowed,
        # so vis = 1 - fade = 0.5 for both pixels (both cascade 2 here).
        edge_u = list(SHADOW_F)
        edge_u[12] = 0.05
        got = self.vis(self.maps(0, 0, 0), volume=(T_FAIL, T_FAIL, IDENT),
                       shadow=(edge_u,) * 3)
        np.testing.assert_allclose(got, [0.5, 0.5], atol=1e-12)


class AnalyzeTests(unittest.TestCase):
    def assert_valid(self, report):
        self.assertEqual(codes(report), [], report["failures"])
        self.assertEqual(report["status"], "valid")

    def test_mixed_run_is_valid_and_exercises_shadow(self):
        rep = run_case()
        self.assert_valid(rep)
        self.assertFalse(rep["parity_claimed"])
        self.assertEqual(rep["totals"]["views"], 3)
        t = rep["totals"]
        self.assertGreater(t["positions"], 0)
        self.assertGreater(t["shadowed"], 0)
        self.assertGreater(t["full"], 0)
        self.assertEqual(t["partial"], 0)
        self.assertEqual(t["shadowed"] + t["full"], t["positions"])
        self.assertEqual(t["over_001"], 0)
        self.assertGreater(t["unshadowed_over_001"], 0)
        self.assertLessEqual(t["max_abs"], rc.DIFF_TOL)

    def test_all_shadow_run_is_valid(self):
        rep = run_case(accum=ALL_SHADOW, maps=ALL_SHADOW)
        self.assert_valid(rep)
        self.assertEqual(rep["totals"]["shadowed"], rep["totals"]["positions"])
        self.assertEqual(rep["totals"]["full"], 0)

    def test_all_lit_run_flags_unshadowed_would_pass(self):
        rep = run_case(accum=ALL_LIT, maps=ALL_LIT)
        self.assertEqual(codes(rep), ["unshadowed_would_pass"])

    def test_accum_ignoring_shadow_mismatches(self):
        rep = run_case(accum=ALL_LIT, maps=MIXED)
        self.assertEqual(rep["status"], "invalid")
        self.assertIn("receiver_mismatch", codes(rep))

    def test_accum_shadowed_where_maps_lit_mismatches(self):
        rep = run_case(accum=ALL_SHADOW, maps=ALL_LIT)
        self.assertIn("receiver_mismatch", codes(rep))

    def test_swapped_map_layout_mismatches(self):
        rep = run_case(accum=MIXED, maps=SWAPPED)
        self.assertIn("receiver_mismatch", codes(rep))

    def test_shadow_pin_mismatch(self):
        def edit(doc):
            _pin(doc, 250, "pip", 1)["shadow"][12] = "00000000"  # 0.5 -> 0.0
        self.assertIn("shadow_mismatch", codes(run_case(pins_edit=edit)))

    def test_pin_dev_mismatch(self):
        def edit(doc):
            _pin(doc, 80, "main", 0)["dev"] = 7
        self.assertIn("sun_dev_mismatch", codes(run_case(pins_edit=edit)))

    def test_volume_tolerance_boundary(self):
        def edit_by(delta):
            def edit(lines):
                i = _index(lines, "LEVELRECV 1080 80 main 0 volume ")
                parts = lines[i].split()
                parts[6 + 10] = td.HEX8(1.0 + delta)
                lines[i] = " ".join(parts)
                return lines
            return edit
        self.assert_valid(run_case(log_edit=edit_by(1e-6)))
        self.assertIn("volume_mismatch", codes(run_case(log_edit=edit_by(1e-5))))

    def test_recv_missing_row(self):
        def edit(lines):
            del lines[_index(lines, "LEVELRECV 1080 80 main 2 shadow ")]
            return lines
        self.assertIn("recv_count", codes(run_case(log_edit=edit)))

    def test_recv_order_swapped(self):
        def edit(lines):
            i = _index(lines, "LEVELRECV 1080 80 main 0 volume ")
            lines[i], lines[i + 1] = lines[i + 1], lines[i]
            return lines
        self.assertIn("recv_order", codes(run_case(log_edit=edit)))

    def test_recv_on_unsampled_view_rejected(self):
        def edit(lines):
            lines.append("LEVELRECV 9251 251 main 0 volume "
                         + " ".join(_words(TRANSFORMS[0])))
            return lines
        self.assertIn("recv_unexpected", codes(run_case(log_edit=edit)))

    def test_recv_corrupt_word_is_malformed(self):
        def edit(lines):
            i = _index(lines, "LEVELRECV 1080 80 main 1 shadow ")
            parts = lines[i].split()
            parts[8] = "zzzzzzzz"
            lines[i] = " ".join(parts)
            return lines
        self.assertIn("native_malformed", codes(run_case(log_edit=edit)))

    def test_sun_order_swapped(self):
        def edit(lines):
            i = _index(lines, "LEVELSUN 1080 80 main 0 ")
            lines[i], lines[i + 1] = lines[i + 1], lines[i]
            return lines
        self.assertIn("sun_sequence", codes(run_case(log_edit=edit)))

    def test_unsampled_sun_triplets_before_between_after_are_valid(self):
        # Unsampled frozen views 800 main (before), 251 main (between the
        # sampled groups) and 1775 main (after) each write a full triple.
        def edit(lines):
            pos = _sun_positions(lines)
            lines[pos[-1] + 1:pos[-1] + 1] = _sun_triple(1775, "main")
            lines[pos[2] + 1:pos[2] + 1] = _sun_triple(251, "main")
            lines[pos[0]:pos[0]] = _sun_triple(800, "main")
            return lines
        self.assert_valid(run_case(log_edit=edit))

    def test_unsampled_sun_partial_triplet_rejected(self):
        def edit(lines):
            pos = _sun_positions(lines)
            lines[pos[0]:pos[0]] = _sun_triple(800, "main")[:2]
            return lines
        self.assertIn("sun_group", codes(run_case(log_edit=edit)))

    def test_unsampled_sun_split_triplet_rejected(self):
        # Cascade 0 before the first sampled group, cascades 1 and 2 after it.
        def edit(lines):
            pos = _sun_positions(lines)
            triple = _sun_triple(800, "main")
            lines[pos[2] + 1:pos[2] + 1] = triple[1:]
            lines[pos[0]:pos[0]] = triple[:1]
            return lines
        self.assertIn("sun_group", codes(run_case(log_edit=edit)))

    def test_unsampled_sun_mixed_dev_rejected(self):
        def edit(lines):
            pos = _sun_positions(lines)
            triple = _sun_triple(800, "main")
            triple[1] = triple[1].replace(f"LEVELSUN {DEV.get(800, 9800)}",
                                          "LEVELSUN 9999", 1)
            lines[pos[0]:pos[0]] = triple
            return lines
        self.assertIn("sun_group", codes(run_case(log_edit=edit)))

    def test_unsampled_sun_swapped_cascades_rejected(self):
        def edit(lines):
            pos = _sun_positions(lines)
            triple = _sun_triple(800, "main")
            lines[pos[0]:pos[0]] = [triple[0], triple[2], triple[1]]
            return lines
        self.assertIn("sun_group", codes(run_case(log_edit=edit)))

    def test_unsampled_sun_duplicate_triplet_rejected(self):
        def edit(lines):
            pos = _sun_positions(lines)
            lines[pos[0]:pos[0]] = _sun_triple(800, "main") * 2
            return lines
        self.assertIn("sun_duplicate", codes(run_case(log_edit=edit)))

    def test_sun_triplets_on_off_pin_views_accepted(self):
        # The native log writes LEVELSUN for every active view, including
        # views outside the frozen table (real replay: dev 397 play 0 main).
        def edit(lines):
            pos = _sun_positions(lines)
            extra = (_sun_triple(0, "main", dev=397) + _sun_triple(800, "pip")
                     + _sun_triple(1775, "main"))
            lines[pos[0]:pos[0]] = extra
            return lines
        found = codes(run_case(log_edit=edit))
        for code in ("sun_unexpected", "sun_group", "sun_duplicate"):
            self.assertNotIn(code, found)

    def test_sun_same_view_other_dev_not_duplicate(self):
        def edit(lines):
            pos = _sun_positions(lines)
            lines[pos[0]:pos[0]] = (_sun_triple(800, "main", dev=397)
                                    + _sun_triple(800, "main", dev=398))
            return lines
        self.assertNotIn("sun_duplicate", codes(run_case(log_edit=edit)))

    def test_sun_trailing_partial_rows_rejected(self):
        def edit(lines):
            lines.extend(_sun_triple(1775, "main")[:2])
            return lines
        self.assertIn("sun_group", codes(run_case(log_edit=edit)))

    def test_sun_dev_mismatch_in_log(self):
        def edit(lines):
            i = _index(lines, "LEVELSUN 1080 80 main 1 ")
            lines[i] = lines[i].replace("LEVELSUN 1080", "LEVELSUN 1081", 1)
            return lines
        self.assertIn("sun_dev_mismatch", codes(run_case(log_edit=edit)))

    def test_sun_nonfinite_word_is_malformed(self):
        def edit(lines):
            i = _index(lines, "LEVELSUN 1080 80 main 2 ")
            parts = lines[i].split()
            parts[10] = "7f800000"  # +inf
            lines[i] = " ".join(parts)
            return lines
        self.assertIn("native_malformed", codes(run_case(log_edit=edit)))

    def test_wind_missing_and_dev_mismatch(self):
        def missing(lines):
            del lines[_index(lines, "LEVELSUNWIND 1080 80 main ")]
            return lines

        def dev(lines):
            i = _index(lines, "LEVELSUNWIND 1080 80 main ")
            lines[i] = lines[i].replace("LEVELSUNWIND 1080", "LEVELSUNWIND 1081", 1)
            return lines
        self.assertIn("wind_count", codes(run_case(log_edit=missing)))
        self.assertIn("wind_dev_mismatch", codes(run_case(log_edit=dev)))

    def test_pins_swapped_order_fails(self):
        def edit(doc):
            maps = doc["R4"]["maps"]
            maps[0], maps[1] = maps[1], maps[0]
        self.assertIn("pins_order", codes(run_case(pins_edit=edit)))

    def test_pins_duplicate_and_malformed(self):
        def dup(doc):
            doc["R4"]["maps"][1] = dict(doc["R4"]["maps"][0])
        def short(doc):
            doc["R4"]["maps"][0]["shadow"] = doc["R4"]["maps"][0]["shadow"][:15]
        self.assertIn("pins_duplicate", codes(run_case(pins_edit=dup)))
        self.assertIn("pins_malformed", codes(run_case(pins_edit=short)))

    def test_pins_invalid_json_raises_input_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            log, dump, pins = write_run(Path(tmp))
            pins.write_text("{not json", encoding="utf-8")
            with self.assertRaises(rc.InputError):
                rc.analyze(str(log), str(dump), str(pins), FRAMES, PIP, SIZE)

    def test_size_mismatch(self):
        self.assertIn("view_size_mismatch", codes(run_case(size=(32, 64))))

    def test_frame_folder_and_stray_entries(self):
        def missing(dump):
            shutil.rmtree(dump / "f250")

        def extra(dump):
            (dump / "f999").mkdir()
            (dump / "notes.txt").write_text("x", encoding="utf-8")
        self.assertIn("frame_dir_missing", codes(run_case(dump_edit=missing)))
        self.assertIn("extra_frame", codes(run_case(dump_edit=extra)))

    def test_sun_map_length_and_high_byte(self):
        def short(dump):
            _write(dump / "f80" / "main.sun0.raw", b"\0" * 16)

        def stencil(dump):
            codes_arr = np.zeros(rc.DIMS[0] * rc.DIMS[0], dtype="<u4")
            codes_arr[7] = 0x01000000
            _write(dump / "f80" / "main.sun0.raw", codes_arr.tobytes())
        self.assertIn("raw_size_mismatch", codes(run_case(dump_edit=short)))
        self.assertIn("stencil_nonzero", codes(run_case(dump_edit=stencil)))

    def test_depth_range_and_nan(self):
        def too_big(dump):
            _write(dump / "f80" / "main.depth.raw", np.full(PIX, 1.5, "<f4").tobytes())

        def nan(dump):
            _write(dump / "f250" / "pip.depth.raw", np.full(PIX, np.nan, "<f4").tobytes())
        self.assertIn("depth_range", codes(run_case(dump_edit=too_big)))
        self.assertIn("depth_range", codes(run_case(dump_edit=nan)))

    def test_plane_length_and_nonfinite_accum(self):
        def short(dump):
            _write(dump / "f80" / "main.albedo.raw", b"\0" * 8)

        def inf_accum(play, view, planes):
            if (play, view) == (80, "main"):
                planes["accum.raw"][3, 0] = np.float16(np.inf)

        def alpha(play, view, planes):
            if (play, view) == (80, "main"):
                planes["accum.raw"][5, 3] = np.float16(1.0)
        self.assertIn("raw_size_mismatch", codes(run_case(dump_edit=short)))
        self.assertIn("nonfinite_accum", codes(run_case(planes_edit=inf_accum)))
        self.assertIn("accum_alpha_nonzero", codes(run_case(planes_edit=alpha)))


class CliTests(unittest.TestCase):
    def _argv(self, log, dump, pins, **extra):
        argv = ["--log", str(log), "--dump", str(dump), "--pins", str(pins),
                "--frames", "80,250", "--pip", "250", "--size", "64x32"]
        for key, value in extra.items():
            argv += [f"--{key}", str(value)]
        return argv

    def _run(self, argv):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = rc.main(argv)
        return code, out.getvalue(), err.getvalue()

    def test_valid_run_writes_report_and_exits_zero(self):
        with tempfile.TemporaryDirectory() as tmp:
            log, dump, pins = write_run(Path(tmp))
            out = Path(tmp) / "report.json"
            code, _, err = self._run(self._argv(log, dump, pins, output=out))
            self.assertEqual(code, 0, err)
            report = json.loads(out.read_text(encoding="utf-8"))
            self.assertEqual(report["status"], "valid")
            self.assertEqual(report["tool"], rc.TOOL)
            self.assertEqual(report["size"], {"width": W, "height": H, "pixels": PIX})

    def test_invalid_run_exits_one_and_report_lists_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            log, dump, pins = write_run(Path(tmp), accum=ALL_LIT, maps=ALL_LIT)
            out = Path(tmp) / "report.json"
            code, _, _ = self._run(self._argv(log, dump, pins, output=out))
            self.assertEqual(code, 1)
            report = json.loads(out.read_text(encoding="utf-8"))
            self.assertEqual(codes(report), ["unshadowed_would_pass"])

    def test_stdout_report_when_no_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            log, dump, pins = write_run(Path(tmp))
            code, out, _ = self._run(self._argv(log, dump, pins))
            self.assertEqual(code, 0)
            self.assertEqual(json.loads(out)["status"], "valid")

    def test_bad_arguments_exit_two(self):
        with tempfile.TemporaryDirectory() as tmp:
            log, dump, pins = write_run(Path(tmp))
            base = self._argv(log, dump, pins)
            cases = [
                ["--frames", "80,80"],
                ["--frames", "80,x"],
                ["--frames", ""],
                ["--pip", "7"],
                ["--size", "0x5"],
                ["--size", "64X32"],
                ["--size", "20000x2"],
                ["--size", "16384x4096"],
            ]
            for patch in cases:
                with self.subTest(patch=patch):
                    argv = list(base)
                    flag = patch[0]
                    i = argv.index(flag)
                    argv[i + 1] = patch[1]
                    code, _, err = self._run(argv)
                    self.assertEqual(code, 2, err)

    def test_missing_required_argument_exits_via_argparse(self):
        with self.assertRaises(SystemExit):
            self._run(["--log", "x.log"])

    def test_output_aliasing_log_is_refused_and_log_untouched(self):
        with tempfile.TemporaryDirectory() as tmp:
            log, dump, pins = write_run(Path(tmp))
            before = log.read_bytes()
            code, _, err = self._run(self._argv(log, dump, pins, output=log))
            self.assertEqual(code, 2)
            self.assertIn("aliases", err)
            self.assertEqual(log.read_bytes(), before)

    def test_output_inside_dump_root_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            log, dump, pins = write_run(Path(tmp))
            code, _, err = self._run(self._argv(log, dump, pins,
                                                output=dump / "report.json"))
            self.assertEqual(code, 2)
            self.assertIn("dump root", err)
            self.assertFalse((dump / "report.json").exists())


class ParseTests(unittest.TestCase):
    def test_frames_and_size(self):
        self.assertEqual(rc._parse_frames("80, 250", "--frames"), [80, 250])
        self.assertEqual(rc._parse_size("64x32"), (64, 32))
        for bad in ("", "80,,250", "-1", "4294967296"):
            with self.subTest(frames=bad), self.assertRaises(rc.InputError):
                rc._parse_frames(bad, "--frames")
        too_many = ",".join(str(i) for i in range(rc.MAX_FRAMES + 1))
        with self.assertRaises(rc.InputError):
            rc._parse_frames(too_many, "--frames")
        for bad in ("64", "0x32", "16385x2"):
            with self.subTest(size=bad), self.assertRaises(rc.InputError):
                rc._parse_size(bad)

    def test_num_drops_non_finite(self):
        self.assertIsNone(rc._num(float("nan")))
        self.assertIsNone(rc._num(None))
        self.assertEqual(rc._num(0.25), 0.25)


if __name__ == "__main__":
    unittest.main()
