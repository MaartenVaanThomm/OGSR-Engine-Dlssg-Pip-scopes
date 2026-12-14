#!/usr/bin/env python3
"""N4.3 tree-receipt checker tests: synthetic in-memory positives/negatives,
plus optional real-data integration gated by LEVEL_CATALOG_DIR.

Python 3.11 + NumPy, CPU only. Author — Mistral Large 4 (mistral-large-4-0).

All standard tests run against a synthetic in-memory source model (no private
files, no raw level bytes, no checkout assumptions): the level_live /
level_catalog helpers are the mirror copies adjacent to this file under
tools/renderer_research/. The optional real-data integration test is skipped
unless LEVEL_CATALOG_DIR points at a raw level source directory.

"""


import json
import math
import os
import struct
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
_RENDERER_RESEARCH = HERE.parent / "renderer_research"
for _helper in (_RENDERER_RESEARCH / "level_live", _RENDERER_RESEARCH / "level_catalog"):
    if str(_helper) not in sys.path:
        sys.path.insert(0, str(_helper))

from check_tree_receipts import (  # noqa: E402
    INSTANCE_FLOATS,
    LOD_NO_WINDOW_BITS,
    TREEDEF2_SIZE,
    TREE_TYPE_PM,
    TREE_TYPE_ST,
    TREE_VB_ELEMS,
    TREE_VERTEX_STRIDE,
    check_receipt,
    check_tree_vb_decl,
    payload_counter,
    source_group_key,
    source_groups,
    tree_model,
    tree_payload_bits,
)
from level_live import trees_digest  # noqa: E402

NON_TREE_TYPE = 1
SHADER_ST = 5
SHADER_PM = 6


def make_treedef2(tx: float, hemi_scale: float = 0.7, hemi_bias: float = -0.3,
                  raw_override=None) -> bytes:
    """One synthetic 104-byte OGF_TREEDEF2 chunk: identity xform translated by
    tx, plus c_scale/c_bias; raw_override patches raw float indices."""
    floats = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, tx, 0, 0, 1.0,
              0, 0, 0, hemi_scale, 0, 0, 0, 0, hemi_bias, 0]
    if raw_override:
        for idx, val in raw_override.items():
            floats[idx] = val
    return struct.pack(f"<{len(floats)}f", *floats)


def make_payload(tx: float, **kw) -> list[int]:
    return tree_payload_bits(make_treedef2(tx, **kw))


def synthetic_model() -> dict:
    """In-memory source model: one non-tree visual, an ST compatible mesh shared
    by visuals 1, 2 (same payload) and 5 (a distinct second transform), a unique
    ST visual 4 on its own geometry, and a PM mesh shared by visuals 3 and 6
    (distinct payloads) with three slide windows."""
    st_a = make_payload(1.0)
    pm = make_payload(3.0)
    st_unique = make_payload(9.0)
    st_second = make_payload(5.0)
    pm_second = make_payload(6.0)
    geom_st = {"vbId": 0, "vBase": 0, "vCount": 100, "ibId": 0, "iBase": 0, "iCount": 300}
    geom_st_uniq = {"vbId": 0, "vBase": 0, "vCount": 90, "ibId": 0, "iBase": 0, "iCount": 270}
    geom_pm = {"vbId": 0, "vBase": 100, "vCount": 50, "ibId": 0, "iBase": 300, "iCount": 150}
    pm_windows = [[0, 10, 20], [30, 5, 12], [60, 8, 16]]
    trees = {
        1: {"type": TREE_TYPE_ST, "shaderId": SHADER_ST, "payload": st_a,
            "geom": dict(geom_st), "windows": []},
        2: {"type": TREE_TYPE_ST, "shaderId": SHADER_ST, "payload": list(st_a),
            "geom": dict(geom_st), "windows": []},
        3: {"type": TREE_TYPE_PM, "shaderId": SHADER_PM, "payload": pm,
            "geom": dict(geom_pm), "windows": [list(w) for w in pm_windows]},
        4: {"type": TREE_TYPE_ST, "shaderId": SHADER_ST, "payload": st_unique,
            "geom": dict(geom_st_uniq), "windows": []},
        5: {"type": TREE_TYPE_ST, "shaderId": SHADER_ST, "payload": st_second,
            "geom": dict(geom_st), "windows": []},
        6: {"type": TREE_TYPE_PM, "shaderId": SHADER_PM, "payload": pm_second,
            "geom": dict(geom_pm), "windows": [list(w) for w in pm_windows]},
    }
    return {
        "visual_types": {0: NON_TREE_TYPE, 1: TREE_TYPE_ST, 2: TREE_TYPE_ST,
                         3: TREE_TYPE_PM, 4: TREE_TYPE_ST, 5: TREE_TYPE_ST,
                         6: TREE_TYPE_PM},
        "trees": trees,
        "vbs": [{"count": 1000, "stride": TREE_VERTEX_STRIDE}],
        "ibs": [{"count": 3000}],
    }


def pack_batch(ordinal, lod_bits, payloads):
    words = [ordinal, lod_bits, len(payloads)]
    for p in payloads:
        words.extend(p)
    return struct.pack(f"<{len(words)}I", *words)


class TreeReceiptSyntheticTests(unittest.TestCase):
    """Standard tests: synthetic in-memory source data only."""

    @classmethod
    def setUpClass(cls):
        cls.model = synthetic_model()
        cls.st_id = 4            # unique ST source (own mesh, multiplicity 1)
        cls.st_dup_a = 1         # ST mesh shared by visuals 1, 2 (payload 1.0) and 5 (payload 5.0)
        cls.st_dup_b = 2
        cls.st_second = 5
        cls.pm_id = 3            # PM mesh shared by visuals 3 (payload 3.0) and 6 (payload 6.0)
        cls.pm_second = 6

    # -- helpers ---------------------------------------------------------
    def _tree_row(self, ordinal, vid, lod=None):
        t = self.model["trees"][vid]
        g = t["geom"]
        if t["type"] == TREE_TYPE_ST or lod is None or lod < 0:
            vc, fi, ic = g["vCount"], g["iBase"], g["iCount"]
            lod_bits = LOD_NO_WINDOW_BITS
        else:
            w = t["windows"][lod]
            vc, fi, ic = w[2], g["iBase"] + w[0], 3 * w[1]
            lod_bits = lod
        return (ordinal, vid, t["shaderId"], g["vbId"], g["ibId"], TREE_VERTEX_STRIDE,
                g["vBase"], vc, fi, ic), lod_bits

    def _non_tree_row(self, ordinal):
        return (ordinal, 0, 0, 0, 0, 32, 0, 4, 0, 6)

    def _build(self, tree_specs):
        """tree_specs: list of (vid, lod_or_None, payloads). Returns rows, data."""
        rows = [self._non_tree_row(0)]
        batches = []
        for vid, lod, payloads in tree_specs:
            ordinal = len(rows)
            row, lod_bits = self._tree_row(ordinal, vid, lod)
            rows.append(row)
            batches.append(pack_batch(ordinal, lod_bits, payloads))
        return rows, b"".join(batches)

    def _payload(self, vid):
        return self.model["trees"][vid]["payload"]

    def _one(self, vid, lod=None, count=1):
        return self._build([(vid, lod, [self._payload(vid)] * count)])

    def _expect_fail(self, rows, data, token=None):
        with self.assertRaises(ValueError) as ctx:
            check_receipt(self.model, rows, data)
        if token:
            self.assertIn(token, str(ctx.exception))

    # -- positives -------------------------------------------------------
    def test_positive_st_and_pm(self):
        rows, data = self._build([
            (self.st_id, None, [self._payload(self.st_id)]),
            (self.pm_id, 1, [self._payload(self.pm_id)]),
        ])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["batches"], 2)
        self.assertEqual(result["instances"], 2)
        self.assertEqual(result["digest"], trees_digest(data))
        self.assertEqual(result["by_type"], {"ST": 1, "PM": 1})
        self.assertEqual([l["lod"] for l in result["lods"]], [-1, 1])
        self.assertEqual([l["visual"] for l in result["lods"]], [self.st_id, self.pm_id])
        json.dumps(result, allow_nan=False)  # must be JSON serializable

    def test_positive_genuine_repeated_source_multiplicity(self):
        # The ST mesh of visuals 1/2 genuinely carries payload 1.0 twice (both
        # source visuals), so a 2-instance batch of that payload is consumed
        # exactly up to its seeded multiplicity.
        counter = payload_counter(self.model)
        key = (source_group_key(self.model["trees"][1]), tuple(self._payload(1)))
        self.assertEqual(counter[key], 2)
        rows, data = self._build([(self.st_dup_a, None, [self._payload(1), self._payload(1)])])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["instances"], 2)

    def test_positive_two_distinct_transforms_one_batch_st(self):
        # The reproduced Cordon shape: one ST batch whose first instance is the
        # representative's own transform and whose second instance comes from a
        # different source visual of the same compatible mesh.
        rows, data = self._build([
            (self.st_dup_a, None, [self._payload(1), self._payload(self.st_second)]),
        ])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["batches"], 1)
        self.assertEqual(result["instances"], 2)
        self.assertEqual(result["by_type"], {"ST": 1, "PM": 0})

    def test_positive_two_distinct_transforms_one_batch_pm(self):
        # Same shape on the PM mesh at a slide-window lod.
        rows, data = self._build([
            (self.pm_id, 1, [self._payload(self.pm_id), self._payload(self.pm_second)]),
        ])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["batches"], 1)
        self.assertEqual(result["instances"], 2)
        self.assertEqual(result["by_type"], {"ST": 0, "PM": 1})
        self.assertEqual(result["lods"][0]["lod"], 1)

    def test_positive_distinct_transforms_across_batches_and_lods(self):
        # First batch consumes the representative plus the second transform;
        # a second PM lod batch on the other member consumes its own payload.
        rows, data = self._build([
            (self.st_dup_a, None, [self._payload(1), self._payload(self.st_second)]),
            (self.pm_id, 0, [self._payload(self.pm_id)]),
            (self.pm_second, 2, [self._payload(self.pm_second)]),
        ])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["instances"], 4)
        self.assertEqual([l["lod"] for l in result["lods"]], [-1, 0, 2])

    def test_positive_different_group_members_accepted(self):
        # Two batches on the two distinct members of the same source group.
        rows, data = self._build([
            (self.st_dup_a, None, [self._payload(1)]),
            (self.st_dup_b, None, [self._payload(2)]),
        ])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["batches"], 2)
        self.assertEqual(result["instances"], 2)
        self.assertEqual(result["visuals"], [1, 2])

    def test_payload_digest_stable(self):
        rows, data = self._one(self.st_id)
        r1 = check_receipt(self.model, rows, data)
        r2 = check_receipt(self.model, rows, data)
        self.assertEqual(r1["payload_digest"], r2["payload_digest"])
        self.assertEqual(len(r1["payload_digest"]), 64)

    def test_tree_payload_bits_float32(self):
        chunk = make_treedef2(0.0)
        bits = tree_payload_bits(chunk)
        import numpy as np
        s = np.float32(np.float32(1.5) * np.float32(1.3333))
        scale = np.float32(np.float32(1.0) / np.float32(np.float32(32768.0) / np.float32(16.0)))
        self.assertEqual(bits[12], struct.unpack("<I", struct.pack("<f", scale))[0])
        self.assertEqual(bits[14], struct.unpack("<I", struct.pack("<f", np.float32(np.float32(0.7 * np.float32(0.5)) * s)))[0])
        self.assertEqual(bits[15], struct.unpack("<I", struct.pack("<f", np.float32(np.float32(-0.3 * np.float32(0.5)) * s)))[0])

    # -- the reproduced false rejection and its negatives ----------------
    def test_corruption_overuse_second_transform_st(self):
        # One batch with the second transform used twice: the counter holds it
        # only once, fail closed.
        rows, data = self._build([
            (self.st_dup_a, None, [self._payload(1), self._payload(5), self._payload(5)]),
        ])
        self._expect_fail(rows, data, "source_overconsumed")

    def test_corruption_overuse_second_transform_pm(self):
        rows, data = self._build([
            (self.pm_id, 1, [self._payload(3), self._payload(6), self._payload(6)]),
        ])
        self._expect_fail(rows, data, "source_overconsumed")

    def test_corruption_second_transform_overused_across_batches(self):
        # Batch one consumes the only copy of payload 5.0; a later batch on
        # visual 5 cannot consume it again.
        rows, data = self._build([
            (self.st_dup_a, None, [self._payload(1), self._payload(5)]),
            (self.st_second, None, [self._payload(5)]),
        ])
        self._expect_fail(rows, data, "source_overconsumed")

    def test_corruption_duplicated_first_source_st(self):
        # 2-instance ST batch on a multiplicity-1 source, second transform a
        # duplicate of the first: overconsumption, fail closed.
        rows, data = self._one(self.st_id, count=2)
        self._expect_fail(rows, data, "source_overconsumed")

    def test_corruption_all_zero_second_transform(self):
        bad = [self._payload(self.st_id), [0] * INSTANCE_FLOATS]
        rows, data = self._build([(self.st_id, None, bad)])
        self._expect_fail(rows, data, "transform_not_in_source_group")

    def test_corruption_pm_payload_second_transform(self):
        bad = [self._payload(self.st_id), self._payload(self.pm_id)]
        rows, data = self._build([(self.st_id, None, bad)])
        self._expect_fail(rows, data, "transform_not_in_source_group")

    def test_corruption_swapped_representative(self):
        bad = [self._payload(self.pm_id), self._payload(self.st_id)]
        rows, data = self._build([(self.st_id, None, bad)])
        self._expect_fail(rows, data, "representative_mismatch")

    def test_corruption_second_transform_wrong_mesh(self):
        # A distinct transform from a different compatible mesh (PM payload in
        # an ST batch) is not in the batch's counter.
        bad = [self._payload(1), self._payload(3)]
        rows, data = self._build([(self.st_dup_a, None, bad)])
        self._expect_fail(rows, data, "transform_not_in_source_group")

    # -- multiplicity bookkeeping ----------------------------------------
    def test_duplicate_representative_visual(self):
        rows, data = self._build([
            (self.st_id, None, [self._payload(self.st_id)]),
            (self.st_id, None, [self._payload(self.st_id)]),
        ])
        self._expect_fail(rows, data, "duplicate_representative")

    def test_overconsumption_across_batches(self):
        # Payload 1.0 exists twice (visuals 1 and 2); 2 instances in batch one
        # plus 1 in batch two across the same mesh must fail in the second.
        rows, data = self._build([
            (self.st_dup_a, None, [self._payload(1), self._payload(1)]),
            (self.st_dup_b, None, [self._payload(2)]),
        ])
        self._expect_fail(rows, data, "source_overconsumed")

    def test_overconsumption_across_lods(self):
        # The PM source consumed once per LOD window still exists only once.
        rows, data = self._build([
            (self.pm_id, 0, [self._payload(self.pm_id)]),
            (self.pm_id, 1, [self._payload(self.pm_id)]),
        ])
        self._expect_fail(rows, data, "duplicate_representative")

    # -- tree vertex declaration ------------------------------------------
    def test_tree_vb_decl_cordon_short4_accepted(self):
        vb = {"count": 1000, "stride": TREE_VERTEX_STRIDE,
              "elems": [tuple(e) for e in TREE_VB_ELEMS]}
        check_tree_vb_decl(vb)  # must not raise

    def test_tree_vb_decl_wrong_stride(self):
        vb = {"count": 1000, "stride": 36, "elems": [tuple(e) for e in TREE_VB_ELEMS]}
        with self.assertRaises(ValueError) as ctx:
            check_tree_vb_decl(vb)
        self.assertIn("tree_vb_decl_mismatch", str(ctx.exception))

    def test_tree_vb_decl_missing_short4(self):
        elems = [tuple(e) for e in TREE_VB_ELEMS[:-1]]
        vb = {"count": 1000, "stride": 24, "elems": elems}
        with self.assertRaises(ValueError) as ctx:
            check_tree_vb_decl(vb)
        self.assertIn("tree_vb_decl_mismatch", str(ctx.exception))

    def test_tree_vb_decl_swapped_offsets(self):
        elems = [tuple(e) for e in TREE_VB_ELEMS]
        elems[1], elems[2] = (0, 4, 6, 0, 0, 12), (0, 4, 3, 0, 0, 16)
        vb = {"count": 1000, "stride": TREE_VERTEX_STRIDE, "elems": elems}
        with self.assertRaises(ValueError) as ctx:
            check_tree_vb_decl(vb)
        self.assertIn("tree_vb_decl_mismatch", str(ctx.exception))

    def test_tree_vb_decl_extra_element(self):
        elems = [tuple(e) for e in TREE_VB_ELEMS] + [(0, 4, 5, 1, 0, 32)]
        vb = {"count": 1000, "stride": 48, "elems": elems}
        with self.assertRaises(ValueError) as ctx:
            check_tree_vb_decl(vb)
        self.assertIn("tree_vb_decl_mismatch", str(ctx.exception))

    # -- raw OGF_TREEDEF2 validation --------------------------------------
    def test_nonfinite_unused_field(self):
        # c_scale alpha (raw float 20) is not part of the payload but must
        # still be finite.
        with self.assertRaises(ValueError) as ctx:
            tree_payload_bits(make_treedef2(0.0, raw_override={20: math.inf}))
        self.assertIn("treedef2_nonfinite", str(ctx.exception))

    def test_nonfinite_xform_field(self):
        with self.assertRaises(ValueError) as ctx:
            tree_payload_bits(make_treedef2(math.nan))
        self.assertIn("treedef2_nonfinite", str(ctx.exception))

    def test_bad_layout(self):
        with self.assertRaises(ValueError) as ctx:
            tree_payload_bits(make_treedef2(0.0)[:TREEDEF2_SIZE - 4])
        self.assertIn("treedef2_bad_size", str(ctx.exception))

    # -- receipt grammar negatives (reused level_live parser) ------------
    def test_nonfinite_payload_word(self):
        rows, _ = self._one(self.st_id)
        bad = pack_batch(1, LOD_NO_WINDOW_BITS, [[0x7F800000] * INSTANCE_FLOATS])
        self._expect_fail(rows, bad)  # nonfinite rejected by parse_trees_binary

    def test_truncated_payload(self):
        rows, data = self._one(self.st_id, count=2)
        self._expect_fail(rows, data[:-4])

    def test_size_not_word_aligned(self):
        rows, data = self._one(self.st_id)
        self._expect_fail(rows, data + b"\x00")

    def test_zero_instance_count(self):
        rows, _ = self._one(self.st_id)
        bad = struct.pack("<3I", 1, LOD_NO_WINDOW_BITS, 0)
        self._expect_fail(rows, bad)

    def test_batch_ordinal_mismatch(self):
        rows, _ = self._one(self.st_id)
        bad = pack_batch(0, LOD_NO_WINDOW_BITS, [self._payload(self.st_id)])
        self._expect_fail(rows, bad, "batch_ordinal_mismatch")

    def test_extra_batch(self):
        rows, data = self._one(self.st_id)
        extra = pack_batch(1, LOD_NO_WINDOW_BITS, [self._payload(self.st_id)])
        self._expect_fail(rows, data + extra)

    def test_shader_mismatch(self):
        rows, data = self._one(self.st_id)
        row = list(rows[1])
        row[2] = SHADER_PM
        rows[1] = tuple(row)
        self._expect_fail(rows, data, "shader_mismatch")

    def test_geometry_ref_mismatch(self):
        rows, data = self._one(self.st_id)
        row = list(rows[1])
        row[6] += 1  # baseVertex
        rows[1] = tuple(row)
        self._expect_fail(rows, data, "geometry_ref_mismatch")

    def test_bad_range_st(self):
        rows, data = self._one(self.st_id)
        row = list(rows[1])
        row[9] += 3  # indexCount off the full range
        rows[1] = tuple(row)
        self._expect_fail(rows, data, "st_range_mismatch")

    def test_bad_lod_pm_window_out_of_range(self):
        rows, _ = self._one(self.pm_id, lod=0)
        bad = pack_batch(1, 3, [self._payload(self.pm_id)])  # only 3 windows: 0..2
        self._expect_fail(rows, bad, "window_index_out_of_range")

    def test_bad_lod_st_with_window_lod(self):
        rows, _ = self._one(self.st_id)
        bad = pack_batch(1, 0, [self._payload(self.st_id)])
        self._expect_fail(rows, bad, "tree_type_lod_mismatch")

    def test_bad_lod_pm_no_window(self):
        rows, _ = self._one(self.pm_id, lod=2)
        bad = pack_batch(1, LOD_NO_WINDOW_BITS, [self._payload(self.pm_id)])
        self._expect_fail(rows, bad, "tree_type_lod_mismatch")


@unittest.skipUnless(os.environ.get("LEVEL_CATALOG_DIR"),
                     "real-data integration needs LEVEL_CATALOG_DIR")
class TreeReceiptRealDataTests(unittest.TestCase):
    """Optional integration on a raw level source dir via LEVEL_CATALOG_DIR."""

    @classmethod
    def setUpClass(cls):
        import level_catalog
        cls.raw = Path(os.environ["LEVEL_CATALOG_DIR"])
        cls.catalog = level_catalog.parse_level_sources(cls.raw)
        cls.model = tree_model(cls.raw, cls.catalog)
        cls.st_id = next(v for v, t in cls.model["trees"].items() if t["type"] == TREE_TYPE_ST)
        cls.pm_id = next(v for v, t in cls.model["trees"].items() if t["type"] == TREE_TYPE_PM)
        # Compatible-mesh pairs with two distinct transforms, as reproduced on
        # the Cordon ST lod-0 batch (one batch, both transforms).
        cls.st_pair = cls._distinct_payload_pair(TREE_TYPE_ST)
        cls.pm_pair = cls._distinct_payload_pair(TREE_TYPE_PM)

    @classmethod
    def _distinct_payload_pair(cls, typ):
        by_mesh = {}
        for vid, t in cls.model["trees"].items():
            if t["type"] != typ:
                continue
            by_mesh.setdefault(source_group_key(t), []).append(vid)
        for members in by_mesh.values():
            payloads = {tuple(cls.model["trees"][m]["payload"]) for m in members}
            if len(members) >= 2 and len(payloads) >= 2:
                a, b = sorted(members)[:2]
                if tuple(cls.model["trees"][a]["payload"]) != tuple(cls.model["trees"][b]["payload"]):
                    return a, b
        raise AssertionError(f"no compatible-mesh {typ} pair with distinct payloads")

    def _tree_row(self, ordinal, vid, lod=None):
        t = self.model["trees"][vid]
        g = t["geom"]
        if t["type"] == TREE_TYPE_ST or lod is None or lod < 0:
            vc, fi, ic = g["vCount"], g["iBase"], g["iCount"]
            lod_bits = LOD_NO_WINDOW_BITS
        else:
            w = t["windows"][lod]
            vc, fi, ic = w[2], g["iBase"] + w[0], 3 * w[1]
            lod_bits = lod
        return (ordinal, vid, t["shaderId"], g["vbId"], g["ibId"], TREE_VERTEX_STRIDE,
                g["vBase"], vc, fi, ic), lod_bits

    def _build(self, tree_specs):
        rows = [(0, next(i for i, t in self.model["visual_types"].items()
                         if t not in (TREE_TYPE_ST, TREE_TYPE_PM)), 0, 0, 0, 32, 0, 4, 0, 6)]
        batches = []
        for vid, lod, payloads in tree_specs:
            ordinal = len(rows)
            row, lod_bits = self._tree_row(ordinal, vid, lod)
            rows.append(row)
            batches.append(pack_batch(ordinal, lod_bits, payloads))
        return rows, b"".join(batches)

    def _p(self, vid):
        return self.model["trees"][vid]["payload"]

    def test_real_tree_vb_decl_is_cordon_short4(self):
        for vid, t in self.model["trees"].items():
            vb = self.catalog["n_vbs"][t["geom"]["vbId"]]
            self.assertEqual(tuple(tuple(e) for e in vb["elems"]), TREE_VB_ELEMS)
            self.assertEqual(vb["stride"], TREE_VERTEX_STRIDE)

    def test_real_positive_st_and_pm(self):
        pm_lod = min(3, len(self.model["trees"][self.pm_id]["windows"]) - 1)
        rows, data = self._build([
            (self.st_id, None, [self._p(self.st_id)]),
            (self.pm_id, pm_lod, [self._p(self.pm_id)]),
        ])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["batches"], 2)
        self.assertEqual(result["instances"], 2)
        self.assertEqual(result["digest"], trees_digest(data))

    def test_real_two_distinct_transforms_one_batch_st(self):
        a, b = self.st_pair
        rows, data = self._build([(a, None, [self._p(a), self._p(b)])])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["batches"], 1)
        self.assertEqual(result["instances"], 2)
        self.assertEqual(result["by_type"]["ST"], 1)

    def test_real_two_distinct_transforms_one_batch_pm(self):
        a, b = self.pm_pair
        rows, data = self._build([(a, 0, [self._p(a), self._p(b)])])
        result = check_receipt(self.model, rows, data)
        self.assertEqual(result["batches"], 1)
        self.assertEqual(result["instances"], 2)
        self.assertEqual(result["by_type"]["PM"], 1)

    def test_real_corruption_overuse_second_transform_st(self):
        a, b = self.st_pair
        rows, data = self._build([(a, None, [self._p(a), self._p(b), self._p(b)])])
        with self.assertRaises(ValueError) as ctx:
            check_receipt(self.model, rows, data)
        self.assertIn("source_overconsumed", str(ctx.exception))

    def test_real_corruption_overuse_second_transform_pm(self):
        a, b = self.pm_pair
        rows, data = self._build([(a, 0, [self._p(a), self._p(b), self._p(b)])])
        with self.assertRaises(ValueError) as ctx:
            check_receipt(self.model, rows, data)
        self.assertIn("source_overconsumed", str(ctx.exception))

    def test_real_corruption_duplicated_st_instance(self):
        payload = self._p(self.st_id)
        rows, data = self._build([(self.st_id, None, [payload, payload])])
        with self.assertRaises(ValueError):
            check_receipt(self.model, rows, data)


if __name__ == "__main__":
    unittest.main(verbosity=2)
