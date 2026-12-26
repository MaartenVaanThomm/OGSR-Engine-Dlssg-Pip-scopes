"""The revision 8 amendment: scope lens entries in the draw counts, and OGSR_VK_OUTPUT.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import unittest

import test_score_v5 as base


class Amendment(base.Score):
    def lines(self, run, **counts):
        """Rewrite the run's drawcounts lines: the fixture's counts with `counts` over them."""
        path = self.root / run / "game.log"
        out = []
        for line in path.read_text().splitlines():
            if " drawcounts " in line:
                head, _, tail = line.partition(" play=")
                got = dict(item.split("=") for item in tail.split()[1:])
                got.update({k: str(v) for k, v in counts.items()})
                line = f"{head} play={tail.split()[0]} " + " ".join(f"{k}={v}" for k, v in got.items())
            out.append(line)
        path.write_text("\n".join(out) + "\n")

    def lens(self, **vk):
        for run in ("r4-a", "r4-b"):
            self.lines(run, hud_lens=1, distort_lens=1)
        for run in ("vk", "vk-b", "control", *base.FAULTS):
            self.lines(run, **{"hud": 2, "distortion": 2, "hud_lens": 1, "distort_lens": 1, **vk})

    def test_lens_entries_are_taken_out_of_r4(self):
        self.lens()
        code, report = self.run_score()
        self.assertEqual(code, 0, report["failures"] if code == 1 else report)

    def test_another_kind_still_fails(self):
        self.lens(forward=2)
        self.failed("draw counts of vk differ")

    def test_lens_entries_must_be_equal(self):
        self.lens(hud_lens=0)
        self.failed("draw counts of vk differ")

    def test_skipping_without_logging_fails(self):
        for run in ("vk", "vk-b"):
            self.lines(run, hud=2)
        self.failed("draw counts of vk differ")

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


for name in [n for n in vars(base.Score) if n.startswith("test_")]:
    setattr(Amendment, name, None)

if __name__ == "__main__":
    unittest.main()
