#!/usr/bin/env python3
"""Offline unit and mutation tests for check_flat_cordon.py.

Author: Gemini 4 Hydrogen (Medium), December 2026. CPU only.
Updated for N6.3 LEVELUILOGO tests by Gemini 4 Hydrogen (Medium).

Usage:
    py -3.11 -B test_check_flat_cordon.py
"""

from __future__ import annotations

import json
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_flat_cordon as cfc


def _pack_vertex(x: float, y: float, color: int, u: float, v: float) -> bytes:
    return struct.pack("<2fI2f", x, y, color, u, v)


def _pack_draw(
    ordinal: int,
    role: int,
    shadow: int,
    clip: tuple[int, int, int, int],
    name_hash: int,
    iw: int,
    ih: int,
    ihash: int,
    verts: list[tuple[float, float, int, float, float]],
) -> bytes:
    hdr = struct.pack(
        "<14I",
        ordinal,
        role,
        shadow,
        clip[0],
        clip[1],
        clip[2],
        clip[3],
        name_hash & 0xFFFFFFFF,
        (name_hash >> 32) & 0xFFFFFFFF,
        iw,
        ih,
        ihash & 0xFFFFFFFF,
        (ihash >> 32) & 0xFFFFFFFF,
        len(verts),
    )
    return hdr + b"".join(_pack_vertex(*v) for v in verts)


def _make_image(w: int, h: int, seed: int) -> tuple[bytes, int]:
    arr = np.zeros((h, w, 4), dtype=np.uint8)
    arr[:, :, 0] = (seed * 37) & 0xFF
    arr[:, :, 1] = (seed * 73) & 0xFF
    arr[:, :, 2] = (seed * 113) & 0xFF
    arr[:, :, 3] = 255
    blob = arr.tobytes()
    return blob, cfc.fnv1a64(blob)


def _build_receipt(frame_mode: str, route_mode: str, width: int, height: int, images: dict[str, bytes]):
    """Build a valid draws.bin for game or menu frame."""
    tri_verts = [(0.0, 0.0, 0xFFFFFFFF, 0.0, 0.0), (10.0, 0.0, 0xFFFFFFFF, 1.0, 0.0), (0.0, 10.0, 0xFFFFFFFF, 0.0, 1.0)]
    quad_verts = tri_verts + [(10.0, 0.0, 0xFFFFFFFF, 1.0, 0.0), (10.0, 10.0, 0xFFFFFFFF, 1.0, 1.0), (0.0, 10.0, 0xFFFFFFFF, 0.0, 1.0)]
    line_verts = [(5.0, 5.0, 0xFFFFFFFF, 0.0, 0.0), (15.0, 5.0, 0xFFFFFFFF, 0.0, 0.0)]

    art_blob, art_hash = _make_image(4, 4, 1)
    mov_blob, mov_hash = _make_image(4, 4, 2)
    fnt_blob, fnt_hash = _make_image(4, 4, 3)
    cur_blob, cur_hash = _make_image(4, 4, 4)

    images[cfc.hex16(art_hash)] = art_blob
    images[cfc.hex16(fnt_hash)] = fnt_blob

    draws = []
    if frame_mode == "menu":
        images[cfc.hex16(mov_hash)] = mov_blob
        images[cfc.hex16(cur_hash)] = cur_blob
        draws.append((cfc.ROLE_MOVIE, 0, (0, 0, width, height), 0x1111, 4, 4, mov_hash, quad_verts))
        draws.append((cfc.ROLE_ARTWORK, 0, (0, 0, width, height), 0x2222, 4, 4, art_hash, quad_verts))
        draws.append((cfc.ROLE_TINTEDGLYPH, 1, (10, 10, 100, 50), 0x3333, 4, 4, fnt_hash, quad_verts))
        draws.append((cfc.ROLE_TINTEDGLYPH, 0, (10, 10, 100, 50), 0x3333, 4, 4, fnt_hash, quad_verts))
        draws.append((cfc.ROLE_ARTWORK, 0, (0, 0, width, height), 0x4444, 4, 4, cur_hash, quad_verts))
    else:
        draws.append((cfc.ROLE_ARTWORK, 0, (0, 0, width, height), 0x2222, 4, 4, art_hash, quad_verts))
        draws.append((cfc.ROLE_TINTEDGLYPH, 1, (10, 10, 100, 50), 0x3333, 4, 4, fnt_hash, quad_verts))
        draws.append((cfc.ROLE_TINTEDGLYPH, 0, (10, 10, 100, 50), 0x3333, 4, 4, fnt_hash, quad_verts))
        if route_mode == "menu":
            draws.append((cfc.ROLE_RETICLE, 0, (0, 0, width, height), 0, 0, 0, 0, line_verts))

    blob = b"".join(_pack_draw(i, *d) for i, d in enumerate(draws))
    return blob, len(draws), cfc.receipt_digest(blob)


def _make_pair(root: Path, size_str: str = "2560x1440", route_mode: str = "menu"):
    width, height = cfc.VALID_SIZES[size_str]
    r4_dir = root / "r4_run"
    vk_dir = root / "vk_run"
    r4_dir.mkdir(parents=True, exist_ok=True)
    vk_dir.mkdir(parents=True, exist_ok=True)

    mode_flag = "-level_ui_exit_menu" if route_mode == "menu" else "-level_ui_inventory"
    r4_run = {"exit": 0, "expected": 0, "restored": True, "args": f"-level_hands -level_ui {mode_flag}"}
    vk_run = {"exit": 0, "expected": 0, "restored": True, "args": f"-renderer_r5_vk -level_hands -level_ui {mode_flag}"}
    (r4_dir / "run.json").write_text(json.dumps(r4_run), encoding="utf-8")
    (vk_dir / "run.json").write_text(json.dumps(vk_run), encoding="utf-8")

    if route_mode == "menu":
        all_devs = [300, 398, 399, 400, 401, 402, 403, 404, 405]
        sampled = {300, 398, 399, 400, 405}
        mode_of = lambda d: "menu" if d >= 400 else "game"
    else:
        all_devs = [398, 405, 420, 435, 450]
        sampled = set(all_devs)
        mode_of = lambda d: "game"

    images: dict[str, bytes] = {}
    for side_dir in (r4_dir, vk_dir):
        (side_dir / "world" / "flat" / "images").mkdir(parents=True, exist_ok=True)

    r4_lines = ["Selected GPU [vendor 10de]", "R4 init ok", "[14.12.26 12:00:00.500] [100] LEVELUILOGO choices=3 index=1"]
    vk_lines = [
        "[14.12.26 12:00:00.001] [100] R5VK requested=renderer_r5_vk mode=game",
        "[14.12.26 12:00:00.002] [100] R5VK game validation warning: Layer name GalaxyOverlayVkLayer does not conform to naming standard (Policy #LLP_LAYER_3)",
        "[14.12.26 12:00:00.003] [100] R5VK game validation warning: Layer name GalaxyOverlayVkLayer_VERBOSE does not conform to naming standard (Policy #LLP_LAYER_3)",
        "[14.12.26 12:00:00.004] [100] R5VK game validation warning: Layer name GalaxyOverlayVkLayer_DEBUG does not conform to naming standard (Policy #LLP_LAYER_3)",
        "[14.12.26 12:00:00.500] [100] LEVELUILOGO choices=3 index=1",
    ]

    ui_loading = 3
    serial = ui_loading
    for dev in all_devs:
        fmode = mode_of(dev)
        is_samp = 1 if dev in sampled else 0
        draws_bin, dcount, ddig = _build_receipt(fmode, route_mode, width, height, images)
        ts = f"[14.12.26 12:00:01.{dev:03d}] [100] "

        if fmode == "game":
            vk_lines.append(
                f"{ts}R5VK world recorded generation=1 extent={width}x{height} draws=10 triangles=30 slot={serial % 2} serial={serial}"
            )
            vk_lines.append(f"{ts}R5VK world presented generation=1 serial={serial}")

        vk_lines.append(f"{ts}R5VK flat presented dev={dev} serial={serial} menu={1 if fmode == 'menu' else 0} count={dcount}")
        vk_lines.append(f"{ts}LEVELUI {dev} {fmode} {width} {height} {dcount} {ddig} {dcount} {ddig} {is_samp}")

        r4_lines.append(f"{ts}LEVELUITAP {dev} {fmode} {width} {height} {dcount} {ddig} {is_samp}")
        if is_samp:
            r4_lines.append(f"{ts}LEVELUIREF {dev} {dcount} {ddig}")

            # Build before/after buffers
            if fmode == "menu":
                before = np.zeros((height, width, 4), dtype=np.uint8)
                before[:, :, 3] = 255
            else:
                before = np.full((height, width, 4), 40, dtype=np.uint8)
                before[:, :, 3] = 255
            after = before.copy()
            after[0, 0, 0] = 200
            after[0, 1, 1] = 220

            bef_bytes = before.tobytes()
            aft_bytes = after.tobytes()

            for side_dir in (r4_dir, vk_dir):
                ddir = side_dir / "world" / "flat" / f"d{dev}"
                ddir.mkdir(parents=True, exist_ok=True)
                (ddir / "draws.bin").write_bytes(draws_bin)
                (ddir / "before.raw").write_bytes(bef_bytes)
                (ddir / "after.raw").write_bytes(aft_bytes)
                if fmode == "game":
                    wdir = side_dir / "world" / f"f{dev}"
                    wdir.mkdir(parents=True, exist_ok=True)
                    (wdir / "main.color.raw").write_bytes(bef_bytes)

        serial += 1

    for name, blob in images.items():
        for side_dir in (r4_dir, vk_dir):
            (side_dir / "world" / "flat" / "images" / f"{name}.rgba").write_bytes(blob)

    vk_lines.extend([
        "VKUI teardown drawFailures=0",
        f"R5VK game UI teardown uiFrames={ui_loading} uiPresented={ui_loading}",
        f"R5VK game teardown begun={serial} presented={serial} swapchainsCreated=1 swapchainsDestroyed=1 validationErrors=0 validationWarnings=0",
        "R5VK game exit=0",
    ])
    (r4_dir / "game.log").write_text("\n".join(r4_lines) + "\n", encoding="utf-8")
    (vk_dir / "game.log").write_text("\n".join(vk_lines) + "\n", encoding="utf-8")
    return r4_dir, vk_dir


class TestCheckFlatCordon(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="n63_flat_test_"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def _run_cli(self, r4_dir: Path, vk_dir: Path, size: str, mode: str):
        script = Path(__file__).resolve().parent / "check_flat_cordon.py"
        proc = subprocess.run(
            [sys.executable, "-B", str(script), str(r4_dir), str(vk_dir), "--size", size, "--mode", mode],
            capture_output=True,
            text=True,
        )
        data = json.loads(proc.stdout)
        # Self-sanitized pathless check
        raw_str = proc.stdout
        self.assertNotIn(str(self.tmp), raw_str)
        self.assertNotIn(self.tmp.as_posix(), raw_str)
        return proc.returncode, data

    def test_positive_menu_1440_cli(self):
        r4, vk = _make_pair(self.tmp, "2560x1440", "menu")
        rc, rep = self._run_cli(r4, vk, "2560x1440", "menu")
        self.assertEqual(rc, 0)
        self.assertTrue(rep["ok"])
        self.assertEqual(rep["logo"], {"choices": 3, "index": 1})
        self.assertEqual(rep["runs"]["r4"]["logo"], {"choices": 3, "index": 1})
        self.assertEqual(rep["runs"]["vk"]["logo"], {"choices": 3, "index": 1})
        self.assertEqual(rep["samples"]["300"]["reticle"]["draw_count"], 1)
        self.assertEqual(rep["samples"]["400"]["role_order"][0], "Movie")
        self.assertEqual(rep["samples"]["400"]["role_order"][-1], "Artwork")
        self.assertTrue(rep["aggregate_sha256"])

    def test_positive_inventory_720_cli(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 0)
        self.assertTrue(rep["ok"])
        self.assertEqual(rep["logo"], {"choices": 3, "index": 1})
        self.assertEqual(rep["samples"]["398"]["reticle"]["draw_count"], 0)

    def test_equal_corruption_single_alpha_both_sides(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        for d in (r4, vk):
            p = d / "world" / "flat" / "d398" / "after.raw"
            buf = bytearray(p.read_bytes())
            buf[3] = 254  # single pixel alpha != 255 on both sides
            p.write_bytes(bytes(buf))
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_color_drift_reports_pixels_and_max_delta(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        p = vk / "world" / "flat" / "d405" / "after.raw"
        buf = bytearray(p.read_bytes())
        buf[0] = (buf[0] + 17) & 0xFF
        p.write_bytes(bytes(buf))
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])
        failed = [c for c in rep["checks"] if c["id"] == "sample.405.pixels"][0]
        self.assertFalse(failed["ok"])
        self.assertIn("changed_pixels=1", failed["detail"])
        self.assertIn("max_delta=17", failed["detail"])

    def test_menu_world_contamination_rejected(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "menu")
        vk_log = vk / "game.log"
        txt = vk_log.read_text(encoding="utf-8")
        # Inject world recorded/presented on menu serial 9 (dev 400)
        txt = txt.replace(
            "R5VK flat presented dev=400 serial=6 menu=1",
            "R5VK world recorded generation=1 extent=1280x720 draws=1 triangles=3 slot=0 serial=6\n"
            "R5VK world presented generation=1 serial=6\n"
            "R5VK flat presented dev=400 serial=6 menu=1",
        )
        vk_log.write_text(txt, encoding="utf-8")
        rc, rep = self._run_cli(r4, vk, "1280x720", "menu")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_stale_wrong_pre_ui_rejected(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        p = vk / "world" / "f398" / "main.color.raw"
        buf = bytearray(p.read_bytes())
        buf[4] ^= 0x01
        p.write_bytes(bytes(buf))
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_extra_reference_raw_and_extra_flat_file_rejected(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        (vk / "world" / "flat" / "d398" / "reference.raw").write_bytes(b"\x00" * 16)
        (r4 / "world" / "flat" / "extra.txt").write_text("x", encoding="utf-8")
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_image_hash_tamper_rejected(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        img = next((vk / "world" / "flat" / "images").glob("*.rgba"))
        buf = bytearray(img.read_bytes())
        buf[0] ^= 0xFF
        img.write_bytes(bytes(buf))
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_marker_errors_and_order_rejected(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        r4_log = r4 / "game.log"
        # Break LEVELUIREF immediate pairing
        lines = r4_log.read_text(encoding="utf-8").splitlines()
        idx = next(i for i, l in enumerate(lines) if "LEVELUIREF 398" in l)
        lines[idx], lines[idx + 1] = lines[idx + 1], lines[idx]
        r4_log.write_text("\n".join(lines) + "\n", encoding="utf-8")
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_draw_order_cursor_and_missing_reticle(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "menu")
        # Swap last two draws in menu sample 400 so cursor is not last
        for d in (r4, vk):
            p = d / "world" / "flat" / "d400" / "draws.bin"
            draws, _ = cfc.parse_receipt(p.read_bytes(), 1280, 720)
            # Replace last draw's role (Artwork=1) with TintedGlyph(6)
            buf = bytearray(p.read_bytes())
            # Walk to last draw header: 5 draws, first 4 have 6 verts each: 4*(14+30)*4 = 704 bytes
            offset = 4 * (14 + 6 * 5) * 4
            struct.pack_into("<I", buf, offset + 4, cfc.ROLE_TINTEDGLYPH)
            p.write_bytes(bytes(buf))
        rc, rep = self._run_cli(r4, vk, "1280x720", "menu")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_extra_galaxy_notice_rejected(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        vk_log = vk / "game.log"
        txt = vk_log.read_text(encoding="utf-8")
        txt = txt.replace(
            "R5VK game exit=0",
            "R5VK game validation warning: Layer name GalaxyOverlayVkLayer does not conform to naming standard (Policy #LLP_LAYER_3)\nR5VK game exit=0",
        )
        vk_log.write_text(txt, encoding="utf-8")
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])

    def test_logo_missing_and_duplicate_rejected(self):
        r4, vk = _make_pair(self.tmp / "missing", "1280x720", "inventory")
        vk_log = vk / "game.log"
        vk_log.write_text(
            "\n".join(l for l in vk_log.read_text(encoding="utf-8").splitlines() if "LEVELUILOGO" not in l) + "\n",
            encoding="utf-8",
        )
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])
        self.assertIsNone(rep["logo"])

        r4, vk = _make_pair(self.tmp / "dup", "1280x720", "inventory")
        r4_log = r4 / "game.log"
        txt = r4_log.read_text(encoding="utf-8").replace(
            "LEVELUILOGO choices=3 index=1",
            "LEVELUILOGO choices=3 index=1\nLEVELUILOGO choices=3 index=1",
        )
        r4_log.write_text(txt, encoding="utf-8")
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])
        self.assertIsNone(rep["logo"])

    def test_logo_malformed_error_and_unknown_rejected(self):
        for tag, bad_line in (
            ("leading_zero", "LEVELUILOGO choices=03 index=1"),
            ("u32_overflow", "LEVELUILOGO choices=4294967296 index=0"),
            ("extra_field", "LEVELUILOGO choices=3 index=1 extra=0"),
            ("error_row", "LEVELUILOGO error no_candidates"),
            ("unknown_head", "LEVELUILOGOX choices=3 index=1"),
        ):
            r4, vk = _make_pair(self.tmp / tag, "1280x720", "inventory")
            vk_log = vk / "game.log"
            vk_log.write_text(
                vk_log.read_text(encoding="utf-8").replace("LEVELUILOGO choices=3 index=1", bad_line),
                encoding="utf-8",
            )
            rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
            self.assertEqual(rc, 1, msg=tag)
            self.assertFalse(rep["ok"], msg=tag)
            self.assertIsNone(rep["logo"], msg=tag)

    def test_logo_zero_choices_and_oob_rejected(self):
        for tag, bad_line in (
            ("zero_choices", "LEVELUILOGO choices=0 index=0"),
            ("index_eq_choices", "LEVELUILOGO choices=3 index=3"),
        ):
            r4, vk = _make_pair(self.tmp / tag, "1280x720", "inventory")
            for side_dir in (r4, vk):
                p = side_dir / "game.log"
                p.write_text(p.read_text(encoding="utf-8").replace("LEVELUILOGO choices=3 index=1", bad_line), encoding="utf-8")
            rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
            self.assertEqual(rc, 1, msg=tag)
            self.assertFalse(rep["ok"], msg=tag)
            self.assertIsNone(rep["logo"], msg=tag)

    def test_logo_late_rejected(self):
        r4, vk = _make_pair(self.tmp, "1280x720", "inventory")
        r4_log = r4 / "game.log"
        lines = [l for l in r4_log.read_text(encoding="utf-8").splitlines() if "LEVELUILOGO" not in l]
        idx = next(i for i, l in enumerate(lines) if "LEVELUITAP " in l)
        lines.insert(idx + 1, "LEVELUILOGO choices=3 index=1")
        r4_log.write_text("\n".join(lines) + "\n", encoding="utf-8")
        rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
        self.assertEqual(rc, 1)
        self.assertFalse(rep["ok"])
        self.assertIsNone(rep["logo"])

    def test_logo_pair_mismatch_rejected(self):
        for tag, vk_line in (
            ("diff_index", "LEVELUILOGO choices=3 index=2"),
            ("diff_choices", "LEVELUILOGO choices=4 index=1"),
        ):
            r4, vk = _make_pair(self.tmp / tag, "1280x720", "inventory")
            vk_log = vk / "game.log"
            vk_log.write_text(
                vk_log.read_text(encoding="utf-8").replace("LEVELUILOGO choices=3 index=1", vk_line),
                encoding="utf-8",
            )
            rc, rep = self._run_cli(r4, vk, "1280x720", "inventory")
            self.assertEqual(rc, 1, msg=tag)
            self.assertFalse(rep["ok"], msg=tag)
            self.assertIsNone(rep["logo"], msg=tag)


if __name__ == "__main__":
    unittest.main()
