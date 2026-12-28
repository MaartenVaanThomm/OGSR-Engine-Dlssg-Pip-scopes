"""The engine's refusal against the built modules. Claude Sonnet 5.6 (Claude Code), Vulkan N7 worker D.

Set R5VK_MODULE_DIR to the folder of the built DLLs; skipped otherwise. vk_startup.h refuses a module
when GetProcAddress finds r5vkPlanted; this asks the loaded DLLs the same question.
"""
import ctypes
import os
import unittest
from pathlib import Path

FOLDER = os.environ.get("R5VK_MODULE_DIR")


@unittest.skipUnless(FOLDER, "R5VK_MODULE_DIR is not set")
class Exports(unittest.TestCase):
    def load(self, name):
        return ctypes.CDLL(str(Path(FOLDER, name).resolve()))

    def check(self, name, refused, scoring):
        module = self.load(name)
        self.assertTrue(hasattr(module, "GetVkGameApi"))
        self.assertEqual(hasattr(module, "r5vkPlanted"), refused, "engine refusal")
        self.assertEqual(hasattr(module, "r5vkPlantedScoring"), scoring)

    def test_release(self):
        self.check("renderer_r5_vk.dll", False, False)

    def test_planted_is_refused(self):
        self.check("renderer_r5_vk_planted.dll", True, False)

    def test_scoring_is_loaded(self):
        self.check("renderer_r5_vk_scoring.dll", False, True)
        # The launchers' text search still refuses it.
        self.assertIn(b"r5vkPlanted", Path(FOLDER, "renderer_r5_vk_scoring.dll").read_bytes())


if __name__ == "__main__":
    unittest.main()
