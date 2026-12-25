# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
"""score_v5.py on synthetic 64x64 run folders: a matching pair passes, each rule fails alone."""
import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import numpy as np

import score_v5 as s

N = 64
FRAMES = [800, 1769]
MATRIX = [float(i == j) for i in range(4) for j in range(4)]
FAULTS = ("blend_linear", "exposure_110")


def planes():
    """Rows: 0-15 sky, 16-31 trees, 32-39 grass, 40-47 unlit, 48-55 opaque, 56-63 weapon."""
    depth = np.full((N, N), 0.9, np.float32)
    depth[:16] = 1
    depth[56:] = 0.01
    position = np.zeros((N, N, 4), "<f2")
    position[16:, :, 2] = 5
    ids = np.zeros((N, N), "<u4")
    ids[16:32] = 8
    colour = np.full((N, N, 4), 0.5, "<f2")
    return depth, position, ids, colour


def put(path, array):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(array.tobytes())


class Score(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        limits = json.loads(s.LIMITS.read_text())
        limits.update(status="approved", approver="test", min_frame_gate_pixels=1,
                      fault={"min_good_to_bad": 100, "min_good_to_bad_per_bad_to_good": 20},
                      tiles={"size": 16, "bad_share": 0.5, "max_tiles": 0})
        view = limits["viewpoints"]["stock"]
        view["min_class_pixels"] = {n: 1 for n in view["min_class_pixels"]}
        view["faults"] = {n: view["faults"][n] for n in FAULTS}
        previous = s.LIMITS
        self.addCleanup(setattr, s, "LIMITS", previous)
        s.LIMITS = self.root / "limits.json"
        s.LIMITS.write_text(json.dumps(limits))
        for name in ("r4-a", "r4-b", "sunless", "nograss"):
            self.r4(name)
        for name in ("vk", "vk-b"):
            self.vk(name)
        for name in FAULTS:
            self.vk(name, {"OGSR_VK_V5_FAULT": name})
        self.change("blend_linear", "main.scene.encoded.raw", slice(48, 56))
        self.change("exposure_110", "main.display.toned.raw", slice(48, 56))

    def common(self, name, switches=None):
        run = self.root / name
        run.mkdir()
        hashes = [{"Path": f"x.{k}", "Hash": k} for k in ("exe", "imr", "ltx", "sav")]
        (run / "hashes.json").write_text(json.dumps(hashes))
        switches = switches or {}
        lines = [f"x Test switches count={len(switches)}"] + [f"x Test switch {k}={v}" for k, v in switches.items()]
        for frame in FRAMES:
            lines.append(f"x R4DUMP wind play={frame} v=1,2")
        (run / "game.log").write_text("\n".join(lines) + "\n")
        return run

    def r4(self, name):
        run = self.common(name)
        depth, position, _, colour = planes()
        if name == "nograss":
            depth[32:40] = 0.95
        if name == "sunless":
            colour = colour.copy()
            colour[:, :, :3] = 0.25
            colour[40:48] = 0.5
        rows = []
        for frame in FRAMES:
            def add(stage, role, form, array):
                file = f"f{frame}_{stage}_{role}.raw"
                put(run / "dump" / file, array)
                rows.append({"kind": "dump", "play_frame": frame, "view": "main", "stage": stage, "role": role,
                             "format": form, "width": array.shape[-1] if array.ndim == 2 else N,
                             "height": 1 if array.size == 1 else N, "file": file, "view_projection": MATRIX})
            add("gbuffer", "depth", "d24_unorm_s8_uint", (depth.astype(np.float64) * 0xFFFFFF).astype("<u4"))
            add("gbuffer", "position", "r16g16b16a16_float", position)
            add("gbuffer", "color", "r8g8b8a8_unorm", np.zeros((N, N, 4), "u1"))
            add("pre_tonemap", "scene_color", "r16g16b16a16_float", colour)
            add("pre_tonemap", "exposure", "r32_float", np.ones((1, 1), "<f4"))
            add("pre_aa", "scene_color", "r16g16b16a16_float", colour)
            add("post_combine2", "display_color", "r16g16b16a16_float", colour)
            add("post_pp", "base_color", "r8g8b8a8_unorm", np.full((N, N, 4), 128, "u1"))
        (run / "dump" / "manifest.jsonl").write_text("".join(json.dumps(r) + "\n" for r in rows))

    def vk(self, name, switches=None):
        run = self.common(name, {"OGSR_VK_WORLD_CAPTURE": "c", **(switches or {})})
        with (run / "game.log").open("a") as log:
            log.write("x N7LATEBONES armed\n")
            for frame in FRAMES:
                log.write(f"x R5VK collect capture play={frame} sun=1 written=1 lights=0 dropped_sections=0x0\n")
        depth, position, ids, colour = planes()
        for frame in FRAMES:
            folder = run / "m" / f"f{frame}"
            put(run / "l" / f"f{frame}" / "main.vp", np.array(MATRIX, "<f4"))
            (run / "l" / f"f{frame}" / "main.lights").write_bytes(b"")
            put(folder / "main.depth.raw", depth)
            put(folder / "main.position.raw", position)
            put(folder / "main.id.raw", ids)
            (folder / "main.issued").write_text("0 7\n")
            put(folder / "main.trees", np.array([0, 0, 0], "<u4"))
            put(folder / "main.exposure.raw", np.ones(1, "<f4"))
            for file in ("main.scene.encoded.raw", "main.display.toned.raw", "main.display.combined.raw"):
                put(folder / file, colour)
            put(folder / "main.display.output.raw", np.full((N, N, 4), 128, "u1"))

    def change(self, run, file, rows, value=0.7, frames=FRAMES):
        for frame in frames:
            path = self.root / run / "m" / f"f{frame}" / file
            data = np.frombuffer(path.read_bytes(), "<f2").reshape(N, N, 4).copy()
            data[rows] = value
            path.write_bytes(data.tobytes())

    def run_score(self, *extra, faults=FAULTS):
        args = ["--viewpoint", "stock"]
        for flag, name in (("--r4-a", "r4-a"), ("--r4-b", "r4-b"), ("--sunless", "sunless"),
                           ("--nograss", "nograss"), ("--vk", "vk"), ("--vk-b", "vk-b")):
            args += [flag, str(self.root / name)]
        for name in faults:
            args += ["--fault", f"{name}={self.root / name}"]
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = s.main(args + list(extra))
        return code, json.loads(out.getvalue()) if out.getvalue() else err.getvalue()

    def failed(self, word):
        code, report = self.run_score()
        self.assertEqual(code, 1, report)
        self.assertTrue(any(word in f for f in report["failures"]), report["failures"])
        return report

    def test_match_passes_with_every_class(self):
        code, report = self.run_score()
        self.assertEqual(code, 0, report["failures"] if code == 1 else report)
        self.assertEqual(report["class_pixels"]["grass"], 2 * 8 * N)
        self.assertEqual(report["class_pixels"]["weapon"], 2 * 8 * N)
        self.assertEqual(report["class_pixels"]["unlit"], 2 * 8 * N)
        self.assertEqual(report["class_pixels"]["trees"], 2 * 16 * N)

    def test_missing_fault_run_is_incomplete(self):
        code, report = self.run_score(faults=("blend_linear",))
        self.assertEqual((code, report["not_run"]), (3, ["exposure_110"]))

    def test_each_stage_is_gated(self):
        for file, stage in (("main.scene.encoded.raw", "encoded"), ("main.display.combined.raw", "combined")):
            self.setUp()
            for run in ("vk", "vk-b"):
                self.change(run, file, slice(48, 56))
            self.failed(f"Vulkan {stage} opaque")

    def test_sky_is_gated(self):
        for run in ("vk", "vk-b"):
            self.change(run, "main.scene.encoded.raw", slice(0, 16))
        self.failed("Vulkan encoded sky")

    def test_weapon_coverage(self):
        for run in ("vk", "vk-b"):
            for frame in FRAMES:
                path = self.root / run / "m" / f"f{frame}" / "main.depth.raw"
                depth = np.frombuffer(path.read_bytes(), "<f4").reshape(N, N).copy()
                depth[56:, :8] = 0.9
                path.write_bytes(depth.tobytes())
        self.failed("weapon coverage")

    def test_exposure(self):
        for run in ("vk", "vk-b"):
            put(self.root / run / "m" / "f800" / "main.exposure.raw", np.array([1.02], "<f4"))
        self.failed("exposure 1.0")

    def test_fault_that_changes_nothing_is_not_detected(self):
        self.change("blend_linear", "main.scene.encoded.raw", slice(48, 56), 0.5)
        self.failed("fault blend_linear not detected")

    def test_fault_that_shows_before_its_stage_fails(self):
        self.change("exposure_110", "main.scene.encoded.raw", slice(48, 56))
        self.failed("before toned")

    def test_vulkan_repeat(self):
        self.change("vk-b", "main.scene.encoded.raw", slice(0, 1), 0.501)
        self.failed("Vulkan repeat differs")

    def test_r4_repeat_blocks_the_vulkan_score(self):
        path = self.root / "r4-b" / "dump" / "f800_pre_tonemap_scene_color.raw"
        path.write_bytes(np.full((N, N, 4), 0.7, "<f2").tobytes())
        report = self.failed("R4 repeat encoded")
        self.assertFalse(report["vulkan_scored"])

    def test_dropped_section_is_refused(self):
        log = self.root / "vk" / "game.log"
        log.write_text(log.read_text().replace("dropped_sections=0x0", "dropped_sections=0x180"))
        code, message = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("every section", message)

    def test_unapproved_limits_are_refused(self):
        limits = json.loads(s.LIMITS.read_text())
        limits["status"] = "proposed"
        s.LIMITS.write_text(json.dumps(limits))
        code, message = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("not approved", message)


if __name__ == "__main__":
    unittest.main()
