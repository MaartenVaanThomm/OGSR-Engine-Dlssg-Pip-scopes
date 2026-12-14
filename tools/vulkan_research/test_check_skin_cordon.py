"""N6.2 skin Cordon checker synthetic positive/negative controls.

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code), December 2026. CPU only, no private
captures: all fixtures are synthetic and in-memory or in TemporaryDirectory.
N6.1 rigid retention is proven by the unchanged test_check_rigid_cordon
suite running beside this one; the frozen N6 M2 grammar references are
ogsr_engine/Include/level_skin.h at 070a99a90 (author MiMo-V2.6-Pro) and the
stock level_live.py --skin / level_actor.py parsers at 070a99a90 (author
Mistral Large 4, fixture by GPT-6.3 Astra (Codex)).

Regressions covered here: constants and both FNV hashes against independent
references (never by calling the function under test), key-projection field
inclusion/exclusion, palette-motion semantics (numeric float32 compare,
signed-zero and world-only motion excluded), marker stream grammar and
malformations, LEVELSKIN selected == LEVELRIGID multi and the zero-iff
rules, LEVELSKINISSUE subset rules (R4 only, count <= selected, nonzero
aggregate, never compared to key hashes), variable-length receipt framing
and every structural rule including 129 bones and dropped history with
recomputed hashes, generation/mesh/lifetime changes, count/digest/key
reconciliation, skin-vs-rigid-vs-static id distinction, opaque/solid pixel
gates, consecutive sampled world+palette history bits, run coverage, the
LEVELACTOR lifecycle (events, strict physical and device registration order
with positive lifetime, all four actual unload boundary forms as interval
splits, bracketing, pre/post absence, strict interior witness, same-row
visible multibone joint motion during registration including split-evidence
controls, same-owner rigid absence/lifetime/sampled generation rules), the
actor route pair contract, and the strict pathless JSON / rc1 CLI contract.
"""

import contextlib
import csv
import io
import json
import re
import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np

import check_skin_cordon as skin

UINT32_MAX = 0xFFFFFFFF


# ---------------------------------------------------------------------------
# Fixture builders (synthetic .skin rows, markers, captures).
# ---------------------------------------------------------------------------

def _matrix_bits(tx=0.0):
    """Row-major affine matrix bits: identity rotation, translation tx,
    [3,7,11,15] = 0,0,0,1 as required by level_skin.h."""
    m = [0] * 16
    m[0] = m[5] = m[10] = m[15] = 0x3F800000
    m[12] = struct.unpack("<I", struct.pack("<f", tx))[0]
    return m


def _palette_bits(bone_count, seed=0.0):
    """bone_count*12 finite palette words with distinct numeric values."""
    out = []
    for b in range(bone_count):
        for r in range(12):
            out.append(struct.unpack(
                "<I", struct.pack("<f", seed + float(b * 12 + r + 1)))[0])
    return out


def _skin_draw(idx, *, obj=7, lifetime=3, model=0x123456789ABCDEF0, child=1,
               mesh=0x0FEDCBA987654321, first=0, count=3, vertices=3,
               influences=2, bone_count=2, history=0, generation=1,
               world=None, previous=None, palette=None, prev_palette=None):
    """One synthetic .skin draw row: 47 head words + palette + previous
    palette (boneCount*12 words each)."""
    world = _matrix_bits(float(idx)) if world is None else list(world)
    previous = list(world) if previous is None else list(previous)
    palette = _palette_bits(bone_count) if palette is None else list(palette)
    prev_palette = (list(palette) if prev_palette is None
                    else list(prev_palette))
    assert len(palette) == bone_count * 12 == len(prev_palette)
    return (idx, obj, lifetime, model & 0xFFFFFFFF, model >> 32, child,
            mesh & 0xFFFFFFFF, mesh >> 32, first, count, vertices, influences,
            bone_count, history, generation) + tuple(world) + tuple(previous) \
        + tuple(palette) + tuple(prev_palette)


def _pack(rows):
    return b"".join(struct.pack(f"<{len(row)}I", *row) for row in rows)


def _skin_marker(dev, rows):
    return dict(dev=dev, selected=len(rows),
                history=sum(1 for r in rows if r[13] == 1),
                digest=skin.fnv_words(rows),
                key_digest=skin.skin_key_hash(rows))


def _skin_line(dev, rows):
    m = _skin_marker(dev, rows)
    return (f"LEVELSKIN {dev} main {m['selected']} {m['history']} "
            f"{m['digest']} {m['key_digest']}")


def _skin_issue_line(dev, count, hash16):
    return f"LEVELSKINISSUE {dev} main {count} {hash16}"


def _issue_hash(rows, keep):
    """The R4 real-issue key hash of a subset in issue order. Its content is
    never compared by the checker; only the zero-iff and subset rules."""
    return skin.skin_key_hash([rows[i] for i in keep])


def _rigid_stub(dev, multi):
    """The only LEVELRIGID fields the skin marker rules read."""
    return dict(dev=dev, total=multi, selected=0, multi=multi, other=0,
                history=0, digest=skin.EMPTY_FNV64)


def _skin_control_log(devs, rows, *, keep=(0,), prefix=""):
    """LEVELSKIN + LEVELSKINISSUE rows per dev (matched opaque control)."""
    lines = []
    for dev in devs:
        lines.append(_skin_line(dev, rows))
        lines.append(_skin_issue_line(dev, len(keep), _issue_hash(rows, keep)))
    return "".join(f"{prefix}{line}\n" for line in lines)


def _skin_route_log(devs, rows, *, prefix=""):
    """LEVELSKIN rows per dev only (Vulkan route)."""
    return "".join(f"{prefix}{_skin_line(dev, rows)}\n" for dev in devs)


def _write_skin_capture(cap, draw_rows, id_values, *, rigid_rows=(),
                        width=4, height=4, trees=0):
    """One synthetic sampled capture with all seven files."""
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
    (cap / "main.trees").write_bytes(struct.pack("<I", trees)
                                     + b"\xff\xff\xff\xff" * trees)
    (cap / "main.rigid").write_bytes(_pack(rigid_rows))
    (cap / "main.skin").write_bytes(_pack(draw_rows))


def _build_skin_pair(root, frames, width=4, height=4):
    """Write both run folders for the given sampled frames and return
    (r4, vk, skins) with skins indexed by play. frames: dicts with play,
    dev, draws (46+24*boneCount-word skin rows) and ids (pixel values)."""
    n_frames = max(f["play"] for f in frames) + 1
    empty = dict(dev=0, selected=0, history=0,
                 digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
    skins = [dict(empty) for _ in range(n_frames)]
    for f in frames:
        skins[f["play"]] = _skin_marker(f["dev"], f["draws"])
        for tag in ("r4", "vk"):
            _write_skin_capture(root / tag / "world" / f"f{f['play']}",
                                f["draws"], f.get("ids", ()),
                                rigid_rows=f.get("rigid", ()),
                                width=width, height=height)
    return (root / "r4", root / "vk", skins)


def _base_skin_frames():
    """Two dev-adjacent sampled frames with one persistent moving skinned
    draw (world AND palette motion) visible in both id planes."""
    w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
    pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
    rows_a = [_skin_draw(0, obj=7, world=w_a, palette=pal_a)]
    rows_b = [_skin_draw(0, obj=7, world=w_b, previous=w_a,
                         palette=pal_b, prev_palette=pal_a, history=1)]
    return [
        dict(play=1, dev=100, draws=rows_a, ids=(skin.SKIN_ID_FLAG | 0, 1)),
        dict(play=2, dev=101, draws=rows_b, ids=(skin.SKIN_ID_FLAG | 0,)),
    ]


def _entries(*specs):
    """(play, dev, rows) tuples for check_skin_history_continuity."""
    return list(specs)


class TestSkinConstantsAndHash(unittest.TestCase):
    def test_n62_constants_match_contract(self):
        self.assertEqual(skin.WIDTH, 2560)
        self.assertEqual(skin.HEIGHT, 1440)
        self.assertEqual(skin.FRAME_COUNT, 2551)
        self.assertEqual(skin.FLASH_FRAMES, 10)
        self.assertEqual(skin.COMPLETED_FRAMES, 2561)
        self.assertEqual(len(skin.WALL_SAMPLES), 16)
        self.assertEqual(sorted(skin.WALL_SAMPLES)[0], 50)
        self.assertIn(250, skin.WALL_SAMPLES)
        self.assertIn(251, skin.WALL_SAMPLES)
        self.assertEqual(skin.WALL_SAMPLES,
                         tuple(sorted(set(skin.n5.SAMPLES) | {251})))
        self.assertEqual(skin.ACTOR_FRAME_COUNT, 2471)
        self.assertEqual(skin.ACTOR_FLASH_FRAMES, 10)
        self.assertEqual(skin.ACTOR_COMPLETED_FRAMES, 2481)
        self.assertEqual(skin.ACTOR_SAMPLES,
                         (80, 250, 251, 972, 973, 974, 975, 1020,
                          1342, 1400, 1500, 1950, 2142, 2143, 2144, 2420))
        self.assertEqual(skin.ACTOR_OBJECTS, (34022, 8417))
        self.assertEqual(skin.SKIN_HEAD_WORDS, 47)
        self.assertEqual(skin.MAX_SKIN_BONES, 128)
        self.assertEqual(skin.SKIN_ROW_MAX_WORDS, 47 + 2 * 128 * 12)
        self.assertEqual(skin.MAX_SKIN_DRAWS, 4096)
        self.assertEqual(skin.MAX_SKIN_VERTICES, 65536)
        self.assertEqual(skin.MAX_SKIN_INFLUENCES, 4)
        self.assertEqual(skin.SKIN_ID_FLAG, 0xC0000000)
        self.assertEqual(skin.SKIN_ID_MASK, 0x3FFFFFFF)
        self.assertEqual(skin.EMPTY_FNV64, "cbf29ce484222325")
        self.assertEqual(skin.CAPTURE_NAMES,
                         ("main.issued", "main.trees", "main.rigid", "main.skin",
                          "main.id.raw", "main.color.raw", "main.depth.raw"))

    def _ref_fnv(self, words):
        h = 14695981039346656037
        for w in words:
            for b in struct.pack("<I", w & UINT32_MAX):
                h ^= b
                h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
        return f"{h:016x}"

    def test_fnv_matches_independent_reference(self):
        rows = [_skin_draw(0), _skin_draw(1, obj=9, bone_count=3, history=1,
                                        previous=_matrix_bits(-1.0),
                                        palette=_palette_bits(3, 0.0),
                                        prev_palette=_palette_bits(3, 5.0))]
        flat = [w for r in rows for w in r]
        self.assertEqual(skin.fnv_words(rows), self._ref_fnv(flat))
        self.assertEqual(skin.fnv_words([]), "cbf29ce484222325")
        self.assertEqual(skin.skin_key_hash([]), "cbf29ce484222325")
        # Independent key projection: row[:6] + row[8:13] + row[15:31] +
        # current palette (boneCount*12), one stream across ordered rows.
        projection = []
        for r in rows:
            bc = r[12]
            projection.extend(list(r[:6]) + list(r[8:13]) + list(r[15:31])
                              + list(r[47:47 + bc * 12]))
        self.assertEqual(skin.skin_key_hash(rows), self._ref_fnv(projection))
        self.assertEqual(len(projection), (11 + 16 + 2 * 12) + (11 + 16 + 3 * 12))

    def test_key_hash_field_inclusion_exclusion(self):
        base = _skin_draw(0, history=1, previous=_matrix_bits(-1.0),
                          palette=_palette_bits(2, 0.0),
                          prev_palette=_palette_bits(2, 5.0))
        rows = [base]
        key_hash = skin.skin_key_hash(rows)
        # Excluded fields: meshLo/meshHi, history, generation, previous[16],
        # previous palette - mutating them leaves the key hash unchanged.
        excluded = {
            "mesh_lo": base[:6] + ((base[6] ^ 1),) + base[7:],
            "mesh_hi": base[:7] + ((base[7] ^ 1),) + base[8:],
            "history": base[:13] + (0,) + base[14:],
            "generation": base[:14] + (9,) + base[15:],
            "previous": base[:31] + (base[31] ^ 1,) + base[32:],
            "prev_palette": base[:71] + (base[71] ^ 1,) + base[72:],
        }
        for name, row in excluded.items():
            with self.subTest(excluded=name):
                self.assertEqual(skin.skin_key_hash([row]), key_hash)
        # Included fields change the hash.
        included = {
            "ordinal": (1,) + base[1:],
            "object": base[:1] + (8,) + base[2:],
            "lifetime": base[:2] + (4,) + base[3:],
            "model_lo": base[:3] + (base[3] ^ 1,) + base[4:],
            "model_hi": base[:4] + (base[4] ^ 1,) + base[5:],
            "child": base[:5] + (2,) + base[6:],
            "first": base[:8] + (5,) + base[9:],
            "count": base[:9] + (6,) + base[10:],
            "vertices": base[:10] + (4,) + base[11:],
            "influences": base[:11] + (3,) + base[12:],
            "world": base[:15] + (base[15] ^ 1,) + base[16:],
            "palette": base[:47] + (base[47] ^ 1,) + base[48:],
        }
        for name, row in included.items():
            with self.subTest(included=name):
                self.assertNotEqual(skin.skin_key_hash([row]), key_hash)

    def test_skin_draw_moved_semantics(self):
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
        zero = struct.unpack("<I", struct.pack("<f", 0.0))[0]
        neg_zero = struct.unpack("<I", struct.pack("<f", -0.0))[0]
        # Real numeric palette change on a history=1 draw is motion.
        moved = _skin_draw(0, history=1, previous=_matrix_bits(-1.0),
                           palette=pal_b, prev_palette=pal_a)
        self.assertTrue(skin.skin_draw_moved(moved))
        # A signed-zero bit flip is not palette motion.
        flip_cur = [zero] * 24
        flip_prev = [neg_zero] + [zero] * 23
        flip = _skin_draw(0, history=1, previous=_matrix_bits(-1.0),
                          palette=flip_cur, prev_palette=flip_prev)
        self.assertFalse(skin.skin_draw_moved(flip))
        # World-only motion is not palette motion.
        world_only = _skin_draw(0, history=1, previous=_matrix_bits(-1.0),
                                palette=pal_a, prev_palette=pal_a)
        self.assertFalse(skin.skin_draw_moved(world_only))
        self.assertTrue(skin.skin_world_moved(world_only))
        # Without history there is no motion at all.
        still = _skin_draw(0, palette=pal_b, prev_palette=pal_a)
        self.assertFalse(skin.skin_draw_moved(still))
        self.assertFalse(skin.skin_world_moved(still))


class TestSkinMarkers(unittest.TestCase):
    def test_marker_stream_2551_positive_control(self):
        devs = list(range(100, 100 + 2551))
        rows = [_skin_draw(0), _skin_draw(1, obj=8, bone_count=3)]
        text = _skin_control_log(devs, rows, keep=(1,))
        rigids = [_rigid_stub(d, len(rows)) for d in devs]
        skins, issues = skin.skin_marker_rows(text, "r4", devs, 2551, control=True)
        self.assertEqual(len(skins), 2551)
        self.assertEqual(len(issues), 2551)
        skin.check_skin_marker_frames(skins, issues, rigids, "r4")
        counts = skin.skin_marker_counts(skins, issues)
        self.assertEqual(counts["frames"], 2551)
        self.assertEqual(counts["selected"], 2 * 2551)
        self.assertEqual(counts["issued"], 2551)
        self.assertEqual(counts["issue_frames_below_selected"], 2551)
        self.assertEqual(counts["issue_zero_frames"], 0)

    def test_marker_stream_actor_length_positive(self):
        devs = list(range(50, 50 + skin.ACTOR_FRAME_COUNT))
        rows = [_skin_draw(0, obj=34022, bone_count=4)]
        text = _skin_control_log(devs, rows, keep=(0,))
        rigids = [_rigid_stub(d, len(rows)) for d in devs]
        skins, issues = skin.skin_marker_rows(
            text, "r4", devs, skin.ACTOR_FRAME_COUNT, control=True)
        skin.check_skin_marker_frames(skins, issues, rigids, "r4")

    def test_marker_stream_route_without_issue(self):
        devs = [100, 101]
        rows = [_skin_draw(0)]
        text = _skin_route_log(devs, rows)
        rigids = [_rigid_stub(d, len(rows)) for d in devs]
        skins, issues = skin.skin_marker_rows(text, "vk", devs, 2, control=False)
        self.assertEqual(len(skins), 2)
        self.assertEqual(issues, [])
        skin.check_skin_marker_frames(skins, issues, rigids, "vk")
        self.assertEqual(skin.skin_marker_counts(skins, issues)["issued"], 0)

    def test_marker_allows_log_prefix(self):
        devs = [100]
        rows = [_skin_draw(0)]
        text = _skin_route_log(devs, rows, prefix="[12.12.2026 10:00:00.000] [3456] ")
        skins, _ = skin.skin_marker_rows(text, "r4", devs, 1)
        self.assertEqual(skins[0]["dev"], 100)
        self.assertEqual(skins[0]["selected"], 1)

    def test_marker_rejects_malformed_lines(self):
        devs = [100]
        digest = skin.EMPTY_FNV64
        cases = {
            "missing field": f"LEVELSKIN 100 main 1 0 {digest}\n",
            "wrong view": f"LEVELSKIN 100 pip 1 0 {digest} {digest}\n",
            "uppercase digest": f"LEVELSKIN 100 main 1 0 {'A' * 16} {digest}\n",
            "short key digest": f"LEVELSKIN 100 main 1 0 {digest} {'0' * 15}\n",
            "trailing suffix": f"LEVELSKIN 100 main 1 0 {digest} {digest} extra\n",
            "leading zero dev": f"LEVELSKIN 0100 main 1 0 {digest} {digest}\n",
            "leading zero selected": f"LEVELSKIN 100 main 01 0 {digest} {digest}\n",
            "uint32 overflow": f"LEVELSKIN 100 main 4294967296 0 {digest} {digest}\n",
            "negative count": f"LEVELSKIN 100 main -1 0 {digest} {digest}\n",
            "malformed issue line": f"LEVELSKINISSUE 100 main 1 {'0' * 15}\n",
            "issue wrong view": f"LEVELSKINISSUE 100 pip 1 {'0' * 16}\n",
            "two markers one line": (f"LEVELSKIN 100 main 1 0 {digest} {digest} "
                                     f"LEVELSKIN 100 main 1 0 {digest} {digest}\n"),
            "explicit error line": "LEVELSKIN error bad stream\n",
            "explicit issue error line": "LEVELSKINISSUE error bad stream\n",
            "explicit levelive error line": "LEVELIVE error skin_history_rejected\n",
        }
        for reason, text in cases.items():
            with self.subTest(reason=reason):
                with self.assertRaises(ValueError):
                    skin.skin_marker_rows(text, "r4", devs, 1)

    def test_marker_rejects_duplicate_missing_reordered(self):
        rows = [_skin_draw(0)]
        good = _skin_route_log([100, 101], rows)
        with self.assertRaisesRegex(ValueError, "LEVELSKIN stream length"):
            skin.skin_marker_rows(_skin_route_log([100], rows), "r4", [100, 101], 2)
        with self.assertRaisesRegex(ValueError, "LEVELSKIN stream length"):
            skin.skin_marker_rows(good + _skin_route_log([100], rows),
                                  "r4", [100, 101], 2)
        swapped = (_skin_line(101, rows) + "\n" + _skin_line(100, rows) + "\n")
        with self.assertRaisesRegex(ValueError, "dev/order mismatch"):
            skin.skin_marker_rows(swapped, "r4", [100, 101], 2)

    def test_marker_frame_invariants(self):
        rows = [_skin_draw(0)]
        rigids = [_rigid_stub(100, 1)]
        good = _skin_marker(100, rows)
        with self.assertRaisesRegex(ValueError, "levelskin_selected_not_rigid_multi"):
            skin.check_skin_marker_frames(
                [dict(good, selected=2)], [], rigids, "r4")
        over = dict(good, selected=4097)
        with self.assertRaisesRegex(ValueError, "levelskin_selected_exceeds_limit"):
            skin.check_skin_marker_frames(
                [over], [], [_rigid_stub(100, 4097)], "r4")
        with self.assertRaisesRegex(ValueError, "levelskin_history_exceeds_selected"):
            skin.check_skin_marker_frames(
                [dict(good, history=2)], [], rigids, "r4")
        zero = dict(dev=100, selected=0, history=0,
                    digest="1" * 16, key_digest=skin.EMPTY_FNV64)
        with self.assertRaisesRegex(ValueError, "levelskin_zero_selected_digest"):
            skin.check_skin_marker_frames(
                [zero], [], [_rigid_stub(100, 0)], "r4")
        zero2 = dict(dev=100, selected=0, history=0,
                     digest=skin.EMPTY_FNV64, key_digest="1" * 16)
        with self.assertRaisesRegex(ValueError, "levelskin_zero_key_digest"):
            skin.check_skin_marker_frames(
                [zero2], [], [_rigid_stub(100, 0)], "r4")
        skin.check_skin_marker_frames(
            [dict(dev=100, selected=0, history=0,
                  digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)],
            [], [_rigid_stub(100, 0)], "r4")

    def test_issue_required_on_control_only(self):
        devs = [100, 101]
        rows = [_skin_draw(0)]
        with self.assertRaisesRegex(ValueError, "LEVELSKINISSUE stream length"):
            skin.skin_marker_rows(_skin_route_log(devs, rows), "r4", devs, 2,
                                  control=True)
        with self.assertRaisesRegex(ValueError, "LEVELSKINISSUE rows in non-control log"):
            skin.skin_marker_rows(_skin_control_log(devs, rows), "vk", devs, 2,
                                  control=False)

    def test_issue_subset_and_zero_iff(self):
        rows = [_skin_draw(0), _skin_draw(1, obj=8)]
        srow = _skin_marker(100, rows)
        with self.assertRaisesRegex(ValueError,
                                    "levelskinissue_count_exceeds_selected"):
            skin.check_skin_marker_frames(
                [srow], [dict(dev=100, count=3, hash16="1" * 16)],
                [_rigid_stub(100, 2)], "r4")
        with self.assertRaisesRegex(ValueError, "levelskinissue_count_hash_iff"):
            skin.check_skin_marker_frames(
                [srow], [dict(dev=100, count=0, hash16="1" * 16)],
                [_rigid_stub(100, 2)], "r4")
        with self.assertRaisesRegex(ValueError, "levelskinissue_count_hash_iff"):
            skin.check_skin_marker_frames(
                [srow], [dict(dev=100, count=1, hash16=skin.EMPTY_FNV64)],
                [_rigid_stub(100, 2)], "r4")
        # A real subset row verifies.
        skin.check_skin_marker_frames(
            [srow], [dict(dev=100, count=1, hash16=_issue_hash(rows, [1]))],
            [_rigid_stub(100, 2)], "r4")

    def test_issue_aggregate_must_be_nonzero(self):
        zero = dict(dev=100, selected=0, history=0,
                    digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
        with self.assertRaisesRegex(ValueError, "levelskinissue_aggregate_count_zero"):
            skin.check_skin_marker_frames(
                [zero, zero],
                [dict(dev=100, count=0, hash16=skin.EMPTY_FNV64),
                 dict(dev=101, count=0, hash16=skin.EMPTY_FNV64)],
                [_rigid_stub(100, 0), _rigid_stub(101, 0)], "r4")

    def test_issue_hash_never_compared_to_key(self):
        """The LEVELSKINISSUE hash covers the really issued subset in actual
        issue order and must never be compared with the selection key
        digest: different subset orders must all verify."""
        devs = [100]
        rows = [_skin_draw(0), _skin_draw(1, obj=8), _skin_draw(2, obj=9)]
        key_hash = skin.skin_key_hash(rows)
        for keep in ([2, 0], [0, 2], [1], [0]):
            with self.subTest(keep=keep):
                text = _skin_control_log(devs, rows, keep=keep)
                skins, issues = skin.skin_marker_rows(
                    text, "r4", devs, 1, control=True)
                self.assertEqual(skins[0]["key_digest"], key_hash)
                self.assertNotEqual(issues[0]["hash16"], key_hash)
                skin.check_skin_marker_frames(
                    skins, issues, [_rigid_stub(100, 3)], "r4")

    def test_pair_requires_exact_agreement_every_frame(self):
        devs = [100, 101]
        rows = [_skin_draw(0)]
        a = _skin_route_log(devs, rows)
        flipped = a.replace(skin.fnv_words(rows), "0" * 16, 1)
        key_flipped = a.replace(skin.skin_key_hash(rows), "0" * 16, 1)
        skins_a, _ = skin.skin_marker_rows(a, "r4", devs, 2)
        skins_b, _ = skin.skin_marker_rows(flipped, "vk", devs, 2)
        skins_k, _ = skin.skin_marker_rows(key_flipped, "vk", devs, 2)
        with self.assertRaisesRegex(ValueError, "LEVELSKIN rows differ.*frame 0"):
            skin.compare_skin_markers(skins_a, skins_b)
        with self.assertRaisesRegex(ValueError, "LEVELSKIN rows differ.*frame 0"):
            skin.compare_skin_markers(skins_a, skins_k)
        skin.compare_skin_markers(skins_a, skins_a)


class TestSkinReceipt(unittest.TestCase):
    def setUp(self):
        self.rows = [
            _skin_draw(0, obj=7, bone_count=2),
            _skin_draw(1, obj=8, bone_count=3, history=1,
                       previous=_matrix_bits(-1.0),
                       palette=_palette_bits(3, 0.0),
                       prev_palette=_palette_bits(3, 5.0)),
        ]
        self.data = _pack(self.rows)

    def test_roundtrip_and_marker_reconciliation(self):
        parsed = skin.parse_skin_receipt(self.data, "play 1")
        self.assertEqual(parsed, [tuple(r) for r in self.rows])
        self.assertEqual([len(r) for r in parsed],
                         [47 + 24 * 2, 47 + 24 * 3])
        srow = _skin_marker(100, self.rows)
        out = skin.check_skin_receipt(self.data, srow, "play 1")
        self.assertEqual(len(out), 2)
        self.assertEqual(srow["history"], 1)

    def test_empty_receipt(self):
        self.assertEqual(skin.parse_skin_receipt(b"", "play 1"), [])
        zero = dict(dev=100, selected=0, history=0,
                    digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
        skin.check_skin_receipt(b"", zero, "play 1")

    def test_malformed_receipt_rejects(self):
        cases = [
            ("non_dense_ordinal", "skin_non_dense_ordinal",
             lambda rs: [(5,) + rs[0][1:]]),
            ("object_out_of_range", "skin_object_out_of_range",
             lambda rs: [rs[0][:1] + (65535,) + rs[0][2:]]),
            ("zero_lifetime", "skin_zero_lifetime",
             lambda rs: [(r[0], r[1], 0) + r[3:] for r in rs[:1]]),
            ("zero_model", "skin_zero_model",
             lambda rs: [rs[0][:3] + (0, 0) + rs[0][5:]]),
            ("child_out_of_range", "skin_child_out_of_range",
             lambda rs: [rs[0][:5] + (65535,) + rs[0][6:]]),
            ("vertices_zero", "skin_vertices_out_of_range",
             lambda rs: [rs[0][:10] + (0,) + rs[0][11:]]),
            ("vertices_over_limit", "skin_vertices_out_of_range",
             lambda rs: [rs[0][:10] + (65537,) + rs[0][11:]]),
            ("count_not_multiple_of_3", "skin_count_not_positive_multiple_of_3",
             lambda rs: [rs[0][:9] + (4,) + rs[0][10:]]),
            ("count_zero", "skin_count_not_positive_multiple_of_3",
             lambda rs: [rs[0][:9] + (0,) + rs[0][10:]]),
            ("first_count_uint32_overflow", "skin_first_count_uint32_overflow",
             lambda rs: [rs[0][:8] + (UINT32_MAX - 1, 6) + rs[0][10:]]),
            ("history_not_0_or_1", "skin_history_not_0_or_1",
             lambda rs: [rs[0][:13] + (2,) + rs[0][14:]]),
            ("influences_zero", "skin_influences_out_of_range",
             lambda rs: [rs[0][:11] + (0,) + rs[0][12:]]),
            ("influences_five", "skin_influences_out_of_range",
             lambda rs: [rs[0][:11] + (5,) + rs[0][12:]]),
            ("zero_generation", "skin_zero_generation",
             lambda rs: [rs[0][:14] + (0,) + rs[0][15:]]),
            ("generation_mismatch", "skin_generation_mismatch",
             lambda rs: [rs[0], rs[1][:14] + (2,) + rs[1][15:]]),
            ("nonfinite_matrix", "skin_nonfinite_matrix",
             lambda rs: [rs[0][:15] + (0x7FC00000,) + rs[0][16:]]),
            ("nonfinite_palette", "skin_nonfinite_palette",
             lambda rs: [rs[0][:47] + (0x7FC00000,) + rs[0][48:]]),
            ("world_not_affine", "skin_world_not_affine",
             lambda rs: [rs[0][:30] + (0,) + rs[0][31:]]),
            ("previous_not_affine", "skin_previous_not_affine",
             lambda rs: [rs[0], rs[1][:46] + (0,) + rs[1][47:]]),
            ("no_history_previous_differs", "skin_no_history_previous_differs",
             lambda rs: [rs[0][:31] + (0x3F800001,) + rs[0][32:]]),
            ("no_history_prev_palette_differs",
             "skin_no_history_previous_differs",
             lambda rs: [rs[0][:71] + (0x3F800001,) + rs[0][72:]]),
            ("duplicate_draw_key", "skin_duplicate_draw_key",
             lambda rs: [rs[0], (rs[1][0], 7) + rs[1][2:]]),
        ]
        for name, pattern, mutate in cases:
            with self.subTest(case=name):
                rows = [tuple(r) for r in self.rows]
                with self.assertRaisesRegex(ValueError, pattern):
                    skin.parse_skin_receipt(_pack(mutate(rows)), "play 1")

    def test_invalid_129_bones_rejects(self):
        row = _skin_draw(0, bone_count=129,
                         palette=_palette_bits(129),
                         prev_palette=_palette_bits(129))
        self.assertEqual(len(row), 47 + 2 * 129 * 12)
        with self.assertRaisesRegex(ValueError, "skin_bone_count_out_of_range"):
            skin.parse_skin_receipt(_pack([row]), "play 1")
        # 128 bones is the exact accepted limit.
        row128 = _skin_draw(0, bone_count=128,
                            palette=_palette_bits(128),
                            prev_palette=_palette_bits(128))
        parsed = skin.parse_skin_receipt(_pack([row128]), "play 1")
        self.assertEqual(len(parsed), 1)

    def test_draw_cap_rejects(self):
        rows = [_skin_draw(i, obj=i) for i in range(skin.MAX_SKIN_DRAWS + 1)]
        with self.assertRaisesRegex(ValueError, "skin_too_many_draws"):
            skin.parse_skin_receipt(_pack(rows), "play 1")

    def test_size_and_framing_guards(self):
        with self.assertRaisesRegex(ValueError, "skin_size_not_word_aligned"):
            skin.parse_skin_receipt(self.data[:-2], "play 1")
        with self.assertRaisesRegex(ValueError, "skin_oversize"):
            skin.parse_skin_receipt(self.data, "play 1", max_bytes=4)
        with self.assertRaisesRegex(ValueError, "skin_truncated_row"):
            skin.parse_skin_receipt(struct.pack("<I", 0), "play 1")
        # Declared boneCount 3 with the palette cut short.
        words = list(self.rows[1][:47 + 3 * 12])
        with self.assertRaisesRegex(ValueError, "skin_truncated_palette"):
            skin.parse_skin_receipt(_pack([tuple(words)]), "play 1")

    def test_receipt_marker_mismatches_reject(self):
        srow = _skin_marker(100, self.rows)
        with self.assertRaisesRegex(ValueError, "levelskin_selected_mismatch"):
            skin.check_skin_receipt(_pack(self.rows[:1]), srow, "play 1")
        with self.assertRaisesRegex(ValueError, "levelskin_digest_mismatch"):
            skin.check_skin_receipt(self.data, dict(srow, digest="0" * 16),
                                    "play 1")
        with self.assertRaisesRegex(ValueError, "levelskin_key_digest_mismatch"):
            skin.check_skin_receipt(self.data, dict(srow, key_digest="0" * 16),
                                    "play 1")
        with self.assertRaisesRegex(ValueError, "levelskin_history_mismatch"):
            skin.check_skin_receipt(self.data, dict(srow, history=0), "play 1")
        with self.assertRaisesRegex(ValueError, "levelskin_selected_exceeds_limit"):
            skin.check_skin_receipt(self.data, dict(srow, selected=5000), "play 1")

    def test_dropped_history_with_recomputed_hashes_rejects(self):
        """Drop the history flag while keeping the real previous state and
        recompute every marker digest: the receipt grammar rejects the stale
        previous. Drop it and also reset previous to current: the grammar
        passes but the adjacent continuity proof rejects the missing
        history on the persistent key."""
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
        rows_a = [_skin_draw(0, obj=7, world=w_a, palette=pal_a)]
        rows_b = [_skin_draw(0, obj=7, world=w_b, previous=w_a,
                             palette=pal_b, prev_palette=pal_a, history=1)]
        # Variant 1: history dropped, previous kept.
        dropped = [(0,) + rows_b[0][1:13] + (0,) + rows_b[0][14:]]
        with self.assertRaisesRegex(ValueError,
                                    "skin_no_history_previous_differs"):
            skin.parse_skin_receipt(_pack(dropped), "play 2")
        # Variant 2: history dropped and previous reset, hashes recomputed.
        reset = [_skin_draw(0, obj=7, world=w_b, palette=pal_b)]
        srow = _skin_marker(101, reset)
        self.assertEqual(srow["history"], 0)
        skin.check_skin_receipt(_pack(reset), srow, "play 2")
        with self.assertRaisesRegex(
                ValueError, "skin_history_missing_for_persistent_key"):
            skin.check_skin_history_continuity(
                _entries((1, 100, [tuple(r) for r in rows_a]),
                         (2, 101, [tuple(r) for r in reset])))

    def test_generation_mesh_lifetime_changes_reject(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
        rows_a = [tuple(_skin_draw(0, obj=7, world=w_a, palette=pal_a))]
        # Mesh change with history=1: the key is new, history must not claim
        # continuity.
        mesh_changed = tuple(
            _skin_draw(0, obj=7, world=w_b, previous=w_a, mesh=0xAAAA,
                       palette=pal_b, prev_palette=pal_a, history=1))
        with self.assertRaisesRegex(ValueError, "skin_history_on_new_key"):
            skin.check_skin_history_continuity(
                _entries((1, 100, rows_a), (2, 101, [mesh_changed])))
        # Lifetime change behaves the same (the key is the object identity).
        life_changed = tuple(
            _skin_draw(0, obj=7, lifetime=9, world=w_b, previous=w_a,
                       palette=pal_b, prev_palette=pal_a, history=1))
        with self.assertRaisesRegex(ValueError, "skin_history_on_new_key"):
            skin.check_skin_history_continuity(
                _entries((1, 100, rows_a), (2, 101, [life_changed])))
        # Generation regression between captures is a bad history reset.
        gen2 = [tuple(_skin_draw(0, obj=7, world=w_a, generation=2,
                                 palette=pal_a))]
        gen1 = [tuple(_skin_draw(0, obj=7, world=w_b, previous=w_a,
                                 generation=1, palette=pal_b,
                                 prev_palette=pal_a, history=1))]
        with self.assertRaisesRegex(ValueError, "skin_generation_regression"):
            skin.check_skin_history_continuity(
                _entries((1, 100, gen2), (2, 101, gen1)))


class TestSkinSamples(unittest.TestCase):
    def _pair(self, frames, width=4, height=4):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        return _build_skin_pair(root, frames, width=width, height=height)

    def test_positive_pair_with_report(self):
        r4, vk, skins = self._pair(_base_skin_frames())
        report = skin.check_skin_samples(r4, vk, skins, skins, samples=(1, 2), width=4, height=4)
        for run in ("r4", "vk"):
            totals = report["runs"][run]["totals"]
            self.assertEqual(totals["skin_pixels"], 2)
            self.assertEqual(totals["moving_draws"], 1)
            self.assertEqual(totals["palette_motion_draws"], 1)
            self.assertEqual(totals["visible_moving_draws"], 1)
            self.assertEqual(totals["visible_palette_motion_draws"], 1)
            self.assertEqual(totals["adjacent_history_proofs"], 1)
            self.assertEqual(
                report["runs"][run]["first_appearance"], {"play": 1, "dev": 100})
            self.assertEqual(
                report["runs"][run]["last_appearance"], {"play": 2, "dev": 101})
            self.assertEqual(
                report["runs"][run]["first_visible_appearance"],
                {"play": 1, "dev": 100})
            self.assertEqual(report["runs"][run]["samples"][2]["history"], 1)
        self.assertEqual(report["paired_capture_files"], 14)
        skin.rigid.require_pathless(report)

    def test_samples_verify_independently_per_run(self):
        r4, vk, skins = self._pair(_base_skin_frames())
        for folder in (r4, vk):
            report = skin.check_run_skin(folder, skins, samples=(1, 2), width=4, height=4)
            self.assertEqual(report["totals"]["adjacent_history_proofs"], 1)
            skin.rigid.require_pathless(report)
        # One run's corruption fails that run's verification only (a palette
        # word flip keeps the grammar valid and breaks the full digest).
        rows_b = _base_skin_frames()[1]["draws"][0]
        bad = _pack([rows_b[:47] + (rows_b[47] ^ 1,) + rows_b[48:]])
        (vk / "world" / "f2" / "main.skin").write_bytes(bad)
        with self.assertRaisesRegex(ValueError, "levelskin_digest_mismatch"):
            skin.check_run_skin(vk, skins, samples=(1, 2), width=4, height=4)
        skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

    def test_pair_bytes_must_match_all_seven_files(self):
        r4, vk, skins = self._pair(_base_skin_frames())
        for name in skin.CAPTURE_NAMES:
            with self.subTest(name=name):
                r4f, vkf = r4 / "world" / "f1" / name, vk / "world" / "f1" / name
                data = bytearray(vkf.read_bytes())
                if data:
                    data[-1] = (data[-1] + 1) % 256
                else:
                    data += b"\x00"
                vkf.write_bytes(bytes(data))
                with self.assertRaisesRegex(
                        ValueError, f"play 1: {re.escape(name)} bytes differ"):
                    skin.check_skin_samples(r4, vk, skins, skins, samples=(1, 2), width=4, height=4)
                vkf.write_bytes(r4f.read_bytes())
        (vk / "world" / "f1" / "main.skin").unlink()
        with self.assertRaisesRegex(ValueError, "main.skin missing"):
            skin.check_skin_samples(r4, vk, skins, skins, samples=(1, 2), width=4, height=4)

    def test_hostile_and_namespaced_ids_reject(self):
        # A skin id whose ordinal is not a real draw rejects.
        frames = _base_skin_frames()
        frames[1]["ids"] = (skin.SKIN_ID_FLAG | 5,)
        r4, vk, skins = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "skin_id_ordinal_out_of_range"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

        # A skin id must never resolve past an empty skin stream.
        frames = [dict(play=1, dev=100, draws=[], ids=(skin.SKIN_ID_FLAG | 0,)),
                  dict(play=2, dev=101, draws=[], ids=())]
        r4, vk, skins = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "skin_id_ordinal_out_of_range"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

    def test_rigid_and_static_ids_are_not_skin(self):
        """0x80000000 rigid ids and plain static ids are a different
        namespace: they never satisfy the skin foreground coverage and never
        trip the skin ordinal gate."""
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
        rows_a = [_skin_draw(0, obj=7, world=w_a, palette=pal_a)]
        rows_b = [_skin_draw(0, obj=7, world=w_b, previous=w_a,
                             palette=pal_b, prev_palette=pal_a, history=1)]
        frames = [
            dict(play=1, dev=100, draws=rows_a,
                 ids=(0x80000000 | 0, 2)),
            dict(play=2, dev=101, draws=rows_b,
                 ids=(0x80000000 | 0,)),
        ]
        r4, vk, skins = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "no_skin_foreground_across_run"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

    def test_skin_pixels_require_opaque_alpha_and_solid_depth(self):
        r4, vk, skins = self._pair(_base_skin_frames())
        color = bytearray((r4 / "world" / "f2" / "main.color.raw").read_bytes())
        color[3] = 128  # alpha of the skin pixel
        for run in (r4, vk):
            (run / "world" / "f2" / "main.color.raw").write_bytes(bytes(color))
        with self.assertRaisesRegex(ValueError, "skin_alpha_not_255"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

        r4, vk, skins = self._pair(_base_skin_frames())
        depth = np.frombuffer((r4 / "world" / "f2" / "main.depth.raw").read_bytes(),
                              dtype="<f4").copy()
        depth[0] = 1.0  # skin pixel at background depth
        for run in (r4, vk):
            (run / "world" / "f2" / "main.depth.raw").write_bytes(depth.tobytes())
        with self.assertRaisesRegex(ValueError, "skin_depth_invalid"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

    def test_history_continuity_requires_world_and_palette_bits(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
        rows_a = [tuple(_skin_draw(0, obj=7, world=w_a, palette=pal_a))]
        good_b = tuple(_skin_draw(0, obj=7, world=w_b, previous=w_a,
                                  palette=pal_b, prev_palette=pal_a, history=1))
        # The proven reuse is counted when both previous world and previous
        # palette match the adjacent capture bit-for-bit.
        self.assertEqual(skin.check_skin_history_continuity(
            _entries((1, 100, rows_a), (2, 101, [good_b]))), 1)
        # Previous palette mismatch (world matches) is not a proof.
        bad_palette = tuple(_skin_draw(0, obj=7, world=w_b, previous=w_a,
                                       palette=pal_b, prev_palette=pal_a[:],
                                       history=1))
        bad_palette = bad_palette[:71] + (bad_palette[71] ^ 1,) + bad_palette[72:]
        with self.assertRaisesRegex(ValueError,
                                    "skin_history_without_adjacent_proof"):
            skin.check_skin_history_continuity(
                _entries((1, 100, rows_a), (2, 101, [bad_palette])))
        # Previous world mismatch is not a proof either.
        bad_world = tuple(_skin_draw(0, obj=7, world=w_b,
                                     previous=_matrix_bits(9.0),
                                     palette=pal_b, prev_palette=pal_a,
                                     history=1))
        with self.assertRaisesRegex(ValueError,
                                    "skin_history_without_adjacent_proof"):
            skin.check_skin_history_continuity(
                _entries((1, 100, rows_a), (2, 101, [bad_world])))
        # Non-adjacent captures never compare and never prove.
        self.assertEqual(skin.check_skin_history_continuity(
            _entries((1, 100, rows_a), (5, 105, [good_b]))), 0)

    def test_missing_coverage_rejects(self):
        w_a, w_b = _matrix_bits(1.0), _matrix_bits(2.0)
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)

        # No skin foreground pixels at all.
        frames = [
            dict(play=1, dev=100,
                 draws=[_skin_draw(0, obj=7, world=w_a, palette=pal_a)],
                 ids=(1, 0)),
            dict(play=2, dev=101,
                 draws=[_skin_draw(0, obj=7, world=w_b, previous=w_a,
                                   palette=pal_b, prev_palette=pal_a, history=1)],
                 ids=(1,)),
        ]
        r4, vk, skins = self._pair(frames)
        with self.assertRaisesRegex(ValueError, "no_skin_foreground_across_run"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

        # World-only motion is visible but no palette moves.
        frames = [
            dict(play=1, dev=100,
                 draws=[_skin_draw(0, obj=7, world=w_a, palette=pal_a)],
                 ids=(skin.SKIN_ID_FLAG | 0,)),
            dict(play=2, dev=101,
                 draws=[_skin_draw(0, obj=7, world=w_b, previous=w_a,
                                   palette=pal_a, prev_palette=pal_a, history=1)],
                 ids=(skin.SKIN_ID_FLAG | 0,)),
        ]
        r4, vk, skins = self._pair(frames)
        with self.assertRaisesRegex(
                ValueError, "no_visible_moving_skin_palette_across_run"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)

        # Moving palettes exist but no adjacent capture pair is provable.
        frames = [
            dict(play=1, dev=100,
                 draws=[_skin_draw(0, obj=7, world=w_a, palette=pal_a)],
                 ids=(skin.SKIN_ID_FLAG | 0,)),
            dict(play=2, dev=105,
                 draws=[_skin_draw(0, obj=7, world=w_b, previous=w_a,
                                   palette=pal_b, prev_palette=pal_a, history=1)],
                 ids=(skin.SKIN_ID_FLAG | 0,)),
        ]
        r4, vk, skins = self._pair(frames)
        with self.assertRaisesRegex(
                ValueError, "no_adjacent_skin_history_proof_across_run"):
            skin.check_run_skin(r4, skins, samples=(1, 2), width=4, height=4)


# ---------------------------------------------------------------------------
# Actor lifecycle (supplemental stock cordon-actor.imr route).
# ---------------------------------------------------------------------------

def _actor_events(*rows):
    """(lineno, dev, op, object, lifetime) tuples for parse/lifecycle tests.
    Line numbers are spaced by 10 so an unload line can sit between them."""
    return [(i * 10,) + row for i, row in enumerate(rows)]


def _actor_target_frames(dev_first=100, plays=6):
    return [{"dev": dev_first + i} for i in range(plays)]


def _actor_target_pair(root, target=34022, lifetime=77, gen=1):
    """Sampled captures for plays 0..5 at devs 100..105 with the target
    registered from dev 102 (add) to dev 104 (remove): boundary/inside
    samples carry target draws, before/after carry none, and the strictly
    inside sample (play 3, dev 103) has a visible moving multibone target
    draw."""
    pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
    world = {p: _matrix_bits(float(p)) for p in range(6)}
    draws = {}
    ids = {}
    rigid = {}
    draws[0] = []
    draws[1] = []
    draws[2] = [_skin_draw(0, obj=target, lifetime=lifetime, world=world[2],
                           palette=pal_a, bone_count=2, generation=gen)]
    draws[3] = [_skin_draw(0, obj=target, lifetime=lifetime, world=world[3],
                           previous=world[2], palette=pal_b,
                           prev_palette=pal_a, history=1, bone_count=2,
                           generation=gen)]
    draws[4] = [_skin_draw(0, obj=target, lifetime=lifetime, world=world[4],
                           previous=world[3], palette=pal_b,
                           prev_palette=pal_b, history=1, bone_count=2,
                           generation=gen)]
    draws[5] = []
    ids[0] = (1,)
    ids[1] = (1,)
    ids[2] = (skin.SKIN_ID_FLAG | 0,)
    ids[3] = (skin.SKIN_ID_FLAG | 0,)
    ids[4] = (skin.SKIN_ID_FLAG | 0,)
    ids[5] = (1,)
    # An attachment/rigid draw on the same owner, present at one sample.
    rigid[3] = [(0, target, lifetime, 0x1111, 0, 1, 2, 0x2222, 0x3333, 0, 3, 3, 0, gen)
                + tuple(_matrix_bits(1.0)) + tuple(_matrix_bits(1.0))]
    frames = []
    for play in range(6):
        frames.append(dict(play=play, dev=100 + play, draws=draws[play],
                           ids=ids[play], rigid=rigid.get(play, ())))
    return frames


def _rigid_draw(idx, *, obj=34022, lifetime=77, model=0x1111, child=1, bone=2,
                generation=1, world=None):
    """One synthetic 46-word main.rigid row (level_rigid.h grammar):
    ordinal, object, lifetime, modelLo, modelHi, child, bone, meshLo, meshHi,
    first, count, vertices, history, generation, world[16], previous[16].
    history=0 keeps previous bitwise identical to world."""
    world = _matrix_bits(1.0) if world is None else list(world)
    return (idx, obj, lifetime, model & UINT32_MAX, model >> 32, child, bone,
            0x2222, 0x3333, 0, 3, 3, 0, generation) \
        + tuple(world) + tuple(world)


class TestActorRoutesAndLifecycle(unittest.TestCase):
    ROUTE_COLUMNS = [
        "route_idx", "replay_frame", "play_frame", "flash", "marker", "events",
        "dev_frame", "level", "sector", "state",
        "actor_x", "actor_y", "actor_z", "actor_dir_x", "actor_dir_y",
        "actor_dir_z",
        "ray_fwd", "ray_right", "ray_back", "ray_left", "ray_up", "ray_down",
    ]

    def _write_route(self, path, *, dev_gap=None, play_gap=None, level="l01_escape"):
        rows = []
        dev = 0
        for i in range(skin.ACTOR_FLASH_FRAMES):
            rows.append([i, i, -1, 1, "", "", dev, level, 15, 0,
                         0, 0, 0, 1, 0, 0, "", "", "", "", "", ""])
            dev += 1
        for play in range(skin.ACTOR_FRAME_COUNT):
            if dev_gap is not None and play == dev_gap:
                dev += 5
            frame = play if play_gap is None or play < play_gap else play + 3
            rows.append([10 + play, 10 + play, frame, 0, "", "", dev, level, 15, 3,
                         0, 0, 0, 1, 0, 0, 1, "", "", "", "", ""])
            dev += 1
        with path.open("w", encoding="utf-8", newline="") as handle:
            writer = csv.writer(handle)
            writer.writerow(self.ROUTE_COLUMNS)
            writer.writerows(rows)

    def _route_pair(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        r4, vk = root / "r4", root / "vk"
        r4.mkdir()
        vk.mkdir()
        self._write_route(r4 / "run.route.csv")
        self._write_route(vk / "run.route.csv")
        return r4, vk

    def test_actor_route_positive(self):
        r4, vk = self._route_pair()
        report = skin.check_actor_routes(r4, vk)
        self.assertEqual(report["play_frames"], 2471)
        self.assertEqual(report["route_pair"], "byte-identical")
        self.assertTrue(report["r4"]["ok"])
        skin.rigid.require_pathless(report)

    def test_actor_route_rejects_drift_and_gaps(self):
        r4, vk = self._route_pair()
        (vk / "run.route.csv").write_bytes((vk / "run.route.csv").read_bytes() + b"\n")
        with self.assertRaisesRegex(ValueError, "actor route structure failed"):
            skin.check_actor_routes(r4, vk)

        r4, vk = self._route_pair()
        self._write_route(vk / "run.route.csv", dev_gap=100)
        with self.assertRaisesRegex(ValueError, "actor route structure failed"):
            skin.check_actor_routes(r4, vk)

        r4, vk = self._route_pair()
        self._write_route(vk / "run.route.csv", play_gap=50)
        with self.assertRaisesRegex(ValueError, "actor route structure failed"):
            skin.check_actor_routes(r4, vk)

    def test_actor_rows_strict_parsing(self):
        events, unloads = skin.parse_actor_rows(
            "[12.12.2026 10:00:00.000] [1] LEVELACTOR 102 add 34022 77\n"
            "LEVELACTOR 104 remove 34022 77\n"
            "LEVELLIFE unload 5\n", "r4")
        self.assertEqual([e[1:] for e in events],
                         [(102, "add", 34022, 77), (104, "remove", 34022, 77)])
        self.assertEqual(unloads, [2])
        for bad in ("LEVELACTOR 102 add 34022\n",
                    "LEVELACTOR 102 add 34022 77 extra\n",
                    "LEVELACTOR 0102 add 34022 77\n",
                    "LEVELACTOR 102 swap 34022 77\n",
                    "LEVELACTOR 102 add 34022 -1\n",
                    "LEVELACTORX 102 add 34022 77\n"):
            with self.subTest(bad=bad):
                with self.assertRaises(ValueError):
                    skin.parse_actor_rows(bad, "r4")

    def test_actor_rows_detect_unload_boundary_forms(self):
        """All four actual engine unload boundary rows are detected, with
        variable counts and behind a genuine timestamp prefix."""
        events, unloads = skin.parse_actor_rows(
            "LEVELACTOR 102 add 34022 77\n"
            "LEVELLIFE unload 5\n"
            "LEVELLIFE unload gen=1 buffers=0\n"
            "LEVELTEX unload 403\n"
            "LEVELTEX unload 7\n"
            "[12.12.2026 10:00:00.000] [1] R5VK world unloaded generation=1\n"
            "R5VK level_Unload frame=2960\n"
            "LEVELACTOR 104 remove 34022 77\n", "r4")
        self.assertEqual([e[1:] for e in events],
                         [(102, "add", 34022, 77), (104, "remove", 34022, 77)])
        self.assertEqual(unloads, [1, 2, 3, 4, 5, 6])

    def test_actor_rows_ignore_non_boundary_rows(self):
        """Other LEVELTEX / R5VK rows are neither unload boundaries nor
        failures."""
        events, unloads = skin.parse_actor_rows(
            "LEVELTEX begin native=1 shaders=5 textures=5 aniso=16 bias=-0.5\n"
            "LEVELTEX image 0 tex_0 BC1 64 64 4 1024 0123456789abcdef -\n"
            "LEVELTEX ready 5 16 4096\n"
            "R5VK world staged generation=2\n"
            "R5VK frame 12 begin\n", "r4")
        self.assertEqual(events, [])
        self.assertEqual(unloads, [])

    def test_actor_rows_reject_malformed_unload_boundaries(self):
        """A near-miss of an unload boundary head fails closed instead of
        being ignored: a missed boundary could hide a level unload between
        the registration events."""
        for bad in ("LEVELTEX unload\n",
                    "LEVELTEX unload x\n",
                    "LEVELTEX unload 0403\n",
                    "LEVELTEX unload 403 5\n",
                    "LEVELTEX unloadx 403\n",
                    "R5VK world unloaded\n",
                    "R5VK world unloaded generation=\n",
                    "R5VK world unloaded generation=x\n",
                    "R5VK world unloaded generation=01\n",
                    "R5VK level_Unload\n",
                    "R5VK level_Unload frame=\n",
                    "R5VK level_Unload frame=1x\n"):
            with self.subTest(bad=bad):
                with self.assertRaises(ValueError):
                    skin.parse_actor_rows(bad, "r4")

    def test_actor_pair_events_must_agree(self):
        a = _actor_events((102, "add", 34022, 77), (104, "remove", 34022, 77))
        b = _actor_events((102, "add", 34022, 77), (105, "remove", 34022, 77))
        with self.assertRaisesRegex(ValueError, "LEVELACTOR rows differ"):
            skin.compare_actor_events(a, b)
        skin.compare_actor_events(a, list(a))

    def _lifecycle(self, root, *, events=None, unloads=(), frames=None,
                   samples=(0, 1, 2, 3, 4, 5), target=34022, lifetime=77):
        frames = frames if frames is not None else _actor_target_pair_frames()
        skin_frames = _actor_target_pair(root, target=target, lifetime=lifetime)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        events = events if events is not None else _actor_events(
            (102, "add", target, lifetime), (104, "remove", target, lifetime))
        return skin.check_actor_target(
            root / "r4", frames, samples, skins, events, list(unloads),
            target, "r4", width=4, height=4)

    def test_actor_lifecycle_positive(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        report = self._lifecycle(root)
        self.assertEqual(report["add_frame"], 102)
        self.assertEqual(report["remove_frame"], 104)
        self.assertEqual(report["lifetime"], 77)
        self.assertEqual(report["generation"], 1)
        self.assertEqual(report["first_appearance"], {"play": 2, "dev": 102})
        self.assertEqual(report["last_appearance"], {"play": 4, "dev": 104})
        self.assertGreater(report["total_target_pixels"], 0)
        self.assertGreater(report["total_target_palette_motion_draws"], 0)
        self.assertEqual(report["rigid_same_owner_draws"], 1)
        classes = [s["class"] for s in report["samples"]]
        self.assertEqual(classes, ["before", "before", "boundary",
                                   "inside", "boundary", "after"])
        inside = report["samples"][3]
        self.assertEqual(inside["target_draws"], 1)
        self.assertGreater(inside["target_pixels"], 0)
        self.assertEqual(inside["target_palette_motion_draws"], 1)
        self.assertEqual(inside["rigid_same_owner_draws"], 1)
        skin.rigid.require_pathless(report)

    def test_actor_lifecycle_event_failures(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77
        cases = {
            "missing remove": dict(events=_actor_events(
                (102, "add", target, lifetime))),
            "double add": dict(events=_actor_events(
                (101, "add", target, lifetime),
                (102, "add", target, lifetime),
                (104, "remove", target, lifetime))),
            "remove before add": dict(events=_actor_events(
                (100, "remove", target, lifetime),
                (102, "add", target, lifetime))),
            "lifetime mismatch": dict(events=_actor_events(
                (102, "add", target, lifetime),
                (104, "remove", target, lifetime + 1))),
            "unload between": dict(events=_actor_events(
                (102, "add", target, lifetime),
                (104, "remove", target, lifetime)), unloads=(1,)),
            "unbracketed add": dict(events=_actor_events(
                (100, "add", target, lifetime),
                (104, "remove", target, lifetime))),
        }
        patterns = {
            "missing remove": "actor_event_count",
            "double add": "actor_event_count",
            "remove before add": "actor_remove_before_add",
            "lifetime mismatch": "actor_lifetime_mismatch",
            "unload between": "actor_unload_between_events",
            "unbracketed add": "actor_not_bracketed_by_views",
        }
        for name, kwargs in cases.items():
            with self.subTest(case=name):
                with self.assertRaisesRegex(ValueError, patterns[name]):
                    self._lifecycle(root, **kwargs)

    def test_actor_lifecycle_sample_class_gates(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        with self.assertRaisesRegex(ValueError, "actor_no_sample_before"):
            self._lifecycle(root, samples=(2, 3, 4, 5))
        with self.assertRaisesRegex(ValueError, "actor_no_sample_after"):
            self._lifecycle(root, samples=(0, 1, 2, 3, 4))
        with self.assertRaisesRegex(ValueError, "actor_no_sample_inside"):
            self._lifecycle(root, samples=(0, 1, 2, 4, 5))

    def test_actor_lifecycle_draw_and_motion_witnesses(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77
        # Target draws only on boundary samples: no strictly inside draw.
        frames = _actor_target_pair_frames()
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["draws"] = []
        skin_frames[3]["ids"] = (1,)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        events = _actor_events((102, "add", target, lifetime),
                               (104, "remove", target, lifetime))
        with self.assertRaisesRegex(ValueError, "actor_no_inside_target_draw"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4", width=4, height=4)

        # The strictly inside draw is multibone but invisible.
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["ids"] = (1,)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError, "actor_no_strict_interior_witness"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4", width=4, height=4)

        # The strictly inside draw is visible and multibone but its palette
        # never moves (world-only motion): no visible joint motion.
        skin_frames = _actor_target_pair(root)
        pal_a = _palette_bits(2, 0.0)
        skin_frames[3]["draws"] = [_skin_draw(
            0, obj=target, lifetime=lifetime, world=_matrix_bits(3.0),
            previous=_matrix_bits(2.0), palette=pal_a, prev_palette=pal_a,
            history=1, bone_count=2)]
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError, "actor_no_visible_joint_motion"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4", width=4, height=4)

    def test_actor_lifecycle_pre_post_absence_and_identity(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77
        frames = _actor_target_pair_frames()
        # A target draw before the registration interval fails.
        skin_frames = _actor_target_pair(root)
        skin_frames[0]["draws"] = [_skin_draw(0, obj=target, lifetime=lifetime)]
        skin_frames[0]["ids"] = (skin.SKIN_ID_FLAG | 0,)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        events = _actor_events((102, "add", target, lifetime),
                               (104, "remove", target, lifetime))
        with self.assertRaisesRegex(ValueError,
                                    "actor_target_draw_outside_interval"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4", width=4, height=4)

        # A target draw after removal fails the same way.
        skin_frames = _actor_target_pair(root)
        skin_frames[5]["draws"] = [_skin_draw(0, obj=target, lifetime=lifetime)]
        skin_frames[5]["ids"] = (skin.SKIN_ID_FLAG | 0,)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError,
                                    "actor_target_draw_outside_interval"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4", width=4, height=4)

        # Every target draw must carry the actor lifetime.
        skin_frames = _actor_target_pair(root, lifetime=lifetime)
        skin_frames[3]["draws"] = [_skin_draw(
            0, obj=target, lifetime=lifetime + 1,
            world=_matrix_bits(3.0), previous=_matrix_bits(2.0),
            palette=_palette_bits(2, 10.0), prev_palette=_palette_bits(2, 0.0),
            history=1, bone_count=2)]
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError,
                                    "actor_target_lifetime_mismatch"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4", width=4, height=4)

    def test_actor_lifecycle_generation_change_inside_interval(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77
        frames = _actor_target_pair_frames()
        skin_frames = _actor_target_pair(root)
        # Regenerate the strictly inside capture at a new level generation.
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
        skin_frames[3]["draws"] = [_skin_draw(
            0, obj=target, lifetime=lifetime, world=_matrix_bits(3.0),
            previous=_matrix_bits(2.0), palette=pal_b, prev_palette=pal_a,
            history=1, bone_count=2, generation=2)]
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        events = _actor_events((102, "add", target, lifetime),
                               (104, "remove", target, lifetime))
        with self.assertRaisesRegex(
                ValueError, "actor_generation_change_inside_interval"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4", width=4, height=4)

    def test_actor_lifecycle_unload_boundaries_between_events_reject(self):
        """Each actual unload boundary form splits the registration interval
        and rejects."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        for boundary in ("LEVELLIFE unload 5",
                         "LEVELTEX unload 403",
                         "R5VK world unloaded generation=1",
                         "R5VK level_Unload frame=2960"):
            with self.subTest(boundary=boundary):
                events, unloads = skin.parse_actor_rows(
                    "LEVELACTOR 102 add 34022 77\n"
                    f"{boundary}\n"
                    "LEVELACTOR 104 remove 34022 77\n", "r4")
                self.assertEqual(unloads, [1])
                with self.assertRaisesRegex(ValueError,
                                            "actor_unload_between_events"):
                    self._lifecycle(root, events=events, unloads=unloads)

    def test_actor_lifecycle_unload_boundaries_outside_interval_pass(self):
        """Unload boundaries before the add line or after the remove line do
        not split the registration."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        events, unloads = skin.parse_actor_rows(
            "LEVELTEX unload 403\n"
            "LEVELACTOR 102 add 34022 77\n"
            "LEVELACTOR 104 remove 34022 77\n"
            "R5VK level_Unload frame=2960\n"
            "R5VK world unloaded generation=1\n", "r4")
        self.assertEqual(unloads, [0, 3, 4])
        report = self._lifecycle(root, events=events, unloads=unloads)
        self.assertEqual((report["add_frame"], report["remove_frame"]),
                         (102, 104))

    def test_actor_lifecycle_registration_order_gates(self):
        """Registration is proven in physical order: dev_a < dev_r strictly,
        the add line physically before the remove line (independent of device
        order), and a positive lifetime."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77

        # dev_a < dev_r is strict: a same-frame add/remove pair is not a
        # registration.
        events = _actor_events((102, "add", target, lifetime),
                               (102, "remove", target, lifetime))
        with self.assertRaisesRegex(ValueError, "actor_remove_before_add"):
            self._lifecycle(root, events=events)

        # Split between the orderings: the remove line logged before the add
        # line rejects even when the device frames are correctly ordered.
        events = _actor_events((104, "remove", target, lifetime),
                               (102, "add", target, lifetime))
        with self.assertRaisesRegex(ValueError,
                                    "actor_add_line_not_before_remove"):
            self._lifecycle(root, events=events)

        # The registration lifetime must be positive.
        events = _actor_events((102, "add", target, 0),
                               (104, "remove", target, 0))
        with self.assertRaisesRegex(ValueError, "actor_nonpositive_lifetime"):
            self._lifecycle(root, events=events)

        # Positive: strict physical and device order with a positive lifetime
        # verifies.
        events = _actor_events((102, "add", target, lifetime),
                               (104, "remove", target, lifetime))
        report = self._lifecycle(root, events=events)
        self.assertEqual((report["add_frame"], report["remove_frame"]),
                         (102, 104))

    def test_actor_lifecycle_rigid_attachment_identity_gates(self):
        """Same-owner rigid attachments must be absent outside registration
        just as the skin target rows and must match the registration
        lifetime and the sampled skin level generation."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77
        frames = _actor_target_pair_frames()
        events = _actor_events((102, "add", target, lifetime),
                               (104, "remove", target, lifetime))

        # Positive: a second matching attachment (distinct draw key) verifies.
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["rigid"] = (
            _rigid_draw(0, obj=target, lifetime=lifetime, generation=1),
            _rigid_draw(1, obj=target, lifetime=lifetime, child=2,
                        generation=1),
        )
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        report = skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                         skins, events, [], target, "r4",
                                         width=4, height=4)
        self.assertEqual(report["rigid_same_owner_draws"], 2)
        self.assertEqual(report["samples"][3]["rigid_same_owner_draws"], 2)

        # An attachment outside registration fails just like a skin draw.
        for play in (0, 5):
            with self.subTest(play=play):
                skin_frames = _actor_target_pair(root)
                skin_frames[play]["rigid"] = (
                    _rigid_draw(0, obj=target, lifetime=lifetime,
                                generation=1),
                )
                _, _, skins = _build_skin_pair_frames(root, skin_frames)
                with self.assertRaisesRegex(
                        ValueError, "actor_rigid_draw_outside_interval"):
                    skin.check_actor_target(root / "r4", frames,
                                            (0, 1, 2, 3, 4, 5), skins, events,
                                            [], target, "r4", width=4, height=4)

        # The attachment must carry the registration lifetime.
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["rigid"] = (
            _rigid_draw(0, obj=target, lifetime=lifetime + 1, generation=1),
        )
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError,
                                    "actor_rigid_lifetime_mismatch"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4",
                                    width=4, height=4)

        # The attachment must match the sampled skin level generation (the
        # skin receipts sample generation 1 here).
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["rigid"] = (
            _rigid_draw(0, obj=target, lifetime=lifetime, generation=2),
        )
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError,
                                    "actor_rigid_generation_mismatch"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4",
                                    width=4, height=4)

    def test_actor_lifecycle_rigid_split_from_skin_generation(self):
        """Split-evidence control: a same-owner attachment sampled on a
        capture with no skin rows is still checked against the skin level
        generation sampled inside the interval - a different generation must
        not pass."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77
        frames = [{"dev": 100 + i} for i in range(7)]
        events = _actor_events((102, "add", target, lifetime),
                               (105, "remove", target, lifetime))
        skin_frames = _actor_target_pair(root)
        # Registration dev 102..105: play 4 (dev 104) is strictly inside and
        # carries only the attachment; play 6 (dev 106) is the after sample.
        skin_frames[4]["draws"] = []
        skin_frames[4]["ids"] = (1,)
        skin_frames[4]["rigid"] = (
            _rigid_draw(0, obj=target, lifetime=lifetime, generation=2),
        )
        skin_frames.append(dict(play=6, dev=106, draws=[], ids=(1,), rigid=()))
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError,
                                    "actor_rigid_generation_mismatch"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5, 6),
                                    skins, events, [], target, "r4",
                                    width=4, height=4)

        # The same split with the attachment on the sampled skin generation
        # verifies.
        skin_frames[4]["rigid"] = (
            _rigid_draw(0, obj=target, lifetime=lifetime, generation=1),
        )
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        report = skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5, 6),
                                         skins, events, [], target, "r4",
                                         width=4, height=4)
        self.assertEqual(report["rigid_same_owner_draws"], 2)

    def test_actor_lifecycle_same_row_visible_motion_witness(self):
        """Visible multibone palette motion must hold on one and the same
        target row (boneCount > 1, skin_draw_moved and actual id pixels of
        that row)."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        target, lifetime = 34022, 77
        frames = _actor_target_pair_frames()
        events = _actor_events((102, "add", target, lifetime),
                               (104, "remove", target, lifetime))
        pal_a, pal_b = _palette_bits(2, 0.0), _palette_bits(2, 10.0)
        pal_c = _palette_bits(2, 3.0)
        single_a, single_b = _palette_bits(1, 5.0), _palette_bits(1, 15.0)

        # Positive: the moving multibone draw is visible on its own row; an
        # occluded moving single-bone draw neither creates nor breaks the
        # witness.
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["draws"] = [
            _skin_draw(0, obj=target, lifetime=lifetime,
                       world=_matrix_bits(3.0), previous=_matrix_bits(2.0),
                       palette=pal_b, prev_palette=pal_a, history=1,
                       bone_count=2, child=1),
            _skin_draw(1, obj=target, lifetime=lifetime,
                       world=_matrix_bits(3.5), previous=_matrix_bits(2.5),
                       palette=single_b, prev_palette=single_a, history=1,
                       bone_count=1, child=2),
        ]
        skin_frames[3]["ids"] = (skin.SKIN_ID_FLAG | 0,)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        report = skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                         skins, events, [], target, "r4",
                                         width=4, height=4)
        self.assertEqual(
            report["samples"][3]["target_visible_moved_multi_draws"], 1)
        self.assertEqual(report["total_visible_moved_multi_draws"], 1)

        # Split-evidence negative: an occluded moving multibone draw, a
        # visible moving single-bone draw and a visible stationary multibone
        # draw carry the witness evidence on three different rows - no single
        # row is multibone, palette-moving and visible.
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["draws"] = [
            _skin_draw(0, obj=target, lifetime=lifetime,
                       world=_matrix_bits(3.0), previous=_matrix_bits(2.0),
                       palette=pal_b, prev_palette=pal_a, history=1,
                       bone_count=2, child=1),
            _skin_draw(1, obj=target, lifetime=lifetime,
                       world=_matrix_bits(3.5), previous=_matrix_bits(2.5),
                       palette=single_b, prev_palette=single_a, history=1,
                       bone_count=1, child=2),
            _skin_draw(2, obj=target, lifetime=lifetime,
                       world=_matrix_bits(4.0), previous=_matrix_bits(3.0),
                       palette=pal_c, prev_palette=pal_c, history=1,
                       bone_count=2, child=3),
        ]
        skin_frames[3]["ids"] = (skin.SKIN_ID_FLAG | 1, skin.SKIN_ID_FLAG | 2)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError,
                                    "actor_no_visible_joint_motion"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4",
                                    width=4, height=4)

        # An occluded moving multibone draw cannot borrow the pixels of a
        # visible stationary multibone draw.
        skin_frames = _actor_target_pair(root)
        skin_frames[3]["draws"] = [
            _skin_draw(0, obj=target, lifetime=lifetime,
                       world=_matrix_bits(3.0), previous=_matrix_bits(2.0),
                       palette=pal_b, prev_palette=pal_a, history=1,
                       bone_count=2, child=1),
            _skin_draw(1, obj=target, lifetime=lifetime,
                       world=_matrix_bits(4.0), previous=_matrix_bits(3.0),
                       palette=pal_c, prev_palette=pal_c, history=1,
                       bone_count=2, child=2),
        ]
        skin_frames[3]["ids"] = (skin.SKIN_ID_FLAG | 1,)
        _, _, skins = _build_skin_pair_frames(root, skin_frames)
        with self.assertRaisesRegex(ValueError,
                                    "actor_no_visible_joint_motion"):
            skin.check_actor_target(root / "r4", frames, (0, 1, 2, 3, 4, 5),
                                    skins, events, [], target, "r4",
                                    width=4, height=4)


def _actor_target_pair_frames(dev_first=100, plays=6):
    return [{"dev": dev_first + i} for i in range(plays)]


def _build_skin_pair_frames(root, frames, width=4, height=4):
    """(r4, vk, skins) for prebuilt frame dicts, writing only the r4 side
    (lifecycle checks read one run at a time)."""
    n_frames = max(f["play"] for f in frames) + 1
    empty = dict(dev=0, selected=0, history=0,
                 digest=skin.EMPTY_FNV64, key_digest=skin.EMPTY_FNV64)
    skins = [dict(empty) for _ in range(n_frames)]
    for f in frames:
        skins[f["play"]] = _skin_marker(f["dev"], f["draws"])
        _write_skin_capture(root / "r4" / "world" / f"f{f['play']}",
                            f["draws"], f.get("ids", ()),
                            rigid_rows=f.get("rigid", ()),
                            width=width, height=height)
    return (root / "r4", root / "vk", skins)


class TestPathlessAndCli(unittest.TestCase):
    def test_require_pathless_accepts_and_rejects(self):
        check = skin.rigid.require_pathless
        check({"ok": True, "sha256": {"main.skin": "0" * 16},
               "vals": [1, 2.5, None, "cbf29ce484222325"]})
        for bad in ({"detail": "world/f1"}, {"detail": "C:"}, ["a/b"],
                    {"nested": {"x": ["y\\z"]}}):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "report path string"):
                    check(bad)

    def test_scrub_paths_leaves_no_separators(self):
        out = skin.rigid.scrub_paths("failed at D:/runs/r4/world/f1 in x",
                                     "D:/runs/r4", "D:/runs/vk")
        self.assertIsNone(re.search(r"[\\/]", out))
        self.assertIn("@PATH@", out)

    def test_cli_returns_rc1_with_pathless_json_on_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            raw, r4, vk = root / "raw", root / "r4", root / "vk"
            for p in (raw, r4, vk):
                p.mkdir()
            for extra in ([], ["--actor"]):
                with self.subTest(extra=extra):
                    out, err = io.StringIO(), io.StringIO()
                    with contextlib.redirect_stdout(out), \
                            contextlib.redirect_stderr(err):
                        rc = skin.main([str(raw), str(r4), str(vk)] + extra)
                    self.assertEqual(rc, 1)
                    payload = json.loads(out.getvalue())
                    self.assertIs(payload["ok"], False)
                    self.assertIn("error", payload)
                    skin.rigid.require_pathless(payload)
                    self.assertTrue(err.getvalue().startswith("FAIL:"))

    def test_cli_usage_error_is_rc2(self):
        with self.assertRaises(SystemExit) as ctx:
            with contextlib.redirect_stderr(io.StringIO()):
                skin.main([])
        self.assertEqual(ctx.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
