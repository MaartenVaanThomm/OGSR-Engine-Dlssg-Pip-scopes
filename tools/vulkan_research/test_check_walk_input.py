"""Offline synthetic tests for check_walk_input.py.

Author: Gemini 4 Hydrogen (Medium), December 2026.
"""
import json
import math
from pathlib import Path
import tempfile
import unittest

from check_walk_input import MC_BACK, MC_FWD, MC_RSTRAFE, check


def make_synthetic_run(root: Path):
    run_dir = root / "run"
    run_dir.mkdir(parents=True, exist_ok=True)

    run_json = {
        "exit": 0,
        "restored": True,
        "args": (
            "-renderer_r5_vk -vk_world -vk_live -vk_textures -vk_surface "
            "-vk_foliage -vk_atmosphere -vk_walk -start server(test/single/alife/load) client(localhost)"
        ),
    }

    window_json = {
        "schema": "vk_walk_input_v1",
        "time": "2026-12-14T10:00:00.0000000+01:00",
        "pid": 12345,
        "hwnd": "0x1a2b3c",
        "foregroundAttempted": False,
        "success": True,
        "error": None,
        "startDev": 100,
        "endDev": 119,
        "devAdvanced": 19,
        "timeline": [
            {"name": "hold_s", "kind": "key_hold", "scanCode": "0x1f", "durationMs": 1800, "startMs": 10, "endMs": 1810, "startDev": 100, "endDev": 104},
            {"name": "pause_1", "kind": "pause", "durationMs": 250, "startMs": 1810, "endMs": 2060, "startDev": 104, "endDev": 105},
            {"name": "hold_w", "kind": "key_hold", "scanCode": "0x11", "durationMs": 1000, "startMs": 2060, "endMs": 3060, "startDev": 105, "endDev": 109},
            {"name": "pause_2", "kind": "pause", "durationMs": 250, "startMs": 3060, "endMs": 3310, "startDev": 109, "endDev": 110},
            {"name": "mouse_turn", "kind": "mouse_turn", "dx": 120, "dy": 0, "steps": 10, "startMs": 3310, "endMs": 3520, "startDev": 110, "endDev": 113},
            {"name": "pause_3", "kind": "pause", "durationMs": 150, "startMs": 3520, "endMs": 3670, "startDev": 113, "endDev": 114},
            {"name": "hold_d", "kind": "key_hold", "scanCode": "0x20", "durationMs": 600, "startMs": 3670, "endMs": 4270, "startDev": 114, "endDev": 117},
            {"name": "rest", "kind": "pause", "durationMs": 300, "startMs": 4270, "endMs": 4570, "startDev": 117, "endDev": 119},
            {"name": "wm_close", "kind": "close", "startMs": 4570, "endMs": 4575, "startDev": 119, "endDev": 119},
        ],
    }

    def vk_line(dev, mstate, ax, ay, az, dx, dy, dz, ready=1, alive=1, paused=0, precache=0, finite=1):
        cx, cy, cz = ax, ay + 1.6, az
        return (
            f"VKWALK dev={dev} ready={ready} alive={alive} paused={paused} precache={precache} "
            f"finite={finite} sector=15 mstate=0x{mstate:08x} "
            f"actor={ax:.4f},{ay:.4f},{az:.4f} cam={cx:.4f},{cy:.4f},{cz:.4f} "
            f"dir={dx:.4f},{dy:.4f},{dz:.4f} range=12.5000"
        )

    lines = [
        "R5VK requested=renderer_r5_vk mode=game",
        "R5VK game validation layer VK_LAYER_KHRONOS_validation",
        "R5VK game ready hwnd=001a2b3c slots=2 validation=1",
        vk_line(99, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, ready=0, precache=1),
        # hold_s (100..104): move -Z with MC_BACK
        vk_line(100, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0),
        vk_line(101, MC_BACK, 0.0, 0.0, -0.25, 0.0, 0.0, 1.0),
        vk_line(102, MC_BACK, 0.0, 0.0, -0.55, 0.0, 0.0, 1.0),
        vk_line(103, MC_BACK, 0.0, 0.0, -0.85, 0.0, 0.0, 1.0),
        vk_line(104, 0, 0.0, 0.0, -0.90, 0.0, 0.0, 1.0),
        # hold_w (105..109): move +Z with MC_FWD
        vk_line(105, 0, 0.0, 0.0, -0.90, 0.0, 0.0, 1.0),
        vk_line(106, MC_FWD, 0.0, 0.0, -0.70, 0.0, 0.0, 1.0),
        vk_line(107, MC_FWD, 0.0, 0.0, -0.45, 0.0, 0.0, 1.0),
        vk_line(108, MC_FWD, 0.0, 0.0, -0.20, 0.0, 0.0, 1.0),
        vk_line(109, 0, 0.0, 0.0, -0.15, 0.0, 0.0, 1.0),
        # mouse_turn (110..113): rotate dir in XZ plane
        vk_line(110, 0, 0.0, 0.0, -0.15, 0.0, 0.0, 1.0),
        vk_line(111, 0, 0.0, 0.0, -0.15, math.sin(0.05), 0.0, math.cos(0.05)),
        vk_line(112, 0, 0.0, 0.0, -0.15, math.sin(0.12), 0.0, math.cos(0.12)),
        vk_line(113, 0, 0.0, 0.0, -0.15, math.sin(0.15), 0.0, math.cos(0.15)),
        # hold_d (114..117): strafe right with MC_RSTRAFE
        vk_line(114, 0, 0.0, 0.0, -0.15, math.sin(0.15), 0.0, math.cos(0.15)),
        vk_line(115, MC_RSTRAFE, 0.15, 0.0, -0.15, math.sin(0.15), 0.0, math.cos(0.15)),
        vk_line(116, MC_RSTRAFE, 0.35, 0.0, -0.15, math.sin(0.15), 0.0, math.cos(0.15)),
        vk_line(117, 0, 0.40, 0.0, -0.15, math.sin(0.15), 0.0, math.cos(0.15)),
        vk_line(118, 0, 0.40, 0.0, -0.15, math.sin(0.15), 0.0, math.cos(0.15)),
        vk_line(119, 0, 0.40, 0.0, -0.15, math.sin(0.15), 0.0, math.cos(0.15)),
        "R5VK game closing",
        "R5VK game teardown begun=120 presented=120 validationErrors=0 validationWarnings=0",
        "R5VK game exit=0",
    ]

    (run_dir / "run.json").write_text(json.dumps(run_json), encoding="utf-8")
    (run_dir / "window.json").write_text(json.dumps(window_json), encoding="utf-8")
    (run_dir / "game.log").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return run_dir


class WalkInputTests(unittest.TestCase):
    def test_valid_run(self):
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = make_synthetic_run(Path(tmp))
            result = check(run_dir)
            self.assertEqual(result["start_dev"], 100)
            self.assertEqual(result["end_dev"], 119)
            self.assertIn("hold_s", result["segments"])
            self.assertIn("hold_w", result["segments"])
            self.assertIn("mouse_turn", result["segments"])
            self.assertIn("hold_d", result["segments"])

    def test_rejects_replay_and_missing_vk_walk(self):
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = make_synthetic_run(Path(tmp))
            run_path = run_dir / "run.json"
            data = json.loads(run_path.read_text(encoding="utf-8"))
            data["args"] += " -immersion_replay"
            run_path.write_text(json.dumps(data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "forbidden replay/sim arg"):
                check(run_dir)

            data["args"] = data["args"].replace("-immersion_replay", "").replace("-vk_walk", "")
            run_path.write_text(json.dumps(data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "missing required arg -vk_walk"):
                check(run_dir)

    def test_rejects_missing_state_bit(self):
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = make_synthetic_run(Path(tmp))
            log_path = run_dir / "game.log"
            text = log_path.read_text(encoding="utf-8")
            log_path.write_text(text.replace(f"mstate=0x{MC_BACK:08x}", "mstate=0x00000000"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "mstate bit 0x2 not observed in hold_s"):
                check(run_dir)

    def test_rejects_stationary_actor(self):
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = make_synthetic_run(Path(tmp))
            log_path = run_dir / "game.log"
            lines = log_path.read_text(encoding="utf-8").splitlines()
            patched = []
            for line in lines:
                if "VKWALK dev=115 " in line or "VKWALK dev=116 " in line or "VKWALK dev=117 " in line:
                    line = line.replace("actor=0.1500,", "actor=0.0000,").replace("actor=0.3500,", "actor=0.0000,").replace("actor=0.4000,", "actor=0.0000,")
                patched.append(line)
            log_path.write_text("\n".join(patched) + "\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "insufficient actor movement in hold_d"):
                check(run_dir)

    def test_rejects_no_camera_turn(self):
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = make_synthetic_run(Path(tmp))
            log_path = run_dir / "game.log"
            lines = log_path.read_text(encoding="utf-8").splitlines()
            patched = []
            for line in lines:
                if any(f"VKWALK dev={d} " in line for d in (111, 112, 113)):
                    idx = line.index("dir=")
                    line = line[:idx] + "dir=0.0000,0.0000,1.0000 range=12.5000"
                patched.append(line)
            log_path.write_text("\n".join(patched) + "\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "insufficient camera turn"):
                check(run_dir)

    def test_rejects_validation_errors_and_present_imbalance(self):
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = make_synthetic_run(Path(tmp))
            log_path = run_dir / "game.log"
            text = log_path.read_text(encoding="utf-8")
            log_path.write_text(text.replace("validationErrors=0", "validationErrors=1"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "nonzero validation errors"):
                check(run_dir)

            log_path.write_text(text.replace("presented=120", "presented=119"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "present balance mismatch"):
                check(run_dir)

    def test_rejects_abnormal_close_and_unrestored_run(self):
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = make_synthetic_run(Path(tmp))
            log_path = run_dir / "game.log"
            text = log_path.read_text(encoding="utf-8")
            log_path.write_text(text.replace("R5VK game closing", "R5VK game loading canceled"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "loading cancellation"):
                check(run_dir)

            log_path.write_text(text, encoding="utf-8")
            run_path = run_dir / "run.json"
            data = json.loads(run_path.read_text(encoding="utf-8"))
            data["restored"] = False
            run_path.write_text(json.dumps(data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "exit or restoration"):
                check(run_dir)


if __name__ == "__main__":
    unittest.main()
