"""Unit tests for check_world_window.py.

Author: Gemini 4 Hydrogen Medium. CPU only.
"""

from datetime import datetime, timedelta
import io
import json
from pathlib import Path
import tempfile
import unittest
from contextlib import redirect_stdout

import check_world_window as cww

REQUIRED_FLAGS = (
    "-nodlssg -renderer_r5_vk -vk_validation -vk_controls -vk_world "
    "-vk_textures -vk_surface -vk_live -immersion_sim -immersion_reference "
    "-immersion_replay immersion_replay\\cordon-wall.imr "
    "-start server(test/single/alife/load) client(localhost) "
    "-vk_foliage -vk_atmosphere"
)


def _fmt_ts(dt):
    return dt.strftime("%d.%m.%y %H:%M:%S.") + f"{dt.microsecond // 1000:03d}"


def build_synthetic_run(root_dir):
    """Create a complete synthetic valid N5 world-window run in root_dir."""
    root = Path(root_dir)
    run_json = {
        "tag": "synth-window",
        "args": REQUIRED_FLAGS,
        "expected": 0,
        "exit": 0,
        "restored": True,
    }
    (root / "run.json").write_text(json.dumps(run_json, indent=2), encoding="utf-8")

    t0 = datetime(2026, 12, 14, 11, 0, 0, 0)
    lines = []

    def add(dt, msg):
        lines.append(f"[{_fmt_ts(dt)}] [1234] {msg}")

    add(t0, "R5VK requested=renderer_r5_vk mode=game")
    add(t0 + timedelta(milliseconds=10), "R5VK game validation layer VK_LAYER_KHRONOS_validation spec 1.4.363 impl 1")
    add(t0 + timedelta(milliseconds=11), "R5VK game validation warning: Layer name GalaxyOverlayVkLayer does not conform to naming standard (Policy #LLP_LAYER_3)")
    add(t0 + timedelta(milliseconds=20), "R5VK game vkwsi: swapchain 2560x1440 VK_FORMAT_B8G8R8A8_UNORM VK_PRESENT_MODE_MAILBOX_KHR images=3 retired=0")
    add(t0 + timedelta(milliseconds=21), "R5VK game ready hwnd=0000000003B924C8 slots=2 validation=1")
    # Initial same-size recreate (allowed)
    add(t0 + timedelta(milliseconds=30), "R5VK game vkwsi: swapchain 2560x1440 VK_FORMAT_B8G8R8A8_UNORM VK_PRESENT_MODE_MAILBOX_KHR images=3 retired=1")
    add(t0 + timedelta(milliseconds=35), "R5VK game vkwsi: retired swapchain destroyed after 3 presents")
    add(t0 + timedelta(milliseconds=40), "R5VK live entering object creation")

    ui_presents = 10
    base_dev = 397
    serial = ui_presents

    # Flash frames (10)
    t = t0 + timedelta(milliseconds=100)
    for f in range(10):
        add(t, f"immersion_replay: flash frame={f}")
        add(t + timedelta(milliseconds=2), f"R5VK world recorded generation=1 extent=2560x1440 draws=50 triangles=1000 slot={serial % 2} serial={serial}")
        add(t + timedelta(milliseconds=4), f"R5VK world presented generation=1 serial={serial}")
        serial += 1
        t += timedelta(milliseconds=10)

    # Play frames 0..2550
    # Schedule:
    # - play 0..105: 2560x1440 (readiness at play=100)
    # - play 106..115: resize to 1280x720
    # - after play 115: suspend at dev = base_dev + 115 + 1 = 513, dwell 600ms, resume at same dev frame
    # - play 116..125: fresh 1280x720
    # - play 126..2550: resize back to 2560x1440
    ready_first_serial = ui_presents
    ready_last_serial = None
    r720_first_serial = None
    r720_last_serial = None
    fresh_first_serial = None
    fresh_last_serial = None
    r1440_first_serial = None
    r1440_last_serial = None

    for play in range(2551):
        dev = base_dev + play
        if play == 106:
            add(t, "R5VK game vkwsi: swapchain 1280x720 VK_FORMAT_B8G8R8A8_UNORM VK_PRESENT_MODE_MAILBOX_KHR images=3 retired=1")
            add(t + timedelta(milliseconds=1), "R5VK game vkwsi: retired swapchain destroyed after 3 presents")
            t += timedelta(milliseconds=2)
        elif play == 126:
            add(t, "R5VK game vkwsi: swapchain 2560x1440 VK_FORMAT_B8G8R8A8_UNORM VK_PRESENT_MODE_MAILBOX_KHR images=3 retired=1")
            add(t + timedelta(milliseconds=1), "R5VK game vkwsi: retired swapchain destroyed after 3 presents")
            t += timedelta(milliseconds=2)

        extent = "1280x720" if 106 <= play <= 125 else "2560x1440"
        add(t, f"R5VK world recorded generation=1 extent={extent} draws=100 triangles=2000 slot={serial % 2} serial={serial}")
        add(t + timedelta(milliseconds=2), f"R5VK world presented generation=1 serial={serial}")
        add(
            t + timedelta(milliseconds=3),
            f"CORDONLIVE play={play} dev={dev} sector=15 sectors=17 traversal=11bf3f14b82f7b44 "
            f"candidates=100 visible=ec9cf1bf99678e58 skipped=0 progressive=0 empty=0 "
            f"lod=fa1796ca2a1555da draws=100 issued=0123456789abcdef invalid=0",
        )

        if play == 100:
            ready_last_serial = serial
        elif play == 106:
            r720_first_serial = serial
        elif play == 110:
            r720_last_serial = serial
        elif play == 116:
            fresh_first_serial = serial
        elif play == 120:
            fresh_last_serial = serial
        elif play == 126:
            r1440_first_serial = serial
        elif play == 130:
            r1440_last_serial = serial

        serial += 1
        t += timedelta(milliseconds=10)

        if play == 115:
            susp_frame = dev + 1
            add(t, f"R5VK live suspended frame={susp_frame} iconic=1 client=0x0")
            t += timedelta(milliseconds=600)
            add(t, f"R5VK live resumed frame={susp_frame} iconic=0 client=1280x720")
            t += timedelta(milliseconds=5)

    total_presents = serial
    add(t, "immersion_replay: done frames=2561 csv=synthetic.csv")
    add(t + timedelta(milliseconds=5), "R5VK world unloaded generation=1")
    add(t + timedelta(milliseconds=6), "R5VK game closing")
    add(t + timedelta(milliseconds=7), "VKUI teardown texturedBatches=10 texturedTriangles=20 fontBatches=5 fontGlyphQuads=10 fontTriangles=20 scissoredBatches=1 drawFailures=0")
    add(t + timedelta(milliseconds=8), "R5VK game vkwsi: destroyed (swapchains created=4 destroyed=4)")
    add(t + timedelta(milliseconds=9), f"R5VK game UI teardown uiFrames={ui_presents} uiPresented={ui_presents} batches=10 vertices=100")
    add(t + timedelta(milliseconds=10), f"R5VK game teardown begun={total_presents} presented={total_presents} swapchainsCreated=4 swapchainsDestroyed=4 validationErrors=0 validationWarnings=0")
    add(t + timedelta(milliseconds=11), "R5VK game exit=0")

    (root / "game.log").write_text("\n".join(lines) + "\n", encoding="utf-8")

    window_json = {
        "schema": "vk_world_window_v1",
        "author": "Gemini 4 Hydrogen Medium",
        "hwnd": "0x3b924c8",
        "elapsedMs": 5000,
        "readiness": {
            "elapsedMs": 1000,
            "play": 100,
            "dev": base_dev + 100,
            "client": [2560, 1440],
            "matched1440Count": 3,
            "firstSerial": ready_first_serial,
            "lastSerial": ready_last_serial,
        },
        "resizeTo720": {
            "startMs": 1100,
            "clientObservedMs": 1120,
            "renderedMs": 1200,
            "initialClient": [2560, 1440],
            "finalClient": [1280, 720],
            "extent": "1280x720",
            "matchedCount": 2,
            "firstSerial": r720_first_serial,
            "lastSerial": r720_last_serial,
        },
        "minimizeAndRestore": {
            "initialIconic": False,
            "minimizeStartMs": 1300,
            "suspendedObservedMs": 1320,
            "minimizedIconic": True,
            "heldIconic": True,
            "dwellMs": 510,
            "suspendedMarker": {"frame": base_dev + 116, "iconic": 1, "client": "0x0"},
            "restoreStartMs": 1830,
            "resumedObservedMs": 1860,
            "restoredIconic": False,
            "restoredClient": [1280, 720],
            "resumedMarker": {"frame": base_dev + 116, "iconic": 0, "client": "1280x720"},
            "sameDevFrame": True,
            "fresh720Extent": "1280x720",
            "fresh720MatchedCount": 2,
            "fresh720FirstSerial": fresh_first_serial,
            "fresh720LastSerial": fresh_last_serial,
        },
        "resizeTo1440": {
            "startMs": 2000,
            "clientObservedMs": 2020,
            "renderedMs": 2100,
            "initialClient": [1280, 720],
            "finalClient": [2560, 1440],
            "extent": "2560x1440",
            "matchedCount": 2,
            "firstSerial": r1440_first_serial,
            "lastSerial": r1440_last_serial,
        },
    }
    (root / "window.json").write_text(json.dumps(window_json, indent=2), encoding="utf-8")
    return root


class TestCheckWorldWindow(unittest.TestCase):
    def test_synthetic_positive_and_cli_pathless(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            summary = cww.check(root)
            self.assertTrue(summary["ok"])
            self.assertEqual(summary["cordonPlays"], 2551)
            self.assertEqual(summary["uiPresents"], 10)
            self.assertEqual(summary["worldPresents"], 2561)
            self.assertEqual(summary["totalPresents"], 2571)
            self.assertEqual(summary["swapchainsCreated"], 4)
            self.assertEqual(summary["swapchainsRetired"], 3)
            self.assertEqual(summary["swapchainsDestroyed"], 4)
            self.assertEqual(summary["loaderNotices"], 1)
            self.assertGreater(summary["bracketingGapMs"], 500.0)
            self.assertLess(summary["maxPresentGapMs"], 50.0)

            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = cww.main([str(root)])
            self.assertEqual(rc, 0)
            out_text = buf.getvalue()
            self.assertNotIn("0x3b924c8", out_text.lower())
            self.assertNotIn("\\", out_text)
            self.assertNotIn("/", out_text)
            self.assertEqual(json.loads(out_text), summary)

    def test_run_json_negatives(self):
        cases = (
            ("exit", 1, "exit"),
            ("restored", False, "restored"),
            ("windowError", "Timed out", "windowError"),
            ("args", "-renderer_r5_vk", "missing required flags"),
        )
        for key, val, err in cases:
            with self.subTest(key=key), tempfile.TemporaryDirectory() as tmp:
                root = build_synthetic_run(tmp)
                run = json.loads((root / "run.json").read_text(encoding="utf-8"))
                run[key] = val
                (root / "run.json").write_text(json.dumps(run), encoding="utf-8")
                with self.assertRaisesRegex(ValueError, err):
                    cww.check(root)

    def test_window_json_negatives(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            win = json.loads((root / "window.json").read_text(encoding="utf-8"))
            win["hwnd"] = "0xdeadbeef"
            (root / "window.json").write_text(json.dumps(win), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "hwnd mismatch"):
                cww.check(root)

        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            win = json.loads((root / "window.json").read_text(encoding="utf-8"))
            win["readiness"]["play"] = 99
            (root / "window.json").write_text(json.dumps(win), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "play < 100"):
                cww.check(root)

        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            win = json.loads((root / "window.json").read_text(encoding="utf-8"))
            win["minimizeAndRestore"]["dwellMs"] = 100
            (root / "window.json").write_text(json.dumps(win), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "dwellMs"):
                cww.check(root)

    def test_suspension_progression_and_frame_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            text = (root / "game.log").read_text(encoding="utf-8")
            text = text.replace(
                "R5VK live resumed frame=513 iconic=0 client=1280x720",
                "R5VK world recorded generation=1 extent=1280x720 draws=1 triangles=3 slot=0 serial=99999\n"
                "[14.12.26 11:00:02.000] [1234] R5VK live resumed frame=513 iconic=0 client=1280x720",
            )
            (root / "game.log").write_text(text, encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "mismatch|during suspension"):
                cww.check(root)

        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            text = (root / "game.log").read_text(encoding="utf-8")
            text = text.replace(
                "R5VK live resumed frame=513 iconic=0 client=1280x720",
                "R5VK live resumed frame=514 iconic=0 client=1280x720",
            )
            (root / "game.log").write_text(text, encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "frame mismatch"):
                cww.check(root)

    def test_validation_and_cordon_negatives(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            text = (root / "game.log").read_text(encoding="utf-8")
            text = text.replace("GalaxyOverlayVkLayer", "UnexpectedLayer")
            (root / "game.log").write_text(text, encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "unexpected validation warning"):
                cww.check(root)

        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            text = (root / "game.log").read_text(encoding="utf-8")
            text = text.replace("CORDONLIVE play=500 ", "CORDONLIVE play=501 ")
            (root / "game.log").write_text(text, encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "play discontinuity"):
                cww.check(root)

    def test_cli_nonzero_on_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = build_synthetic_run(tmp)
            (root / "window.json").unlink()
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = cww.main([str(root)])
            self.assertNotEqual(rc, 0)
            payload = json.loads(buf.getvalue())
            self.assertFalse(payload["ok"])
            self.assertNotIn("\\", buf.getvalue())
            self.assertNotIn("/", buf.getvalue())


if __name__ == "__main__":
    unittest.main()
