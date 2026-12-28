"""v6_r4_limits.json takes every gate of V5 unchanged; only the viewpoints are its own.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import json
import unittest
from pathlib import Path

HERE = Path(__file__).parent
OWN = ("sav_sha256", "launcher_sha256", "author", "status", "approver", "note", "viewpoints", "release_module_sha256", "release_exe_sha256",
       "reused_r4_exe_sha256",
       "test_module_sha256", "scorer_sha256", "weapon_texture", "val_weapon_texture", "r4_fixed")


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
            for kind, size in view["min_class_pixels"].items():
                self.assertGreaterEqual(size, 2000 if kind == "self_lit" else 20000, f"{name} {kind}")
            if v6["approver"]:
                self.assertTrue(view["frames"], f"{name}: approved without frames")
                self.assertGreaterEqual(min(view["frames"]), v6["first_frame"], name)

    def test_fault_sizes_are_never_signed(self):
        for name, view in load("v6_r4_limits.json")["viewpoints"].items():
            for fault in view["faults"].values():
                self.assertIsNone(fault.get("min_pixels"), name)

    def test_the_draft_has_every_key_the_scorer_reads(self):
        v6 = load("v6_r4_limits.json")
        for key in ("scorer_sha256", "release_exe_sha256", "release_module_sha256", "test_module_sha256",
                    "sav_sha256", "weapon_texture", "val_weapon_texture", "launcher_sha256"):
            self.assertIn(key, v6)
        for name, view in v6["viewpoints"].items():
            for key in ("script_sha256", "ltx_sha256", "sunless_ltx_sha256", "imr_sha256", "candidates",
                        "must_plays", "census_file", "census_sha256", "r4_empty_entries", "time"):
                self.assertIn(key, view, name)
        self.assertIn("val_script_sha256", v6["viewpoints"]["day"])
        self.assertIn("val_r4_empty_entries", v6["viewpoints"]["day"])

    def test_the_lamp_view(self):
        views = load("v6_r4_limits.json")["viewpoints"]
        self.assertEqual([n for n, v in views.items() if "self_lit" in v["min_class_pixels"]], ["lamp"])
        lamp = views["lamp"]
        self.assertFalse({"effects", "water"} & set(lamp["min_class_pixels"]))
        self.assertEqual((lamp["faults"], lamp["control"], lamp["shared_fault"]), ({}, False, False))
        for name, view in views.items():  # no other view may go without them
            if name != "lamp":
                self.assertEqual((bool(view["faults"]), view["control"], view["shared_fault"]), (True, True, True), name)

    def test_no_water_view(self):  # vanilla Cordon has no water
        v6 = load("v6_r4_limits.json")
        self.assertNotIn("pond", v6["viewpoints"])
        for name, view in v6["viewpoints"].items():
            self.assertNotIn("water", view["min_class_pixels"], name)
            self.assertNotIn("no_water", view["faults"], name)

    def test_day_lists_no_sunlit_class(self):  # overcast at 13:05: R4 has no sunlit pixel there
        views = load("v6_r4_limits.json")["viewpoints"]
        self.assertNotIn("opaque", views["day"]["min_class_pixels"])
        self.assertIn("opaque", views["sun"]["min_class_pixels"])

    def test_the_corrected_weapon_frames(self):  # cycle 2 (Claude Sonnet 5.6)
        v6 = load("v6_r4_limits.json")
        got = {n: v["corrected_weapon_frames"] for n, v in v6["viewpoints"].items() if "corrected_weapon_frames" in v}
        self.assertEqual(got, {"shots": [995, 1005]})
        pins = v6["r4_fixed"]
        self.assertNotEqual(pins["accum_base_sha256"], pins["accum_base_fixed_sha256"])
        self.assertEqual(set(pins["shadow_blob_sha256"]), set(pins["shadow_blob_fixed_sha256"]))
        self.assertEqual(len(pins["shadow_blob_sha256"]), 3)
        for name, sha in pins["shadow_blob_sha256"].items():
            self.assertNotEqual(sha, pins["shadow_blob_fixed_sha256"][name], name)

    def test_every_view_is_dry(self):
        views = load("v6_r4_limits.json")["viewpoints"]
        self.assertEqual({n: v["time"] for n, v in views.items()},
                         {"day": "13:05", "night": "23:00", "sun": "21:00", "shots": "13:05", "lamp": "13:05"})
        self.assertTrue(all(v["dry_weather"] for v in views.values()))


if __name__ == "__main__":
    unittest.main()
