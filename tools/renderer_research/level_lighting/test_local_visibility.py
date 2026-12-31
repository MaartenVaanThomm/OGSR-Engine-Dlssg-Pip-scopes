#!/usr/bin/env python3
"""Synthetic CPU tests for local_visibility.py and the receiver --local profile.

No assets, engine, GPU or live root: every log, pins file, depth tile and
cookie is generated into a temp directory and validated in-process through
the real receiver.analyze (local=True) and the real local_visibility
helpers. Known answers pin the RGB565 conversion, the BC1/BC2/BC3 uniform
blocks and tails, the channel order, the bilinear clamp weights, the tile
PCF taps (bilinear weights, inclusive compare, beyond-tile clear, jitter),
the row-vector projection (invalid and w<=0), the cookie FNV-1a64 join and
the direct._predict callback (ones identical, zeros kill local only).

Author: Muse Code (Muse Spark, T3 Code)
"""
import os
import struct
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

import numpy as np

import direct
import local_visibility as lv
import receiver as rc
import test_direct as td
import test_receiver as tr
from inputs import Report, decode_stream

W, H = 64, 32
PIX = W * H
PLAY, VIEW, DEV = 80, "main", 1080
SIZE = (W, H)
EDGE = 1024

SHADOW_F = [0.0] * 16
SHADOW_F[12] = SHADOW_F[13] = SHADOW_F[14] = 0.5
SHADOW_F[15] = 1.0
LMAP_F = [0.0] * 16
LMAP_F[12] = LMAP_F[13] = 0.5
IDENT_F = [1.0 if i % 5 == 0 else 0.0 for i in range(16)]

DIR = [0.0, 0.0, 1.0]
POS = [0.0, 0.0, -4.0]


def hexwords(values):
    return [td.HEX8(v) for v in values]


def spot(color, rng, spec=0.3, shadow=1, kind=2):
    return td.light_words(POS, color, spec, kind, shadow, DIR, -1.0, 1.0, rng)


def omni(color, rng, spec=0.2):
    return td.light_words(POS, color, spec, 3, 1, DIR, 0.0, 1.0, rng)


def lights_default():
    return [spot([0.5, 0.4, 0.3], 50.0),
            omni([0.4, 0.35, 0.3], 40.0),
            spot([0.45, 0.4, 0.35], 30.0)]


def vols_default():
    vols = [
        {"edge": EDGE, "counts": [1, 0, 0, 1],
         "transform": list(IDENT_F), "shadow": list(SHADOW_F),
         "lmap": list(LMAP_F)},
        {"edge": EDGE, "counts": [2, 1, 3, 0],
         "transform": list(IDENT_F), "shadow": list(SHADOW_F),
         "lmap": list(LMAP_F)},
        {"edge": EDGE, "counts": [0, 0, 0, 0],
         "transform": list(IDENT_F), "shadow": list(SHADOW_F),
         "lmap": list(LMAP_F)},
    ]
    return vols


def cookie_payload():
    return bytes([128, 64, 32, 255] * 16)


def cookie2_payload():
    return bytes([16, 200, 100, 255] * 16)


def cookie_file_bytes(payload=cookie_payload(), width=4, height=4,
                      levels=1, fmt=14):
    digest = lv.fnv1a64(payload)
    return (lv.COOKIE_STRUCT.pack(width, height, levels, fmt, digest)
            + payload), f"{digest:016x}"


def local_log_lines(dev, play, view, vols, cookie_hash, cookie2_hash=None,
                    mask=0):
    if cookie2_hash is None:
        lines = [f"LEVELLOCAL {dev} {play} {view} {len(vols)} {cookie_hash}"]
    else:
        lines = [f"LEVELLOCAL {dev} {play} {view} {len(vols)} {cookie_hash} "
                 f"{cookie2_hash} {mask & (1 << 64) - 1:016x}"
                 + (f" {mask >> 64:016x}" if mask >> 64 else "")]
    for i, vol in enumerate(vols):
        counts = " ".join(str(c) for c in vol["counts"])
        lines.append(f"LEVELLOCALVOL {dev} {play} {view} {i} "
                     f"{vol['edge']} {counts} " + " ".join(hexwords(vol["transform"])))
        lines.append(f"LEVELLOCALMAT {dev} {play} {view} {i} shadow "
                     + " ".join(hexwords(vol["shadow"])))
        lines.append(f"LEVELLOCALMAT {dev} {play} {view} {i} lmap "
                     + " ".join(hexwords(vol["lmap"])))
    return lines


def full_log(words, vols, cookie_hash, drop=(), swap_mat=False,
             edge_override=None, nvol_override=None, cookie2_hash=None,
             mask=0):
    lines = []
    lights = decode_stream(words)["lights"]
    groups = {"point": 0, "spot": 0, "shadowed": 0}
    for light in lights:
        group = 0 if light["shadow"] == 1 else (1 if light["kind"] == 1 else 2)
        groups[("shadowed", "point", "spot")[group]] += 1
    lines.append(f"LEVELIVE view {DEV} {PLAY} {VIEW} 15 1 {W} {H} 9 "
                 f"{'0' * 16} {' '.join(['00000000'] * 16)}")
    lines.append(f"LEVELLIGHT {DEV} {VIEW} {groups['point']} "
                 f"{groups['spot']} {groups['shadowed']} {td.fnv(words)}")
    for off in range(0, len(words), 16):
        chunk = words[off:off + 16]
        lines.append(f"LEVELLIGHTDATA {DEV} {VIEW} {off} "
                     + " ".join(f"{w:08x}" for w in chunk))
    lines.append(td.brdf_line(DEV, VIEW))
    lines.extend(tr.native_rows(PLAY, VIEW))
    local = local_log_lines(DEV, PLAY, VIEW, vols, cookie_hash,
                            cookie2_hash, mask)
    if edge_override is not None:
        local = [line.replace(f" {EDGE} ", f" {edge_override} ", 1)
                 if line.startswith("LEVELLOCALVOL") else line
                 for line in local]
    if nvol_override is not None:
        local[0] = (f"LEVELLOCAL {DEV} {PLAY} {VIEW} "
                    f"{nvol_override} {cookie_hash}")
    if swap_mat:
        head, rest = local[:1], local[1:]
        fixed = [head]
        for i in range(0, len(rest), 3):
            fixed += [rest[i], rest[i + 2], rest[i + 1]]
        local = fixed
    local = [line for j, line in enumerate(local) if j not in drop]
    lines.extend(local)
    return "\n".join(lines) + "\n"


def base_planes():
    ids = np.zeros(PIX, dtype="<u4")
    ids[1:] = np.arange(1, PIX, dtype="<u4")
    ids[10] = np.uint32(0x80000001)
    pos = np.zeros((PIX, 4), dtype="<f2")
    pos[1:, 0] = np.float16(0.875)
    pos[1:, 1] = np.float16(0.875)
    pos[1:, 2] = np.float16(0.8)
    alb = np.zeros((PIX, 4), dtype=np.uint8)
    alb[1:, 0], alb[1:, 1], alb[1:, 2], alb[1:, 3] = 90, 60, 30, 128
    return ids, pos, alb


def sampled_subset(ids):
    fg = np.flatnonzero(ids)
    return np.unique(np.concatenate(
        [fg[::67], np.flatnonzero(ids >= np.uint32(0x80000000))[::31]]))


class LocalRun:
    """One synthetic --local run: log, pins, planes, sun maps, tiles, cookie."""

    def __init__(self, root, light_list=None, vols=None, tiles=None,
                 cookie=True, log_hook=None, cookie2_payload=None, mask=0):
        self.root = Path(root)
        self.words = td.receipt_words(light_list if light_list is not None
                                      else lights_default())
        self.vols = vols if vols is not None else vols_default()
        self.mask = mask
        payload = cookie_payload()
        self.cookie_bytes, self.cookie_hash = cookie_file_bytes(payload)
        if cookie == "zero":
            self.cookie_hash = "0" * 16
        self.cookie2_bytes, self.cookie2_hash = None, None
        if cookie2_payload is not None:
            self.cookie2_bytes, self.cookie2_hash = \
                cookie_file_bytes(cookie2_payload)
        text = full_log(self.words, self.vols, self.cookie_hash,
                        cookie2_hash=self.cookie2_hash, mask=mask)
        if log_hook is not None:
            text = log_hook(text)
        (self.root / "run.log").write_text(text, encoding="utf-8")
        doc = tr.pins_doc()
        (self.root / "pins.json").write_text(__import__("json").dumps(doc),
                                             encoding="utf-8")
        dump = self.root / "dump" / f"f{PLAY}"
        dump.mkdir(parents=True)
        ids, pos, alb = base_planes()
        (dump / f"{VIEW}.id.raw").write_bytes(ids.tobytes())
        (dump / f"{VIEW}.position.raw").write_bytes(pos.tobytes())
        (dump / f"{VIEW}.albedo.raw").write_bytes(alb.tobytes())
        (dump / f"{VIEW}.depth.raw").write_bytes(
            np.ones(PIX, dtype="<f4").tobytes())
        for casc in (0, 1, 2):
            edge_c = rc.DIMS[casc]
            (dump / f"{VIEW}.sun{casc}.raw").write_bytes(
                np.full(edge_c * edge_c, rc.D24_MAX, dtype="<u4").tobytes())
        default_tiles = {0: np.full(EDGE * EDGE, 0x00FFFFFF, dtype="<u4"),
                         1: np.zeros(EDGE * EDGE, dtype="<u4"),
                         2: np.full(EDGE * EDGE, 0x00FFFFFF, dtype="<u4")}
        if tiles is None:
            tiles = default_tiles
        for i in range(len(self.vols)):
            (dump / f"{VIEW}.local{i}.raw").write_bytes(
                np.asarray(tiles[i], dtype="<u4").tobytes())
        (dump / f"{VIEW}.local").write_bytes(
            b"local-receipt" if len(self.vols) else b"")
        if cookie is True:
            (dump / f"{VIEW}.cookie").write_bytes(self.cookie_bytes)
        if self.cookie2_bytes is not None:
            (dump / f"{VIEW}.cookie2").write_bytes(self.cookie2_bytes)
        self.dump = self.root / "dump"
        self._finish_planes(ids, pos, alb)

    def _finish_planes(self, ids, pos, alb):
        idx = sampled_subset(ids)
        y, x = np.divmod(idx, W)
        gb = pos[idx].astype(np.float64)
        ab = alb[idx].astype(np.float64) / 255.0
        rep = Report()
        sample = SimpleNamespace(play=PLAY, view=VIEW, words=self.words,
                                 row={"dev": DEV})
        stream = decode_stream(self.words)
        checked = {"nvol": len(self.vols), "cookie": None
                   if self.cookie_hash == "0" * 16 else self.cookie_hash,
                   "cookie2": self.cookie2_hash, "cookie2Mask": self.mask,
                   "volumes": [
                       {"ordinal": i, "edge": v["edge"], "counts": v["counts"],
                        "shadow": np.array(v["shadow"], dtype=np.float64)
                        .reshape(4, 4),
                        "lmap": np.array(v["lmap"], dtype=np.float64)
                        .reshape(4, 4)} for i, v in enumerate(self.vols)]}
        scales, _ = lv.prepare_view(rep, self.dump, sample, stream, gb,
                                    x.astype(np.float64), y.astype(np.float64),
                                    W, H, checked)
        assert rep.failures == [], rep.failures
        self.checked = checked
        sun, local = direct._predict(x.astype(np.float64), y.astype(np.float64),
                                     gb, ab, np.asarray(self.words, dtype="<u4"),
                                     np.array(td.RESP),
                                     np.array(td.SUNU)[:3].copy(), W, H,
                                     light_scale=lv.callback_for(scales))
        acc = np.zeros((PIX, 4), dtype="<f2")
        acc[idx, :3] = (sun + local).astype("<f2")
        (self.dump / f"f{PLAY}" / f"{VIEW}.accum.raw").write_bytes(acc.tobytes())

    def analyze(self, local=True):
        return rc.analyze(str(self.root / "run.log"), str(self.dump),
                          str(self.root / "pins.json"), [PLAY], [], SIZE,
                          local=local)


class UnitTests(unittest.TestCase):
    def test_rgb565_known(self):
        self.assertEqual(lv.rgb565_to_rgb888(0xF800), (255, 0, 0))
        self.assertEqual(lv.rgb565_to_rgb888(0x07E0), (0, 255, 0))
        self.assertEqual(lv.rgb565_to_rgb888(0x001F), (0, 0, 255))
        self.assertEqual(lv.rgb565_to_rgb888(0xFFFF), (255, 255, 255))
        self.assertEqual(lv.rgb565_to_rgb888(0x0000), (0, 0, 0))

    def test_bc1_uniform_and_transparent(self):
        red, blue = 0xF800, 0x001F
        block = struct.pack("<HHI", red, blue, 0x00000000)
        img = lv._decode_bc1_block(block, 0)
        self.assertTrue((img == np.array([255, 0, 0], dtype=np.uint8)).all())
        block = struct.pack("<HHI", blue, red, 0xFFFFFFFF)
        img = lv._decode_bc1_block(block, 0)
        self.assertTrue((img == 0).all())

    def test_bc2_bc3_uniform_and_tails(self):
        red = 0xF800
        color = struct.pack("<HHI", red, 0x001F, 0x00000000)
        for filler in (b"\x00" * 8, b"\xFF" * 8):
            info = {"width": 4, "height": 4, "format": "BC3" if filler[0] else "BC2",
                    "payload": filler + color}
            rgb = lv.decode_mip0(info)
            self.assertEqual(rgb.shape, (4, 4, 3))
            self.assertTrue((rgb == np.array([1.0, 0.0, 0.0])).all())
        info = {"width": 6, "height": 6, "format": "BC1",
                "payload": struct.pack("<HHI", red, 0x001F, 0) * 4}
        rgb = lv.decode_mip0(info)
        self.assertEqual(rgb.shape, (6, 6, 3))
        self.assertTrue((rgb == np.array([1.0, 0.0, 0.0])).all())

    def test_channel_order(self):
        px = bytes([10, 20, 30, 255, 40, 50, 60, 255])
        self.assertTrue((lv.decode_mip0({"width": 2, "height": 1,
                                         "format": "RGBA8",
                                         "payload": px})[0, 0]
                         == np.array([10, 20, 30]) / 255.0).all())
        self.assertTrue((lv.decode_mip0({"width": 2, "height": 1,
                                         "format": "BGRA8",
                                         "payload": px})[0, 0]
                         == np.array([30, 20, 10]) / 255.0).all())
        self.assertTrue((lv.decode_mip0({"width": 2, "height": 1,
                                         "format": "BGRX8",
                                         "payload": px})[0, 1]
                         == np.array([60, 50, 40]) / 255.0).all())

    def test_bilinear_clamp_weights(self):
        img = np.array([[[0.0], [1.0]], [[2.0], [3.0]]])
        at = lambda v: float(np.ravel(np.asarray(v, dtype=np.float64))[0])
        self.assertAlmostEqual(at(lv.bilinear_clamp(img, 0.5, 0.5)), 1.5)
        self.assertAlmostEqual(at(lv.bilinear_clamp(img, 0.25, 0.25)), 0.0)
        self.assertAlmostEqual(at(lv.bilinear_clamp(img, -1.0, -1.0)), 0.0)
        self.assertAlmostEqual(at(lv.bilinear_clamp(img, 2.0, 2.0)), 3.0)

    def test_pcf_known(self):
        edge = 4
        lit = np.full((edge, edge), 0x00FFFFFF, dtype=np.int64)
        dark = np.zeros((edge, edge), dtype=np.int64)
        self.assertEqual(float(lv.pcf_tile(lit, 0.5, 0.5, 0.5, edge)), 1.0)
        self.assertEqual(float(lv.pcf_tile(dark, 0.5, 0.5, 0.5, edge)), 0.0)
        # Inclusive compare: zref exactly on the stored depth hits.
        half = np.full((edge, edge), 0x007FFFFF, dtype=np.int64)
        self.assertEqual(
            float(lv.pcf_tile(half, 0.5, 0.5, 0x7FFFFF / lv.D24_MAX, edge)), 1.0)
        # Beyond-tile taps read clear.
        self.assertEqual(float(lv.pcf_tile(dark, 2.0, 0.5, 0.99, edge)), 1.0)
        # Non-finite coords fail closed.
        self.assertEqual(float(lv.pcf_tile(lit, np.nan, 0.5, 0.5, edge)), 0.0)
        # Centered half/half pattern pins the bilinear weights with jitter.
        tx = 0.5 * 2 + lv.JITTER[0] - 0.5
        ty = 0.5 * 2 + lv.JITTER[1] - 0.5
        tile = np.array([[0x00FFFFFF, 0], [0, 0x00FFFFFF]], dtype=np.int64)
        got = float(lv.pcf_tile(tile, 0.5, 0.5, 0.5, 2))
        self.assertAlmostEqual(got, (1 - tx) * (1 - ty) + tx * ty, places=9)

    def test_projection_guards(self):
        shadow = np.array(SHADOW_F, dtype=np.float64).reshape(4, 4)
        lmap = np.array(LMAP_F, dtype=np.float64).reshape(4, 4)
        tile = np.full((8, 8), 0x00FFFFFF, dtype=np.int64)
        p4 = np.array([[1.0, 2.0, 3.0, 1.0]])
        scale, vis = lv.volume_scales(shadow, lmap, tile, 8, False, None, p4)
        self.assertEqual(float(vis[0]), 1.0)
        self.assertTrue((scale[0] == 1.0).all())
        bad = shadow.copy()
        bad[3, 3] = 0.0  # w == 0
        scale, vis = lv.volume_scales(bad, lmap, tile, 8, False, None, p4)
        self.assertTrue((scale == 0.0).all() and (vis == 0.0).all())
        bad = shadow.copy()
        bad[0, 0] = np.nan
        scale, vis = lv.volume_scales(bad, lmap, tile, 8, False, None, p4)
        self.assertTrue((scale == 0.0).all() and (vis == 0.0).all())
        scale, vis = lv.volume_scales(shadow, lmap, tile, 8, True, None, p4)
        self.assertTrue((scale == 0.0).all())

    def test_cookie_scale_and_fnv(self):
        self.assertEqual(lv.fnv1a64(b""), 14695981039346656037)
        self.assertEqual(lv.fnv1a64(b"foobar"), 0x85944171F73967E8)
        payload = cookie_payload()
        info = {"width": 4, "height": 4, "levels": 1, "format": "RGBA8",
                "hash": 0, "payload": payload}
        rgb = lv.decode_mip0(info)
        shadow = np.array(SHADOW_F, dtype=np.float64).reshape(4, 4)
        lmap = np.array(LMAP_F, dtype=np.float64).reshape(4, 4)
        tile = np.full((8, 8), 0x00FFFFFF, dtype=np.int64)
        p4 = np.array([[1.0, 2.0, 3.0, 1.0]])
        scale, _ = lv.volume_scales(shadow, lmap, tile, 8, False, rgb, p4)
        want = (np.array([128, 64, 32]) / 255.0) ** 2.2
        self.assertTrue(np.abs(scale[0] - want).max() < 1e-12)
        bad_uv = lmap.copy()
        bad_uv[:, :] = np.nan
        scale, _ = lv.volume_scales(shadow, bad_uv, tile, 8, False, rgb, p4)
        self.assertTrue((scale == 0.0).all())

    def test_parse_errors(self):
        rep = Report()
        with self.assertRaises(ValueError):
            lv.parse_local_row("LEVELLOCAL 1 2 main 3".split())
        with self.assertRaises(ValueError):
            lv.parse_local_row(
                f"LEVELLOCAL 1 2 side 3 {'0' * 16}".split())
        with self.assertRaises(ValueError):
            lv.parse_local_row(
                f"LEVELLOCAL 1 2 main 3 {'0' * 15}X".split())
        with self.assertRaises(ValueError):
            lv.parse_vol_row("LEVELLOCALVOL 1 2 main 0 1024 0 0 0 0".split())
        with self.assertRaises(ValueError):
            lv.parse_mat_row(
                ("LEVELLOCALMAT 1 2 main 0 bogus " + " ".join(["00000000"] * 16)).split())
        with self.assertRaises(ValueError):
            lv.parse_vol_row(
                ("LEVELLOCALVOL 1 2 main 0 1024 0 0 0 0 "
                 + " ".join(["7FC00000"] + ["00000000"] * 15)).split())
        self.assertEqual(rep.failures, [])

    def test_predict_callback(self):
        ids, pos, alb = base_planes()
        idx = sampled_subset(ids)
        y, x = np.divmod(idx, W)
        words = td.receipt_words(lights_default())
        gb = pos[idx].astype(np.float64)
        ab = alb[idx].astype(np.float64) / 255.0
        args = (x.astype(np.float64), y.astype(np.float64), gb, ab,
                np.asarray(words, dtype="<u4"), np.array(td.RESP),
                np.array(td.SUNU)[:3].copy(), W, H)
        sun0, local0 = direct._predict(*args)
        sun1, local1 = direct._predict(*args, light_scale=lambda i, inds: 1.0)
        self.assertTrue(np.abs(sun0 - sun1).max() == 0.0)
        self.assertTrue(np.abs(local0 - local1).max() == 0.0)
        sun2, local2 = direct._predict(*args, light_scale=lambda i, inds: 0.0)
        self.assertTrue(np.abs(sun2 - sun0).max() == 0.0)
        self.assertTrue((local2 == 0.0).all())
        self.assertTrue(np.abs(local0).max() > 0.0)


# GPT-6.3 Astra: each synthetic fixture belongs to the test that created it.
class FixtureTests(unittest.TestCase):
    def fixture_dir(self, prefix):
        root = None
        if os.name == "nt":
            for drive in ("D", "E"):
                project = Path(drive + ":/BzExcluded/R5")
                if project.is_dir():
                    root = project / "R5-Scratch" / "DX12" / "local_visibility"
                    root.mkdir(parents=True, exist_ok=True)
                    break
        tmp = tempfile.TemporaryDirectory(prefix=prefix, dir=root)
        self.addCleanup(tmp.cleanup)
        return tmp.name


class ProfileTests(FixtureTests):
    def test_valid_run(self):
        folder = self.fixture_dir(prefix="lvlv_valid_")
        run = LocalRun(folder)
        report = run.analyze()
        self.assertEqual(report["status"], "valid", report["failures"])
        view = report["views"][0]
        self.assertTrue(view["complete"])
        local = view["local"]
        self.assertEqual(local["volumes"], 3)
        self.assertTrue(local["cookie"])
        self.assertEqual(local["pairs"],
                         view["samples"] * 3)
        self.assertEqual(local["occluded"] + local["partial"] + local["lit"],
                         local["pairs"])
        self.assertGreater(local["suppressed_over_001"], 0)
        totals = report["local_totals"]
        self.assertEqual(totals["pairs"], local["pairs"])
        self.assertEqual(totals["suppressed_over_001"],
                         local["suppressed_over_001"])
        self.assertEqual(totals["cookie_views"], 1)

    def test_default_profile_ignores_local(self):
        # The default profile never reads the local rows or tiles, so the
        # unscaled replay cannot explain the locally shadowed accum: it must
        # report receiver_mismatch with no local keys anywhere.
        folder = self.fixture_dir(prefix="lvlv_def_")
        run = LocalRun(folder)
        report = run.analyze(local=False)
        self.assertEqual(report["status"], "invalid")
        self.assertIn("receiver_mismatch", self.codes(report))
        self.assertNotIn("local", report["views"][0])
        self.assertNotIn("local_totals", report)

    def test_zero_volume_run(self):
        # Nothing to scale: the join succeeds with zero pairs, but the run
        # is invalid with only unshadowed_would_pass, because suppressing an
        # empty prefix changes nothing.
        folder = self.fixture_dir(prefix="lvlv_zero_")
        point = td.light_words([0.0, 0.0, 6.0], [0.5, 0.4, 0.3], 0.3, 1, 0,
                               [0.0, 0.0, 0.0], 0.0, 1.0, 50.0)
        run = LocalRun(folder, light_list=[point], vols=[],
                       tiles={}, cookie="zero")
        report = run.analyze()
        self.assertEqual(report["status"], "invalid")
        self.assertEqual(self.codes(report), ["unshadowed_would_pass"])
        view = report["views"][0]
        self.assertTrue(view["complete"])
        local = view["local"]
        self.assertEqual(local["volumes"], 0)
        self.assertFalse(local["cookie"])
        self.assertEqual(local["pairs"], 0)
        self.assertEqual(local["suppressed_over_001"], 0)

    def test_suppressed_isolates_prefix(self):
        # Two lit OmniFace volumes replay exactly unscaled, so the prefix
        # delta is zero even though the bright unshadowed point light makes
        # the naive abs(local) large. The report must carry the prefix delta
        # (zero), and the only failure is the unexercised run gate.
        folder = self.fixture_dir(prefix="lvlv_iso_")
        lights = [omni([0.4, 0.35, 0.3], 50.0), omni([0.4, 0.35, 0.3], 40.0),
                  td.light_words([0.0, 0.0, 6.0], [0.9, 0.8, 0.7], 0.3, 1, 0,
                                 [0.0, 0.0, 0.0], 0.0, 1.0, 50.0)]
        vols = [dict(v) for v in vols_default()[:2]]
        tiles = {0: np.full(EDGE * EDGE, 0x00FFFFFF, dtype="<u4"),
                 1: np.full(EDGE * EDGE, 0x00FFFFFF, dtype="<u4")}
        run = LocalRun(folder, light_list=lights, vols=vols, tiles=tiles,
                       cookie="zero")
        report = run.analyze()
        self.assertEqual(report["status"], "invalid")
        self.assertEqual(self.codes(report), ["unshadowed_would_pass"])
        view = report["views"][0]
        self.assertTrue(view["complete"])
        local = view["local"]
        self.assertFalse(local["cookie"])
        self.assertEqual(local["suppressed_over_001"], 0)
        acc = np.frombuffer(
            (run.dump / f"f{PLAY}" / f"{VIEW}.accum.raw").read_bytes(),
            dtype="<f2").reshape(PIX, 4)
        self.assertGreater(float(np.abs(acc[:, :3]).max()), 0.05)

    def hostile(self, **kwargs):
        folder = self.fixture_dir(prefix="lvlv_hostile_")
        run = LocalRun(folder, **kwargs)
        return run.analyze()

    def codes(self, report):
        return [failure["code"] for failure in report["failures"]]

    def test_hostile_rows(self):
        report = self.hostile(
            log_hook=lambda text: "\n".join(
                line for line in text.splitlines()
                if not line.startswith("LEVELLOCALVOL") or " main 1 " not in line)
            + "\n")
        self.assertIn("local_count", self.codes(report))
        folder = self.fixture_dir(prefix="lvlv_h2_")
        run = LocalRun(folder)
        lines = (run.root / "run.log").read_text(encoding="utf-8").splitlines()
        for j, line in enumerate(lines):
            if line.startswith("LEVELLOCALVOL") and " main 1 " in line:
                parts = line.split()
                parts[4] = "5"
                lines[j] = " ".join(parts)
        (run.root / "run.log").write_text("\n".join(lines) + "\n",
                                          encoding="utf-8")
        self.assertIn("local_order", self.codes(run.analyze()))
        # Header count 2 vs 3 receipt prefix lights: the header-vs-receipt
        # join fails first with local_prefix.
        report = self.hostile(
            log_hook=lambda text: text.replace("LEVELLOCAL 1080 80 main 3",
                                               "LEVELLOCAL 1080 80 main 2"))
        self.assertIn("local_prefix", self.codes(report))
        report = self.hostile(
            log_hook=lambda text: text.replace(" main 0 1024 ", " main 0 512 "))
        self.assertIn("local_edge", self.codes(report))

    def test_hostile_prefix_and_cookie(self):
        bad = [td.light_words(POS, [0.5, 0.4, 0.3], 0.3, 1, 1,
                              [0.0, 0.0, 0.0], 0.0, 1.0, 50.0)]
        bad += lights_default()[1:]
        report = self.hostile(light_list=bad)
        self.assertIn("local_prefix", self.codes(report))
        report = self.hostile(cookie="zero")
        self.assertIn("local_cookie_missing", self.codes(report))
        folder = self.fixture_dir(prefix="lvlv_hc_")
        run = LocalRun(folder)
        cookie = run.dump / f"f{PLAY}" / f"{VIEW}.cookie"
        data = bytearray(cookie.read_bytes())
        data[lv.COOKIE_HEADER_BYTES] ^= 0xFF
        cookie.write_bytes(bytes(data))
        self.assertIn("local_cookie_mismatch", self.codes(run.analyze()))
        folder2 = self.fixture_dir(prefix="lvlv_hn_")
        run2 = LocalRun(folder2)
        lines = (run2.root / "run.log").read_text(encoding="utf-8").splitlines()
        lines = [line for line in lines
                 if not line.startswith(("LEVELLOCAL", "LEVELLOCALVOL",
                                          "LEVELLOCALMAT"))]
        (run2.root / "run.log").write_text("\n".join(lines) + "\n",
                                            encoding="utf-8")
        self.assertIn("local_missing", self.codes(run2.analyze()))

    def test_hostile_files(self):
        folder = self.fixture_dir(prefix="lvlv_hf_")
        run = LocalRun(folder)
        (run.dump / f"f{PLAY}" / f"{VIEW}.local9.raw").write_bytes(b"\x00" * 16)
        self.assertIn("local_extra_file", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_hs_")
        run = LocalRun(folder)
        tile = run.dump / f"f{PLAY}" / f"{VIEW}.local0.raw"
        data = bytearray(tile.read_bytes())
        data[3] = 0x01
        tile.write_bytes(bytes(data))
        self.assertIn("local_stencil", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_hm_")
        run = LocalRun(folder)
        (run.dump / f"f{PLAY}" / f"{VIEW}.local1.raw").unlink()
        self.assertIn("local_map_read", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_hn2_")
        run = LocalRun(folder)
        tile = run.dump / f"f{PLAY}" / f"{VIEW}.local2.raw"
        data = bytearray(tile.read_bytes())
        data[0] = 0x00
        tile.write_bytes(bytes(data))
        self.assertIn("local_not_clear", self.codes(run.analyze()))

    def test_receipt_files(self):
        # The <view>.local companion draw receipt is required (presence
        # only) with the real name, including for 0-volume views.
        folder = self.fixture_dir(prefix="lvlv_r_missing_")
        run = LocalRun(folder)
        (run.dump / f"f{PLAY}" / f"{VIEW}.local").unlink()
        self.assertIn("local_map_read", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_r_dir_")
        run = LocalRun(folder)
        receipt = run.dump / f"f{PLAY}" / f"{VIEW}.local"
        receipt.unlink()
        receipt.mkdir()
        self.assertIn("local_map_read", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_r_link_")
        run = LocalRun(folder)
        receipt = run.dump / f"f{PLAY}" / f"{VIEW}.local"
        target = run.dump / f"f{PLAY}" / f"{VIEW}.local0.raw"
        receipt.unlink()
        try:
            receipt.symlink_to(target)
        except OSError:
            self.skipTest("symlinks unavailable")
        self.assertIn("local_map_read", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_r_extra_")
        run = LocalRun(folder)
        (run.dump / f"f{PLAY}" / f"{VIEW}.local.bak").write_bytes(b"extra")
        self.assertIn("local_extra_file", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_r_extra0_")
        run = LocalRun(folder)
        (run.dump / f"f{PLAY}" / f"{VIEW}.local0").write_bytes(b"extra")
        self.assertIn("local_extra_file", self.codes(run.analyze()))

    def test_tamper_trips_gate(self):
        folder = self.fixture_dir(prefix="lvlv_tamper_")
        run = LocalRun(folder)
        tile = run.dump / f"f{PLAY}" / f"{VIEW}.local0.raw"
        data = np.frombuffer(tile.read_bytes(), dtype="<u4").reshape(EDGE, EDGE)
        data = data.copy()
        data[511:513, 511:513] = np.uint32(0)
        tile.write_bytes(data.tobytes())
        report = run.analyze()
        self.assertIn("receiver_mismatch", self.codes(report))

    def test_cli_local_flag(self):
        import contextlib
        import io
        folder = self.fixture_dir(prefix="lvlv_cli_")
        run = LocalRun(folder)
        out = str(Path(folder) / "report.json")
        base = ["--log", str(run.root / "run.log"), "--dump", str(run.dump),
                "--pins", str(run.root / "pins.json"), "--frames", str(PLAY),
                "--size", f"{W}x{H}", "--output", out]
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(rc.main(base + ["--local"]), 0)
            # The default profile cannot explain the locally shadowed accum.
            self.assertEqual(rc.main(base), 1)


def replay_args(run):
    ids, pos, alb = base_planes()
    idx = sampled_subset(ids)
    y, x = np.divmod(idx, W)
    gb = pos[idx].astype(np.float64)
    sample = SimpleNamespace(play=PLAY, view=VIEW, words=run.words,
                             row={"dev": DEV})
    return sample, decode_stream(run.words), gb, x.astype(np.float64), \
        y.astype(np.float64)


class TwoCookieTests(FixtureTests):
    """Two projected cookies per view: the 8-token LEVELLOCAL row, the
    cookie2 mask join, the exact file set and mask-selected replay."""

    def two_vols(self):
        return [
            {"edge": EDGE, "counts": [1, 0, 0, 1], "transform": list(IDENT_F),
             "shadow": list(SHADOW_F), "lmap": list(LMAP_F)},
            {"edge": EDGE, "counts": [2, 1, 3, 0], "transform": list(IDENT_F),
             "shadow": list(SHADOW_F), "lmap": list(LMAP_F)},
            {"edge": EDGE, "counts": [1, 1, 0, 1], "transform": list(IDENT_F),
             "shadow": list(SHADOW_F), "lmap": list(LMAP_F)},
        ]

    def clear_tiles(self, n=3):
        return {i: np.full(EDGE * EDGE, 0x00FFFFFF, dtype="<u4")
                for i in range(n)}

    def valid_two(self, **kwargs):
        folder = self.fixture_dir(prefix="lvlv_2c_")
        kwargs.setdefault("vols", self.two_vols())
        kwargs.setdefault("tiles", self.clear_tiles())
        kwargs.setdefault("cookie2_payload", cookie2_payload())
        kwargs.setdefault("mask", 0b100)
        return LocalRun(folder, **kwargs)

    def codes(self, report):
        return [failure["code"] for failure in report["failures"]]

    def test_parse_forms(self):
        row6 = lv.parse_local_row(
            f"LEVELLOCAL 1 2 main 3 {'ab' * 8}".split())
        self.assertIsNone(row6["cookie2"])
        self.assertEqual(row6["cookie2Mask"], 0)
        row8 = lv.parse_local_row(
            f"LEVELLOCAL 1 2 main 3 {'ab' * 8} {'cd' * 8} "
            "0000000000000004".split())
        self.assertEqual(row8["cookie2"], "cd" * 8)
        self.assertEqual(row8["cookie2Mask"], 4)
        # Claude Sonnet 5.6: bits 64 and up arrive as a ninth word.
        row9 = lv.parse_local_row(
            f"LEVELLOCAL 1 2 main 80 {'ab' * 8} {'cd' * 8} 8000000000000000 0000000000008001".split())
        self.assertEqual(row9["cookie2Mask"], (1 << 63) | (1 << 64) | (1 << 79))
        with self.assertRaises(ValueError):
            lv.parse_local_row(
                f"LEVELLOCAL 1 2 main 80 {'ab' * 8} {'cd' * 8} {'0' * 16} {'0' * 16}".split())
        with self.assertRaises(ValueError):
            lv.parse_local_row(
                f"LEVELLOCAL 1 2 main 3 {'ab' * 8} {'cd' * 8}".split())
        with self.assertRaises(ValueError):
            lv.parse_local_row(
                f"LEVELLOCAL 1 2 main 3 {'ab' * 8} {'CD' * 8} "
                "0000000000000004".split())
        with self.assertRaises(ValueError):
            lv.parse_local_row(
                f"LEVELLOCAL 1 2 main 3 {'ab' * 8} {'cd' * 8} "
                "000000000000000F".split())

    def test_valid_two_cookie_run(self):
        run = self.valid_two()
        report = run.analyze()
        self.assertEqual(report["status"], "valid", report["failures"])
        local = report["views"][0]["local"]
        self.assertEqual(local["volumes"], 3)
        self.assertTrue(local["cookie"])
        self.assertEqual(local["pairs"], report["views"][0]["samples"] * 3)
        self.assertEqual(local["occluded"] + local["partial"] + local["lit"],
                         local["pairs"])
        self.assertGreater(local["suppressed_over_001"], 0)

    def test_mask_selects_cookie2(self):
        # The same tiles replayed with the mask bit cleared must change only
        # the masked Spot volume: bit 2 selects cookie2 for ordinal 2.
        run = self.valid_two()
        sample, stream, gb, x, y = replay_args(run)
        rep = Report()
        masked, _ = lv.prepare_view(rep, run.dump, sample, stream, gb, x, y,
                                    W, H, run.checked)
        self.assertEqual(rep.failures, [])
        plain, _ = lv.prepare_view(rep, run.dump, sample, stream, gb, x, y,
                                   W, H,
                                   dict(run.checked, cookie2Mask=0))
        self.assertEqual(rep.failures, [])
        self.assertGreater(float(np.abs(masked[2] - plain[2]).max()), 1e-6)
        self.assertEqual(float(np.abs(masked[0] - plain[0]).max()), 0.0)
        self.assertEqual(float(np.abs(masked[1] - plain[1]).max()), 0.0)

    def test_hostile_mask_bits(self):
        for mask in (0b001, 0b010, 1 << 5, 1 << 63, 1 << 64, 1 << 79, 0):
            run = self.valid_two(mask=mask)
            self.assertIn("local_mask", self.codes(run.analyze()),
                          f"mask {mask:#x}")

    def test_hostile_hashes(self):
        run = self.valid_two(cookie2_payload=cookie_payload())
        self.assertIn("local_cookie_duplicate", self.codes(run.analyze()))

        def zero_cookie2(text):
            out = []
            for line in text.splitlines():
                parts = line.split()
                if parts and parts[0] == "LEVELLOCAL" and len(parts) == 8:
                    parts[6] = "0" * 16
                    line = " ".join(parts)
                out.append(line)
            return "\n".join(out) + "\n"

        run = self.valid_two(log_hook=zero_cookie2)
        self.assertIn("local_cookie2_missing", self.codes(run.analyze()))

    def test_omniface_only_rejects_second_cookie(self):
        folder = self.fixture_dir(prefix="lvlv_2c_omni_")
        lights = [omni([0.4, 0.35, 0.3], 50.0), omni([0.4, 0.35, 0.3], 40.0)]
        vols = [dict(v, counts=[1, 0, 0, 1]) for v in self.two_vols()[:2]]
        run = LocalRun(folder, light_list=lights, vols=vols,
                       tiles=self.clear_tiles(2), cookie="zero",
                       cookie2_payload=cookie2_payload(), mask=0b10)
        self.assertIn("local_cookie_unexpected", self.codes(run.analyze()))

    def test_single_spot_rejects_mask(self):
        folder = self.fixture_dir(prefix="lvlv_2c_one_")
        point = td.light_words([0.0, 0.0, 6.0], [0.5, 0.4, 0.3], 0.3, 1, 0,
                               [0.0, 0.0, 0.0], 0.0, 1.0, 50.0)
        run = LocalRun(folder, light_list=[spot([0.5, 0.4, 0.3], 50.0),
                                           point],
                       vols=self.two_vols()[:1], tiles=self.clear_tiles(1),
                       cookie2_payload=cookie2_payload(), mask=0b001)
        self.assertIn("local_mask", self.codes(run.analyze()))

    def test_hostile_cookie2_files(self):
        folder = self.fixture_dir(prefix="lvlv_2c_nofile_")
        run = self.valid_two()
        (run.dump / f"f{PLAY}" / f"{VIEW}.cookie2").unlink()
        self.assertIn("local_cookie_read", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_2c_stray_")
        run = LocalRun(folder)
        (run.dump / f"f{PLAY}" / f"{VIEW}.cookie2").write_bytes(b"stray")
        self.assertIn("local_extra_file", self.codes(run.analyze()))
        folder = self.fixture_dir(prefix="lvlv_2c_bad_")
        run = self.valid_two()
        cookie2 = run.dump / f"f{PLAY}" / f"{VIEW}.cookie2"
        data = bytearray(cookie2.read_bytes())
        data[lv.COOKIE_HEADER_BYTES] ^= 0xFF
        cookie2.write_bytes(bytes(data))
        self.assertIn("local_cookie_mismatch", self.codes(run.analyze()))

    def test_single_cookie_api_unchanged(self):
        # Old positional calls keep working: no cookie2 anywhere.
        folder = self.fixture_dir(prefix="lvlv_2c_api_")
        run = LocalRun(folder)
        rep = Report()
        self.assertTrue(lv.check_local_files(rep, run.dump, PLAY, VIEW,
                                             len(run.vols),
                                             run.cookie_hash))
        info = lv.load_cookie(rep, run.dump, PLAY, VIEW, run.cookie_hash)
        self.assertIsNotNone(info)
        self.assertEqual(rep.failures, [])


if __name__ == "__main__":
    unittest.main()
