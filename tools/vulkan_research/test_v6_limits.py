"""v6_r4_limits.json takes every gate of V5 unchanged; only the viewpoints are its own.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import json
import unittest
from pathlib import Path

HERE = Path(__file__).parent
OWN = ("author", "status", "approver", "note", "viewpoints", "release_module_sha256", "release_exe_sha256",
       "reused_r4_exe_sha256",
       "test_module_sha256", "scorer_sha256", "weapon_texture", "val_weapon_texture")


def load(name):
    return json.loads((HERE / name).read_text(encoding="utf-8"))


class V6Limits(unittest.TestCase):
    def test_gates_are_v5s(self):
        v5, v6 = load("v5_r4_limits.json"), load("v6_r4_limits.json")
        self.assertEqual(v6["max_bad_ratio"].pop("self_lit"), 0.02)  # V6's own class
        self.assertEqual({k: v for k, v in v6.items() if k not in OWN}, {k: v for k, v in v5.items() if k not in OWN})

    def test_minimums_and_approval(self):
        v6 = load("v6_r4_limits.json")
        for name, view in v6["viewpoints"].items():
            self.assertGreaterEqual(min(view["min_class_pixels"].values()), 20000, name)
            if v6["approver"]:
                self.assertTrue(view["frames"], f"{name}: approved without frames")
                self.assertGreaterEqual(min(view["frames"]), v6["first_frame"], name)

    def test_effects_faults_have_the_floor(self):
        # Set after R4 scouting: half of the pooled R4 effects size, at least 20000. Null until then.
        for name, view in load("v6_r4_limits.json")["viewpoints"].items():
            for fault in view["faults"].values():
                if fault.get("class") == "effects" and fault.get("min_pixels") is not None:
                    self.assertGreaterEqual(fault["min_pixels"], 20000, name)

    def test_every_view_is_dry(self):
        views = load("v6_r4_limits.json")["viewpoints"]
        self.assertEqual({n: v["time"] for n, v in views.items()},
                         {"day": "13:05", "night": "23:00", "sun": "08:00", "pond": "13:05", "shots": "13:05"})
        self.assertTrue(all(v["dry_weather"] for v in views.values()))


if __name__ == "__main__":
    unittest.main()
