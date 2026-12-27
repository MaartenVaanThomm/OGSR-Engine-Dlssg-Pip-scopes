# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
"""score_v5.py on synthetic 64x64 run folders: a matching pair passes, each rule fails alone."""
import contextlib
import io
import json
import re
import tempfile
import unittest
from pathlib import Path

import numpy as np

import check_run
import test_check_run
import score_v5 as s

N = 64
FRAMES = [800, 1769]
MATRIX = [float(i == j) for i in range(4) for j in range(4)]
FAULTS = ("blend_linear", "exposure_110")
RELEASE, TEST = "release", "testdll"
KINDS = " ".join(f"{k}={0 if k == 'glass' else 3}" for k in s.KINDS)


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


def presented():
    out = np.full((N, N, 4), 128, "u1")
    out[60:62, 40:48] = 255  # UI
    return out


def put(path, array):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(array.tobytes())


def presented_lines(count):
    return [f"x R5VK world presented generation=1 serial={i}" for i in range(count)]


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
        limits["release_module_sha256"] = RELEASE
        limits.update(release_exe_sha256="exe", reused_r4_exe_sha256="oldexe")  # test_score_v5_reuse.py
        previous = s.LIMITS
        self.addCleanup(setattr, s, "LIMITS", previous)
        s.LIMITS = self.root / "limits.json"
        s.LIMITS.write_text(json.dumps(limits))
        for name in ("r4-a", "r4-b", "sunless", "nograss"):
            self.r4(name)
        for name in ("vk", "vk-b"):
            self.vk(name)
        self.vk("control", module=TEST)
        for name in FAULTS:
            self.vk(name, {"OGSR_VK_V5_FAULT": name}, TEST)
        self.change("blend_linear", "main.scene.encoded.raw", slice(48, 56))
        self.change("exposure_110", "main.display.toned.raw", slice(48, 56))

    def hashes(self, run, module=None):
        hashes = [{"Path": f"x.{k}", "Hash": k} for k in ("exe", "imr", "ltx", "sav", "script")]
        if module:
            hashes.append({"Path": "renderer_r5_vk.dll", "Hash": module})
        (run / "hashes.json").write_text(json.dumps(hashes))

    def common(self, name, switches=None, module=None, frames=FRAMES):
        run = self.root / name
        run.mkdir(exist_ok=True)
        self.hashes(run, module)
        (run / "exit.txt").write_text("0\n")
        switches = switches or {}
        lines = [f"x Test switches count={len(switches)}"] + [f"x Test switch {k}={v}" for k, v in switches.items()]
        tag = "R5VK" if module else "R4DUMP"
        for frame in frames:
            lines.append(f"x R4DUMP wind play={frame} v=1,2")
            lines.append(f"x {tag} drawcounts play={frame} {KINDS}")
            lines.append(f"x {tag} lens play={frame} hud_lens=0 distort_lens=0")
            lines.append(f"x R4DUMP volumetric play={frame} lights={int(frame == 800)}")
            lines.append(f"x R4DUMP extra play={frame} faded_portals=0 hud_sorted=2 fluid_volumes=0")
            lines.append(f"x R4DUMP display play={frame} rain={0.5 if frame == 1769 else 0} wetness=0")
        count = check_run.PLAY_FRAMES["v5"]["stock"]
        lines.append(f"x immersion_replay: done frames={count + check_run.FLASH_FRAMES} csv=a.csv")
        lines.append("x CommandLine: [a.exe" + (" -renderer_r5_vk -vk_validation]" if module else " -nodlssg]"))
        if module:
            lines += test_check_run.VALIDATION
        if module:
            lines += ["x R5VK collect validate result=PASS dev=1 play=4294967295",
                      "x R5VK collect preplay submitted=0 dropped=0 tokens=0"] + presented_lines(count)
        (run / "game.log").write_text("\n".join(lines) + "\n")
        return run

    def r4(self, name, frames=FRAMES):
        run = self.common(name, frames=frames)
        depth, position, _, colour = planes()
        if name == "nograss":
            depth[32:40] = 0.95
        if name == "sunless":
            colour = colour.copy()
            colour[:, :, :3] = 0.25
            colour[40:48] = 0.5
        before = colour.copy()
        before[48:50, :8] = 0.2  # effects: 16 px of opaque
        rows = []
        for frame in frames:
            def add(stage, role, form, array):
                file = f"f{frame}_{stage}_{role}.raw"
                put(run / "dump" / file, array)
                rows.append({"kind": "dump", "play_frame": frame, "view": "main", "stage": stage, "role": role,
                             "format": form, "width": array.shape[-1] if array.ndim == 2 else N,
                             "height": 1 if array.size == 1 else N, "file": file, "view_projection": MATRIX})
            add("gbuffer", "depth", "d24_unorm_s8_uint", (depth.astype(np.float64) * 0xFFFFFF).astype("<u4"))
            add("gbuffer", "position", "r16g16b16a16_float", position)
            add("gbuffer", "color", "r8g8b8a8_unorm", np.zeros((N, N, 4), "u1"))
            add("pre_forward", "scene_color", "r16g16b16a16_float", before)
            add("pre_tonemap", "scene_color", "r16g16b16a16_float", colour)
            add("pre_tonemap", "exposure", "r32_float", np.ones((1, 1), "<f4"))
            add("pre_aa", "scene_color", "r16g16b16a16_float", colour)
            add("post_combine2", "display_color", "r16g16b16a16_float", colour)
            add("post_pp", "base_color", "r8g8b8a8_unorm", np.full((N, N, 4), 128, "u1"))
            add("pre_present", "base_color", "r8g8b8a8_unorm", presented())
        (run / "dump" / "manifest.jsonl").write_text("".join(json.dumps(r) + "\n" for r in rows))

    def vk(self, name, switches=None, module=RELEASE, frames=FRAMES):
        run = self.common(name, {"OGSR_VK_WORLD_CAPTURE": "c", **(switches or {})}, module, frames)
        with (run / "game.log").open("a") as log:
            log.write("x N7LATEBONES armed\n")
            for frame in frames:
                log.write(f"x R5VK collect capture play={frame} sun=1 written=1 lights=1 dropped_sections=0x0\n")
        depth, position, ids, colour = planes()
        for frame in frames:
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
            put(folder / "main.display.presented.raw", presented())  # grey: BGRA equals RGBA

    def change(self, run, file, rows, value=0.7, frames=FRAMES):
        for frame in frames:
            path = self.root / run / "m" / f"f{frame}" / file
            data = np.frombuffer(path.read_bytes(), "<f2").reshape(N, N, 4).copy()
            data[rows] = value
            path.write_bytes(data.tobytes())

    def normalise(self, viewpoint):
        # The fixtures are written with the stock replay's length; give them the scored viewpoint's.
        for log in self.root.glob("*/game.log"):
            count = next(v[viewpoint] for v in check_run.PLAY_FRAMES.values() if viewpoint in v)
            text = [x for x in log.read_text().splitlines()
                    if not re.fullmatch(r"x R5VK world presented generation=1 serial=\d+", x)]
            text = [re.sub(r"done frames=\d+", f"done frames={count + check_run.FLASH_FRAMES}", x) for x in text]
            if "x R5VK collect preplay submitted=0 dropped=0 tokens=0" in text:
                text += presented_lines(count)
            log.write_text("\n".join(text) + "\n")

    def run_score(self, *extra, faults=FAULTS, viewpoint="stock", control=True):
        self.normalise(viewpoint)
        args = ["--viewpoint", viewpoint]
        if control:
            args += ["--control", str(self.root / "control")]
        for flag, name in (("--r4-a", "r4-a"), ("--r4-b", "r4-b"), ("--sunless", "sunless"),
                           ("--nograss", "nograss"), ("--vk", "vk"), ("--vk-b", "vk-b")):
            args += [flag, str(self.root / name)]
        for name in faults:
            args += ["--fault", f"{name}={self.root / name}"]
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = s.main(args + list(extra))
        return code, json.loads(out.getvalue()) if out.getvalue() else err.getvalue()

    def failed(self, word, **how):
        code, report = self.run_score(**how)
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

    def both(self, file, rows, value=0.7, frames=FRAMES):
        for run in ("vk", "vk-b", "control"):
            self.change(run, file, rows, value, frames)

    # 1 and 3: frame 490 gates every class, and the fire patch by the pixels R4's effects change.
    def test_a_run_whose_collection_stopped_is_refused(self):
        with (self.root / "vk" / "game.log").open("a") as log:
            log.write("x R5VK collect validate result=FAIL dev=1 play=1800 token=display_middle_gray fatal=1\n")
        code, text = self.run_score()
        self.assertEqual(code, 2, text)
        self.assertIn("vk: the log says", text)

    def fire(self):
        for name in ("r4-a", "r4-b", "sunless", "nograss"):
            self.r4(name, [490])
        for name in ("vk", "vk-b", "control"):
            self.vk(name, module=TEST if name == "control" else RELEASE, frames=[490])
        limits = json.loads(s.LIMITS.read_text())
        view = limits["viewpoints"]["fire"]
        view.update(frames=[490], box=[0, 40, 32, 56], faults={}, min_class_pixels={"fire_effects": 16})
        s.LIMITS.write_text(json.dumps(limits))
        return {"viewpoint": "fire", "faults": ()}

    def test_fire_missing_particles_fails_on_the_effects_pixels(self):
        how = self.fire()
        self.assertEqual(self.run_score(**how)[0], 0)
        for run in ("vk", "vk-b", "control"):  # no particles: the pre_forward colour stays
            self.change(run, "main.scene.encoded.raw", (slice(48, 50), slice(0, 8)), 0.2, [490])
        report = self.failed("Vulkan encoded fire_effects", **how)
        self.assertLess(report["frames"]["490"]["vk"]["encoded"]["frame"]["bad_ratio"], 0.02)

    def test_fire_gates_all_classes(self):
        how = self.fire()
        self.both("main.scene.encoded.raw", slice(16, 32), frames=[490])
        self.failed("Vulkan encoded trees", **how)

    def test_effects_gated_at_any_size(self):  # 2
        limits = json.loads(s.LIMITS.read_text())
        limits["min_frame_gate_pixels"] = 100
        s.LIMITS.write_text(json.dumps(limits))
        self.both("main.scene.encoded.raw", (slice(48, 50), slice(0, 8)), 0.2)
        self.failed("frame 800 Vulkan encoded effects")

    def test_pooled_gate_catches_small_classes(self):  # 4
        limits = json.loads(s.LIMITS.read_text())
        limits["min_frame_gate_pixels"] = 10 ** 6
        s.LIMITS.write_text(json.dumps(limits))
        self.both("main.scene.encoded.raw", slice(48, 56))
        report = self.failed("all frames vk encoded opaque")
        self.assertFalse(any(f.startswith("frame 800 Vulkan encoded opaque") for f in report["failures"]))

    def test_module_hashes(self):  # 5
        for run, module, word in (("vk", TEST, "not the frozen release"), ("vk-b", "other", "not the frozen release"),
                                  ("blend_linear", "other", "different modules"),
                                  ("control", RELEASE, "different modules")):
            self.setUp()
            self.hashes(self.root / run, module)
            code, message = self.run_score()
            self.assertEqual(code, 2, message)
            self.assertIn(word, message)
        self.setUp()
        for run in ("blend_linear", "exposure_110", "control"):
            self.hashes(self.root / run, RELEASE)
        self.assertIn("used the release DLL", self.run_score()[1])
        self.setUp()
        self.hashes(self.root / "vk")
        self.assertIn("lacks the module DLL", self.run_score()[1])

    def test_no_grass_needs_the_release_dll(self):  # 5
        runs = {n: self.root / n for n in ("vk", "control")}
        limits = {"release_module_sha256": RELEASE}
        self.vk("grassless", module=TEST)
        with self.assertRaisesRegex(s.Bad, "fault-no_grass: the module is not"):
            s.check_modules({**runs, "fault-no_grass": self.root / "grassless"}, limits)

    def test_control_run(self):  # 6
        code, report = self.run_score(control=False)
        self.assertEqual((code, report["not_run"]), (3, ["control"]))
        self.change("control", "main.scene.encoded.raw", slice(0, 1), 0.501)
        self.failed("without a fault differs")

    def test_draw_counts(self):  # 7
        code, report = self.run_score()
        self.assertEqual(report["not_covered"], ["glass"])
        log = self.root / "vk" / "game.log"
        log.write_text(log.read_text().replace("particles=3", "particles=2"))
        self.failed("draw counts of vk differ")
        log.write_text(log.read_text().replace("drawcounts", "nocounts"))
        self.assertEqual(self.run_score()[0], 2)

    def test_ui_is_compared_on_the_presented_stage(self):  # 8
        for run in ("vk", "vk-b", "control"):
            for frame in FRAMES:
                put(self.root / run / "m" / f"f{frame}" / "main.display.presented.raw", np.full((N, N, 4), 128, "u1"))
        report = self.failed("Vulkan presented ui")
        self.assertFalse(any("output" in f for f in report["failures"]))

    def test_pond_water_raster(self):  # 9
        frames = [900, 1100]
        for name in ("r4-a", "r4-b", "sunless", "nograss"):
            self.r4(name, frames)
        for name in ("vk", "vk-b", "control"):
            self.vk(name, module=TEST if name == "control" else RELEASE, frames=frames)
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"]["pond"].update(faults={}, min_class_pixels={"water": 1, "sky": 1})
        del limits["viewpoints"]["pond"]["r4_empty_entries"]  # test_score_v5_empty.py covers the table
        s.LIMITS.write_text(json.dumps(limits))
        level, log = write_level(self.root)
        how = {"viewpoint": "pond", "faults": ()}
        extra = ("--level", str(level), "--draw-logs", str(log))
        code, report = self.run_score(*extra, **how)
        self.assertEqual(code, 0, report)
        # One triangle over the screen at z .5: every pixel except the weapon rows, whose depth is .01.
        self.assertEqual(report["class_pixels"]["water"], 2 * 56 * N)
        self.both("main.scene.encoded.raw", slice(48, 56), frames=frames)
        code, report = self.run_score(*extra, **how)
        self.assertTrue(any("Vulkan encoded water" in f for f in report["failures"]), report["failures"])

    def test_every_viewpoint_of_the_limits_can_be_run_and_scored(self):
        here = Path(__file__).parent
        views = json.loads((here / "v5_r4_limits.json").read_text())["viewpoints"]
        launcher = (here / "Run-V5.ps1").read_text(encoding="utf-8")
        scorer = (here / "score_v5.py").read_text(encoding="utf-8")
        for name in views:
            self.assertIn(f'"{name}"', scorer)
            self.assertIn(f"'{name}'", launcher)
            self.assertRegex(launcher, rf"(?m)(^|; )\s*{name}\s*= \"")

    def test_placement_script_must_be_the_same_in_every_run(self):
        path = self.root / "vk" / "hashes.json"
        path.write_text(path.read_text().replace('"script"}', '"other"}'))
        code, message = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("placement script", message)

    def test_exit_code_is_required(self):
        for run in ("r4-b", "vk"):
            self.setUp()
            (self.root / run / "exit.txt").write_text("-1073741819\n")
            code, message = self.run_score()
            self.assertEqual(code, 2)
            self.assertIn("exit code", message)
            (self.root / run / "exit.txt").unlink()
            self.assertIn("no exit.txt", self.run_score()[1])

    def test_not_drawn_is_refused(self):
        with (self.root / "r4-b" / "game.log").open("a") as log:
            log.write("x R5VK particles NOT DRAWN: 3\n")
        code, message = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("NOT DRAWN", message)

    def test_unclaimed_hud_item_is_refused(self):
        log = self.root / "vk" / "game.log"
        log.write_text(log.read_text() + "x R5VK collect NOT DRAWN hud_item_unclaimed weapons\\pm\\wpn_pm_hud\n")
        code, message = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("hud_item_unclaimed", message)

    def test_dynamic_forward_not_drawn_is_refused(self):
        # The C5 guard's lines, on a scored frame and on another one.
        log = self.root / "vk" / "game.log"
        text = log.read_text()
        for token in ("dynamic_forward", "dynamic_forward_pass"):
            for play in (800, 123):
                with self.subTest(token=token, play=play):
                    log.write_text(text + f"x R5VK collect NOT DRAWN {token} play={play} count=1 shader=a\\b\n")
                    code, message = self.run_score()
                    self.assertEqual(code, 2, message)
                    self.assertIn(token, message)

    def test_scope_not_drawn_only_counts_on_scored_frames(self):
        log = self.root / "vk" / "game.log"
        text = log.read_text()
        log.write_text(text + "x NOT DRAWN scope play=123\n")
        self.assertEqual(self.run_score()[0], 0)
        log.write_text(text + "x NOT DRAWN scope play=800\n")
        self.assertEqual(self.run_score()[0], 2)

    def test_local_lit_in_the_scorer(self):  # 9
        for name in ("r4-a", "r4-b", "sunless", "nograss", "vk", "vk-b"):
            run = self.root / name
            for frame in FRAMES:
                for path in (run / "dump" / f"f{frame}_gbuffer_position.raw", run / "m" / f"f{frame}" / "main.position.raw"):
                    if path.exists():
                        data = np.frombuffer(path.read_bytes(), "<f2").reshape(N, N, 4).copy()
                        data[16:, :, :2] = 1  # normal towards the eye
                        path.write_bytes(data.tobytes())
                if name.startswith("vk"):
                    light = np.zeros(1, s.lit.LIGHT)
                    light["position"], light["inv_range2"], light["kind"] = (0, 0, 3), 1 / 36, s.lit.POINT
                    light["color"], light["specular"] = 1, 0.5
                    matrices = np.eye(4, dtype="<f4").tobytes() * 2
                    (run / "l" / f"f{frame}" / "main.lights").write_bytes(
                        b"R5LT" + np.uint32(1).tobytes() + matrices + light.tobytes())
            if name in ("r4-a", "r4-b", "sunless", "nograss"):
                for frame in FRAMES:
                    put(run / "dump" / f"f{frame}_gbuffer_color.raw", np.full((N, N, 4), 128, "u1"))
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"]["torch"].update(frames=FRAMES, min_class_pixels={"local_lit": 1})
        s.LIMITS.write_text(json.dumps(limits))
        how = {"viewpoint": "torch", "faults": (), "control": False}
        code, report = self.run_score(**how)
        self.assertEqual(code, 0, report)
        lit_pixels = report["class_pixels"]["local_lit"]
        self.assertTrue(0 < lit_pixels < 2 * N * N)
        for run in ("vk", "vk-b"):
            self.change(run, "main.scene.encoded.raw", slice(16, 64))
        self.failed("Vulkan encoded local_lit", **how)


class Scout(Score):
    """scout_v5.py on the same synthetic R4 runs."""

    def test_scout(self):
        import scout_v5

        for name in ("r4-a", "r4-b", "r4-sunless", "r4-nograss", "r4-noshafts", "r4-noflare", "r4-weakbloom"):
            self.r4(name)
        for name in ("r4-a", "r4-b", "r4-sunless", "r4-nograss", "r4-noshafts", "r4-noflare", "r4-weakbloom"):
            (self.root / name).rename(self.root / f"stock-{name}")
        path = self.root / "stock-r4-noshafts" / "dump" / "f800_post_combine2_display_color.raw"
        path.write_bytes(np.full((N, N, 4), 0.7, "<f2").tobytes())
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(scout_v5.main([str(self.root), "--viewpoints", "stock"]), 0)
        frames = json.loads(out.getvalue())["stock"]["frames"]
        self.assertEqual(frames["800"]["changed_by_noshafts"]["combined"], N * N)
        self.assertEqual(frames["800"]["changed_by_noshafts"]["output"], 0)
        self.assertEqual(frames["800"]["changed_by_weakbloom"]["combined"], 0)
        self.assertEqual(frames["800"]["pixels"]["effects"], 16)
        self.assertEqual(frames["800"]["pixels"]["ui"], 16)
        stock = json.loads(out.getvalue())["stock"]
        self.assertEqual(stock["volumetric_non_zero"], ["800"])
        self.assertEqual(stock["extra_total"],
                         {"faded_portals": 0, "hud_sorted": 4, "fluid_volumes": 0, "hud_emissive": 0})
        self.assertEqual(stock["hud_emissive_unknown"], ["800", "1769"])
        self.assertEqual(stock["flags"], ["play 800: volumetric_lights=1", "play 1769: rain=0.5"])


    def test_hud_emissive_is_counted_apart(self):
        import scout_v5

        self.r4("r4-a")
        (self.root / "r4-a").rename(self.root / "stock-r4-a")
        log = self.root / "stock-r4-a" / "game.log"
        log.write_text(log.read_text().replace("play=1769 faded_portals=0 hud_sorted=2 fluid_volumes=0",
                                               "play=1769 faded_portals=0 hud_sorted=2 fluid_volumes=0 hud_emissive=1"))
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(scout_v5.main([str(self.root), "--viewpoints", "stock", "--counts-only"]), 0)
        stock = json.loads(out.getvalue())["stock"]
        self.assertEqual(stock["hud_emissive_frames"], ["1769"])
        self.assertEqual(stock["frames"]["1769"]["world_emissive"], 2)
        self.assertEqual(stock["frames"]["800"]["hud_emissive"], None)


# Scout reuses the fixtures, not the scorer's tests.
for name in [n for n in vars(Score) if n.startswith("test_")]:
    setattr(Scout, name, None)


def write_level(root):
    """A level.geom with one screen-covering triangle and the log row that draws it as water."""
    decl = np.array([(0, 0, 2, 0, 0, 0), (0xFF, 0, 17, 0, 0, 0)], "<u2,<u2,u1,u1,u1,u1").tobytes()
    verts = np.array([(-1, 1, .5), (3, 1, .5), (-1, -3, .5)], "<f4").tobytes()
    vbs = np.uint32(1).tobytes() + decl + np.uint32(3).tobytes() + verts
    ibs = np.uint32([1, 3]).tobytes() + np.array([0, 1, 2], "<u2").tobytes()
    data = b"".join(np.uint32([cid, len(body)]).tobytes() + body for cid, body in ((9, vbs), (10, ibs)))
    level, log = root / "level.geom", root / "draws.log"
    level.write_bytes(data)
    log.write_text("x LEVELFORWARDDRAW 0 800 main 0 2 0 0 0 0 0 0 3 0 3\n")
    return level, log


if __name__ == "__main__":
    unittest.main()
