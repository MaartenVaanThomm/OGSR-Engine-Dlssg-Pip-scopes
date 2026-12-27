"""Tests of check_validation.py. Claude Sonnet 5.6 (Claude Code), Vulkan N7 worker C."""
import contextlib
import hashlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import check_validation as v

NOISE = "".join(f"R5VK game validation warning: Layer name GalaxyOverlayVkLayer{s} does not conform to naming "
                "standard (Policy #LLP_LAYER_3)\n" for s in ("", "_VERBOSE", "_DEBUG"))
GOOD = ('CommandLine: ["x.exe" -renderer_r5_vk -vk_validation -vk_live]\n'
        "R5VK game validation layer VK_LAYER_KHRONOS_validation spec 1.4.363 impl 1\n" + NOISE +
        "R5VK game device ready extent=2560x1440 validation=1\n"
        "R5VK game teardown begun=5 presented=5 swapchainsDestroyed=2 validationErrors=0 validationWarnings=0\n")


class Validation(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def run_check(self, text):
        run = self.root / "vk"
        run.mkdir(exist_ok=True)
        (run / "game.log").write_text(text, newline="\n")
        with contextlib.redirect_stdout(io.StringIO()):
            code = v.main(["--out", str(self.root / "out.json"), str(run)])
        return code, json.loads((self.root / "out.json").read_text())["runs"][0]

    def fails(self, old, new, message):
        self.assertIn(old, GOOD)
        code, result = self.run_check(GOOD.replace(old, new))
        self.assertEqual((code, result["pass"]), (1, False))
        self.assertEqual(len(result["failures"]), 1, result["failures"])
        self.assertIn(message, result["failures"][0])

    def test_good_log(self):
        code, result = self.run_check(GOOD)
        self.assertEqual((code, result["pass"], result["other_messages"]), (0, True, []))
        self.assertEqual(result["sha256"], hashlib.sha256(GOOD.encode()).hexdigest())

    def test_errors(self):
        self.fails("validationErrors=0", "validationErrors=1", "validationErrors=1")

    def test_warnings(self):
        self.fails("validationWarnings=0", "validationWarnings=2", "validationWarnings=2")

    def test_no_teardown(self):
        self.fails("R5VK game teardown ", "R5VK game gone ", "got 0")

    def test_two_teardowns(self):
        self.fails("R5VK game teardown ", "R5VK game teardown validationErrors=0 validationWarnings=0\n"
                   "R5VK game teardown ", "got 2")

    def test_layer_line_missing(self):
        self.fails("validation layer VK_LAYER_KHRONOS_validation", "validation layer none", "layer line")

    def test_validation_zero(self):
        self.fails("validation=1", "validation=0", "validation=1")

    def test_switch_missing(self):
        self.fails(" -vk_validation", "", "command line")

    def test_other_messages_fail_with_clean_counts(self):
        late = NOISE.splitlines()[0]
        text = GOOD.replace("R5VK game teardown", f"R5VK game validation ERROR: bad\n{late}\nR5VK game teardown")
        code, result = self.run_check(text)
        self.assertEqual((code, result["pass"]), (1, False))
        self.assertEqual(result["other_messages"], ["R5VK game validation ERROR: bad", late])

    def test_without_teardown_the_rest_still_holds(self):
        text = GOOD.replace("R5VK game teardown ", "R5VK game gone ")
        self.assertEqual(v.check_log(text, teardown=False)[0], [])
        self.assertTrue(v.check_log(text + "R5VK game validation ERROR: bad\n", teardown=False)[0])

    def test_missing_log(self):
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(v.main([str(self.root / "absent")]), 1)


if __name__ == "__main__":
    unittest.main()
