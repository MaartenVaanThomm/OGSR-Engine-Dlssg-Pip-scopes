import copy
import json
from pathlib import Path
import subprocess
import sys
import unittest

from reconcile import ValidationError, reconcile

HERE = Path(__file__).resolve().parent


class ReconcileTests(unittest.TestCase):
    def setUp(self):
        self.data = json.loads((HERE / "example.json").read_text(encoding="utf-8"))
        self.view = self.data["observed_views"][0]
        self.root = self.view["root"]
        self.children = self.root["children"]

    def reject(self):
        with self.assertRaises(ValidationError):
            reconcile(self.data)

    def test_accounting(self):
        result = reconcile(self.data)["views"][0]["root"]
        self.assertEqual((result["duration_ticks"], result["covered_ticks"], result["unresolved_ticks"]), (1000, 940, 60))
        gap = result["children"][1]
        self.assertEqual((gap["covered_ticks"], gap["unresolved_ticks"]), (240, 160))
        self.assertEqual(gap["children"][1]["reason"], "not needed")

    def test_bad_capture_status(self):
        for field, value in [("disjoint", True), ("disjoint", 0), ("dropped_records", 1), ("dropped_records", True), ("frequency_hz", 0), ("frequency_hz", True)]:
            with self.subTest(field=field, value=value):
                original = self.data[field]
                self.data[field] = value
                self.reject()
                self.data[field] = original

    def test_view_coverage(self):
        self.data["observed_views"].append(copy.deepcopy(self.view))
        self.reject()
        self.data["observed_views"].clear()
        self.reject()

    def test_expected_duplicate_view(self):
        self.data["expected_views"].append(copy.deepcopy(self.data["expected_views"][0]))
        self.reject()

    def test_missing_duplicate_reordered_and_mismatched_spans(self):
        for mutate in (lambda c: c.pop(), lambda c: c.__setitem__(1, copy.deepcopy(c[0])), lambda c: c.reverse(), lambda c: c[0]["key"].__setitem__("frame", 43)):
            with self.subTest(mutate=mutate):
                data = copy.deepcopy(self.data)
                mutate(self.children)
                self.reject()
                self.data = data
                self.children = self.data["observed_views"][0]["root"]["children"]

    def test_bad_intervals(self):
        for index, field, value in [(0, "start", True), (0, "end", 0), (1, "start", 199), (1, "end", 1001), (2, "start", 599)]:
            with self.subTest(index=index, field=field, value=value):
                original = self.children[index][field]
                self.children[index][field] = value
                self.reject()
                self.children[index][field] = original

    def test_disabled_rules(self):
        disabled = self.children[1]["children"][1]
        disabled["reason"] = " "
        self.reject()
        disabled["reason"] = "not needed"
        disabled["start"] = 1
        self.reject()

    def test_cli(self):
        result = subprocess.run([sys.executable, str(HERE / "reconcile.py"), str(HERE / "example.json")], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout)["views"][0]["root"]["unresolved_ticks"], 60)


if __name__ == "__main__":
    unittest.main()
