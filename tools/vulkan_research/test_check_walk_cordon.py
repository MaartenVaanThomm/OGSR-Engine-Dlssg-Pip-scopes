"""N5 wall-push Cordon checker synthetic positive/negative controls.

Author: Gemini 4 Hydrogen Medium. CPU only, no private captures: all
fixtures are synthetic and in-memory or in TemporaryDirectory.
"""

import csv
from pathlib import Path
import struct
import tempfile
import unittest

import numpy as np

import check_atmosphere_cordon as atmo
import check_foliage_cordon as foliage
import check_live_cordon as live
import check_walk_cordon as walk
import level_walk


def _write_synthetic_route(path, ray_left_1769="0.692611814", ray_right_1769="0.367385954",
                           extra_cut=False):
    fieldnames = list(level_walk.REQUIRED_COLUMNS)
    rows = []
    dev = 100
    for idx in range(10):
        rows.append({
            "route_idx": str(idx),
            "replay_frame": str(idx),
            "play_frame": "-1",
            "flash": "1",
            "marker": "",
            "events": "",
            "dev_frame": str(dev),
            "level": "l01_escape",
            "sector": "15",
            "state": "0",
            "actor_x": "0.0",
            "actor_y": "0.0",
            "actor_z": "-100.0",
            "actor_dir_x": "0.0",
            "actor_dir_y": "0.0",
            "actor_dir_z": "1.0",
            "ray_fwd": "",
            "ray_right": "",
            "ray_back": "",
            "ray_left": "",
            "ray_up": "",
            "ray_down": "",
        })
        dev += 1

    for play in range(2551):
        idx = play + 10
        sector = walk.n5_sector(play)
        marker = ""
        state = 0
        x = 0.0
        z = -100.0
        ray_left = ""
        ray_right = ""
        ray_fwd = ""
        events = "cut" if (extra_cut and play == 500) else ""

        if play == 1342:
            x = 25.0
        elif play == 1769:
            ray_left = ray_left_1769
            ray_right = ray_right_1769

        if 1900 <= play <= 2299:
            state = 1
            if play == 1900:
                marker = "seg:push"
                z = -120.0
            elif play < 2125:
                z = -125.0
            else:
                z = -128.66
                ray_fwd = "0.35"

        if 2340 <= play <= 2469:
            state = 2
            if play == 2340:
                marker = "seg:retreat"
                z = -128.66
            else:
                z = -126.0
        elif play >= 2500:
            z = -124.0

        rows.append({
            "route_idx": str(idx),
            "replay_frame": str(idx),
            "play_frame": str(play),
            "flash": "0",
            "marker": marker,
            "events": events,
            "dev_frame": str(dev),
            "level": "l01_escape",
            "sector": str(sector),
            "state": str(state),
            "actor_x": f"{x:.6f}",
            "actor_y": "0.0",
            "actor_z": f"{z:.6f}",
            "actor_dir_x": "0.0",
            "actor_dir_y": "0.0",
            "actor_dir_z": "1.0",
            "ray_fwd": ray_fwd,
            "ray_right": ray_right,
            "ray_back": "",
            "ray_left": ray_left,
            "ray_up": "",
            "ray_down": "",
        })
        dev += 1

    with Path(path).open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(rows)


def _write_synthetic_capture(cap_dir, issued_visuals, id_pixels_map):
    cap_dir.mkdir(parents=True, exist_ok=True)
    lines = []
    for ordinal, vis in enumerate(issued_visuals):
        lines.append(f"{ordinal} {vis} 0 0 0 32 0 100 0 30")
    (cap_dir / "main.issued").write_text("\n".join(lines) + ("\n" if lines else ""), encoding="utf-8", newline="\n")

    n_pixels = walk.WIDTH * walk.HEIGHT
    id_arr = np.zeros(n_pixels, dtype="<u4")
    offset = 0
    for val, count in id_pixels_map.items():
        if count > 0:
            id_arr[offset:offset + count] = val
            offset += count
    depth_arr = np.ones(n_pixels, dtype="<f4")
    depth_arr[id_arr != 0] = 0.5
    (cap_dir / "main.id.raw").write_bytes(id_arr.tobytes())
    (cap_dir / "main.depth.raw").write_bytes(depth_arr.tobytes())
    (cap_dir / "main.color.raw").write_bytes(bytes(n_pixels * 4))
    (cap_dir / "main.trees").write_bytes(struct.pack("<I", len(issued_visuals)) + b"\xff\xff\xff\xff" * len(issued_visuals))


class TestWalkCordon(unittest.TestCase):
    def test_n5_sector_schedule(self):
        self.assertEqual(walk.n5_sector(0), 15)
        self.assertEqual(walk.n5_sector(1768), 15)
        self.assertEqual(walk.n5_sector(1769), 4)
        self.assertEqual(walk.n5_sector(1971), 4)
        self.assertEqual(walk.n5_sector(1972), 3)
        self.assertEqual(walk.n5_sector(2550), 3)

    def test_samples_and_counts(self):
        self.assertEqual(walk.FRAME_COUNT, 2551)
        self.assertEqual(walk.FLASH_FRAMES, 10)
        self.assertEqual(walk.COMPLETED_FRAMES, 2561)
        self.assertEqual(len(walk.SAMPLES), 15)
        self.assertEqual(walk.SAMPLES[-5:], (1972, 2050, 2125, 2299, 2500))

    def test_walk_routes_positive_and_1769_exact_widths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            r4, vk = root / "r4", root / "vk"
            r4.mkdir()
            vk.mkdir()
            _write_synthetic_route(r4 / "walk.route.csv")
            _write_synthetic_route(vk / "walk.route.csv")
            res = walk.check_walk_routes(r4, vk)
            self.assertTrue(res["r4"]["ok"])
            self.assertTrue(res["vk"]["ok"])
            self.assertAlmostEqual(res["doorway_1769"]["ray_left"], 0.692611814)
            self.assertAlmostEqual(res["doorway_1769"]["ray_right"], 0.367385954)

    def test_walk_routes_rejects_wrong_positive_1769_widths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            r4, vk = root / "r4", root / "vk"
            r4.mkdir()
            vk.mkdir()
            # Positive finite widths that pass level_walk.validate but fail exact N4 check.
            _write_synthetic_route(r4 / "walk.route.csv", ray_left_1769="0.500000000", ray_right_1769="0.500000000")
            _write_synthetic_route(vk / "walk.route.csv", ray_left_1769="0.500000000", ray_right_1769="0.500000000")
            with self.assertRaisesRegex(ValueError, "1769 doorway ray widths"):
                walk.check_walk_routes(r4, vk)

    def test_walk_routes_rejects_pair_byte_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            r4, vk = root / "r4", root / "vk"
            r4.mkdir()
            vk.mkdir()
            _write_synthetic_route(r4 / "walk.route.csv")
            _write_synthetic_route(vk / "walk.route.csv", extra_cut=True)
            with self.assertRaisesRegex(ValueError, "level_walk failed"):
                walk.check_walk_routes(r4, vk)

    def test_extended_n4_stream_helpers_2551(self):
        devs = list(range(100, 100 + 2551))
        rows = [{"play_frame": i, "dev_frame": devs[i], "sector": walk.n5_sector(i)} for i in range(2551)]
        live_lines = []
        tree_lines = []
        sky_lines = []
        vp_lines = []
        sky_words = " ".join(["3f800000"] * 17)
        vp_words = " ".join(["3f800000"] * 16)
        for i, d in enumerate(devs):
            sec = walk.n5_sector(i)
            live_lines.append(
                f"CORDONLIVE play={i} dev={d} sector={sec} sectors=1 traversal=0000000000000001 "
                f"candidates=10 visible=0000000000000002 skipped=0 progressive=0 empty=0 "
                f"lod=0000000000000003 draws=10 issued=0000000000000004 invalid=0"
            )
            tree_lines.append(f"LEVELTREE {d} main 0 0 {foliage.EMPTY_DIGEST} 0")
            sky_lines.append(f"LEVELSKY {d} main {sky_words}")
            vp_lines.append(f"CORDONVP {d} main {vp_words}")

        parsed_live = live.records("\n".join(live_lines), rows, frame_count=2551, sector_fn=walk.n5_sector)
        self.assertEqual(len(parsed_live), 2551)
        live.agreement(parsed_live, parsed_live, frame_count=2551)

        parsed_trees = foliage.tree_rows("\n".join(tree_lines), "vk", devs, frame_count=2551)
        foliage.check_tree_frames(parsed_trees, parsed_live, "vk", frame_count=2551)
        self.assertEqual(len(atmo.sky_rows("\n".join(sky_lines), "vk", devs, frame_count=2551)), 2551)
        self.assertEqual(len(atmo.vp_rows("\n".join(vp_lines), "vk", devs, frame_count=2551)), 2551)

        with self.assertRaisesRegex(ValueError, "sector at 1972"):
            live.records("\n".join(live_lines), rows, frame_count=2551)
        with self.assertRaisesRegex(ValueError, "incomplete live record stream"):
            live.records("\n".join(live_lines[:-1]), rows[:-1], frame_count=2551)

    def test_occlusion_turnover_positive_and_negative(self):
        with tempfile.TemporaryDirectory() as tmp:
            run = Path(tmp) / "run"
            _write_synthetic_capture(run / "world/f1900", [2064], {2065: 120})
            _write_synthetic_capture(run / "world/f1972", [2060], {2061: 80})
            _write_synthetic_capture(run / "world/f2125", [1], {2: 10})
            _write_synthetic_capture(run / "world/f2500", [2060], {2061: 95})

            occ = walk.check_occlusion_turnover(run)
            self.assertEqual(occ["2064"][1900]["pixels"], 120)
            self.assertEqual(occ["2064"][1972]["pixels"], 0)
            self.assertEqual(occ["2060"][1972]["pixels"], 80)
            self.assertEqual(occ["2060"][2125]["pixels"], 0)
            self.assertEqual(occ["2060"][2500]["pixels"], 95)

            # Negative: 2064 still visible at 1972
            _write_synthetic_capture(run / "world/f1972", [2060, 2064], {2061: 80, 2065: 5})
            with self.assertRaisesRegex(ValueError, "2064 not occluded"):
                walk.check_occlusion_turnover(run)

            # Restore 1972, break 2500 (2060 still occluded)
            _write_synthetic_capture(run / "world/f1972", [2060], {2061: 80})
            _write_synthetic_capture(run / "world/f2500", [1], {2: 10})
            with self.assertRaisesRegex(ValueError, "2060 not visible again"):
                walk.check_occlusion_turnover(run)


if __name__ == "__main__":
    unittest.main()
