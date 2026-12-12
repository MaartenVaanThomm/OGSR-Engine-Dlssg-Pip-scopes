"""Synthetic unit tests: these fixtures are not GPU or WARP measurements."""
import unittest
import report


def fixture(fail=(), skip=(), debug=True, override=False, errors=0):
    lines = ["Reflected 263. Max end (exclusive) b/t/s 4/14/4. Arrays 0, other 0"]
    if override:
        lines.append("Two VS overrides active")
    lines.append("Debug layer " + ("on" if debug else "off"))
    for i, (vs, ps) in enumerate(report.CASES):
        name = f"{vs} + {ps}"
        lines.append(f"Missing shader for {name}" if i in skip else f"{name}: " + ("0x80070057" if i in fail else "0x00000000"))
    if errors:
        lines.append("Synthetic debug error: linkage")
    lines.append(f"Cases 11, failed {len(fail)}, skipped {len(skip)}")
    if debug:
        lines.append(f"Debug errors {errors}")
    return "\n".join(lines) + "\n"


class SyntheticProbeTests(unittest.TestCase):
    def test_baseline_and_changed(self):
        baseline = report.parse(fixture(fail=(7, 8, 9), errors=3), 1)
        changed = report.parse(fixture(override=True), 0)
        self.assertEqual([x[1] for x in baseline[3]].count("FAIL"), 3)
        self.assertEqual([x[1] for x in changed[3]].count("PASS"), 11)
        self.assertIn("not diagnoses", report.report(baseline))

    def test_missing_and_debug_off(self):
        data = report.parse(fixture(skip=(2,), debug=False), 1)
        self.assertEqual(data[3][2][1], "SKIP")
        self.assertIn("not observed (debug off)", report.report(data))

    def test_malformed_and_unaccounted(self):
        good = fixture()
        bad = [good[:-1], good.replace("Cases 11", "Cases 10"),
               good.replace("Debug errors 0\n", ""),
               good.replace("0x00000000", "0xBAD", 1),
               good.replace("Debug layer on", "Debug layer perhaps"),
               good.replace("Cases 11", "Missing shader for unexpected\nCases 11"),
               good.replace("Cases 11", "Cases 11, failed 1, skipped 0\nCases 11")]
        for text in bad:
            with self.subTest(text=text), self.assertRaises(ValueError):
                report.parse(text, 0)
        with self.assertRaises(ValueError):
            report.parse(good, 1)
        with self.assertRaises(ValueError):
            report.parse(fixture(errors=1).replace("Synthetic debug error: linkage\n", ""), 1)


if __name__ == "__main__":
    unittest.main()
