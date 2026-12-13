"""N4.2 surface-cordon checker synthetic positive/negative controls. Mistral Large 4 (mistral-large-4-0)."""
import json
import struct
import tempfile
import unittest
from collections import Counter
from pathlib import Path

import numpy as np

from check_live_cordon import check_rows, level_catalog
from check_surface_cordon import (
    MAGENTA,
    bind_rows,
    canonical_decl,
    check_binds,
    check_color,
    color_delta,
    load_capture,
    ranges_from_catalog,
    require_visible_coverage,
)

import level_texture


ENTRIES = [
    b"",  # shader 0 must be empty
    b"default/textures\\wall1",
    b"levels\\l01_escape_terrain/terrain\\terrain_escape",
    b"def_shaders\\def_aref_noblend/flora\\leaf",
    b"effects\\wallmarkblend/effects\\mark",
]
SHADERS_LTX = (
    "[levels\\l01_escape_terrain]\n"
    "r2_r = detail\\earth\n"
    "r2_g = detail\\grass\n"
    "r2_b = detail\\sand\n"
    "r2_a = detail\\gravel\n"
    "[def_shaders\\def_aref_noblend]\n"
    "alpha_ref = 128\n"
)


def synthetic_raw(root):
    root.mkdir(parents=True, exist_ok=True)
    chunk = struct.pack("<I", len(ENTRIES)) + b"\x00".join(ENTRIES) + b"\x00"
    (root / "level").write_bytes(struct.pack("<II", 2, len(chunk)) + chunk)
    (root / "shaders.ltx").write_bytes(SHADERS_LTX.encode("cp1251"))
    return root


def render_binds(model, scale_override=None, drop=None, slot_override=None):
    lines = []
    for b in model["binds"]:
        if drop is not None and b["shader"] == drop:
            continue
        scale = level_texture.format_g9(b["scale"]) if b["scale"] is not None else "144"
        if scale_override is not None and b["scale"] is None:
            scale = scale_override
        slots = [b[k] for k in ("base", "mask", "r", "g", "b", "a")]
        if slot_override is not None and b["shader"] == slot_override[0]:
            slots[slot_override[1]] = slot_override[2]
        lines.append(f"LEVELMAT bind {b['shader']} {b['kind']} {' '.join(map(str, slots))} "
                     f"{scale} {level_texture.format_g9(b['alphaRef'])}")
    return "\n".join(lines) + "\n"


class Binds(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory()
        cls.dir = synthetic_raw(Path(cls._tmp.name) / "raw")
        cls.shader_count, cls.entries = level_texture.parse_shader_entries(cls.dir)
        cls.model = level_texture.build_surface_model(
            cls.shader_count, cls.entries, level_texture.parse_shaders_ltx(cls.dir / "shaders.ltx"))

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def test_positive(self):
        rows, kinds = check_binds(self.dir, render_binds(self.model), "vk")
        self.assertEqual(len(rows), len(self.model["binds"]))
        self.assertEqual(kinds, Counter({1: 1, 2: 1, 3: 1, 0: 1}))
        self.assertTrue(all(r["scale"] == "144" for r in rows if self.model["binds"][r["shader"] - 1]["scale"] is None))

    def test_wrong_terrain_scale_rejected(self):
        for bad in ("143", "144.1", "1"):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "terrain scale"):
                check_binds(self.dir, render_binds(self.model, scale_override=bad), "r4")

    def test_invalid_image_id_rejected(self):
        with self.assertRaisesRegex(ValueError, "out of range"):
            check_binds(self.dir, render_binds(self.model, slot_override=(1, 0, 9999)), "vk")

    def test_missing_terrain_rejected(self):
        with self.assertRaisesRegex(ValueError, "bind count|terrain"):
            check_binds(self.dir, render_binds(self.model, drop=2), "vk")

    def test_wrong_kind_rejected(self):
        text = render_binds(self.model).replace("LEVELMAT bind 1 1 ", "LEVELMAT bind 1 0 ", 1)
        with self.assertRaisesRegex(ValueError, "kind mismatch"):
            check_binds(self.dir, text, "vk")

    def test_malformed_row_rejected(self):
        with self.assertRaisesRegex(ValueError, "malformed"):
            bind_rows("LEVELMAT bind 1 1 0 0", "vk")

    def test_stray_levelmat_rejected(self):
        with self.assertRaisesRegex(ValueError, "stray LEVELMAT"):
            bind_rows(render_binds(self.model) + "LEVELMAT note something\n", "vk")


def make_capture(folder, flip=None):
    folder.mkdir(parents=True, exist_ok=True)
    rows = [(0, 5, 1, 0, 0, 32, 0, 4, 0, 6), (1, 7, 3, 0, 0, 32, 0, 4, 6, 6)]
    (folder / "main.issued").write_bytes(
        "".join(" ".join(map(str, r)) + "\n" for r in rows).encode("ascii"))
    ids = np.array([6, 8, 6, 0], dtype="<u4")
    depth = np.array([0.5, 0.25, 0.5, 1.0], dtype="<f4")
    color = np.array([[10, 20, 30, 255], MAGENTA, [10, 20, 30, 255], [0, 0, 0, 0]], dtype=np.uint8)
    if flip == "alpha":
        color[0, 3] = 254
    elif flip == "bg":
        color[3, 0] = 1
    elif flip == "magenta":
        color[1] = [255, 0, 254, 255]
    elif flip == "id":
        ids[0] = 9
    (folder / "main.id.raw").write_bytes(ids.tobytes())
    (folder / "main.depth.raw").write_bytes(depth.tobytes())
    (folder / "main.color.raw").write_bytes(color.tobytes())
    return rows, ids, depth, color


class Captures(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory()
        cls.base = Path(cls._tmp.name) / "caps"
        cls.rows, cls.ids, cls.depth, cls.color = make_capture(cls.base / "a")
        cls.kind_of_shader = {1: 1, 2: 2, 3: 0, 4: 3}

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def test_positive(self):
        run, id_arr, _ = load_capture(self.base / "a", 2, 2)
        self.assertEqual(run.rows, self.rows)
        metrics = check_color(run.raw_bytes["color"], id_arr, run.rows, self.kind_of_shader, "t")
        self.assertEqual(metrics["foreground_pixels"], 3)
        self.assertEqual(metrics["diagnostic_pixels"], 1)

    def test_color_negatives(self):
        for flip, error in (("alpha", "alpha"), ("bg", "transparent black"), ("magenta", "magenta")):
            with self.subTest(flip=flip):
                folder = self.base / flip
                make_capture(folder, flip=flip)
                run, id_arr, _ = load_capture(folder, 2, 2)
                with self.assertRaisesRegex(ValueError, error):
                    check_color(run.raw_bytes["color"], id_arr, run.rows, self.kind_of_shader, "t")

    def test_unbound_id_rejected(self):
        folder = self.base / "unbound"
        make_capture(folder, flip="id")
        with self.assertRaisesRegex(ValueError, "unbound id"):
            load_capture(folder, 2, 2)

    def test_color_delta_metrics(self):
        other = self.base / "b"
        make_capture(other)
        d = color_delta((self.base / "a" / "main.color.raw").read_bytes(),
                        (other / "main.color.raw").read_bytes())
        self.assertTrue(d["exact_bytes"] and d["changed_pixels"] == 0 and d["max_channel_delta"] == 0)
        raw = bytearray((self.base / "a" / "main.color.raw").read_bytes())
        raw[0] = 11
        d = color_delta(bytes(raw), (other / "main.color.raw").read_bytes())
        self.assertFalse(d["exact_bytes"])
        self.assertEqual(d["changed_pixels"], 1)
        self.assertEqual(d["max_channel_delta"], 1)


CANON_VB = {"stride": 32, "elems": [
    (0, 2, 0, 0, 0, 0), (0, 4, 3, 0, 0, 12), (0, 4, 6, 0, 0, 16),
    (0, 4, 7, 0, 0, 20), (0, 6, 5, 0, 0, 24), (0, 6, 5, 1, 0, 28)]}
ALT_VB = {"stride": 32, "elems": [
    (0, 2, 0, 0, 0, 0), (0, 4, 3, 0, 0, 12), (0, 4, 6, 0, 0, 16),
    (0, 4, 7, 0, 0, 20), (0, 4, 10, 0, 0, 24), (0, 6, 5, 0, 0, 28)]}
FIELD_NAMES = ("stream", "type", "usage", "usage index", "method", "offset")


def synthetic_catalog():
    normal = {"valid": True, "vbId": 0, "ibId": 0, "vBase": 0, "vCount": 8,
              "iBase": 0, "iCount": 12}
    return {"n_vbs": [CANON_VB], "visuals": [
        {"index": 10, "shaderId": 1, "type": 0, "normal": normal, "normal_wins": []},
        {"index": 20, "shaderId": 2, "type": 2, "normal": normal,
         "normal_wins": [(0, 2, 4), (6, 0, 0), (6, 1, 2)]},
    ]}


class Ranges(unittest.TestCase):
    def test_canonical_decl(self):
        self.assertTrue(canonical_decl(CANON_VB))
        self.assertTrue(canonical_decl(ALT_VB))  # second static Cordon layout
        overlap = {"stride": 32, "elems": [e for e in CANON_VB["elems"] if e[5] != 24]}
        overlap["elems"].append((0, 6, 5, 0, 0, 28))  # duplicate offset 28
        for bad in (
            overlap,                                                  # overlapping tail
            {"stride": 32, "elems": CANON_VB["elems"][:4]},           # missing tail
            {"stride": 16, "elems": CANON_VB["elems"]},               # wrong stride
            {"stride": 32, "elems": [(0, 2, 0, 0, 0, 4)] + CANON_VB["elems"][1:]},  # pos off 0
            {"stride": 32, "elems": CANON_VB["elems"][:1] + [(0, 4, 3, 0, 0, 16)]
             + CANON_VB["elems"][2:]},                                # normal at wrong byte
            {"stride": 32, "elems": list(reversed(CANON_VB["elems"]))},  # wrong order
        ):
            with self.subTest(elems=bad["elems"][0]):
                self.assertFalse(canonical_decl(bad))

    def test_canonical_decl_field_corruptions(self):
        for base in (CANON_VB, ALT_VB):
            for ti in range(6):
                for fi, field in enumerate(FIELD_NAMES):
                    elems = [list(e) for e in base["elems"]]
                    elems[ti][fi] += 1
                    bad = {"stride": 32, "elems": [tuple(e) for e in elems]}
                    with self.subTest(layout=base is ALT_VB, tuple=ti, field=field):
                        self.assertFalse(canonical_decl(bad))

    def test_canonical_decl_wrong_count_and_short4_tree(self):
        for bad in (
            {"stride": 32, "elems": CANON_VB["elems"][:5]},               # five elems
            {"stride": 32, "elems": CANON_VB["elems"] + [(0, 6, 5, 2, 0, 28)]},  # seven
            {"stride": 32, "elems": [                                     # Cordon tree layout
                (0, 2, 0, 0, 0, 0), (0, 4, 3, 0, 0, 12), (0, 4, 6, 0, 0, 16),
                (0, 4, 7, 0, 0, 20), (0, 7, 5, 0, 0, 24)]},
        ):
            with self.subTest(elems=bad["elems"][0]):
                self.assertFalse(canonical_decl(bad))

    def test_type2_windows_only(self):
        valid, progressive = ranges_from_catalog(synthetic_catalog())
        full = (20, 2, 0, 0, 32, 0, 8, 0, 12)
        self.assertNotIn(full, valid)  # type 2 never contributes the full range
        self.assertIn((20, 2, 0, 0, 32, 0, 4, 0, 6), valid)      # window (0, 2, 4)
        self.assertIn((20, 2, 0, 0, 32, 0, 2, 6, 3), valid)      # window (6, 1, 2)
        self.assertNotIn((20, 2, 0, 0, 32, 0, 0, 6, 0), valid)  # empty window skipped
        self.assertIn((10, 1, 0, 0, 32, 0, 8, 0, 12), valid)     # type 0 full range
        self.assertEqual(progressive, {20})

    def test_noncanonical_decl_excluded(self):
        cat = synthetic_catalog()
        cat["n_vbs"][0] = {"stride": 32, "elems": CANON_VB["elems"][:4]}
        valid, progressive = ranges_from_catalog(cat)
        self.assertEqual(valid, set())
        self.assertEqual(progressive, set())


class CoverageAndJson(unittest.TestCase):
    def test_visible_base_and_terrain_required(self):
        with self.assertRaisesRegex(ValueError, "visible base"):
            require_visible_coverage(Counter({level_texture.KIND_TERRAIN: 2}))
        with self.assertRaisesRegex(ValueError, "visible terrain"):
            require_visible_coverage(Counter({level_texture.KIND_BASE: 1}))
        require_visible_coverage(Counter({level_texture.KIND_BASE: 1, level_texture.KIND_TERRAIN: 1}))

    def test_diagnostic_draws_json_serializable(self):
        rows = [(0, 5, 1), (1, 7, 3), (2, 9, 3)]
        kind_of_shader = {1: 1, 3: level_texture.KIND_DIAGNOSTIC}
        draws = [{"ordinal": r[0], "visual": r[1], "material": r[2]} for r in rows
                 if kind_of_shader.get(r[2], -1) == level_texture.KIND_DIAGNOSTIC]
        self.assertEqual(draws, [{"ordinal": 1, "visual": 7, "material": 3},
                                 {"ordinal": 2, "visual": 9, "material": 3}])
        json.dumps({"diagnostic_draws": draws}, allow_nan=False)


class Packed(unittest.TestCase):
    def test_rows_reuse(self):
        a = (0, 3, 5, 0, 0, 32, 0, 3, 0, 3)
        b = (1, 4, 2, 0, 0, 32, 3, 3, 3, 3)
        valid = {a[1:], b[1:]}
        d = dict(draws=2, progressive=1, empty=0, issued=level_catalog.fnv1a64(struct.pack("<20I", *a, *b)))
        check_rows([a, b], d, valid, {4})
        with self.assertRaisesRegex(ValueError, "issued digest"):
            check_rows([(1, *a[1:]), (0, *b[1:])], d, valid, {4})


if __name__ == "__main__":
    unittest.main()
