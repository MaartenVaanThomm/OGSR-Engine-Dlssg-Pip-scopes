"""Synthetic positive/negative controls and opt-in real-run checks for check_reload_cycles.

Author: Gemini 4 Hydrogen Medium. CPU only.
"""

import csv
import json
import os
from pathlib import Path
import tempfile
import unittest

import check_reload_cycles as checker

_REAL_DIR = os.environ.get("OGSR_RELOAD_RUN_DIR", "").strip()
REAL_ROOT = Path(_REAL_DIR) if _REAL_DIR else None


def _write_route_csv(path, gen, *, drop_marker=False, forward_state=1, disp=1.5, sector="15"):
    fieldnames = [
        "route_idx", "replay_frame", "play_frame", "flash", "marker",
        "dev_frame", "level", "sector", "state", "actor_x", "actor_y", "actor_z",
    ]
    rows = []
    dev = 100 * gen
    for idx in range(3):
        rows.append({
            "route_idx": str(idx),
            "replay_frame": str(idx),
            "play_frame": "-1",
            "flash": "1",
            "marker": "flash",
            "dev_frame": str(dev),
            "level": "l01_escape",
            "sector": sector,
            "state": "0",
            "actor_x": "0.0",
            "actor_y": "0.0",
            "actor_z": "0.0",
        })
        dev += 1
    for play in range(5):
        marker = "" if drop_marker or play != 1 else f"loaded{gen}"
        state = str(forward_state if play >= 1 else 0)
        x = f"{(disp * play / 4.0):.4f}"
        rows.append({
            "route_idx": str(3 + play),
            "replay_frame": str(3 + play),
            "play_frame": str(play),
            "flash": "0",
            "marker": marker,
            "dev_frame": str(dev),
            "level": "l01_escape",
            "sector": sector,
            "state": state,
            "actor_x": x,
            "actor_y": "0.0",
            "actor_z": "0.0",
        })
        dev += 1
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(rows)


def _build_synthetic_run(
    root,
    *,
    exit_code=0,
    restored=True,
    bad_fixture=False,
    bad_tex_hash=False,
    bad_mat_gen2=False,
    skip_leveltex_unload_gen1=False,
    serial_gap_in_gen2=False,
    ui_leak=False,
    drop_control=False,
    bad_warning=False,
    drop_marker_gen2=False,
    no_forward_gen2=False,
    short_disp_gen2=False,
    bad_sector_gen2=False,
):
    inputs = [
        {"file": name, "sha256": ("0" * 64 if bad_fixture and name == "n5-load2.ltx" else digest)}
        for name, digest in checker.EXPECTED_FIXTURE_HASHES.items()
    ]
    run_json = {
        "exit": exit_code,
        "restored": restored,
        "args": "-renderer_r5_vk -vk_validation -vk_controls",
        "reloadInputs": inputs,
    }
    (root / "run.json").write_text(json.dumps(run_json), encoding="utf-8")

    for gen in (1, 2, 3):
        _write_route_csv(
            root / f"n5-cycle{gen}_synth.csv.route.csv",
            gen,
            drop_marker=(drop_marker_gen2 and gen == 2),
            forward_state=(0 if (no_forward_gen2 and gen == 2) else 1),
            disp=(0.2 if (short_disp_gen2 and gen == 2) else 1.5),
            sector=("4" if (bad_sector_gen2 and gen == 2) else "15"),
        )

    lines = [
        "R5VK requested=renderer_r5_vk mode=game",
        "R5VK game validation layer VK_LAYER_KHRONOS_validation spec 1.4.363 impl 1",
        "R5VK game validation warning: Layer name GalaxyOverlayVkLayer does not conform to naming standard (Policy #LLP_LAYER_3)",
        "R5VK game ready hwnd=0000000000000001 slots=2 validation=1",
        "R5VK game controls generationReuseRejected=1 queuedOverlapControl=1",
        "R5VK game controls passed=1",
        "R5VK game device ready extent=2560x1440 validation=1",
        "R5VK live start frame=0",
        "R5VK game controls duplicateSlotRejected=1 staleDrawRejected=1 queuedTextureRetained=1 slot=0 serial=0",
        "R5VK game first UI present batches=6 vertices=117 descriptors=3 slot=0",
        "R5VK game first present extent=2560x1440 format=44 slot=0",
    ]
    if bad_warning:
        lines.append("R5VK game validation warning: UnexpectedLayer does not conform")
    if drop_control:
        lines = [l for l in lines if "generationReuseRejected=1" not in l]

    serial = 5
    world_presents = 0
    for gen in (1, 2, 3):
        if gen > 1:
            lines.append(f"R5VK live start frame={100 * gen}")
        lines.extend([
            "* Game test is successfully loaded from file 'synth.sav' (0.1s)",
            f"R5VK level_Load level=l01_escape bytes=5588481 frame={100 * gen + 1}",
            f"R5VK world source geometry={checker.EXPECTED_GEOMETRY_HASH} materials={checker.EXPECTED_MATERIALS_HASH} graph={checker.EXPECTED_GRAPH_HASH} retained={checker.EXPECTED_RETAINED_BYTES} warnings=0",
            "R5VK world selection visuals=16513 draws=4183 terrain=551 default=3632 structural=5097 unsupported=7233",
            f"R5VK world staged generation={gen} vbs={checker.EXPECTED_VBS} ibs={checker.EXPECTED_IBS} bytes={checker.EXPECTED_STAGED_BYTES}",
        ])
        if gen > 1:
            lines.append(f"R5VK world staleRejected={gen - 1} current={gen}")
        lines.extend([
            f"LEVELTEX begin native=1 shaders={checker.EXPECTED_SHADER_BINDINGS} textures={checker.EXPECTED_TEXTURE_COUNT} aniso=16 bias=-0.5",
            f"R5VK textures begin generation={gen} count={checker.EXPECTED_TEXTURE_COUNT} anisotropy=16 bias=-0.500",
        ])
        for idx in range(checker.EXPECTED_TEXTURE_COUNT):
            actual = "deadbeefdeadbeef" if (bad_tex_hash and gen == 2 and idx == 0) else "0123456789abcdef"
            lines.append(f"LEVELTEX image {idx} tex_{idx} BC1 64 64 4 1024 0123456789abcdef {actual}")
        lines.extend([
            f"R5VK textures ready generation={gen} count={checker.EXPECTED_TEXTURE_COUNT}",
            f"LEVELTEX ready {checker.EXPECTED_TEXTURE_COUNT} {checker.EXPECTED_TEXTURE_MIPS} {checker.EXPECTED_TEXTURE_BYTES}",
        ])
        for mat_idx in range(1, checker.EXPECTED_LEVELMAT_COUNT + 1):
            val = 99 if (bad_mat_gen2 and gen == 2 and mat_idx == 1) else mat_idx
            lines.append(f"LEVELMAT bind {mat_idx} 1 {val} {val} {val} {val} {val} {val} 1 0")
        lines.extend([
            f"R5VK surface ready generation={gen} bindings={checker.EXPECTED_SHADER_BINDINGS} vbs={checker.EXPECTED_VBS} textures={checker.EXPECTED_TEXTURE_COUNT}",
            f"R5VK surface begin generation={gen} bindings={checker.EXPECTED_SHADER_BINDINGS} vbs={checker.EXPECTED_VBS}",
            f"R5VK surface generation={gen} bindings={checker.EXPECTED_SHADER_BINDINGS} uv={checker.EXPECTED_VBS} entries=11416 terrain=671 base=7906 cutout=2778 diagnostic=61 structural=5097 unsupported=0",
            f"R5VK world loaded level=l01_escape generation={gen}",
            "R5VK live entering object creation",
            "- Game configuring : Started",
            "- Game configuring : Finished",
            f"immersion_replay: start n5-cycle{gen}.imr",
            f"immersion_replay: marker loaded{gen} frame=1",
        ])
        for k in range(4):
            s = serial + (1 if (serial_gap_in_gen2 and gen == 2 and k == 2) else 0)
            lines.append(f"R5VK world recorded generation={gen} extent=2560x1440 draws=100 triangles=1000 slot={k % 2} serial={s}")
            lines.append(f"R5VK world presented generation={gen} serial={s}")
            serial = s + 1
            world_presents += 1
        lines.append(f"immersion_replay: done frames=8 csv=n5-cycle{gen}.csv")
        if gen < 3:
            lines.append(f"R5VK live disconnect pending_start=1 frame={100 * gen + 20}")
        lines.extend([
            "- Disconnect",
            "~ ObjectResources unload...",
            "~ ObjectResources unload completed!",
            f"R5VK world unloaded generation={gen}",
        ])
        if not (skip_leveltex_unload_gen1 and gen == 1):
            lines.append(f"LEVELTEX unload {checker.EXPECTED_TEXTURE_COUNT}")
        lines.append(f"R5VK level_Unload frame={100 * gen + 21}")
        if gen < 3:
            serial += 5  # 5 UI frames between worlds

    ui_frames = 5 + 5 + 5  # initial 5 + two inter-cycle gaps of 5
    total_presents = world_presents + ui_frames
    destroyed_tex = 8 if ui_leak else 9
    lines.extend([
        "R5VK game closing",
        "VKUI teardown texturedBatches=10 texturedTriangles=20 fontBatches=30 fontGlyphQuads=100 fontTriangles=200 scissoredBatches=10 drawFailures=0",
        "R5VK game vkwsi: destroyed (swapchains created=1 destroyed=1)",
        f"R5VK game UI teardown uiFrames={ui_frames} uiPresented={ui_frames} batches=41 vertices=663 clipped=0 descriptors=30 textureUploads=6 textureUploadBytes=1000 vertexUploadBytes=13260 peakFrameUploadBytes=1024 slotUploadCapacity=4096 texturesCreated=9 texturesDestroyed={destroyed_tex} handlesReleased={destroyed_tex} handlesAtShutdown=0 liveTextureBytes=0 peakTextureBytes=4096 slotsOutstandingHighWater=2 fenceProtectedReuses={ui_frames - 2} staleRejected=2 earlyReuseRejected=1 controlTextureRetired=1 captureWritten=0",
        f"R5VK game teardown begun={total_presents} presented={total_presents} minimize=0 notReady=0 resizeExtent=0 resizeRequested=0 acquireOutOfDate=0 presentOutOfDate=0 swapchainsCreated=1 swapchainsDestroyed=1 validationErrors=0 validationWarnings=0",
        "R5VK game exit=0",
    ])
    (root / "game.log").write_text("\n".join(lines) + "\n", encoding="utf-8")


class TestCheckReloadCycles(unittest.TestCase):
    def test_synthetic_positive(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _build_synthetic_run(root)
            report = checker.check(root)
            self.assertTrue(report["ok"])
            self.assertEqual(report["serials"]["world_presents"], 12)
            self.assertEqual(report["serials"]["ui_gaps"], [5, 5, 5, 0])
            self.assertNotIn(str(root), json.dumps(report))

    def test_synthetic_negatives(self):
        cases = [
            ("bad_exit", {"exit_code": 3}),
            ("not_restored", {"restored": False}),
            ("bad_fixture", {"bad_fixture": True}),
            ("bad_tex_hash", {"bad_tex_hash": True}),
            ("bad_mat_gen2", {"bad_mat_gen2": True}),
            ("skip_leveltex_unload_gen1", {"skip_leveltex_unload_gen1": True}),
            ("serial_gap_in_gen2", {"serial_gap_in_gen2": True}),
            ("ui_leak", {"ui_leak": True}),
            ("drop_control", {"drop_control": True}),
            ("bad_warning", {"bad_warning": True}),
            ("drop_marker_gen2", {"drop_marker_gen2": True}),
            ("no_forward_gen2", {"no_forward_gen2": True}),
            ("short_disp_gen2", {"short_disp_gen2": True}),
            ("bad_sector_gen2", {"bad_sector_gen2": True}),
        ]
        for label, kwargs in cases:
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                _build_synthetic_run(root, **kwargs)
                with self.assertRaises(ValueError, msg=label):
                    checker.check(root)

    @unittest.skipUnless(
        REAL_ROOT is not None and (REAL_ROOT / "reload-slots").is_dir(),
        "requires OGSR_RELOAD_RUN_DIR",
    )
    def test_real_positive_and_negative(self):
        report = checker.check(REAL_ROOT / "reload-slots")
        self.assertTrue(report["ok"])
        self.assertEqual(report["census"]["textures"], 403)
        self.assertEqual(report["census"]["levelmat"], 548)
        with self.assertRaises(ValueError):
            checker.check(REAL_ROOT / "reload-pilot")


if __name__ == "__main__":
    unittest.main()
