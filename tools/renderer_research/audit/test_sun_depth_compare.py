"""Tests for sun_depth_compare.py, reconcile.py's adjacent listing and the item
provenance suffix. Claude Sonnet 5.6 (claude-sonnet-5-6), 22 December 2026."""
import contextlib
import io
import json
import os
import struct
import tempfile
import unittest

import numpy as np

import reconcile
import sun_depth_compare as sun
import vis_compare


def words(m):
    return ",".join("%08x" % struct.unpack("<I", struct.pack("<f", v))[0] for v in np.asarray(m).flatten())


class SunDepth(unittest.TestCase):
    def run_maps(self, caster_depth, z=0.5, fmt="d24_unorm_s8_uint", floor=1, frames=(1,), skip=()):
        """One receiver at depth 0.5 under the map centre; b holds one caster."""
        with tempfile.TemporaryDirectory() as root:
            log = os.path.join(root, "game.log")
            identity = np.eye(4)
            with open(log, "w") as f:
                for c in range(3):
                    f.write("R4SUN play=1 view=main cascade=%d combine=%s camview=%s\n"
                            % (c, words(identity), words(identity)))
            folders = []
            for name, depth in (("a", 1.0), ("b", caster_depth)):
                folder = os.path.join(root, name)
                os.mkdir(folder)
                folders.append(folder)
                records = []
                for c in range(3):
                    if c in skip:
                        continue
                    m = np.full((8, 8), 0xFFFFFF, dtype="<u4")
                    m[4, 4] = int(depth * 0xFFFFFF)
                    m.tofile(os.path.join(folder, "s%d.raw" % c))
                    records.append(("sun_smap", "sun%d" % c, "s%d.raw" % c, fmt))
                np.array([0, 0, z, 1], dtype="<f2").tofile(os.path.join(folder, "p.raw"))
                records.append(("gbuffer", "position", "p.raw", "r16g16b16a16_float"))
                with open(os.path.join(folder, "manifest.jsonl"), "w") as f:
                    f.write(json.dumps({"kind": "run", "frames": list(frames)}) + "\n")
                    for stage, role, file, kind in records:
                        f.write(json.dumps({"kind": "dump", "view": "main", "play_frame": 1, "stage": stage,
                                            "role": role, "file": file, "format": kind, "width": 8,
                                            "height": 8}) + "\n")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = sun.main(["--a", folders[0], "--a-log", log, "--b", folders[1], "--radius", "1",
                                 "--min-receivers", str(floor)])
            text = out.getvalue()
            return code, json.loads(text)["cascades"] if text.startswith("{") else text

    def test_caster_above_receiver_flips_it(self):
        code, rows = self.run_maps(0.25)
        self.assertEqual(code, 1)
        self.assertEqual((rows[0]["texels_differ"], rows[0]["flipped_footprint_finest"]), (1, 1))
        self.assertEqual(rows[1]["flipped_footprint_finest"], 0)  # sun0 already holds it

    def test_caster_below_receiver_is_redundant(self):
        code, rows = self.run_maps(0.75)
        self.assertEqual(code, 0)
        self.assertEqual((rows[0]["texels_differ"], rows[0]["flipped_footprint"]), (1, 0))

    def test_no_receivers_is_not_a_pass(self):
        code, rows = self.run_maps(0.25, z=0.0)  # read as sky: none left
        self.assertEqual((code, rows[0]["receivers_inside"]), (2, 0))

    def test_too_few_receivers_is_not_a_pass(self):
        self.assertEqual(self.run_maps(1.0, floor=2)[0], 2)

    def test_wrong_format_missing_cascade_or_missing_play_fail(self):
        self.assertEqual(self.run_maps(1.0, fmt="r32_float")[0], 2)
        self.assertEqual(self.run_maps(1.0, skip=(1,))[0], 2)
        self.assertEqual(self.run_maps(1.0, frames=(1, 2))[0], 2)


class Adjacent(unittest.TestCase):
    HIT = ("R5EXT ecl q=01 n=1 tid=%s rsp=02 lists=03 list0=04\nD3D12Core!x\n"
           "d3d11on12!y\nR5EXT end\n")

    def test_identical_hits_are_listed_and_still_counted(self):
        text = self.HIT % "a" + "(1.b): Unknown exception - code e24c4a02 (first chance)\n" + self.HIT % "a"
        out = reconcile.parse_cdb(text)
        self.assertEqual((out["ecl"], out["on12"]), (2, 2))
        self.assertEqual(len(out["adjacent_identical"]), 1)
        self.assertTrue(out["adjacent_identical"][0]["exception_between"])
        errors = reconcile.compare(out, {"ecl": 1, "lists": 1, "ecl_on12": 1}, {})
        self.assertTrue(any(e.startswith("ecl:") for e in errors))

    def test_different_thread_is_not_listed(self):
        out = reconcile.parse_cdb(self.HIT % "a" + self.HIT % "b")
        self.assertEqual((out["ecl"], out["adjacent_identical"]), (2, []))


class Provenance(unittest.TestCase):
    def test_suffix_is_not_identity(self):
        line = "R5VIS item play=1 view=main graph=sun0 kind=dynamic id=ab obj=7 name=x y @ ctx=%d sector=3"
        a, b = vis_compare.items(line % 0), vis_compare.items(line % 4)
        self.assertEqual(vis_compare.compare_items(a, b), [])
        self.assertEqual(vis_compare.items("R5VIS item play=1 view=main graph=sun0 kind=reject why=hom @ ctx=0"), {})


if __name__ == "__main__":
    unittest.main()
