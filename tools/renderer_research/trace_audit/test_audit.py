import csv
from pathlib import Path
import tempfile
import unittest

from audit import audit, HEADER


def zone(name, start, end):
    return [name, "source", str(start), str(end - start)]


def scene(prefix, start):
    return [zone(prefix + "rr_gpu_" + name, start + offset, start + offset + 2)
            for name, offset in (("gbuffer", 1), ("lights", 4), ("combine", 7))]


class AuditTests(unittest.TestCase):
    def run_audit(self, rows):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "trace.csv"
            with path.open("w", newline="", encoding="utf-8") as stream:
                writer = csv.writer(stream)
                writer.writerow(HEADER)
                writer.writerows(rows)
            return audit(path)

    def base(self):
        return ([zone("Render", 0, 10)] + scene("", 0)
                + [zone("pip_render", 20, 30), zone("Render", 20, 30)] + scene("pip_", 20))

    def test_equal_edges_and_unsorted_rows(self):
        self.assertEqual(self.run_audit(list(reversed(self.base()))), (1, 1, 0))

    def test_startup_missing_lights(self):
        rows = self.base()
        rows = [r for r in rows if r[0] != "rr_gpu_lights"]
        self.assertEqual(self.run_audit(rows), (0, 1, 1))
        rows += [zone("Render", 40, 50)] + [r for r in scene("", 40) if r[0] != "rr_gpu_lights"]
        with self.assertRaises(ValueError):
            self.run_audit(rows)

    def test_missing_lights_without_pip_is_not_before_first_pip(self):
        with self.assertRaises(ValueError):
            self.run_audit([zone("Render", 0, 10)] + [r for r in scene("", 0) if r[0] != "rr_gpu_lights"])

    def test_invalid_cases(self):
        base = self.base()
        cases = {
            "duplicate": base + [zone("rr_gpu_gbuffer", 1, 3)],
            "orphan": base + [zone("rr_gpu_lights", 50, 52)],
            "mixed": base + [zone("pip_rr_gpu_lights", 4, 6)],
            "no wrapper": [r for r in base if r[0] != "pip_render"],
            "orphan wrapper": base + [zone("pip_render", 40, 50)],
            "overlapping render": base + [zone("Render", 9, 15)],
            "overlapping wrapper": base + [zone("pip_render", 29, 40)],
            "overlapping inner": base + [zone("unknown", 0, 1)],
            "malformed": base + [["Render", "source", "bad", "1"]],
            "bad row": base + [["Render"]],
            "zero duration": base + [zone("Render", 50, 50)],
            "wrapper crosses previous render": base + [zone("pip_render", 9, 19)],
        }
        cases["overlapping inner"] = [r if r[0] != "rr_gpu_lights" else zone("rr_gpu_lights", 2, 5) for r in base]
        cases["wrong order"] = [r if r[0] != "rr_gpu_lights" else zone("rr_gpu_lights", 0, 1) for r in base]
        for name, rows in cases.items():
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.run_audit(rows)


if __name__ == "__main__":
    unittest.main()
