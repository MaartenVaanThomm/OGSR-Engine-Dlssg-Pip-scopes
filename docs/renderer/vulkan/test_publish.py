"""Offline checks for the two Vulkan trackers. GPT-6.3 Astra (Codex)."""
import unittest

from publish import RESEARCH_SNAPSHOT, SNAPSHOT_URL, command, render, validate_research


class ResearchTrackerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.snapshot = command("git", "show", f"{RESEARCH_SNAPSHOT}:docs/VULKAN_PROGRESS.md")
        cls.revision = command("git", "rev-parse", "HEAD")

    def change_first_open_check(self, suffix):
        lines = self.snapshot.splitlines()
        index = next(i for i, line in enumerate(lines) if line.startswith("- [ ]"))
        lines[index] = lines[index].replace("[ ]", "[x]", 1) + suffix
        return "\n".join(lines)

    def test_independent_scores_and_revisions(self):
        changed = self.change_first_open_check(" [Test link](VULKAN_CHECKPOINT.md)")
        validate_research(self.snapshot)
        validate_research(changed)
        before, research = render(self.snapshot, self.revision, True).split('<div id="research">')
        after, updated = render(changed, self.revision, True).split('<div id="research">')
        self.assertEqual(before, after)
        release = "https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/vulkan-n7-vanilla-20261231"
        self.assertIn(f'href="{release}"', after)
        self.assertNotIn(release, updated)
        self.assertIn('class="score">27 of 32<', research)
        self.assertIn('class="score">28 of 32<', updated)
        self.assertIn(SNAPSHOT_URL, updated)
        self.assertIn("/blob/vulkan-native/docs/VULKAN_CHECKPOINT.md", updated)
        self.assertNotIn("/blob/vulkan-research/", updated)
        for view in (after, updated):
            self.assertIn(f"/commit/{self.revision}", view)

    def test_evidence_required(self):
        for suffix in ("", " [Missing](missing-report.md)", " [Outside](../CLAUDE.md)"):
            with self.subTest(suffix=suffix), self.assertRaisesRegex(ValueError, "3.2 needs"):
                validate_research(self.change_first_open_check(suffix))

    def test_withdrawing_credit_needs_evidence(self):
        with self.assertRaisesRegex(ValueError, "0.1 needs"):
            validate_research(self.snapshot.replace("- [x]", "- [ ]", 1))


if __name__ == "__main__":
    unittest.main()
