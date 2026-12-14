#!/usr/bin/env python3
"""Offline stdlib unit and mutation tests for check_inventory.py.

Author: Gemini 4 Hydrogen (Medium), December 2026. CPU only, Python standard library only.
Updated for N6.3 LEVELUILOGO tests by Gemini 4 Hydrogen (Medium).

Usage:
    py -3.11 -B test_check_inventory.py
"""

from __future__ import annotations

import json
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_inventory as ci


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


def _build_receipt(is_open: bool, width: int = 2560, height: int = 1440) -> tuple[bytes, int, str]:
    tri_verts = [
        (0.0, 0.0, 0xFFFFFFFF, 0.0, 0.0),
        (10.0, 0.0, 0xFFFFFFFF, 1.0, 0.0),
        (0.0, 10.0, 0xFFFFFFFF, 0.0, 1.0),
    ]
    quad_verts = tri_verts + [
        (10.0, 0.0, 0xFFFFFFFF, 1.0, 0.0),
        (10.0, 10.0, 0xFFFFFFFF, 1.0, 1.0),
        (0.0, 10.0, 0xFFFFFFFF, 0.0, 1.0),
    ]
    draws = [
        (ci.ROLE_ARTWORK, 0, (0, 0, width, height), 0x1111, 64, 64, 0xAAAA0001, quad_verts),
        (ci.ROLE_TINTEDGLYPH, 1, (10, 10, 200, 60), 0x2222, 64, 64, 0xBBBB0002, quad_verts),
    ]
    if is_open:
        draws.append((ci.ROLE_ARTWORK, 0, (0, 0, width, height), 0x3333, 128, 128, 0xCCCC0003, quad_verts))
        draws.append((ci.ROLE_GLYPH, 0, (20, 20, 400, 80), 0x4444, 64, 64, 0xDDDD0004, quad_verts))
        draws.append((ci.ROLE_ARTWORK, 0, (0, 0, width, height), 0x5555, 32, 32, 0xEEEE0005, quad_verts))
    blob = b"".join(_pack_draw(i, *d) for i, d in enumerate(draws))
    return blob, len(draws), ci.receipt_digest(blob)


def _make_pair(root: Path) -> tuple[Path, Path]:
    r4_dir = root / "r4_run"
    vk_dir = root / "vk_run"
    r4_dir.mkdir(parents=True, exist_ok=True)
    vk_dir.mkdir(parents=True, exist_ok=True)

    r4_run = {"exit": 0, "expected": 0, "restored": True, "args": "-level_hands -level_ui -level_ui_inventory"}
    vk_run = {"exit": 0, "expected": 0, "restored": True, "args": "-renderer_r5_vk -level_hands -level_ui -level_ui_inventory"}
    (r4_dir / "run.json").write_text(json.dumps(r4_run), encoding="utf-8")
    (vk_dir / "run.json").write_text(json.dumps(vk_run), encoding="utf-8")

    closed_bin, closed_cnt, closed_dig = _build_receipt(False)
    open_bin, open_cnt, open_dig = _build_receipt(True)

    # Route CSV: 10 flash rows (dev 387..396) + 61 play rows (play 0..60, dev 397..457)
    route_lines = ["route_idx,replay_frame,play_frame,flash,marker,events,script_t_ms,dev_frame,dev_time_global_s,dev_time_ms,level"]
    base_ms = 10000
    for idx in range(71):
        dev = 387 + idx
        t_ms = base_ms + idx * 10
        if idx < 10:
            route_lines.append(f"{idx},{idx},-1,1,flash,,-1,{dev},{t_ms / 1000.0},{t_ms},l01_escape")
        else:
            play = idx - 10
            route_lines.append(f"{idx},{idx},{play},0,,,{play * 10.0},{dev},{t_ms / 1000.0},{t_ms},l01_escape")
    route_text = "\n".join(route_lines) + "\n"
    (r4_dir / "cordon-inventory.csv.route.csv").write_text(route_text, encoding="utf-8")
    (vk_dir / "cordon-inventory.csv.route.csv").write_text(route_text, encoding="utf-8")

    key_map = {(ci.PLAY0_DEV + p): (p, d, h, vb, rb, va, ra) for p, d, h, vb, rb, va, ra in ci.KEY_FIXTURE}

    for side, folder in (("r4", r4_dir), ("vk", vk_dir)):
        lines = ["[14.12.26 15:59:59.000] [100] LEVELUILOGO choices=3 index=1"]
        for play in range(ci.PLAY_FIRST, ci.PLAY_LAST + 1):
            dev = ci.PLAY0_DEV + play
            is_open = ci.OPEN_PLAY_START <= play < ci.OPEN_PLAY_END
            cnt = open_cnt if is_open else closed_cnt
            dig = open_dig if is_open else closed_dig
            sample = 1 if dev in ci.SAMPLED_DEVS else 0

            lines.append(
                f"[14.12.26 16:00:00.000] [100] CORDONLIVE play={play} dev={dev} sector=15 sectors=1 "
                f"traversal=0000000000000001 candidates=100 visible=0000000000000002 skipped=0 "
                f"progressive=0 empty=0 lod=0000000000000003 draws=100 issued=0000000000000004 invalid=0"
            )
            if dev in key_map:
                kp, kd, kh, kvb, krb, kva, kra = key_map[dev]
                lines.append(f"LEVELINVKEY {dev} {kp} {kd} 23 {kh} {kvb} {krb} {kva} {kra}")
            vis = 1 if is_open else 0
            recv = "inventory" if is_open else "none"
            lines.append(f"LEVELINVENTORY {dev} {play} {vis} {recv}")
            if side == "r4":
                lines.append(f"LEVELUITAP {dev} game 2560 1440 {cnt} {dig} {sample}")
            else:
                lines.append(f"LEVELUI {dev} game 2560 1440 {cnt} {dig} {cnt} {dig} {sample}")

        lines.append("immersion_replay: done frames=71 csv=cordon-inventory.csv")
        (folder / "game.log").write_text("\n".join(lines) + "\n", encoding="utf-8")

        for dev in ci.SAMPLED_DEVS:
            ddir = folder / "world" / "flat" / f"d{dev}"
            ddir.mkdir(parents=True, exist_ok=True)
            (ddir / "draws.bin").write_bytes(open_bin if dev in ci.OPEN_DEVS else closed_bin)

    return r4_dir, vk_dir


class CheckInventoryTests(unittest.TestCase):
    def test_valid_pair_cli_and_pathless_json(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            proc = subprocess.run(
                [sys.executable, "-B", str(Path(__file__).resolve().parent / "check_inventory.py"), str(r4_dir), str(vk_dir)],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, msg=proc.stdout + proc.stderr)
            report = json.loads(proc.stdout)
            self.assertTrue(report["ok"])
            self.assertEqual(report["logo"], {"choices": 3, "index": 1})
            self.assertEqual(report["summary"]["failed"], 0)
            self.assertNotIn(str(tmp), proc.stdout)
            self.assertIsNone(re.search(r"[A-Za-z]:[/\\]", proc.stdout))

    def test_reject_missing_click(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            log_path = vk_dir / "game.log"
            lines = [l for l in log_path.read_text(encoding="utf-8").splitlines() if "LEVELINVKEY 434 37 up" not in l]
            log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("inv_keys.vk", failed)

    def test_reject_wrong_visible_or_held_state(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            log_path = r4_dir / "game.log"
            text = log_path.read_text(encoding="utf-8").replace("LEVELINVENTORY 405 8 1 inventory", "LEVELINVENTORY 405 8 0 none")
            log_path.write_text(text, encoding="utf-8")
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("inv_states.r4", failed)
            self.assertIn("pair.states", failed)

    def test_reject_wrong_receiver_proof(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            log_path = vk_dir / "game.log"
            text = log_path.read_text(encoding="utf-8").replace(
                "LEVELINVKEY 402 5 down 23 1 0 none 1 inventory",
                "LEVELINVKEY 402 5 down 23 1 0 none 1 other",
            )
            log_path.write_text(text, encoding="utf-8")
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("inv_keys.vk", failed)

    def test_reject_reordering_inv_before_key(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            log_path = r4_dir / "game.log"
            lines = log_path.read_text(encoding="utf-8").splitlines()
            idx_key = next(i for i, l in enumerate(lines) if l.startswith("LEVELINVKEY 402 5 "))
            idx_inv = next(i for i, l in enumerate(lines) if l.startswith("LEVELINVENTORY 402 5 "))
            lines[idx_key], lines[idx_inv] = lines[idx_inv], lines[idx_key]
            log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("inv_markers.chronology.r4", failed)

    def test_reject_missing_cordonlive(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            log_path = vk_dir / "game.log"
            lines = [l for l in log_path.read_text(encoding="utf-8").splitlines() if "CORDONLIVE play=8 " not in l]
            log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("cordonlive.vk", failed)
            self.assertIn("inv_markers.chronology.vk", failed)

    def test_reject_unchanged_open_receipt(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            closed_bin, closed_cnt, closed_dig = _build_receipt(False)
            for folder, prefix in ((r4_dir, "LEVELUITAP"), (vk_dir, "LEVELUI")):
                (folder / "world" / "flat" / "d405" / "draws.bin").write_bytes(closed_bin)
                log_path = folder / "game.log"
                text = log_path.read_text(encoding="utf-8")
                old_line = next(l for l in text.splitlines() if l.startswith(f"{prefix} 405 "))
                if prefix == "LEVELUITAP":
                    new_line = f"LEVELUITAP 405 game 2560 1440 {closed_cnt} {closed_dig} 1"
                else:
                    new_line = f"LEVELUI 405 game 2560 1440 {closed_cnt} {closed_dig} {closed_cnt} {closed_dig} 1"
                log_path.write_text(text.replace(old_line, new_line), encoding="utf-8")
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("receipts.content.r4", failed)
            self.assertIn("receipts.content.vk", failed)

    def test_reject_error_marker_and_nonzero_cli(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            log_path = r4_dir / "game.log"
            log_path.write_text(
                log_path.read_text(encoding="utf-8") + "LEVELINVKEY error 402 5 down unbound\n",
                encoding="utf-8",
            )
            proc = subprocess.run(
                [sys.executable, "-B", str(Path(__file__).resolve().parent / "check_inventory.py"), str(r4_dir), str(vk_dir)],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 1)
            report = json.loads(proc.stdout)
            self.assertFalse(report["ok"])

    def test_reject_logo_missing_and_duplicate(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp) / "missing")
            vk_log = vk_dir / "game.log"
            vk_log.write_text(
                "\n".join(l for l in vk_log.read_text(encoding="utf-8").splitlines() if "LEVELUILOGO" not in l) + "\n",
                encoding="utf-8",
            )
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            self.assertIsNone(report["logo"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("logo.vk", failed)
            self.assertIn("pair.logo", failed)

            r4_dir, vk_dir = _make_pair(Path(tmp) / "dup")
            r4_log = r4_dir / "game.log"
            r4_log.write_text(
                r4_log.read_text(encoding="utf-8").replace(
                    "LEVELUILOGO choices=3 index=1",
                    "LEVELUILOGO choices=3 index=1\nLEVELUILOGO choices=3 index=1",
                ),
                encoding="utf-8",
            )
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            self.assertIsNone(report["logo"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("logo.r4", failed)

    def test_reject_logo_malformed_error_and_unknown(self):
        with tempfile.TemporaryDirectory() as tmp:
            for tag, bad_line in (
                ("leading_zero", "LEVELUILOGO choices=03 index=1"),
                ("u32_overflow", "LEVELUILOGO choices=4294967296 index=0"),
                ("extra_field", "LEVELUILOGO choices=3 index=1 extra=0"),
                ("error_row", "LEVELUILOGO error no_candidates"),
                ("unknown_head", "LEVELUILOGOX choices=3 index=1"),
            ):
                r4_dir, vk_dir = _make_pair(Path(tmp) / tag)
                vk_log = vk_dir / "game.log"
                vk_log.write_text(
                    vk_log.read_text(encoding="utf-8").replace("LEVELUILOGO choices=3 index=1", bad_line),
                    encoding="utf-8",
                )
                report = ci.verify(r4_dir, vk_dir)
                self.assertFalse(report["ok"], msg=tag)
                self.assertIsNone(report["logo"], msg=tag)
                failed = {c["id"] for c in report["checks"] if not c["ok"]}
                self.assertIn("logo.vk", failed, msg=tag)

    def test_reject_logo_zero_choices_and_oob(self):
        with tempfile.TemporaryDirectory() as tmp:
            for tag, bad_line in (
                ("zero_choices", "LEVELUILOGO choices=0 index=0"),
                ("index_eq_choices", "LEVELUILOGO choices=3 index=3"),
            ):
                r4_dir, vk_dir = _make_pair(Path(tmp) / tag)
                for folder in (r4_dir, vk_dir):
                    p = folder / "game.log"
                    p.write_text(p.read_text(encoding="utf-8").replace("LEVELUILOGO choices=3 index=1", bad_line), encoding="utf-8")
                report = ci.verify(r4_dir, vk_dir)
                self.assertFalse(report["ok"], msg=tag)
                self.assertIsNone(report["logo"], msg=tag)
                failed = {c["id"] for c in report["checks"] if not c["ok"]}
                self.assertIn("logo.r4", failed, msg=tag)
                self.assertIn("logo.vk", failed, msg=tag)

    def test_reject_logo_late(self):
        with tempfile.TemporaryDirectory() as tmp:
            r4_dir, vk_dir = _make_pair(Path(tmp))
            r4_log = r4_dir / "game.log"
            lines = [l for l in r4_log.read_text(encoding="utf-8").splitlines() if "LEVELUILOGO" not in l]
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELUITAP "))
            lines.insert(idx + 1, "LEVELUILOGO choices=3 index=1")
            r4_log.write_text("\n".join(lines) + "\n", encoding="utf-8")
            report = ci.verify(r4_dir, vk_dir)
            self.assertFalse(report["ok"])
            self.assertIsNone(report["logo"])
            failed = {c["id"] for c in report["checks"] if not c["ok"]}
            self.assertIn("logo.r4", failed)

    def test_reject_logo_pair_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            for tag, vk_line in (
                ("diff_index", "LEVELUILOGO choices=3 index=2"),
                ("diff_choices", "LEVELUILOGO choices=4 index=1"),
            ):
                r4_dir, vk_dir = _make_pair(Path(tmp) / tag)
                vk_log = vk_dir / "game.log"
                vk_log.write_text(
                    vk_log.read_text(encoding="utf-8").replace("LEVELUILOGO choices=3 index=1", vk_line),
                    encoding="utf-8",
                )
                report = ci.verify(r4_dir, vk_dir)
                self.assertFalse(report["ok"], msg=tag)
                self.assertIsNone(report["logo"], msg=tag)
                failed = {c["id"] for c in report["checks"] if not c["ok"]}
                self.assertIn("pair.logo", failed, msg=tag)


if __name__ == "__main__":
    unittest.main(verbosity=2)
