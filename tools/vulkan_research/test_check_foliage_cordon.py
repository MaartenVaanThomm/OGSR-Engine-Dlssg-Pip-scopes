"""N4.3 foliage-cordon checker synthetic positive/negative controls.

Mistral Large 4 (mistral-large-4-0), December 2026. CPU only, no private
captures: all fixtures are synthetic and in-memory or in a temp dir.
Per-sample fresh tree pixel counter regression by Mistral Large 4
(mistral-large-4-0).
"""

import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np

from check_live_cordon import level_catalog
from check_surface_cordon import check_binds, load_capture
from check_foliage_cordon import (
    EMPTY_DIGEST,
    check_tree_frame,
    check_tree_frames,
    check_view_rows,
    foliage_ranges,
    pm_transitions,
    tree_pixel_counts,
    tree_rows,
)

import check_tree_receipts as tree_receipts
from check_tree_receipts import (
    LOD_NO_WINDOW_BITS,
    TREE_TYPE_PM,
    TREE_TYPE_ST,
    TREE_VERTEX_STRIDE,
    tree_payload_bits,
)


import level_texture


def make_treedef2(tx):
    floats = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, tx, 0, 0, 1.0,
              0, 0, 0, 0.7, 0, 0, 0, 0, -0.3, 0]
    return struct.pack(f"<{len(floats)}f", *floats)


def make_payload(tx):
    return tree_payload_bits(make_treedef2(tx))


def pack_batch(ordinal, lod_bits, payloads):
    words = [ordinal, lod_bits, len(payloads)]
    for p in payloads:
        words.extend(p)
    return struct.pack(f"<{len(words)}I", *words)


SHADER_ST = 5
SHADER_PM = 6
ST_A = make_payload(1.0)
PM = make_payload(3.0)
PM_SECOND = make_payload(6.0)


def synthetic_model():
    geom_st = {"vbId": 0, "vBase": 0, "vCount": 100, "ibId": 0, "iBase": 0, "iCount": 300}
    geom_pm = {"vbId": 0, "vBase": 100, "vCount": 50, "ibId": 0, "iBase": 300, "iCount": 150}
    pm_windows = [[0, 10, 20], [30, 5, 12], [60, 8, 16]]
    return {
        "visual_types": {0: 1, 1: TREE_TYPE_ST, 3: TREE_TYPE_PM},
        "trees": {
            1: {"type": TREE_TYPE_ST, "shaderId": SHADER_ST, "payload": list(ST_A),
                "geom": dict(geom_st), "windows": []},
            3: {"type": TREE_TYPE_PM, "shaderId": SHADER_PM, "payload": list(PM),
                "geom": dict(geom_pm), "windows": [list(w) for w in pm_windows]},
        },
        "vbs": [{"count": 1000, "stride": TREE_VERTEX_STRIDE}],
        "ibs": [{"count": 3000}],
    }


def view_fixture(lod_bits=0, pm_payload=None, st_payload=None):
    """One static draw, one ST tree draw (full range, lod -1), one PM tree
    draw at window lod 0. Returns (rows, trees_bytes, d, valid, progressive)."""
    rows = [
        (0, 0, 7, 0, 0, 32, 0, 100, 0, 300),
        (1, 1, SHADER_ST, 0, 0, 32, 0, 100, 0, 300),
        (2, 3, SHADER_PM, 0, 0, 32, 100, 20, 300, 30),
    ]
    trees = pack_batch(1, LOD_NO_WINDOW_BITS, [st_payload or ST_A]) + \
        pack_batch(2, lod_bits, [pm_payload or PM])
    d = dict(draws=3, progressive=1, empty=0,
             issued=level_catalog.fnv1a64(b"".join(struct.pack("<10I", *r) for r in rows)))
    valid = {rows[0][1:]}
    progressive = {3}
    return rows, trees, d, valid, progressive


DIGEST = "0123456789abcdef"


def log_with_trees(devs, batches=1, instances=1, digest=DIGEST, zero=0, prefix=""):
    return "".join(f"{prefix}LEVELTREE {d} main {batches} {instances} {digest} {zero}\n"
                   for d in devs)


class TreeRows(unittest.TestCase):
    def setUp(self):
        self.devs = list(range(1901))

    def test_positive_with_prefixes(self):
        rows = tree_rows(log_with_trees(self.devs, prefix="2026-12-14 00:00:00 "), "vk", self.devs)
        self.assertEqual(len(rows), 1901)
        self.assertEqual(rows[7]["dev"], 7)
        self.assertEqual(rows[0]["digest"], DIGEST)

    def test_reordered_rejected(self):
        devs = list(self.devs)
        text = log_with_trees(devs)
        lines = text.splitlines(keepends=True)
        lines[3], lines[4] = lines[4], lines[3]
        with self.assertRaisesRegex(ValueError, "dev/order"):
            tree_rows("".join(lines), "r4", self.devs)

    def test_malformed_marker_rejected(self):
        with self.assertRaisesRegex(ValueError, "malformed LEVELTREE"):
            tree_rows(log_with_trees(self.devs) + "LEVELTREE error boom\n", "vk", self.devs)

    def test_uppercase_digest_rejected(self):
        with self.assertRaisesRegex(ValueError, "malformed LEVELTREE"):
            tree_rows(log_with_trees(self.devs, digest=DIGEST.upper()), "vk", self.devs)

    def test_extra_row_rejected(self):
        with self.assertRaisesRegex(ValueError, "stream length"):
            tree_rows(log_with_trees(self.devs) + f"LEVELTREE 1901 main 1 1 {DIGEST} 0\n",
                      "vk", self.devs)

    def test_duplicate_dev_rejected(self):
        text = log_with_trees(self.devs)
        text = text.replace("LEVELTREE 5 main", "LEVELTREE 4 main", 1)
        with self.assertRaisesRegex(ValueError, "dev/order"):
            tree_rows(text, "vk", self.devs)

    def test_leveltreeissue_rejected(self):
        with self.assertRaisesRegex(ValueError, "LEVELTREEISSUE"):
            tree_rows(log_with_trees(self.devs) + f"LEVELTREEISSUE 0 main 1 1 {DIGEST} 0\n",
                      "vk", self.devs)

    def test_dev_mismatch_rejected(self):
        with self.assertRaisesRegex(ValueError, "dev/order"):
            tree_rows(log_with_trees(self.devs), "vk", list(reversed(self.devs)))

    def test_leading_zero_dev_rejected(self):
        text = log_with_trees(self.devs)
        text = text.replace("LEVELTREE 397 main", "LEVELTREE 0397 main", 1)
        with self.assertRaisesRegex(ValueError, "leading zero"):
            tree_rows(text, "vk", self.devs)

    def test_leading_zero_batches_rejected(self):
        with self.assertRaisesRegex(ValueError, "leading zero"):
            tree_rows(log_with_trees(self.devs, batches=7).replace(
                " main 7 ", " main 07 "), "vk", self.devs)

    def test_fullwidth_digit_rejected(self):
        text = log_with_trees(self.devs)
        text = text.replace("LEVELTREE 397 main", "LEVELTREE ３９７ main", 1)
        with self.assertRaisesRegex(ValueError, "malformed LEVELTREE"):
            tree_rows(text, "vk", self.devs)

    def test_double_marker_prefix_rejected(self):
        text = log_with_trees(self.devs)
        text = text.replace("LEVELTREE 397 main",
                            "2026 LEVELTREEX LEVELTREE 397 main", 1)
        with self.assertRaisesRegex(ValueError, "multiple LEVELTREE markers"):
            tree_rows(text, "vk", self.devs)

    def test_suffix_rejected(self):
        text = log_with_trees(self.devs)
        text = text.replace("LEVELTREE 397 main 1 1 " + DIGEST + " 0",
                            "LEVELTREE 397 main 1 1 " + DIGEST + " 0 extra", 1)
        with self.assertRaisesRegex(ValueError, "malformed LEVELTREE"):
            tree_rows(text, "vk", self.devs)

    def test_uint32_bound_rejected(self):
        text = log_with_trees(self.devs)
        text = text.replace("LEVELTREE 397 main", "LEVELTREE 4294967296 main", 1)
        with self.assertRaisesRegex(ValueError, "not uint32"):
            tree_rows(text, "vk", self.devs)

    def test_identical_corruption_both_sides_rejected(self):
        # The same malformed row in both streams must still fail closed.
        bad = log_with_trees(self.devs) + "LEVELTREE 0397 main 1 1 " + DIGEST + " 0\n"
        for label in ("r4", "vk"):
            with self.assertRaisesRegex(ValueError, "leading zero"):
                tree_rows(bad, label, self.devs)


def frame_d(draws=10, skipped=2, empty=1):
    return dict(draws=draws, skipped=skipped, empty=empty)


def trow(batches=1, instances=1, digest=DIGEST, zero=0):
    return dict(batches=batches, instances=instances, digest=digest, zeroTriangles=zero)


class TreeFrames(unittest.TestCase):
    """Per-frame LEVELTREE invariants, checked for all 1901 plays including
    nonsample rows (frame index 1234 here is outside SAMPLES)."""

    def test_positive_nonsample_frame(self):
        check_tree_frame(1234, trow(2, 3, zero=1), frame_d(draws=10, skipped=2, empty=1), "r4")

    def test_batches_exceed_draws_rejected(self):
        with self.assertRaisesRegex(ValueError, "batches exceed draws"):
            check_tree_frame(1234, trow(batches=11, instances=11), frame_d(draws=10), "r4")

    def test_batches_without_instances_rejected(self):
        with self.assertRaisesRegex(ValueError, "instances < batches"):
            check_tree_frame(1234, trow(batches=7, instances=0), frame_d(), "vk")

    def test_zero_batches_iff_zero_instances_rejected(self):
        with self.assertRaisesRegex(ValueError, "iff zero instances"):
            check_tree_frame(1234, trow(batches=0, instances=1), frame_d(), "r4")

    def test_merged_exceed_skipped_rejected(self):
        with self.assertRaisesRegex(ValueError, "merged instances exceed skipped"):
            check_tree_frame(1234, trow(batches=1, instances=4), frame_d(skipped=2), "r4")

    def test_zero_triangles_exceed_empty_rejected(self):
        with self.assertRaisesRegex(ValueError, "zeroTriangles exceed empty"):
            check_tree_frame(1234, trow(zero=2), frame_d(empty=1), "vk")

    def test_empty_batches_need_fnv_offset_basis(self):
        with self.assertRaisesRegex(ValueError, "FNV offset basis"):
            check_tree_frame(1234, trow(batches=0, instances=0, digest=DIGEST), frame_d(), "r4")
        check_tree_frame(1234, trow(batches=0, instances=0, digest=EMPTY_DIGEST),
                         frame_d(), "r4")

    def test_stream_length_rejected(self):
        with self.assertRaisesRegex(ValueError, "stream length"):
            check_tree_frames([trow()] * 10, [frame_d()] * 10, "vk")


class ViewRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.model = synthetic_model()

    def test_positive(self):
        rows, trees, d, valid, progressive = view_fixture()
        rec = check_view_rows(rows, d, valid, progressive, self.model, trees, "t")
        self.assertEqual((rec["batches"], rec["instances"]), (2, 2))
        self.assertEqual(rec["by_type"], {"ST": 1, "PM": 1})

    def test_wrong_lod_rejected(self):
        rows, trees, d, valid, progressive = view_fixture(lod_bits=LOD_NO_WINDOW_BITS)
        with self.assertRaisesRegex(ValueError, "tree_type_lod_mismatch"):
            check_view_rows(rows, d, valid, progressive, self.model, trees, "t")

    def test_wrong_payload_rejected(self):
        rows, trees, d, valid, progressive = view_fixture(pm_payload=PM_SECOND)
        with self.assertRaisesRegex(ValueError, "representative_mismatch"):
            check_view_rows(rows, d, valid, progressive, self.model, trees, "t")

    def test_missing_receipt_rejected(self):
        rows, _trees, d, valid, progressive = view_fixture()
        with self.assertRaisesRegex(ValueError, "tree_batch_count_mismatch"):
            check_view_rows(rows, d, valid, progressive, self.model, b"", "t")

    def test_issued_digest_rejected(self):
        rows, trees, d, valid, progressive = view_fixture()
        d = dict(d, issued="ffffffffffffffff")
        with self.assertRaisesRegex(ValueError, "issued digest"):
            check_view_rows(rows, d, valid, progressive, self.model, trees, "t")

    def test_progressive_count_rejected(self):
        rows, trees, d, valid, progressive = view_fixture()
        d = dict(d, progressive=2)
        with self.assertRaisesRegex(ValueError, "progressive count"):
            check_view_rows(rows, d, valid, progressive, self.model, trees, "t")

    def test_static_row_out_of_range_rejected(self):
        rows, trees, d, valid, progressive = view_fixture()
        valid = set()
        with self.assertRaisesRegex(ValueError, "packed static draw"):
            check_view_rows(rows, d, valid, progressive, self.model, trees, "t")


class PmTransitions(unittest.TestCase):
    def setUp(self):
        self.model = synthetic_model()
        self.key = tree_receipts.source_group_key(self.model["trees"][3])

    def test_two_windows_positive(self):
        per = {50: [(self.key, tuple(PM), (300, 30))],
               250: [(self.key, tuple(PM), (330, 15))]}
        count, example = pm_transitions(per)
        self.assertEqual(count, 1)
        self.assertEqual(len(example["windows"]), 2)

    def test_example_has_spans_and_samples(self):
        per = {50: [(self.key, tuple(PM), (300, 30))],
               250: [(self.key, tuple(PM), (330, 15))]}
        _, example = pm_transitions(per)
        self.assertEqual(example["samples"], [50, 250])
        self.assertEqual((example["vbId"], example["vBase"], example["vCount"],
                          example["ibId"], example["iBase"], example["iCount"]),
                         (0, 100, 50, 0, 300, 150))
        self.assertNotIn("mesh", example)

    def test_same_window_negative(self):
        per = {50: [(self.key, tuple(PM), (300, 30))],
               250: [(self.key, tuple(PM), (300, 30))]}
        count, _ = pm_transitions(per)
        self.assertEqual(count, 0)

    def test_single_sample_two_windows_negative(self):
        # Two different windows in one sample are not two distinct samples.
        per = {50: [(self.key, tuple(PM), (300, 30)),
                    (self.key, tuple(PM), (330, 15))]}
        count, _ = pm_transitions(per)
        self.assertEqual(count, 0)

    def test_ordinal_alone_insufficient(self):
        # Same payload at a different window but a different mesh: no transition.
        per = {50: [(self.key, tuple(PM), (300, 30))],
               250: [(("other",) + self.key[1:], tuple(PM), (330, 15))]}
        count, _ = pm_transitions(per)
        self.assertEqual(count, 0)


class PerSampleTreePixels(unittest.TestCase):
    """Regression: the second sample's tree_visible_pixels must not include
    the first sample's coverage (fresh counter per sample)."""

    def setUp(self):
        self.visual_types = synthetic_model()["visual_types"]

    def test_second_sample_excludes_first_coverage(self):
        # Sample 1 sees only the ST tree (visual 2, id value 2) with 5 px.
        first = tree_pixel_counts([2], [5], self.visual_types)
        # Sample 2 sees only the PM tree (visual 4, id value 4) with 7 px.
        second = tree_pixel_counts([4], [7], self.visual_types)
        self.assertEqual(dict(first), {"ST": 5})
        self.assertEqual(dict(second), {"PM": 7})
        # A cumulative counter would have reported {"ST": 5, "PM": 7} here.
        self.assertNotIn("ST", second)

    def test_empty_sample_stays_empty(self):
        self.assertEqual(dict(tree_pixel_counts([], [], self.visual_types)), {})


def make_capture(folder, with_trees=True):
    folder.mkdir(parents=True, exist_ok=True)
    rows = [(0, 5, 1, 0, 0, 32, 0, 4, 0, 6)]
    (folder / "main.issued").write_bytes(
        "".join(" ".join(map(str, r)) + "\n" for r in rows).encode("ascii"))
    np.array([6, 0, 0, 0], dtype="<u4").tofile(folder / "main.id.raw")
    np.array([0.5, 1.0, 1.0, 1.0], dtype="<f4").tofile(folder / "main.depth.raw")
    np.array([[10, 20, 30, 255]] + [[0, 0, 0, 0]] * 3, dtype=np.uint8).tofile(folder / "main.color.raw")
    if with_trees:
        (folder / "main.trees").write_bytes(pack_batch(0, LOD_NO_WINDOW_BITS, [ST_A]))


class FoliageCaptures(unittest.TestCase):
    def test_positive(self):
        with tempfile.TemporaryDirectory() as tmp:
            make_capture(Path(tmp) / "a")
            run, id_arr, _ = load_capture(Path(tmp) / "a", 2, 2, foliage=True)
            self.assertIn("trees", run.raw_bytes)

    def test_missing_trees_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            make_capture(Path(tmp) / "a", with_trees=False)
            with self.assertRaisesRegex(ValueError, "capture file set"):
                load_capture(Path(tmp) / "a", 2, 2, foliage=True)

    def test_surface_mode_unchanged(self):
        with tempfile.TemporaryDirectory() as tmp:
            make_capture(Path(tmp) / "a", with_trees=False)
            run, _, _ = load_capture(Path(tmp) / "a", 2, 2)
            self.assertNotIn("trees", run.raw_bytes)


ENTRIES = [
    b"",
    b"default/textures\\wall1",
    b"levels\\l01_escape_terrain/terrain\\terrain_escape",
    b"flora\\trunk_wave/flora\\trunk",
]
SHADERS_LTX = (
    "[levels\\l01_escape_terrain]\n"
    "r2_r = detail\\earth\n"
    "r2_g = detail\\grass\n"
    "r2_b = detail\\sand\n"
    "r2_a = detail\\gravel\n"
)


def synthetic_raw(root):
    root.mkdir(parents=True, exist_ok=True)
    chunk = struct.pack("<I", len(ENTRIES)) + b"\x00".join(ENTRIES) + b"\x00"
    (root / "level").write_bytes(struct.pack("<II", 2, len(chunk)) + chunk)
    (root / "shaders.ltx").write_bytes(SHADERS_LTX.encode("cp1251"))
    return root


def render_binds(model):
    lines = []
    for b in model["binds"]:
        scale = level_texture.format_g9(b["scale"]) if b["scale"] is not None else "144"
        slots = [b[k] for k in ("base", "mask", "r", "g", "b", "a")]
        lines.append(f"LEVELMAT bind {b['shader']} {b['kind']} {' '.join(map(str, slots))} "
                     f"{scale} {level_texture.format_g9(b['alphaRef'])}")
    return "\n".join(lines) + "\n"


class FoliageBinds(unittest.TestCase):
    def test_foliage_family_is_base_only_with_flag(self):
        with tempfile.TemporaryDirectory() as tmp:
            raw = synthetic_raw(Path(tmp) / "raw")
            count, entries = level_texture.parse_shader_entries(raw)
            ltx = level_texture.parse_shaders_ltx(raw / "shaders.ltx")
            strict = level_texture.build_surface_model(count, entries, ltx)
            self.assertEqual(strict["binds"][2]["kind"], level_texture.KIND_DIAGNOSTIC)
            rows, kinds = check_binds(raw, render_binds(strict), "vk")
            self.assertEqual(kinds[level_texture.KIND_DIAGNOSTIC], 1)
            fol = level_texture.build_surface_model(count, entries, ltx, foliage=True)
            self.assertEqual(fol["binds"][2]["kind"], level_texture.KIND_BASE)
            rows, kinds = check_binds(raw, render_binds(fol), "vk", foliage=True)
            self.assertEqual(kinds[level_texture.KIND_BASE], 2)


if __name__ == "__main__":
    unittest.main()
