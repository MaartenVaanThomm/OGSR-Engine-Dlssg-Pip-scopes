"""score_v5.py --limits, on the synthetic runs of test_score_v5.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import contextlib
import hashlib
import io
import json
import unittest

import score_v5 as s
import test_score_v5 as base


class Limits(base.Score):
    def own_file(self, **view):
        """The fixture's limits as another file, its viewpoint renamed to day."""
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"] = {"torch": {**limits["viewpoints"]["stock"], **view}}
        path = self.root / "v6.json"
        path.write_text(json.dumps(limits))
        return path

    def day(self, path):  # any viewpoint name the V5 file lacks
        return self.run_score("--limits", str(path), viewpoint="torch")

    def test_file_names_the_viewpoints_and_is_recorded(self):
        plain_code, plain = self.run_score()
        self.assertNotIn("limits_file", plain)
        path = self.own_file()
        code, report = self.day(path)
        self.assertEqual(code, plain_code, report)
        self.assertEqual(report.pop("limits_file"),
                         {"path": str(path.resolve()), "sha256": hashlib.sha256(path.read_bytes()).hexdigest()})
        self.assertEqual(report.pop("viewpoint"), "torch")
        report.pop("runs"), plain.pop("runs")  # the fixture rewrites the logs for each viewpoint
        for key in ("viewpoint", "limits"):
            plain.pop(key, None)
            report.pop(key, None)
        self.assertEqual(report, plain)

    def test_day_needs_the_option(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            s.main(["--viewpoint", "day"])

    def test_file_says_which_viewpoint_is_placed(self):
        for name in ("r4-a", "r4-b", "sunless", "nograss", "vk", "vk-b", "control", *base.FAULTS):
            path = self.root / name / "hashes.json"
            path.write_text(json.dumps([e for e in json.loads(path.read_text()) if not e["Path"].endswith("script")]))
        code, report = self.day(self.own_file())
        self.assertNotEqual(code, 2, report)
        code, message = self.day(self.own_file(placed=True))
        self.assertEqual(code, 2)
        self.assertIn("lacks the placement script", message)

    def test_output_folder_is_allowed_on_vulkan_runs_only(self):
        def add(run):
            path = self.root / run / "game.log"
            text = path.read_text().replace("Test switches count=1", "Test switches count=2")
            text = text.replace("Test switches count=0", "Test switches count=1")
            path.write_text(text + "x Test switch OGSR_VK_OUTPUT=D:\\x\\ui\n")

        add("vk")
        code, report = self.run_score()
        self.assertEqual(code, 0, report["failures"] if code == 1 else report)
        add("r4-b")
        code, message = self.run_score()
        self.assertEqual(code, 2)
        self.assertIn("OGSR_VK_OUTPUT", message)

    def test_unreadable_file_is_refused(self):
        with contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(s.main(["--limits", str(self.root / "none.json"), "--viewpoint", "day"]), 2)
        self.assertIn("refused", err.getvalue())


for name in [n for n in vars(base.Score) if n.startswith("test_")]:
    setattr(Limits, name, None)

# The fixture of test_score_v5 without its tests.
Fixture = type("Fixture", (unittest.TestCase,),
               {n: f for n, f in vars(base.Score).items() if not n.startswith(("test_", "__"))})


class SharedFault(Fixture):
    """One run as control (two frames) and planted fault (two later frames)."""
    FOUR = [800, 1000, 1200, 1769]
    FAULT = "blend_linear"

    def setUp(self):
        super().setUp()
        for name in ("r4-a", "r4-b", "sunless", "nograss"):
            self.r4(name, self.FOUR)
        for name in ("vk", "vk-b"):
            self.vk(name, frames=self.FOUR)
        self.shared()
        self.change("shared", "main.scene.encoded.raw", slice(48, 56), frames=self.FOUR[2:])
        limits = json.loads(s.LIMITS.read_text())
        view = limits["viewpoints"]["stock"]
        view.update(frames=self.FOUR, shared_fault=True, fault_from=1200,
                    faults={self.FAULT: {"stage": "encoded", "class": "effects", "min_pixels": 1}})
        s.LIMITS.write_text(json.dumps(limits))

    def shared(self, states=("off", "off", "on", "on"), start="1200"):
        self.vk("shared", {"OGSR_VK_V5_FAULT": self.FAULT, "OGSR_VK_V5_FAULT_FROM": start}, base.TEST,
                      self.FOUR)
        with (self.root / "shared" / "game.log").open("a") as log:
            for frame, state in zip(self.FOUR, states):
                if state:
                    log.write(f"x R5VK collect fault play={frame} state={state}\n")

    def score(self):
        run = str(self.root / "shared")
        return self.run_score("--control", run, "--fault", f"{self.FAULT}={run}", faults=(), control=False)

    def limits_view(self, **change):
        limits = json.loads(s.LIMITS.read_text())
        limits["viewpoints"]["stock"].update(change)
        s.LIMITS.write_text(json.dumps(limits))

    def refused(self, word):
        code, message = self.score()
        self.assertEqual(code, 2, message)
        self.assertIn(word, message)

    def failures(self):
        code, report = self.score()
        self.assertEqual(code, 1, report)
        return report

    def test_shared_run_passes_as_both(self):
        code, report = self.score()
        self.assertEqual(code, 0, report["failures"] if code == 1 else report)
        self.assertGreater(report["faults"][self.FAULT]["good_to_bad"], 0)

    def test_the_log_must_say_off_then_on(self):
        for states in (("on", "off", "on", "on"), ("off", "off", "on", "off"), ("off", None, "on", "on")):
            self.shared(states)
            self.refused("must log the fault as")

    def test_the_switch_must_name_the_limits_frame(self):
        self.shared(start="1000")
        self.refused("OGSR_VK_V5_FAULT_FROM")

    def test_a_failed_control_voids_the_fault(self):
        self.change("shared", "main.scene.encoded.raw", slice(0, 1), 0.501, self.FOUR[:1])
        report = self.failures()
        self.assertIn("void", report["faults"][self.FAULT])

    def test_a_classless_fault_needs_only_the_gate(self):
        self.limits_view(faults={self.FAULT: {"stage": "encoded", "class": None, "min_pixels": None}})
        code, report = self.score()
        self.assertEqual(code, 0, report["failures"] if code == 1 else report)

    def test_each_pair_needs_its_classes(self):
        self.limits_view(faults={self.FAULT: {"stage": "encoded", "class": "effects", "min_pixels": 33}})
        report = self.failures()
        self.assertFalse(report["vulkan_scored"])
        self.assertTrue(any("over the fault frames" in f for f in report["failures"]), report["failures"])
        self.limits_view(faults={self.FAULT: {"stage": "encoded", "class": "effects", "min_pixels": 1}},
                         min_class_pixels={"effects": 33})
        self.assertTrue(any("over the control frames" in f for f in self.failures()["failures"]))

    def test_frames_class_and_one_run_are_required(self):
        self.limits_view(fault_from=None)
        self.refused("no fault_from")
        self.limits_view(fault_from=1000)
        self.refused("two frames before")
        self.limits_view(fault_from=1200, faults={"no_particles": {"stage": "encoded", "class": None}})
        self.refused("no class and size")
        self.limits_view(faults={self.FAULT: {"stage": "encoded", "class": "effects", "min_pixels": 1}})
        code, message = self.run_score("--fault", f"{self.FAULT}={self.root / 'shared'}", faults=())
        self.assertEqual(code, 2, message)
        self.assertIn("same run", message)


if __name__ == "__main__":
    unittest.main()
