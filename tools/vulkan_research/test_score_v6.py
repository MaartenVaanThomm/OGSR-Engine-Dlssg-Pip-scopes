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
        limits["viewpoints"] = {"day": {**limits["viewpoints"]["stock"], **view}}
        path = self.root / "v6.json"
        path.write_text(json.dumps(limits))
        return path

    def day(self, path):
        return self.run_score("--limits", str(path), viewpoint="day")

    def test_file_names_the_viewpoints_and_is_recorded(self):
        plain_code, plain = self.run_score()
        self.assertNotIn("limits_file", plain)
        path = self.own_file()
        code, report = self.day(path)
        self.assertEqual(code, plain_code, report)
        self.assertEqual(report.pop("limits_file"),
                         {"path": str(path.resolve()), "sha256": hashlib.sha256(path.read_bytes()).hexdigest()})
        self.assertEqual(report.pop("viewpoint"), "day")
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

if __name__ == "__main__":
    unittest.main()
