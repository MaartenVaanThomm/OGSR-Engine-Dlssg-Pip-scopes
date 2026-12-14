"""N6.1 rigid Cordon checker synthetic positive/negative controls.

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code). CPU only, no private captures: all
fixtures are synthetic and in-memory or in TemporaryDirectory. N5 retention
is proven by the unchanged test_check_walk_cordon suite (Gemini 4 Hydrogen
Medium) running beside this one. Contract fix tests (mandatory LEVELRIGIDKEY
on both streams, R4-only LEVELOPAQUE/LEVELRIGIDISSUE, issue subset and
zero-iff rules, per-run independent sample verification) by MiMo-V2.6-Pro
(Xiaomi, T3 Code), 14 December 2026.

Regressions covered here: reordering while planes unchanged, malformed
receipt, hostile ids, bad history reset and missing coverage, plus marker
malformations, LEVELOPAQUE/LEVELIVE/LEVELRIGIDISSUE error lines, key-stream
and issue-stream contract rules (issued <= selected, count zero iff the empty
FNV offset, nonzero aggregate, never compared with KEY or across launches),
pair byte drift, allocation guards, per-run sample independence and the
strict pathless JSON / rc1 CLI contract.
"""

import contextlib
import io
import json
import re
import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np

import check_rigid_cordon as rigid

UINT32_MAX = 0xFFFFFFFF


def _matrix_bits(tx=0.0):
    """Row-major affine matrix bits: identity rotation, translation tx,
    [3,7,11,15] = 0,0,0,1 as required by level_rigid.h."""
    m = [0] * 16
    m[0] = m[5] = m[10] = m[15] = 0x3F800000
    m[12] = struct.unpack("<I", struct.pack("<f", tx))[0]
    return m


def _draw(idx, *, obj=7, lifetime=3, model=0x123456789ABCDEF0, child=1, bone=2,
          mesh=0x0FEDCBA987654321, first=0, count=3, vertices=3, history=0,
          generation=1, world=None, previous=None):
    world = _matrix_bits(float(idx)) if world is None else list(world)
    previous = list(world) if previous is None else list(previous)
    return (idx, obj, lifetime, model & 0xFFFFFFFF, model >> 32, child, bone,
            mesh & 0xFFFFFFFF, mesh >> 32, first, count, vertices, history,
            generation) + tuple(world) + tuple(previous)


def _pack(rows):
    return b"".join(struct.pack(f"<{len(row)}I", *row) for row in rows)


def _marker(dev, rows, multi=0, other=0):
    return dict(dev=dev, total=len(rows) + multi + other, selected=len(rows),
                multi=multi, other=other,
                history=sum(1 for r in rows if r[12] == 1),
                digest=rigid.fnv_words(rows))


def _key_marker(dev, rows):
    return dict(dev=dev, count=len(rows), hash16=rigid.rigid_key_hash(rows))


def _key_row(row, ordinal):
    """The 26-word key projection of one receipt row (vk_rigid.h keyRow):
    ordinal, object, lifetime, modelLo, modelHi, child, bone, first, count,
    vertices, world[16] bits."""
    return ((ordinal, row[1], row[2], row[3], row[4], row[5], row[6],
             row[9], row[10], row[11]) + tuple(row[14:30]))


def _issue_hash(rows, keep):
    """FNV-1a64 over the key rows R4 really issued, in actual issue order
    with dense 0-based issue ordinals (vk_rigid.h matchIssued): the
    LEVELRIGIDISSUE hash of a verified subset of `rows`."""
    projection = [_key_row(rows[idx], ordinal) for ordinal, idx in enumerate(keep)]
    return rigid.fnv_words(projection)


def _issue_marker(dev, count, hash16):
    return dict(dev=dev, count=count, hash16=hash16)


def _rigid_line(dev, rows, multi=0, other=0, view="main"):
    m = _marker(dev, rows, multi=multi, other=other)
    return (f"LEVELRIGID {dev} {view} {m['total']} {m['selected']} {m['multi']} "
            f"{m['other']} {m['history']} {m['digest']}")


def _key_line(dev, count, hash16):
    return f"LEVELRIGIDKEY {dev} main {count} {hash16}"


def _issue_line(dev, count, hash16):
    return f"LEVELRIGIDISSUE {dev} main {count} {hash16}"


def _control_log(devs, rows, *, keep=(0,), opaque=1, prefix=""):
    """Full matched opaque control log text: LEVELOPAQUE marker(s), and per
    dev one LEVELRIGID + LEVELRIGIDKEY + LEVELRIGIDISSUE row (the ISSUE row
    counts the `keep` subset really issued, in that order)."""
    lines = ["LEVELOPAQUE control=1"] * opaque
    for dev in devs:
        lines.append(_rigid_line(dev, rows))
        lines.append(_key_line(dev, len(rows), rigid.rigid_key_hash(rows)))
        lines.append(_issue_line(dev, len(keep), _issue_hash(rows, keep)))
    return "".join(f"{prefix}{line}\n" for line in lines)


def _route_log(devs, rows, *, prefix=""):
    """Full Vulkan route log text: LEVELRIGID + LEVELRIGIDKEY per dev only."""
    lines = []
    for dev in devs:
        lines.append(_rigid_line(dev, rows))
        lines.append(_key_line(dev, len(rows), rigid.rigid_key_hash(rows)))
    return "".join(f"{prefix}{line}\n" for line in lines)


def _write_capture(cap, rows, id_values, width=4, height=4, trees=0):
    cap.mkdir(parents=True, exist_ok=True)
    lines = [f"{ordinal} {visual} 0 0 0 32 0 100 0 30"
             for ordinal, visual in enumerate((0,))]
    (cap / "main.issued").write_bytes(("\n".join(lines) + "\n").encode("ascii"))
    n = width * height
    id_arr = np.zeros(n, dtype="<u4")
    for pos, val in enumerate(id_values):
        id_arr[pos] = val
    depth = np.ones(n, dtype="<f4")
    depth[id_arr != 0] = 0.5
    color = np.zeros((n, 4), dtype=np.uint8)
    color[:, 3] = 255
    color[id_arr != 0, :3] = (10, 20, 30)
    (cap / "main.id.raw").write_bytes(id_arr.tobytes())
    (cap / "main.depth.raw").write_bytes(depth.tobytes())
    (cap / "main.color.raw").write_bytes(color.tobytes())
    (cap / "main.trees").write_bytes(struct.pack("<I", trees) + b"\xff\xff\xff\xff" * trees)
    (cap / "main.rigid").write_bytes(_pack(rows))


def _build_pair(root, frames, width=4, height=4):
    """Write both run folders for the given sampled frames and return
    (r4, vk, rigids, keys) marker lists indexed by play. frames: dicts with
    play, dev, draws (46-word rows) and ids (pixel values)."""
    n_frames = max(f["play"] for f in frames) + 1
    empty = dict(dev=0, total=0, selected=0, multi=0, other=0, history=0,
                 digest=rigid.EMPTY_FNV64)
    rigids = [dict(empty) for _ in range(n_frames)]
    keys = [dict(dev=0, count=0, hash16=rigid.EMPTY_FNV64)
            for _ in range(n_frames)]
    for f in frames:
        rows = f["draws"]
        rigids[f["play"]] = _marker(f["dev"], rows)
        keys[f["play"]] = _key_marker(f["dev"], rows)
        for tag in ("r4", "vk"):
            _write_capture(root / tag / "world" / f"f{f['play']}", rows,
                           f.get("ids", ()), width=width, height=height)
    return (root / "r4", root / "vk", rigids, keys)


def _base_frames(w_a, w_b, obj=7):
    """Two dev-adjacent sampled frames with one persistent moving rigid draw
    that is visible in both id planes (full coverage)."""
    rows_a = [_draw(0, obj=obj, world=w_a)]
    rows_b = [_draw(0, obj=obj, world=w_b, previous=w_a, history=1)]
    return [
        dict(play=1, dev=100, draws=rows_a, ids=(0x80000000 | 0, 1)),
        dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0,)),
    ]


class TestRigidConstantsAndHash(unittest.TestCase):
    def test_n6_constants_match_contract(self):
        self.assertEqual(rigid.FRAME_COUNT, 2551)
        self.assertEqual(rigid.FLASH_FRAMES, 10)
        self.assertEqual(rigid.COMPLETED_FRAMES, 2561)
        self.assertEqual(len(rigid.SAMPLES), 15)
        self.assertEqual(rigid.SAMPLES[-5:], (1972, 2050, 2125, 2299, 2500))
        self.assertEqual(rigid.RIGID_WORDS_PER_ROW, 46)
        self.assertEqual(rigid.RIGID_ROW_BYTES, 184)
        self.assertEqual(rigid.RIGID_KEY_WORDS, 26)
        self.assertEqual(rigid.MAX_RIGID_DRAWS, 4096)
        self.assertEqual(rigid.RIGID_ID_FLAG, 0x80000000)
        self.assertEqual(rigid.RIGID_ID_MASK, 0x7FFFFFFF)
        self.assertEqual(rigid.EMPTY_FNV64, "cbf29ce484222325")

    def test_fnv_matches_independent_reference(self):
        def ref(words):
            h = 14695981039346656037
            for w in words:
                for b in struct.pack("<I", w & UINT32_MAX):
                    h ^= b
                    h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
            return f"{h:016x}"

        rows = [_draw(0), _draw(1, obj=9, history=1)]
        flat = [w for r in rows for w in r]
        self.assertEqual(rigid.fnv_words(rows), ref(flat))
        self.assertEqual(rigid.fnv_words([]), "cbf29ce484222325")
        projection = [_key_row(r, i) for i, r in enumerate(rows)]
        self.assertEqual(rigid.rigid_key_hash(rows), ref([w for p in projection for w in p]))
        self.assertEqual([len(p) for p in projection], [26, 26])
        # The independent issue hash: same rows, issue ordinals renumbered.
        self.assertEqual(_issue_hash(rows, [1, 0]),
                         ref([w for p in (_key_row(rows[1], 0), _key_row(rows[0], 1))
                              for w in p]))


class TestRigidMarkers(unittest.TestCase):
    def test_marker_stream_2551_positive_control(self):
        """The matched opaque control contract at the full ordered 2551 rows:
        one LEVELOPAQUE marker, and LEVELRIGID + LEVELRIGIDKEY +
        LEVELRIGIDISSUE streams of 2551 rows each, issued a subset of
        selected with its own hash."""
        devs = list(range(100, 100 + 2551))
        rows = [_draw(0), _draw(1, obj=8)]
        text = _control_log(devs, rows, keep=(1,))
        rigids, keys, issues = rigid.rigid_marker_rows(text, "r4", devs, 2551,
                                                       control=True)
        self.assertEqual(len(rigids), 2551)
        self.assertEqual(len(keys), 2551)
        self.assertEqual(len(issues), 2551)
        rigid.check_rigid_marker_frames(rigids, keys, issues, "r4")
        counts = rigid.rigid_marker_counts(rigids, keys, issues)
        self.assertEqual(counts["frames"], 2551)
        self.assertEqual(counts["selected"], 2 * 2551)
        self.assertEqual(counts["issued"], 2551)
        self.assertEqual(counts["issue_frames_below_selected"], 2551)
        self.assertEqual(counts["issue_zero_frames"], 0)
        self.assertEqual(counts["levelrigidkey_rows"], 2551)
        self.assertEqual(counts["levelrigidissue_rows"], 2551)

    def test_marker_stream_vulkan_route_without_issue_or_opaque(self):
        devs = [100, 101]
        rows = [_draw(0)]
        text = _route_log(devs, rows)
        rigids, keys, issues = rigid.rigid_marker_rows(text, "vk", devs, 2,
                                                       control=False)
        self.assertEqual(len(rigids), 2)
        self.assertEqual(len(keys), 2)
        self.assertEqual(issues, [])
        rigid.check_rigid_marker_frames(rigids, keys, issues, "vk")
        counts = rigid.rigid_marker_counts(rigids, keys, issues)
        self.assertEqual(counts["levelrigidissue_rows"], 0)
        self.assertEqual(counts["issued"], 0)

    def test_marker_allows_log_prefix(self):
        devs = [100]
        rows = [_draw(0)]
        text = _route_log(devs, rows, prefix="[12.12.2026 10:00:00.000] [3456] ")
        rigids, keys, _ = rigid.rigid_marker_rows(text, "r4", devs, 1)
        self.assertEqual(rigids[0]["dev"], 100)
        self.assertEqual(keys[0]["count"], 1)

    def test_marker_rejects_malformed_lines(self):
        devs = [100]
        digest = rigid.EMPTY_FNV64
        key = _key_line(100, 1, "0" * 16)
        cases = {
            "missing field": f"LEVELRIGID 100 main 1 1 0 0 0\n{key}\n",
            "wrong view": f"LEVELRIGID 100 pip 1 1 0 0 0 {digest}\n{key}\n",
            "uppercase digest": f"LEVELRIGID 100 main 1 1 0 0 0 {'A' * 16}\n{key}\n",
            "short digest": f"LEVELRIGID 100 main 1 1 0 0 0 {'0' * 15}\n{key}\n",
            "trailing suffix": f"LEVELRIGID 100 main 1 1 0 0 0 {'0' * 16} extra\n{key}\n",
            "leading zero dev": f"LEVELRIGID 0100 main 1 1 0 0 0 {'0' * 16}\n{key}\n",
            "leading zero count": f"LEVELRIGID 100 main 01 1 0 0 0 {'0' * 16}\n{key}\n",
            "uint32 overflow": f"LEVELRIGID 100 main 4294967296 1 0 0 0 {'0' * 16}\n{key}\n",
            "negative count": f"LEVELRIGID 100 main 1 -1 0 0 0 {'0' * 16}\n{key}\n",
            "malformed key line": f"LEVELRIGID 100 main 1 1 0 0 0 {'0' * 16}\n"
                                  f"LEVELRIGIDKEY 100 main 1 {'0' * 15}\n",
            "two markers one line": f"LEVELRIGID 100 main 1 1 0 0 0 {'0' * 16} "
                                    f"LEVELRIGID 100 main 1 1 0 0 0 {'0' * 16}\n",
            "explicit error line": "LEVELRIGID error bad stream\n",
            "explicit key error line": "LEVELRIGIDKEY error bad stream\n",
            "explicit issue error line": "LEVELRIGIDISSUE error bad stream\n",
            "explicit levelive error line": "LEVELIVE error rigid_view_not_closed\n",
            "malformed opaque payload": "LEVELOPAQUE control=0\n",
            "opaque trailing suffix": "LEVELOPAQUE control=1 extra\n",
            "two opaque markers one line": "LEVELOPAQUE control=1 LEVELOPAQUE control=1\n",
        }
        for reason, text in cases.items():
            with self.subTest(reason=reason):
                with self.assertRaises(ValueError):
                    rigid.rigid_marker_rows(text, "r4", devs, 1)

    def test_marker_rejects_duplicate_missing_reordered(self):
        rows = [_draw(0)]
        good = _route_log([100, 101], rows)
        with self.assertRaisesRegex(ValueError, "LEVELRIGID stream length"):
            rigid.rigid_marker_rows(_route_log([100], rows), "r4", [100, 101], 2)
        with self.assertRaisesRegex(ValueError, "LEVELRIGID stream length"):
            rigid.rigid_marker_rows(good + _route_log([100], rows), "r4", [100, 101], 2)
        swapped = (_rigid_line(101, rows) + "\n" + _key_line(101, 1, rigid.rigid_key_hash(rows))
                   + "\n" + _rigid_line(100, rows) + "\n"
                   + _key_line(100, 1, rigid.rigid_key_hash(rows)) + "\n")
        with self.assertRaisesRegex(ValueError, "dev/order mismatch"):
            rigid.rigid_marker_rows(swapped, "r4", [100, 101], 2)
        # The KEY stream is mandatory and complete on both logs.
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDKEY stream length"):
            rigid.rigid_marker_rows(
                "".join(_rigid_line(d, rows) + "\n" for d in (100, 101)),
                "r4", [100, 101], 2)

    def test_marker_frame_invariants(self):
        k = _key_marker(100, [_draw(0)])
        base = dict(dev=100, total=1, selected=1, multi=0, other=0, history=0,
                    digest="0" * 16)
        bad_sum = dict(base, total=2)
        with self.assertRaisesRegex(ValueError, "sum mismatch"):
            rigid.check_rigid_marker_frames([bad_sum], [k], [], "r4")
        over = dict(base, selected=4097, total=4097)
        with self.assertRaisesRegex(ValueError, "selected exceeds 4096"):
            rigid.check_rigid_marker_frames([over], [dict(k, count=4097)], [], "r4")
        hist = dict(base, history=2)
        with self.assertRaisesRegex(ValueError, "history exceeds selected"):
            rigid.check_rigid_marker_frames([hist], [k], [], "r4")
        zero = dict(dev=100, total=0, selected=0, multi=0, other=0, history=0,
                    digest="1" * 16)
        with self.assertRaisesRegex(ValueError, "zero selected digest"):
            rigid.check_rigid_marker_frames(
                [zero], [dict(dev=100, count=0, hash16=rigid.EMPTY_FNV64)], [], "r4")

    def test_key_stream_exact_and_zero_iff(self):
        rows = [_draw(0)]
        k = _key_marker(100, rows)
        r = _marker(100, rows)
        # Count must equal the LEVELRIGID selected count.
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDKEY selected mismatch"):
            rigid.check_rigid_marker_frames([r], [dict(k, count=2)], [], "r4")
        # Count zero iff the hash is the empty FNV offset basis.
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDKEY count/hash iff"):
            rigid.check_rigid_marker_frames(
                [dict(dev=100, total=0, selected=0, multi=0, other=0, history=0,
                      digest=rigid.EMPTY_FNV64)],
                [dict(dev=100, count=0, hash16="1" * 16)], [], "r4")
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDKEY count/hash iff"):
            rigid.check_rigid_marker_frames([r], [dict(k, hash16=rigid.EMPTY_FNV64)],
                                            [], "r4")
        # The empty selection passes with the empty key hash.
        rigid.check_rigid_marker_frames(
            [dict(dev=100, total=0, selected=0, multi=0, other=0, history=0,
                  digest=rigid.EMPTY_FNV64)],
            [dict(dev=100, count=0, hash16=rigid.EMPTY_FNV64)], [], "r4")

    def test_issue_required_on_control_only(self):
        devs = [100, 101]
        rows = [_draw(0)]
        # The matched opaque control must carry the complete ISSUE stream.
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDISSUE stream length"):
            rigid.rigid_marker_rows(_route_log(devs, rows), "r4", devs, 2,
                                    control=True)
        # The Vulkan route must carry no ISSUE row at all.
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDISSUE rows in non-control log"):
            rigid.rigid_marker_rows(_control_log(devs, rows), "vk", devs, 2,
                                    control=False)

    def test_opaque_marker_rules(self):
        devs = [100]
        rows = [_draw(0)]
        # Exactly one LEVELOPAQUE control=1 in the control log.
        with self.assertRaisesRegex(ValueError, "LEVELOPAQUE control=1 count 0"):
            rigid.rigid_marker_rows(_control_log(devs, rows, opaque=0), "r4",
                                    devs, 1, control=True)
        with self.assertRaisesRegex(ValueError, "LEVELOPAQUE control=1 count 2"):
            rigid.rigid_marker_rows(_control_log(devs, rows, opaque=2), "r4",
                                    devs, 1, control=True)
        rigid.rigid_marker_rows(_control_log(devs, rows, opaque=1), "r4",
                                devs, 1, control=True)
        # The Vulkan route log carries no LEVELOPAQUE row.
        with self.assertRaisesRegex(ValueError, "LEVELOPAQUE rows in non-control log"):
            rigid.rigid_marker_rows(
                "LEVELOPAQUE control=1\n" + _route_log(devs, rows), "vk",
                devs, 1, control=False)

    def test_levelive_error_rejects_on_both_logs(self):
        devs = [100]
        rows = [_draw(0)]
        for control in (True, False):
            text = _control_log(devs, rows) if control else _route_log(devs, rows)
            poisoned = text + "LEVELIVE error rigid_history_rejected\n"
            with self.subTest(control=control):
                with self.assertRaisesRegex(ValueError, "explicit LEVELIVE error line"):
                    rigid.rigid_marker_rows(poisoned, "log", devs, 1,
                                            control=control)

    def test_issue_subset_and_zero_iff(self):
        rows = [_draw(0), _draw(1, obj=8)]
        r = _marker(100, rows)
        # Issued is a verified subset: never more than selected.
        over = _issue_marker(100, 3, "1" * 16)
        with self.assertRaisesRegex(ValueError, "issued exceeds selected"):
            rigid.check_rigid_marker_frames([r], [_key_marker(100, rows)],
                                            [over], "r4")
        # Count zero iff the hash is the empty FNV offset basis.
        zero_nonempty = _issue_marker(100, 0, "1" * 16)
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDISSUE count/hash iff"):
            rigid.check_rigid_marker_frames([r], [_key_marker(100, rows)],
                                            [zero_nonempty], "r4")
        nonzero_empty = _issue_marker(100, 1, rigid.EMPTY_FNV64)
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDISSUE count/hash iff"):
            rigid.check_rigid_marker_frames([r], [_key_marker(100, rows)],
                                            [nonzero_empty], "r4")
        # A real subset row verifies.
        subset = _issue_marker(100, 1, _issue_hash(rows, [1]))
        rigid.check_rigid_marker_frames([r], [_key_marker(100, rows)],
                                        [subset], "r4")

    def test_issue_aggregate_must_be_nonzero(self):
        empty = dict(dev=100, total=0, selected=0, multi=0, other=0, history=0,
                     digest=rigid.EMPTY_FNV64)
        k = dict(dev=100, count=0, hash16=rigid.EMPTY_FNV64)
        zero = dict(dev=100, count=0, hash16=rigid.EMPTY_FNV64)
        with self.assertRaisesRegex(ValueError, "aggregate count zero"):
            rigid.check_rigid_marker_frames([empty, empty], [k, k],
                                            [zero, zero], "r4")

    def test_issue_never_compared_to_key_or_across_launches(self):
        """The ISSUE hash covers the really issued subset in actual issue
        order, so it legitimately differs from the KEY hash and between two
        launches of the same workload. The checker must accept both."""
        devs = [100]
        rows = [_draw(0), _draw(1, obj=8), _draw(2, obj=9)]
        key_hash = rigid.rigid_key_hash(rows)
        self.assertNotEqual(_issue_hash(rows, [2, 0]), key_hash)
        for keep in ([2, 0], [0, 2], [1]):
            with self.subTest(keep=keep):
                text = _control_log(devs, rows, keep=keep)
                rigids, keys, issues = rigid.rigid_marker_rows(
                    text, "r4", devs, 1, control=True)
                self.assertEqual(keys[0]["hash16"], key_hash)
                self.assertNotEqual(issues[0]["hash16"], key_hash)
                rigid.check_rigid_marker_frames(rigids, keys, issues, "r4")

    def test_pair_requires_exact_agreement_every_frame(self):
        devs = [100, 101, 102]
        rows = [_draw(0)]
        a = _route_log(devs, rows)
        flipped = a.replace(rigid.fnv_words(rows), "0" * 16, 1)
        key_flipped = a.replace(rigid.rigid_key_hash(rows), "0" * 16, 1)
        rigids_a, keys_a, _ = rigid.rigid_marker_rows(a, "r4", devs, 3)
        rigids_b, _, _ = rigid.rigid_marker_rows(flipped, "vk", devs, 3)
        _, keys_b, _ = rigid.rigid_marker_rows(key_flipped, "vk", devs, 3)
        with self.assertRaisesRegex(ValueError, "LEVELRIGID rows differ.*frame 0"):
            rigid.compare_rigid_markers(rigids_a, rigids_b, "LEVELRIGID")
        with self.assertRaisesRegex(ValueError, "LEVELRIGIDKEY rows differ.*frame 0"):
            rigid.compare_rigid_markers(keys_a, keys_b, "LEVELRIGIDKEY")
        # Equal streams agree exactly.
        rigid.compare_rigid_markers(rigids_a, rigids_a, "LEVELRIGID")
        rigid.compare_rigid_markers(keys_a, keys_a, "LEVELRIGIDKEY")


class TestRigidReceipt(unittest.TestCase):
    def setUp(self):
        self.rows = [_draw(0, obj=7),
                     _draw(1, obj=8, history=1, previous=_matrix_bits(-1.0))]
        self.data = _pack(self.rows)

    def test_roundtrip_and_marker_reconciliation(self):
        parsed = rigid.parse_rigid_receipt(self.data, "play 1")
        self.assertEqual(parsed, [tuple(r) for r in self.rows])
        rrow = _marker(100, self.rows)
        krow = _key_marker(100, self.rows)
        out = rigid.check_rigid_receipt(self.data, rrow, krow, "play 1")
        self.assertEqual(len(out), 2)
        self.assertEqual(rrow["history"], 1)

    def test_empty_receipt(self):
        out = rigid.parse_rigid_receipt(b"", "play 1")
        self.assertEqual(out, [])
        zero = dict(dev=100, total=0, selected=0, multi=0, other=0, history=0,
                    digest=rigid.EMPTY_FNV64)
        kzero = dict(dev=100, count=0, hash16=rigid.EMPTY_FNV64)
        rigid.check_rigid_receipt(b"", zero, kzero, "play 1")

    def test_malformed_receipt_rejects(self):
        cases = [
            ("non_dense_ordinal", "rigid_non_dense_ordinal",
             lambda rs: [rs[0], (5,) + rs[1][1:]]),
            ("object_out_of_range", "rigid_object_out_of_range",
             lambda rs: [rs[0][:1] + (65535,) + rs[0][2:]]),
            ("zero_lifetime", "rigid_zero_lifetime",
             lambda rs: [(r[0], r[1], 0) + r[3:] for r in rs[:1]]),
            ("zero_model", "rigid_zero_model",
             lambda rs: [rs[0][:3] + (0, 0) + rs[0][5:]]),
            ("child_bone_out_of_range", "rigid_child_bone_out_of_range",
             lambda rs: [rs[0][:5] + (0, 65535) + rs[0][7:]]),
            ("vertices_zero", "rigid_vertices_out_of_range",
             lambda rs: [rs[0][:11] + (0,) + rs[0][12:]]),
            ("vertices_over_limit", "rigid_vertices_out_of_range",
             lambda rs: [rs[0][:11] + (65537,) + rs[0][12:]]),
            ("count_not_multiple_of_3", "rigid_count_not_positive_multiple_of_3",
             lambda rs: [rs[0][:10] + (4,) + rs[0][11:]]),
            ("count_zero", "rigid_count_not_positive_multiple_of_3",
             lambda rs: [rs[0][:10] + (0,) + rs[0][11:]]),
            ("first_count_uint32_overflow", "rigid_first_count_uint32_overflow",
             lambda rs: [rs[0][:9] + (UINT32_MAX - 1, 6) + rs[0][11:]]),
            ("history_not_0_or_1", "rigid_history_not_0_or_1",
             lambda rs: [rs[0][:12] + (2,) + rs[0][13:]]),
            ("zero_generation", "rigid_zero_generation",
             lambda rs: [rs[0][:13] + (0,) + rs[0][14:]]),
            ("generation_mismatch", "rigid_generation_mismatch",
             lambda rs: [rs[0], rs[1][:13] + (2,) + rs[1][14:]]),
            ("nonfinite_matrix", "rigid_nonfinite_matrix",
             lambda rs: [rs[0][:14] + (0x7FC00000,) + rs[0][15:]]),
            ("world_not_affine", "rigid_world_not_affine",
             lambda rs: [rs[0][:29] + (0,) + rs[0][30:]]),
            ("previous_not_affine", "rigid_previous_not_affine",
             lambda rs: [rs[0], rs[1][:45] + (0,) + rs[1][46:]]),
            ("no_history_previous_differs", "rigid_no_history_previous_differs",
             lambda rs: [rs[0][:30] + (0x3F800001,) + rs[0][31:]]),
            ("duplicate_draw_key", "rigid_duplicate_draw_key",
             lambda rs: [rs[0], (1,) + rs[0][1:]]),
        ]
        for name, pattern, mutate in cases:
            with self.subTest(case=name):
                rows = [tuple(r) for r in self.rows]
                with self.assertRaisesRegex(ValueError, pattern):
                    rigid.parse_rigid_receipt(_pack(mutate(rows)), "play 1")

    def test_size_alignment_guards(self):
        with self.assertRaisesRegex(ValueError, "rigid_size_not_row_aligned"):
            rigid.parse_rigid_receipt(self.data + b"\x00\x00\x00\x00", "play 1")
        with self.assertRaisesRegex(ValueError, "rigid_size_not_word_aligned"):
            rigid.parse_rigid_receipt(self.data[:-2], "play 1")

    def test_receipt_marker_mismatches_reject(self):
        rrow = _marker(100, self.rows)
        krow = _key_marker(100, self.rows)
        with self.assertRaisesRegex(ValueError, "levelrigid_receipt_size_mismatch"):
            rigid.check_rigid_receipt(_pack(self.rows[:1]), rrow, krow, "play 1")
        with self.assertRaisesRegex(ValueError, "levelrigid_digest_mismatch"):
            rigid.check_rigid_receipt(self.data, dict(rrow, digest="0" * 16),
                                      krow, "play 1")
        with self.assertRaisesRegex(ValueError, "levelrigid_history_mismatch"):
            rigid.check_rigid_receipt(self.data, dict(rrow, history=0),
                                      krow, "play 1")
        # The sample receipt projection must equal the KEY hash.
        with self.assertRaisesRegex(ValueError, "levelrigidkey_hash_mismatch"):
            rigid.check_rigid_receipt(self.data, rrow,
                                      dict(dev=100, count=2, hash16="0" * 16),
                                      "play 1")
        with self.assertRaisesRegex(ValueError, "levelrigidkey_selected_mismatch"):
            rigid.check_rigid_receipt(self.data, rrow,
                                      dict(dev=100, count=1, hash16=krow["hash16"]),
                                      "play 1")
        with self.assertRaisesRegex(ValueError, "levelrigidkey_missing"):
            rigid.check_rigid_receipt(self.data, rrow, None, "play 1")
        # Oversized selected is rejected before any receipt decode.
        with self.assertRaisesRegex(ValueError, "levelrigid_selected_exceeds_limit"):
            rigid.check_rigid_receipt(self.data, dict(rrow, selected=5000),
                                      krow, "play 1")


class TestRigidSamples(unittest.TestCase):
    def _pair(self, frames, width=4, height=4):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        return _build_pair(root, frames, width=width, height=height)

    def _check(self, r4, vk, rigids, keys, samples=(1, 2)):
        return rigid.check_rigid_samples(r4, vk, (rigids, keys), (rigids, keys),
                                         samples=samples, width=4, height=4)

    def test_positive_pair_with_report(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        report = self._check(r4, vk, rigids, keys)
        for run in ("r4", "vk"):
            totals = report["runs"][run]["totals"]
            self.assertEqual(totals["rigid_pixels"], 2)
            self.assertEqual(totals["moving_draws"], 1)
            self.assertEqual(totals["visible_moving_draws"], 1)
            self.assertEqual(totals["adjacent_history_proofs"], 1)
            self.assertEqual(report["runs"][run]["samples"][2]["history"], 1)
        self.assertEqual(report["paired_capture_files"], 12)
        rigid.require_pathless(report)

    def test_samples_verify_independently_per_run(self):
        """Each run's samples verify against that run's own rows on their
        own, with no pair comparison at all."""
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        for folder in (r4, vk):
            report = rigid.check_run_samples(folder, rigids, keys,
                                             samples=(1, 2), width=4, height=4)
            self.assertEqual(report["totals"]["rigid_pixels"], 2)
            self.assertEqual(report["totals"]["adjacent_history_proofs"], 1)
            rigid.require_pathless(report)
        # And one run's corruption fails that run's verification only.
        vk_receipt = vk / "world" / "f2" / "main.rigid"
        rows = [list(r) for r in
                rigid.parse_rigid_receipt(vk_receipt.read_bytes(), "play 2")]
        rows[0][12] = 0  # history flag dropped: previous matrix then differs
        vk_receipt.write_bytes(_pack(rows))
        with self.assertRaisesRegex(ValueError, "rigid_no_history_previous_differs"):
            rigid.check_run_samples(vk, rigids, keys, samples=(1, 2),
                                    width=4, height=4)
        rigid.check_run_samples(r4, rigids, keys, samples=(1, 2),
                                width=4, height=4)

    def test_pair_bytes_must_match(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        (vk / "world" / "f2" / "main.rigid").write_bytes(
            (vk / "world" / "f2" / "main.rigid").read_bytes()[:-1] + b"\x01")
        with self.assertRaisesRegex(ValueError, "main.rigid bytes differ across pair"):
            self._check(r4, vk, rigids, keys)

        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        (vk / "world" / "f1" / "main.id.raw").write_bytes(
            (vk / "world" / "f1" / "main.id.raw").read_bytes()[:-1] + b"\x01")
        with self.assertRaisesRegex(ValueError, "main.id.raw bytes differ across pair"):
            self._check(r4, vk, rigids, keys)

        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        (vk / "world" / "f1" / "main.trees").unlink()
        with self.assertRaisesRegex(ValueError, "main.trees missing"):
            self._check(r4, vk, rigids, keys)

        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        (r4 / "world" / "f1" / "main.rigid").unlink()
        with self.assertRaisesRegex(ValueError, "main.rigid missing"):
            self._check(r4, vk, rigids, keys)

    def test_hostile_ids_reject(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        frames = _base_frames(w_a, w_b)
        frames[1]["ids"] = (0x80000000 | 5,)  # ordinal 5 with selected=1
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "rigid_id_ordinal_out_of_range"):
            self._check(r4, vk, rigids, keys)

        # A high-bit id must never resolve past an empty rigid stream.
        rows_b = []
        frames = [dict(play=1, dev=100, draws=[_draw(0, obj=7, world=w_a)], ids=(0x80000000 | 0,)),
                  dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "rigid_id_ordinal_out_of_range"):
            self._check(r4, vk, rigids, keys)

    def test_rigid_pixels_require_opaque_alpha_and_solid_depth(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        color = bytearray((r4 / "world" / "f2" / "main.color.raw").read_bytes())
        color[3] = 128  # alpha of the rigid pixel
        for run in (r4, vk):
            (run / "world" / "f2" / "main.color.raw").write_bytes(bytes(color))
        with self.assertRaisesRegex(ValueError, "rigid_alpha_not_255"):
            self._check(r4, vk, rigids, keys)

        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        depth = np.frombuffer((r4 / "world" / "f2" / "main.depth.raw").read_bytes(),
                              dtype="<f4").copy()
        depth[0] = 1.0  # rigid pixel at background depth
        for run in (r4, vk):
            (run / "world" / "f2" / "main.depth.raw").write_bytes(depth.tobytes())
        with self.assertRaisesRegex(ValueError, "rigid_depth_invalid"):
            self._check(r4, vk, rigids, keys)

    def test_reordering_while_planes_unchanged_rejects(self):
        # Two persistent moving draws; reorder the receipt payloads (dense
        # ordinals kept) while every plane stays byte-identical.
        w1a, w2a = _matrix_bits(1.0), _matrix_bits(10.0)
        w1b, w2b = _matrix_bits(2.0), _matrix_bits(11.0)
        rows_a = [_draw(0, obj=7, world=w1a), _draw(1, obj=8, world=w2a)]
        rows_b = [_draw(0, obj=7, world=w1b, previous=w1a, history=1),
                  _draw(1, obj=8, world=w2b, previous=w2a, history=1)]
        frames = [dict(play=1, dev=100, draws=rows_a, ids=(0x80000000 | 0, 0x80000000 | 1)),
                  dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0, 0x80000000 | 1))]
        r4, vk, rigids, keys = self._pair(frames)
        reordered = [(0,) + rows_b[1][1:], (1,) + rows_b[0][1:]]
        for run in (r4, vk):
            (run / "world" / "f2" / "main.rigid").write_bytes(_pack(reordered))
        with self.assertRaisesRegex(ValueError, "levelrigid_digest_mismatch"):
            self._check(r4, vk, rigids, keys)

    def test_bad_history_reset_rejects(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)

        # Persistent key without history=1: continuity reset.
        rows_b = [_draw(0, obj=7, world=w_b)]  # history=0, previous=world
        frames = [dict(play=1, dev=100, draws=[_draw(0, obj=7, world=w_a)], ids=(0x80000000 | 0,)),
                  dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "rigid_history_missing_for_persistent_key"):
            self._check(r4, vk, rigids, keys)

        # History claimed on a new object identity.
        rows_b = [_draw(0, obj=99, world=w_b, previous=_matrix_bits(-1.0), history=1)]
        frames = [dict(play=1, dev=100, draws=[_draw(0, obj=7, world=w_a)], ids=(0x80000000 | 0,)),
                  dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "rigid_history_on_new_key"):
            self._check(r4, vk, rigids, keys)

        # Persistent history=1 draw must reuse the previous capture's world.
        rows_b = [_draw(0, obj=7, world=w_b, previous=_matrix_bits(9.0), history=1)]
        frames = [dict(play=1, dev=100, draws=[_draw(0, obj=7, world=w_a)], ids=(0x80000000 | 0,)),
                  dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "rigid_history_without_adjacent_proof"):
            self._check(r4, vk, rigids, keys)

        # Generation regression between captures is a bad history reset.
        rows_a = [_draw(0, obj=7, world=w_a, generation=2)]
        rows_b = [_draw(0, obj=7, world=w_b, previous=w_a, history=1, generation=1)]
        frames = [dict(play=1, dev=100, draws=rows_a, ids=(0x80000000 | 0,)),
                  dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "rigid_generation_regression"):
            self._check(r4, vk, rigids, keys)

    def test_missing_coverage_rejects(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)

        # No rigid foreground pixels at all.
        frames = [dict(play=1, dev=100, draws=[_draw(0, obj=7, world=w_a)], ids=(1, 0)),
                  dict(play=2, dev=101,
                       draws=[_draw(0, obj=7, world=w_b, previous=w_a, history=1)], ids=(1,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "no_rigid_foreground_across_run"):
            self._check(r4, vk, rigids, keys)

        # Rigid draws exist but none actually moves (non-adjacent so history
        # continuity is not provable and cannot mask the coverage failure).
        rows_a = [_draw(0, obj=7, world=w_a)]
        rows_b = [_draw(0, obj=7, world=w_a)]  # identical key and world
        frames = [dict(play=1, dev=100, draws=rows_a, ids=(0x80000000 | 0,)),
                  dict(play=2, dev=105, draws=rows_b, ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "no_moving_history_across_run"):
            self._check(r4, vk, rigids, keys)

        # A moving draw exists but is never visible in the id plane.
        rows_a = [_draw(0, obj=7, world=w_a), _draw(1, obj=8, world=w_a)]
        rows_b = [_draw(0, obj=7, world=w_a, previous=w_a, history=1),
                  _draw(1, obj=8, world=w_b, previous=w_a, history=1)]
        frames = [dict(play=1, dev=100, draws=rows_a, ids=(0x80000000 | 0,)),
                  dict(play=2, dev=101, draws=rows_b, ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "no_visible_rigid_motion_across_run"):
            self._check(r4, vk, rigids, keys)

        # Everything visible and moving, but no adjacent capture pair exists.
        frames = [dict(play=1, dev=100, draws=[_draw(0, obj=7, world=w_a)], ids=(0x80000000 | 0,)),
                  dict(play=2, dev=105,
                       draws=[_draw(0, obj=7, world=w_b, previous=w_a, history=1)],
                       ids=(0x80000000 | 0,))]
        r4, vk, rigids, keys = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "no_adjacent_history_proof_across_run"):
            self._check(r4, vk, rigids, keys)

    def test_allocation_guards_reject_before_decode(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        # Marker claims two draws but the receipt is one row: exact size
        # must match the marker's selected count before any unpack.
        rigids[1]["selected"] = 2
        rigids[1]["total"] = 2
        with self.assertRaisesRegex(ValueError, "levelrigid_receipt_size_mismatch"):
            self._check(r4, vk, rigids, keys)

        r4, vk, rigids, keys = self._pair(_base_frames(w_a, w_b))
        rigids[1]["selected"] = 5000
        rigids[1]["total"] = 5000
        with self.assertRaisesRegex(ValueError, "levelrigid_selected_exceeds_limit"):
            self._check(r4, vk, rigids, keys)


class TestPathlessAndCli(unittest.TestCase):
    def test_require_pathless_accepts_and_rejects(self):
        rigid.require_pathless({"ok": True, "sha256": {"main.id.raw": "0" * 16},
                                "vals": [1, 2.5, None, "cbf29ce484222325"]})
        for bad in ({"detail": "world/f1"}, {"detail": "C:"}, ["a/b"],
                    {"nested": {"x": ["y\\z"]}}):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "report path string"):
                    rigid.require_pathless(bad)

    def test_scrub_paths_leaves_no_separators(self):
        out = rigid.scrub_paths("failed at D:/runs/r4/world/f1 in x",
                                "D:/runs/r4", "D:/runs/vk")
        self.assertIsNone(re.search(r"[\\/]", out))
        self.assertIn("@PATH@", out)

    def test_cli_returns_rc1_with_pathless_json_on_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            raw, r4, vk = root / "raw", root / "r4", root / "vk"
            for p in (raw, r4, vk):
                p.mkdir()
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                rc = rigid.main([str(raw), str(r4), str(vk)])
            self.assertEqual(rc, 1)
            payload = json.loads(out.getvalue())
            self.assertIs(payload["ok"], False)
            self.assertIn("error", payload)
            rigid.require_pathless(payload)
            self.assertTrue(err.getvalue().startswith("FAIL:"))

            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                rc_same = rigid.main([str(raw), str(r4), str(r4)])
            self.assertEqual(rc_same, 1)

    def test_cli_usage_error_is_rc2(self):
        with self.assertRaises(SystemExit) as ctx:
            with contextlib.redirect_stderr(io.StringIO()):
                rigid.main([])
        self.assertEqual(ctx.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
