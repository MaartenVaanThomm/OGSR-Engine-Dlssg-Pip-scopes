"""Verify N6.2 skin Cordon pairs (R4 vs Vulkan), strict main view.

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code), December 2026. CPU only.

Extends the N6.1 rigid Cordon chain (check_rigid_cordon.py) without changing
it: every N6.1 gate is retained - level_walk route validation with the exact
N4 play 1769 doorway widths, the N3 live CORDONLIVE stream (2551 plays, 10
flash frames, 2561 completed), LEVELTREE / LEVELSKY / CORDONVP / LEVELMAT
agreement, the sampled static/foliage/sky capture checks (15 samples plus
play 251), the occlusion visibility turnover for visuals 2064/2060, and the
complete N6.1 rigid marker/receipt/id/history chain with the matched opaque
control LEVELOPAQUE / LEVELRIGIDISSUE subset rules - and adds the N6 M2
skinned draw stream on top of the valid -level_rigid pairing.

Prior credits, preserved: N5 wall-push chain by Gemini 4 Hydrogen Medium
(check_walk_cordon.py); N4.2 surface and N4.3 foliage receipts by Mistral
Large 4 (mistral-large-4-0); N4.4 atmosphere by Mistral Large 4; N3 live
chain by GPT-6.3 Astra (Codex); the N6.1 rigid checker and receipt grammar
reading by MiMo-V2.6-Pro (level_rigid.h author MiMo-V2.6-Pro, rigid mode of
level_live.py by Mistral Large 4). The N6 M2 skin contract is
ogsr_engine/Include/level_skin.h at 070a99a90 (author MiMo-V2.6-Pro); the
frozen stock skin grammar and rules were read from
tools/renderer_research/level_live/level_live.py --skin at 070a99a90 and
tools/renderer_research/level_actor/level_actor.py at 070a99a90 (author
Mistral Large 4, fixture by GPT-6.3 Astra (Codex)); the LEVELACTOR
registration lifecycle and NPCs 34022/8417 follow the N6 M2 supplemental
design recorded in docs/renderer/N6_GAMEPLAY.md and the stock level_actor
README at 070a99a90 (author GPT-6.3 Astra (Codex)). This N6.2 checker is by
MiMo-V2.6-Pro.

N6.2 skin checks against the frozen portable contract (level_skin.h at
070a99a90), fail closed (ValueError) with no silent threshold:

- Both game.log files carry exactly one canonical
  LEVELSKIN <dev> main <selected> <history> <digest16> <keyDigest16> row per
  CORDONLIVE record (2551 wall plays / 2471 actor plays), in device order,
  main view only, in both logs. The selected count equals the same frame's
  LEVELRIGID multi count, is bounded by the 4096 dynamic limit, history is
  bounded by selected, and a zero selected count requires the empty FNV-1a64
  digest cbf29ce484222325 for both digests. The LEVELSKIN rows of the two
  logs agree exactly (every field) for every frame, in order. Malformed,
  duplicate, missing or reordered rows, leading-zero counts, uppercase
  digests and trailing suffixes reject; explicit "LEVELSKIN error" /
  "LEVELSKINISSUE error" lines and any "LEVELIVE error" producer failure
  line reject.
- The R4 folder is the matched opaque control (-r4_rigid_control): a complete
  ordered LEVELSKINISSUE <dev> main <count> <keyDigest16> stream (one row per
  CORDONLIVE record) in addition to its LEVELOPAQUE control=1 marker and the
  rigid ISSUE stream. The Vulkan route log carries no LEVELSKINISSUE row.
  LEVELSKINISSUE counts what R4 really issued (the multi-bone selection as
  submitted) - a verified subset of the selection in actual issue order:
  per frame count <= selected, count zero iff the hash is the empty FNV, and
  a nonzero aggregate issued count over the run. The hash covers the issued
  rows as R4 issued them and is NEVER compared with the LEVELSKIN keyDigest,
  never with the sampled receipts and never across launches (issue order is
  launch-dependent, and the issue-order hash input is not the selection
  order). This is the N6.1 LEVELRIGIDISSUE rule applied to skin; the stock
  DX12 level_live --skin contract instead requires the control ISSUE row to
  equal its LEVELSKIN row field-for-field, which cannot hold for a subset
  observer and is deliberately not applied here.
- Each sampled capture carries seven files: main.issued, main.trees,
  main.rigid, main.skin and the three planes (main.id.raw, main.color.raw,
  main.depth.raw); all seven are byte-exact across the pair.
- main.skin is the raw level_skin.h receipt: little-endian uint32 words with
  no header, variable length per draw - ordinal, object, lifetime, modelLo,
  modelHi, child, meshLo, meshHi, first, count, vertices, influences,
  boneCount, history (0/1), generation (15), world[16], previous[16] float
  bits (47), then the current palette (boneCount*12 words of 3 float4 bone
  rows) and the previous palette (boneCount*12). Parsed fail closed with the
  read bounded before any unpack to min(256 MiB, selected * (47+128*24) * 4)
  bytes: at most 4096 draws, dense ordinals 0..selected-1, object/child <
  65535, lifetime > 0, model nonzero, 0 < vertices <= 65536, count > 0 and a
  multiple of 3, first+count in the uint32 domain, influences 1..4,
  boneCount 1..128 (129 rejects), history 0/1, one uniform nonzero
  generation per capture, finite world/previous matrices and finite palette
  floats, affine row-major [3,7,11,15] = 0,0,0,1 on both matrices,
  history=0 keeping previous bitwise identical to world and the previous
  palette bitwise identical to the current palette, and no duplicate
  (object,lifetime,model,child) per view. The recomputed FNV-1a64 over all
  receipt words equals the LEVELSKIN digest16, the history count equals the
  LEVELSKIN history field, and the recomputed FNV-1a64 over the ordered
  per-draw key projection (ordinal, object, lifetime, modelLo, modelHi,
  child, first, count, vertices, influences, boneCount (11), world[16],
  current palette boneCount*12 - one FNV stream continued across ordered
  rows) equals the LEVELSKIN keyDigest16. Every run's sampled captures are
  verified against that run's own rows.
- Skin id pixels (0xc0000000 | ordinal) form a namespace above the rigid
  high bit and are distinguished from the 0x80000000 rigid ids and the
  static visual ids: the ordinal must resolve to a real skin draw of the
  same frame (< selected), skin pixels are foreground (opaque alpha 255,
  solid finite depth) and are excluded from the static receipt lookups and
  the rigid ordinal decode (check_rigid_cordon skin= mode). Hostile ids
  reject.
- History continuity is proven only where possible: between adjacent sampled
  captures (dev_b == dev_a + 1) with no unknown intermediate views, per draw
  key (generation, object, lifetime, model, child, boneCount, mesh). A
  persistent key must carry history=1 and reuse the previous capture's world
  as its previous matrix and the previous capture's palette as its previous
  palette, both bit-for-bit ("consecutive sampled world+palette bits"); a new
  key must not claim history; the generation may not regress.
- Run coverage is nonzero and real per run: at least one skin foreground
  pixel, at least one actually visible moving palette (history=1 with a
  numeric float32 palette change - world-only motion and signed-zero bit
  flips are not palette motion - and at least one 0xc0000000 pixel of that
  draw in its capture), and at least one proven adjacent-frame history
  reuse. Motion counts, true adjacent history proofs and the first/last
  sampled appearances are reported.

Actor mode (--actor, supplemental stock cordon-actor.imr route, switch
distance 30, paired, 2471 plays + 10 flash, 16 samples 80,250,251,972,973,
974,975,1020,1342,1400,1500,1950,2142,2143,2144,2420) replaces the wall
route pins, the occlusion turnover and the sector pins with: continuous
plays and device rows (generic route structure checks 1-6 of level_walk,
play frames 0..2470 in order, dev_frame +1 per row with no cut events), an
exact route CSV pair (byte-identical), and the LEVELACTOR lifecycle rows on
both runs for NPCs 34022 and 8417. The Vulkan logs carry no LEVELIVE view
rows; the active main views used for bracketing and sample classification
are derived from the CORDONLIVE rows (play -> dev) instead. Per target per
run: exactly one "LEVELACTOR <dev> add <object> <lifetime>" and one
"LEVELACTOR <dev> remove <object> <lifetime>" with the add line physically
before the remove line, strictly increasing device frames (dev_a < dev_r) and
a positive matching lifetime, no unload boundary line between them (LEVELLIFE
unload, "LEVELTEX unload <count>" with a variable count, "R5VK world unloaded
generation=<n>" and "R5VK level_Unload frame=<n>"), the interval strictly
bracketed by earlier and later active main views, no generation change across
the sampled captures inside the interval, sampled captures before/inside/after
the interval with before and after free of target draws ("pre/post absence"),
every target draw carrying the actor lifetime and the active generation, and
at least one strict interior witness plus visible joint motion during
registration (one and the same target draw multibone, carrying a real numeric
palette change, and visible - on the same row - at a capture strictly inside
the interval). The LEVELACTOR streams agree exactly across the pair;
same-owner attachments/rigid draws must be absent outside registration just as
the skin target draws and must match the registration lifetime and the
sampled skin level generation, and are reported per sample where present.

The JSON report is strict (allow_nan=False) and pathless (no filesystem
paths in any key or value); verification failures print the same strict
pathless JSON with ok=false and exit 1, usage errors exit 2.

N6.3 hands keyword extension (check_run_skin / check_skin_samples hands=) by
MiMo-V2.6-Pro (Xiaomi, T3 Code): with hands=True the 0xe0000000 hands
namespace is decoded first and kept out of the skin ordinal decode
(check_hands_cordon validates it); every N6.2 gate is retained unchanged and
the defaults keep the N6.2 behaviour exactly.

Usage:

    python -B check_skin_cordon.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER [--actor]
"""

from pathlib import Path
import argparse
import hashlib
import json
import re
import struct
import sys

import numpy as np

from check_static_world import ROOT, require
import check_live_cordon as live
import check_foliage_cordon as foliage
import check_atmosphere_cordon as atmo
from check_surface_cordon import check_binds, load_capture
from check_world_planes import lstat_regular_file
import check_walk_cordon as n5
import check_rigid_cordon as rigid

sys.path.insert(0, str(ROOT / "tools/renderer_research/level_walk"))
import level_walk  # noqa: E402

# N6.1 chain constants and helpers, reused unchanged.
WIDTH, HEIGHT = n5.WIDTH, n5.HEIGHT
FRAME_COUNT = n5.FRAME_COUNT
FLASH_FRAMES = n5.FLASH_FRAMES
COMPLETED_FRAMES = n5.COMPLETED_FRAMES
# The default wall samples are the existing N6.1/N5 sample set plus play 251
# (adjacent to play 250) so true adjacent history is provable there too.
WALL_SAMPLES = tuple(sorted(n5.SAMPLES + (251,)))
# Supplemental stock cordon-actor.imr actor route.
ACTOR_FRAME_COUNT = 2471
ACTOR_FLASH_FRAMES = 10
ACTOR_COMPLETED_FRAMES = ACTOR_FRAME_COUNT + ACTOR_FLASH_FRAMES
ACTOR_SAMPLES = (80, 250, 251, 972, 973, 974, 975, 1020,
                 1342, 1400, 1500, 1950, 2142, 2143, 2144, 2420)
ACTOR_OBJECTS = (34022, 8417)

UINT32_MAX = 0xFFFFFFFF
# level_skin.h receipt grammar: variable-length LE uint32 rows per draw.
SKIN_HEAD_WORDS = 47  # 15 scalars + world[16] + previous[16]
MAX_SKIN_BONES = 128  # level_skin.h detail::kMaxBones
SKIN_ROW_MAX_WORDS = SKIN_HEAD_WORDS + 2 * MAX_SKIN_BONES * 12
SKIN_MAX_BYTES = 1 << 28  # 256 MiB size-before-read cap
MAX_SKIN_DRAWS = 4096  # level_skin.h detail::kMaxDraws
MAX_SKIN_VERTICES = 65536  # level_skin.h detail::kMaxVertices
MAX_SKIN_INFLUENCES = 4
SKIN_ID_FLAG = 0xC0000000  # id.raw: low 30 bits are a skin ordinal
SKIN_ID_MASK = 0x3FFFFFFF
# N6.3 (MiMo-V2.6-Pro): hands ids sit above the skin flag; the low 29 bits
# are a hands ordinal (level_hands.h / level_live --hands at 87e2feb47). They
# decode FIRST and never alias into the skin namespace.
HANDS_ID_FLAG = 0xE0000000
HANDS_ID_MASK = 0x1FFFFFFF
EMPTY_FNV64 = rigid.EMPTY_FNV64
AFFINE_ONE = 0x3F800000  # float32 1.0 bit pattern; [3,7,11] must be +0.0
# Seven capture files per sampled view, byte-exact across the pair.
CAPTURE_NAMES = ("main.issued", "main.trees", "main.rigid", "main.skin",
                 "main.id.raw", "main.color.raw", "main.depth.raw")

# ASCII-only on purpose (\d would also accept Unicode decimal digits);
# fullmatch forbids any suffix and the per-line marker count forbids a prefix
# containing another marker. LEVELSKINISSUE shares the 5-field key layout of
# LEVELRIGIDKEY/LEVELRIGIDISSUE.
SKIN_LINE_RE = re.compile(
    r"LEVELSKIN ([0-9]+) main ([0-9]+) ([0-9]+) ([0-9a-f]{16}) ([0-9a-f]{16})")
SKIN_ISSUE_LINE_RE = re.compile(
    r"LEVELSKINISSUE ([0-9]+) main ([0-9]+) ([0-9a-f]{16})")
SKIN_MARKER_TOKEN_RE = re.compile(r"LEVELSKIN(?:ISSUE)?")
# Genuine engine timestamp prefix of a log line's message part (the stock
# level_actor prefix with 2- or 4-digit years accepted).
TS_PREFIX_RE = re.compile(
    r"^\[\d{2}\.\d{2}\.\d{2}(?:\d{2})? \d{2}:\d{2}:\d{2}\.\d{3}\] \[\d+\] ")

# Actual engine unload boundary rows besides "LEVELLIFE unload":
# "LEVELTEX unload %u" (vk_level_textures.h, count variable),
# "R5VK world unloaded generation=%u" (game.cpp) and
# "R5VK level_Unload frame=%u" (vk_loading_renderer.h). A line whose message
# starts with one of these heads must carry the exact canonical shape with a
# canonical uint32 payload; a near-miss fails closed instead of being ignored,
# because a missed boundary could hide a level unload between the
# registration events.
UNLOAD_PREFIXES = ("LEVELTEX unload", "R5VK world unloaded", "R5VK level_Unload")

fnv_words = rigid.fnv_words


def _canonical_uint32(token, label, i, field):
    """Canonical bounded ASCII uint32: no signs, no leading zeros, within
    uint32. The ASCII-only regex rejects Unicode decimal digits."""
    require(re.fullmatch(r"(0|[1-9][0-9]*)", token) is not None,
            f"{label}: {field} not canonical uint32 at {i}")
    value = int(token)
    require(value <= UINT32_MAX, f"{label}: {field} not uint32 at {i}")
    return value


def _f32_bits_finite(word):
    return bool(np.isfinite(struct.unpack("<f", struct.pack("<I", word))[0]))


# ---------------------------------------------------------------------------
# Marker streams.
# ---------------------------------------------------------------------------

def skin_marker_rows(text, label, devs, frame_count=None, control=False):
    """Strictly parse the skin marker streams of one game.log: exactly one
    LEVELSKIN row per CORDONLIVE record (device order, view main) in both
    logs, LEVELSKINISSUE mandatory in the matched opaque control
    (control=True) and strictly absent otherwise. Rejects malformed,
    duplicate, missing or reordered rows, explicit "<marker> error" lines and
    any "LEVELIVE error" producer failure line."""
    if frame_count is None:
        frame_count = len(devs)
    require(len(devs) == frame_count, f"{label}: dev count {len(devs)}")
    skins, issues = [], []
    for i, line in enumerate(text.splitlines()):
        require("LEVELIVE error" not in line,
                f"{label}: explicit LEVELIVE error line at {i}")
        tokens = SKIN_MARKER_TOKEN_RE.findall(line)
        if not tokens:
            continue
        require(len(tokens) == 1, f"{label}: multiple skin markers on line {i}")
        marker = tokens[0]
        start = line.index(marker)
        tail = line[start:]
        rest = tail[len(marker):]
        require(not re.fullmatch(r" error.*", rest),
                f"{label}: explicit {marker} error line at {i}")
        if marker == "LEVELSKIN":
            match = SKIN_LINE_RE.fullmatch(tail)
            require(match, f"{label}: malformed LEVELSKIN line at {i}")
            dev, selected, history, digest, key_digest = match.groups()
            skins.append(dict(
                dev=_canonical_uint32(dev, label, i, "LEVELSKIN dev"),
                selected=_canonical_uint32(selected, label, i, "LEVELSKIN selected"),
                history=_canonical_uint32(history, label, i, "LEVELSKIN history"),
                digest=digest,
                key_digest=key_digest))
        else:
            match = SKIN_ISSUE_LINE_RE.fullmatch(tail)
            require(match, f"{label}: malformed LEVELSKINISSUE line at {i}")
            dev, count, hash16 = match.groups()
            issues.append(dict(
                dev=_canonical_uint32(dev, label, i, "LEVELSKINISSUE dev"),
                count=_canonical_uint32(count, label, i, "LEVELSKINISSUE count"),
                hash16=hash16))
    require(len(skins) == frame_count, f"{label}: LEVELSKIN stream length {len(skins)}")
    if control:
        require(len(issues) == frame_count,
                f"{label}: LEVELSKINISSUE stream length {len(issues)}")
    else:
        require(not issues, f"{label}: LEVELSKINISSUE rows in non-control log")
    for name, rows in (("LEVELSKIN", skins), ("LEVELSKINISSUE", issues)):
        for i, (row, dev) in enumerate(zip(rows, devs)):
            require(row["dev"] == dev, f"{label}: {name} dev/order mismatch at {i}")
    return skins, issues


def check_skin_marker_frames(skins, issues, rigids, label):
    """Per-frame skin marker invariants for every CORDONLIVE frame of one
    stream: selected equals the same frame's LEVELRIGID multi count, is
    bounded by the 4096 dynamic limit, history is bounded by selected, and a
    zero selected count requires the empty FNV digest for both LEVELSKIN
    digests. The control's LEVELSKINISSUE rows are a verified subset of the
    selection in actual issue order: count <= selected, empty hash iff zero
    count, and a nonzero aggregate issued count over the whole stream. The
    ISSUE hash is NEVER compared with the LEVELSKIN keyDigest or any
    receipt: R4 really issues a subset in an order that can differ between
    launches (the N6.1 LEVELRIGIDISSUE rule)."""
    require(skins, f"{label}: LEVELSKIN stream empty")
    require(len(skins) == len(rigids),
            f"{label}: LEVELSKIN/LEVELRIGID stream length {len(skins)}!={len(rigids)}")
    require(len(issues) in (0, len(skins)),
            f"{label}: LEVELSKINISSUE stream length {len(issues)}")
    for i, s in enumerate(skins):
        r = rigids[i]
        require(s["selected"] == r["multi"],
                f"levelskin_selected_not_rigid_multi:{label}:{i}:{s['selected']}!={r['multi']}")
        require(s["selected"] <= MAX_SKIN_DRAWS,
                f"levelskin_selected_exceeds_limit:{label}:{i}:{s['selected']}")
        require(s["history"] <= s["selected"],
                f"levelskin_history_exceeds_selected:{label}:{i}")
        if s["selected"] == 0:
            require(s["digest"] == EMPTY_FNV64,
                    f"levelskin_zero_selected_digest:{label}:{i}")
            require(s["key_digest"] == EMPTY_FNV64,
                    f"levelskin_zero_key_digest:{label}:{i}")
    for i, (issue, s) in enumerate(zip(issues, skins)):
        require(issue["count"] <= s["selected"],
                f"levelskinissue_count_exceeds_selected:{label}:{i}")
        require((issue["count"] == 0) == (issue["hash16"] == EMPTY_FNV64),
                f"levelskinissue_count_hash_iff:{label}:{i}")
    if issues:
        require(sum(row["count"] for row in issues) > 0,
                f"levelskinissue_aggregate_count_zero:{label}")


def skin_marker_counts(skins, issues):
    """Report counts of one log's skin streams for the JSON report."""
    return dict(
        frames=len(skins),
        selected=sum(s["selected"] for s in skins),
        history=sum(s["history"] for s in skins),
        levelskinissue_rows=len(issues),
        issued=sum(i["count"] for i in issues),
        issue_frames_below_selected=sum(
            1 for i, s in zip(issues, skins) if i["count"] < s["selected"]),
        issue_zero_frames=sum(1 for i in issues if i["count"] == 0))


def compare_skin_markers(rows_a, rows_b, name="LEVELSKIN"):
    """Exact ordered agreement of the LEVELSKIN stream between the two logs,
    every field including both digests, for every frame. LEVELSKINISSUE rows
    are never compared across logs or launches."""
    require(len(rows_a) == len(rows_b),
            f"{name} rows differ between R4 and Vulkan (stream length)")
    for i, (a, b) in enumerate(zip(rows_a, rows_b)):
        require(a == b, f"{name} rows differ between R4 and Vulkan at frame {i}")


# ---------------------------------------------------------------------------
# Variable-length .skin receipts (level_skin.h at 070a99a90).
# ---------------------------------------------------------------------------

def parse_skin_receipt(data, label, max_bytes=None):
    """Parse the whole main.skin grammar fail closed: concatenated
    little-endian uint32 words, no header, variable length per draw - 15
    scalars, world[16], previous[16], current palette (boneCount*12),
    previous palette (boneCount*12). The read/decode bound is
    min(SKIN_MAX_BYTES, max_bytes) when given (the marker's selected count
    bounds it before any unpack). Structural rules per level_skin.h: at most
    4096 draws, dense ordinals, object/child < 65535, lifetime > 0, model
    nonzero, 0 < vertices <= 65536, count > 0 and a multiple of 3,
    first+count in the uint32 domain, influences 1..4, boneCount 1..128,
    history 0/1, one uniform nonzero generation per capture, finite
    world/previous matrices and finite palette floats, affine row-major
    [3,7,11,15] = 0,0,0,1 on both matrices, history=0 keeping previous
    bitwise identical to world and the previous palette bitwise identical to
    the current palette, and no duplicate (object,lifetime,model,child) per
    view."""
    cap = SKIN_MAX_BYTES if max_bytes is None else min(SKIN_MAX_BYTES, max_bytes)
    require(len(data) <= cap, f"skin_oversize:{label}:{len(data)}")
    require(len(data) % 4 == 0, f"skin_size_not_word_aligned:{label}:{len(data)}")
    words = struct.unpack(f"<{len(data) // 4}I", data)
    rows = []
    seen_keys = set()
    i, n, idx = 0, len(words), 0
    while i < n:
        tag = f"{label}:draw{idx}"
        require(idx < MAX_SKIN_DRAWS, f"skin_too_many_draws:{tag}")
        require(i + SKIN_HEAD_WORDS <= n, f"skin_truncated_row:{tag}:word{i}")
        head = words[i:i + 15]
        (ordinal, object_id, lifetime, model_lo, model_hi, child, mesh_lo, mesh_hi,
         first, count, vertices, influences, bone_count, history, gen) = head
        require(1 <= influences <= MAX_SKIN_INFLUENCES,
                f"skin_influences_out_of_range:{tag}:{influences}")
        require(1 <= bone_count <= MAX_SKIN_BONES,
                f"skin_bone_count_out_of_range:{tag}:{bone_count}")
        palette_words = bone_count * 12
        row_len = SKIN_HEAD_WORDS + 2 * palette_words
        require(i + row_len <= n, f"skin_truncated_palette:{tag}:word{i}")
        row = words[i:i + row_len]
        require(ordinal == idx, f"skin_non_dense_ordinal:{tag}:{ordinal}")
        require(object_id < 65535, f"skin_object_out_of_range:{tag}:{object_id}")
        require(lifetime != 0, f"skin_zero_lifetime:{tag}")
        require(model_lo != 0 or model_hi != 0, f"skin_zero_model:{tag}")
        require(child < 65535, f"skin_child_out_of_range:{tag}:{child}")
        require(0 < vertices <= MAX_SKIN_VERTICES,
                f"skin_vertices_out_of_range:{tag}:{vertices}")
        require(count > 0 and count % 3 == 0,
                f"skin_count_not_positive_multiple_of_3:{tag}:{count}")
        require(first + count <= UINT32_MAX + 1,
                f"skin_first_count_uint32_overflow:{tag}:{first}+{count}")
        require(history in (0, 1), f"skin_history_not_0_or_1:{tag}:{history}")
        require(gen != 0, f"skin_zero_generation:{tag}")
        if rows:
            require(gen == rows[0][14],
                    f"skin_generation_mismatch:{tag}:{gen}!={rows[0][14]}")
        world, previous = row[15:31], row[31:47]
        palette = row[47:47 + palette_words]
        prev_palette = row[47 + palette_words:row_len]
        require(all(_f32_bits_finite(w) for w in world)
                and all(_f32_bits_finite(w) for w in previous),
                f"skin_nonfinite_matrix:{tag}")
        require(all(_f32_bits_finite(w) for w in palette)
                and all(_f32_bits_finite(w) for w in prev_palette),
                f"skin_nonfinite_palette:{tag}")
        require(world[3] == 0 and world[7] == 0 and world[11] == 0
                and world[15] == AFFINE_ONE, f"skin_world_not_affine:{tag}")
        require(previous[3] == 0 and previous[7] == 0 and previous[11] == 0
                and previous[15] == AFFINE_ONE, f"skin_previous_not_affine:{tag}")
        require(history != 0 or (tuple(previous) == tuple(world)
                                 and tuple(prev_palette) == tuple(palette)),
                f"skin_no_history_previous_differs:{tag}")
        key = (object_id, lifetime, model_lo | (model_hi << 32), child)
        require(key not in seen_keys, f"skin_duplicate_draw_key:{tag}")
        seen_keys.add(key)
        rows.append(tuple(row))
        i += row_len
        idx += 1
    return rows


def skin_key_hash(rows):
    """FNV-1a64 over the ordered per-draw key projection of each .skin draw:
    ordinal, object, lifetime, modelLo, modelHi, child (row[:6]), first,
    count, vertices, influences, boneCount (row[8:13]), world[16]
    (row[15:31]) and the current palette (boneCount*12 words) - one FNV
    stream continued across ordered rows. meshLo/meshHi, history, generation
    and previous[16]/previous palette are excluded. This is the LEVELSKIN
    keyDigest16 input (level_skin.h keyDigest)."""
    projection = []
    for row in rows:
        bone_count = row[12]
        projection.append(tuple(row[0:6]) + tuple(row[8:13]) + tuple(row[15:31])
                          + tuple(row[47:47 + bone_count * 12]))
    return fnv_words(projection)


def skin_draw_moved(row):
    """True when a history=1 .skin draw carries an actual numeric bone
    palette change: current and previous palettes are decoded as float32 and
    compared numerically, so world-only motion and a signed-zero bit flip
    (0.0 vs -0.0) are not palette motion. Palettes are finite by the time
    this runs (parse_skin_receipt rejects non-finite palette words)."""
    if row[13] != 1:
        return False
    bone_count = row[12]
    cur = row[47:47 + bone_count * 12]
    prev = row[47 + bone_count * 12:47 + 2 * bone_count * 12]
    for a, b in zip(cur, prev):
        if struct.unpack("<f", struct.pack("<I", a))[0] != \
                struct.unpack("<f", struct.pack("<I", b))[0]:
            return True
    return False


def skin_world_moved(row):
    """True when a history=1 draw carries actual world motion (the previous
    matrix differs bitwise from the current world)."""
    return row[13] == 1 and tuple(row[15:31]) != tuple(row[31:47])


def check_skin_receipt(data, srow, label):
    """Reconcile one sampled main.skin receipt with its run's LEVELSKIN row:
    selected bounded and exact against the marker before the bounded read,
    full grammar, history count, the FNV digest over all receipt words and
    the per-draw key projection hash. The LEVELSKINISSUE rows never take
    part: the issue hash covers a different, launch-dependent subset in
    actual issue order."""
    selected = srow["selected"]
    require(selected <= MAX_SKIN_DRAWS,
            f"levelskin_selected_exceeds_limit:{label}:{selected}")
    bound = min(SKIN_MAX_BYTES, selected * SKIN_ROW_MAX_WORDS * 4)
    rows = parse_skin_receipt(data, label, max_bytes=bound)
    require(len(rows) == selected,
            f"levelskin_selected_mismatch:{label}:{len(rows)}!={selected}")
    history = sum(1 for r in rows if r[13] == 1)
    require(history == srow["history"],
            f"levelskin_history_mismatch:{label}:{history}!={srow['history']}")
    digest = fnv_words(rows)
    require(digest == srow["digest"],
            f"levelskin_digest_mismatch:{label}:{digest}!={srow['digest']}")
    key_hash = skin_key_hash(rows)
    require(key_hash == srow["key_digest"],
            f"levelskin_key_digest_mismatch:{label}:{key_hash}!={srow['key_digest']}")
    return rows


# ---------------------------------------------------------------------------
# History continuity and sampled captures.
# ---------------------------------------------------------------------------

def check_skin_history_continuity(entries):
    """Validate skin history continuity where it is provable and return the
    number of proven adjacent reuses. entries: (play, dev, rows) for the
    sampled captures of one run. Adjacent captures (dev_b == dev_a + 1) have
    no unknown intermediate views, so the draw key (generation, object,
    lifetime, model, child, boneCount, mesh) is object identity: a persistent
    key must carry history=1 and reuse the previous capture's world as its
    previous matrix AND the previous capture's palette as its previous
    palette, both bit-for-bit; a new key must not claim history; and the
    generation may not regress between captures. Gaps between sampled
    captures never compare."""
    ordered = sorted(entries, key=lambda e: e[1])
    proven = 0
    for (play_a, dev_a, rows_a), (play_b, dev_b, rows_b) in zip(ordered, ordered[1:]):
        gen_a = rows_a[0][14] if rows_a else None
        gen_b = rows_b[0][14] if rows_b else None
        if gen_a is not None and gen_b is not None:
            require(gen_b >= gen_a,
                    f"skin_generation_regression:play{play_a}->play{play_b}:{gen_b}<{gen_a}")
        if dev_b != dev_a + 1:
            continue
        prev_frame = {}
        for r in rows_a:
            bone_count = r[12]
            key = (r[14], r[1], r[2], r[3], r[4], r[5], r[12], r[6], r[7])
            prev_frame[key] = (tuple(r[15:31]),
                               tuple(r[47:47 + bone_count * 12]))
        for r in rows_b:
            bone_count = r[12]
            key = (r[14], r[1], r[2], r[3], r[4], r[5], r[12], r[6], r[7])
            if key in prev_frame:
                require(r[13] == 1,
                        f"skin_history_missing_for_persistent_key:play{play_b}:draw{r[0]}")
                prev_world, prev_palette = prev_frame[key]
                require(tuple(r[31:47]) == prev_world
                        and tuple(r[47 + bone_count * 12:47 + 2 * bone_count * 12])
                        == prev_palette,
                        f"skin_history_without_adjacent_proof:play{play_b}:draw{r[0]}")
                proven += 1
            else:
                require(r[13] == 0,
                        f"skin_history_on_new_key:play{play_b}:draw{r[0]}")
    return proven


def check_run_skin(folder, skins, samples, width=WIDTH, height=HEIGHT,
                   hands=False):
    """Validate one run's sampled skin captures independently against that
    run's own LEVELSKIN rows. Per sample: the seven capture files present
    with exact sizes, main.skin reconciled with the run's LEVELSKIN row
    (selected/history/full digest/key digest), and the skin id pixels
    resolving to real skin draws of the same frame with opaque alpha and
    solid depth, distinguished from rigid and static ids. Across the run:
    history continuity where possible, and nonzero real visible moving
    palette coverage. With hands=True (N6.3, MiMo-V2.6-Pro) the 0xe0000000
    hands namespace is decoded first and excluded from the skin mask, so
    hands pixels can never alias into the skin ordinal decode (the hands
    checker validates them); every skin gate is unchanged. The default keeps
    the N6.2 behaviour exactly."""
    require(samples, "no skin samples")
    require(max(samples) < len(skins), "skin samples beyond marker stream")
    world = folder / "world"
    require({p.name for p in world.iterdir()} == {f"f{i}" for i in samples},
            "capture set")
    plane_bytes = width * height * 4
    totals = dict(skin_pixels=0, moving_draws=0, palette_motion_draws=0,
                  visible_moving_draws=0, visible_palette_motion_draws=0)
    entries = []
    per_sample = {}
    first_app = last_app = first_vis = last_vis = None
    for i in samples:
        label = f"play {i}"
        srow = skins[i]
        require(srow["selected"] <= MAX_SKIN_DRAWS,
                f"levelskin_selected_exceeds_limit:{label}:{srow['selected']}")
        cap = world / f"f{i}"
        got = {}
        for name in CAPTURE_NAMES:
            path = cap / name
            st, err = lstat_regular_file(path)
            require(err is None and st is not None, f"{label}: {name} missing")
            if name.endswith(".raw"):
                require(st.st_size == plane_bytes,
                        f"{label}: {name} wrong size {st.st_size}")
            else:
                require(st.st_size <= SKIN_MAX_BYTES,
                        f"{label}: {name} exceeds size cap")
            got[name] = path.read_bytes()
        rows = check_skin_receipt(got["main.skin"], srow, label)
        id_arr = np.frombuffer(got["main.id.raw"], dtype="<u4")
        color = np.frombuffer(got["main.color.raw"], dtype=np.uint8).reshape(-1, 4)
        depth = np.frombuffer(got["main.depth.raw"], dtype="<f4")
        if hands:
            # N6.3 (MiMo-V2.6-Pro): the hands mask is taken FIRST, ahead of
            # the skin mask (the stock level_live --hands decode order at
            # 87e2feb47). Skin ids then resolve on [0xc0000000, 0xe0000000)
            # with the unchanged N6.2 ordinal, alpha and depth gates.
            hands_mask = id_arr >= HANDS_ID_FLAG
            skin_mask = (id_arr >= SKIN_ID_FLAG) & ~hands_mask
        else:
            skin_mask = id_arr >= SKIN_ID_FLAG
        ordinals = id_arr[skin_mask] & SKIN_ID_MASK
        max_ordinal = int(ordinals.max()) if ordinals.size else -1
        require(max_ordinal < srow["selected"],
                f"skin_id_ordinal_out_of_range:{label}:max={max_ordinal}"
                f":selected={srow['selected']}")
        alpha_bad = int(np.count_nonzero(color[skin_mask][:, 3] != 255))
        require(alpha_bad == 0, f"skin_alpha_not_255:{label}:pixels={alpha_bad}")
        skin_depth = depth[skin_mask]
        depth_bad = int(np.count_nonzero(
            (~np.isfinite(skin_depth)) | (skin_depth < 0.0) | (skin_depth > 1.0)
            | (skin_depth == np.float32(1.0))))
        require(depth_bad == 0, f"skin_depth_invalid:{label}:pixels={depth_bad}")
        visible_ordinals = {int(o) for o in ordinals.tolist()}
        moving = [r for r in rows if skin_world_moved(r) or skin_draw_moved(r)]
        palette_motion = [r for r in rows if skin_draw_moved(r)]
        visible_moving = sum(1 for r in moving if r[0] in visible_ordinals)
        visible_palette_motion = sum(1 for r in palette_motion
                                     if r[0] in visible_ordinals)
        skin_pixels = int(skin_mask.sum())
        totals["skin_pixels"] += skin_pixels
        totals["moving_draws"] += len(moving)
        totals["palette_motion_draws"] += len(palette_motion)
        totals["visible_moving_draws"] += visible_moving
        totals["visible_palette_motion_draws"] += visible_palette_motion
        entries.append((i, srow["dev"], rows))
        if rows:
            if first_app is None:
                first_app = dict(play=i, dev=srow["dev"])
            last_app = dict(play=i, dev=srow["dev"])
        if skin_pixels:
            if first_vis is None:
                first_vis = dict(play=i, dev=srow["dev"])
            last_vis = dict(play=i, dev=srow["dev"])
        per_sample[i] = dict(
            dev=srow["dev"],
            draws=len(rows),
            history=srow["history"],
            moving_draws=len(moving),
            palette_motion_draws=len(palette_motion),
            visible_moving_draws=visible_moving,
            visible_palette_motion_draws=visible_palette_motion,
            skin_pixels=skin_pixels,
            visible_skin_ordinals=len(visible_ordinals),
            digest=fnv_words(rows),
            key_hash=skin_key_hash(rows),
            sha256={name: hashlib.sha256(got[name]).hexdigest()
                    for name in CAPTURE_NAMES},
        )
    proven = check_skin_history_continuity(entries)
    require(totals["skin_pixels"] > 0, "no_skin_foreground_across_run")
    require(totals["visible_palette_motion_draws"] > 0,
            "no_visible_moving_skin_palette_across_run")
    require(proven > 0, "no_adjacent_skin_history_proof_across_run")
    return dict(samples=per_sample,
                totals=dict(totals, adjacent_history_proofs=proven),
                first_appearance=first_app, last_appearance=last_app,
                first_visible_appearance=first_vis,
                last_visible_appearance=last_vis)


def check_skin_samples(r4, vk, skins_r4, skins_vk, samples,
                       width=WIDTH, height=HEIGHT, hands=False):
    """Validate the sampled skin captures of one R4 vs Vulkan pair. All seven
    capture files are byte-exact across the pair (strict paired stream,
    including main.skin), and each run's samples are then verified
    independently against that run's own LEVELSKIN rows (check_run_skin).
    hands= is passed through to check_run_skin (N6.3, MiMo-V2.6-Pro)."""
    require(samples, "no skin samples")
    for i in samples:
        label = f"play {i}"
        for name in CAPTURE_NAMES:
            path_r4 = r4 / "world" / f"f{i}" / name
            path_vk = vk / "world" / f"f{i}" / name
            st_r4, err_r4 = lstat_regular_file(path_r4)
            st_vk, err_vk = lstat_regular_file(path_vk)
            require(err_r4 is None and st_r4 is not None
                    and err_vk is None and st_vk is not None,
                    f"{label}: {name} missing")
            require(path_r4.read_bytes() == path_vk.read_bytes(),
                    f"{label}: {name} bytes differ across pair")
    report_r4 = check_run_skin(r4, skins_r4, samples=samples,
                               width=width, height=height, hands=hands)
    report_vk = check_run_skin(vk, skins_vk, samples=samples,
                               width=width, height=height, hands=hands)
    return dict(runs={"r4": report_r4, "vk": report_vk},
                paired_capture_files=len(samples) * len(CAPTURE_NAMES))


# ---------------------------------------------------------------------------
# Actor lifecycle (supplemental stock cordon-actor.imr route).
# ---------------------------------------------------------------------------

def parse_actor_rows(text, label):
    """Strictly parse the LEVELACTOR / LEVELLIFE / unload boundary rows of one
    game.log. The marker counts only at the start of the message part of a
    line (raw line start or after a genuine timestamp prefix). Any LEVELACTOR
    row must be exactly "LEVELACTOR <dev> <add|remove> <object> <lifetime>"
    with canonical uint32 fields - malformed rows fail. Returns (events,
    unloads): events are (lineno, dev, op, object, lifetime) in log order and
    unloads are the line numbers of the actual engine unload boundary rows:
    "LEVELLIFE unload ..." (level_object_lifetime.h stream, stock level_actor
    semantics, variable payload), "LEVELTEX unload <count>"
    (vk_level_textures.h, count variable), "R5VK world unloaded
    generation=<n>" (game.cpp) and "R5VK level_Unload frame=<n>"
    (vk_loading_renderer.h). The three fixed-shape boundary rows carry
    canonical uint32 payloads; a line whose message starts with one of their
    heads but does not match the exact shape fails closed (a missed boundary
    could hide a level unload between the registration events)."""
    events = []
    unloads = []
    for lineno, raw in enumerate(text.splitlines()):
        msg = TS_PREFIX_RE.sub("", raw, count=1)
        if msg.startswith("LEVELACTOR"):
            parts = msg.split()
            require(parts and parts[0] == "LEVELACTOR" and len(parts) == 5,
                    f"{label}: malformed LEVELACTOR line at {lineno}")
            dev = _canonical_uint32(parts[1], label, lineno, "LEVELACTOR dev")
            op = parts[2]
            obj = _canonical_uint32(parts[3], label, lineno, "LEVELACTOR object")
            life = _canonical_uint32(parts[4], label, lineno, "LEVELACTOR lifetime")
            require(op in ("add", "remove"),
                    f"{label}: malformed LEVELACTOR op at {lineno}")
            events.append((lineno, dev, op, obj, life))
        elif msg.startswith("LEVELLIFE"):
            parts = msg.split()
            if len(parts) >= 2 and parts[1] == "unload":
                unloads.append(lineno)
        elif msg.startswith(UNLOAD_PREFIXES):
            parts = msg.split()
            if parts[:2] == ["LEVELTEX", "unload"]:
                require(len(parts) == 3,
                        f"{label}: malformed LEVELTEX unload line at {lineno}")
                _canonical_uint32(parts[2], label, lineno,
                                  "LEVELTEX unload count")
            elif parts[:2] == ["R5VK", "level_Unload"]:
                require(len(parts) == 3 and parts[2].startswith("frame="),
                        f"{label}: malformed R5VK level_Unload line at {lineno}")
                _canonical_uint32(parts[2][len("frame="):], label, lineno,
                                  "R5VK level_Unload frame")
            elif parts[:3] == ["R5VK", "world", "unloaded"]:
                require(len(parts) == 4
                        and parts[3].startswith("generation="),
                        f"{label}: malformed R5VK world unloaded line "
                        f"at {lineno}")
                _canonical_uint32(parts[3][len("generation="):], label, lineno,
                                  "R5VK world unloaded generation")
            else:
                require(False,
                        f"{label}: malformed unload boundary line at {lineno}")
            unloads.append(lineno)
    return events, unloads


def compare_actor_events(events_r4, events_vk):
    """Exact agreement of the LEVELACTOR streams between the two runs (every
    row in order: dev, op, object, lifetime; log line numbers excluded)."""
    rows_r4 = [e[1:] for e in events_r4]
    rows_vk = [e[1:] for e in events_vk]
    require(rows_r4 == rows_vk, "LEVELACTOR rows differ between R4 and Vulkan")


def check_actor_routes(r4, vk):
    """Actor route pair validation: the generic route structure checks of
    level_walk (10 leading flash rows, play frames 0..2470 in order,
    continuous dev clock with no cut events, level identity, finite
    canonical motion/rays) and the exact route CSV pair (byte-identical).
    No wall-push, occlusion or sector pins apply to the stock cordon-actor
    replay."""
    csv_r4, = r4.glob("*.route.csv")
    csv_vk, = vk.glob("*.route.csv")
    rows_r4, bytes_r4 = level_walk.load_route(csv_r4)
    rows_vk, bytes_vk = level_walk.load_route(csv_vk)
    require(len(rows_vk) == len(rows_r4), "actor route row count differs across pair")
    report = level_walk.validate(rows_r4, bytes_r4, bytes_vk, wall=False,
                                 play_last=ACTOR_FRAME_COUNT - 1)
    require(report["ok"],
            f"actor route structure failed: "
            f"{[c for c in report['checks'] if not c['ok']]}")
    return dict(r4=report, play_frames=ACTOR_FRAME_COUNT,
                flash_frames=ACTOR_FLASH_FRAMES, route_pair="byte-identical")


def check_actor_target(folder, frames, samples, skins, events, unloads,
                       target, label, width=WIDTH, height=HEIGHT):
    """Validate one actor registration lifecycle (LEVELACTOR) for one target
    object against one run's CORDONLIVE-derived active main views, sampled
    captures and LEVELSKIN rows. The Vulkan logs carry no LEVELIVE view rows,
    so the active main views are the CORDONLIVE rows (play -> dev) and the
    view generation is the uniform generation of the sampled receipts inside
    the interval. Stock level_actor semantics (070a99a90): the registration is
    proven in physical order (add line before remove line, dev_a < dev_r,
    positive matching lifetime) with no unload boundary between the events,
    the strict interior witness is extended to same-row visible joint motion
    during registration (one and the same target draw multibone,
    palette-moving and visible), and same-owner rigid attachments must be
    absent outside registration and match the registration lifetime and the
    sampled skin level generation."""
    tgt = [(ln, dev, op, life) for (ln, dev, op, obj, life) in events
           if obj == target]
    adds = [e for e in tgt if e[2] == "add"]
    removes = [e for e in tgt if e[2] == "remove"]
    require(len(adds) == 1 and len(removes) == 1,
            f"actor_event_count:{label}:{target}:"
            f"{len(adds)}_add_{len(removes)}_remove")
    add_line, dev_a, _, life_a = adds[0]
    remove_line, dev_r, _, life_r = removes[0]
    require(dev_a < dev_r,
            f"actor_remove_before_add:{label}:{target}:{dev_r}<{dev_a}")
    require(add_line < remove_line,
            f"actor_add_line_not_before_remove:{label}:{target}:"
            f"{add_line}>={remove_line}")
    require(life_a > 0,
            f"actor_nonpositive_lifetime:{label}:{target}:{life_a}")
    require(life_r == life_a,
            f"actor_lifetime_mismatch:{label}:{target}:{life_r}!={life_a}")
    require(not any(add_line < u < remove_line for u in unloads),
            f"actor_unload_between_events:{label}:{target}")
    first_dev, last_dev = frames[0]["dev"], frames[-1]["dev"]
    require(first_dev < dev_a and last_dev > dev_r,
            f"actor_not_bracketed_by_views:{label}:{target}:{dev_a},{dev_r}")

    classes = set()
    report_samples = []
    first_app = last_app = None
    total_pixels = 0
    total_motion_draws = 0
    total_visible_moved_multi = 0
    rigid_same_owner_total = 0
    rigid_gen_rows = []
    gens_inside = set()
    saw_inside_draw = False
    saw_strict_witness = False
    saw_motion_witness = False
    for play in samples:
        dev = frames[play]["dev"]
        srow = skins[play]
        cap = folder / "world" / f"f{play}"
        label_s = f"{label}:f{play}"
        got = {}
        for name in ("main.skin", "main.id.raw", "main.rigid"):
            path = cap / name
            st, err = lstat_regular_file(path)
            require(err is None and st is not None, f"{label_s}: {name} missing")
            if name.endswith(".raw"):
                require(st.st_size == width * height * 4,
                        f"{label_s}: {name} wrong size {st.st_size}")
            else:
                require(st.st_size <= SKIN_MAX_BYTES,
                        f"{label_s}: {name} exceeds size cap")
            got[name] = path.read_bytes()
        rows = check_skin_receipt(got["main.skin"], srow, label_s)
        id_arr = np.frombuffer(got["main.id.raw"], dtype="<u4")
        rigid_rows = rigid.parse_rigid_receipt(got["main.rigid"], label_s)
        same_owner_rigid = [r for r in rigid_rows if r[1] == target]
        rigid_same_owner_total += len(same_owner_rigid)
        if dev < dev_a:
            cls = "before"
        elif dev > dev_r:
            cls = "after"
        elif dev in (dev_a, dev_r):
            cls = "boundary"
        else:
            cls = "inside"
        classes.add(cls)
        tgt_rows = [r for r in rows if r[1] == target]
        if cls in ("before", "after"):
            require(not tgt_rows,
                    f"actor_target_draw_outside_interval:{label}:{target}:"
                    f"f{play}:{cls}")
        if rows and dev_a <= dev <= dev_r:
            gens_inside.add(rows[0][14])
        for r in tgt_rows:
            require(r[2] == life_a,
                    f"actor_target_lifetime_mismatch:{label}:{target}:"
                    f"f{play}:draw{r[0]}:{r[2]}!={life_a}")
        # Same-owner rigid attachments obey the same registration identity as
        # the skin target rows: absent outside the interval, carrying the
        # registration lifetime, and matching the sampled skin level
        # generation (compared after the interval generation gate below).
        if cls in ("before", "after"):
            require(not same_owner_rigid,
                    f"actor_rigid_draw_outside_interval:{label}:{target}:"
                    f"f{play}:{cls}")
        for r in same_owner_rigid:
            require(r[2] == life_a,
                    f"actor_rigid_lifetime_mismatch:{label}:{target}:"
                    f"f{play}:draw{r[0]}:{r[2]}!={life_a}")
            rigid_gen_rows.append((play, r[0], r[13]))
        pixels = 0
        motion_pixels = 0
        motion_draws = 0
        visible_moved_multi = 0
        max_bones = max((r[12] for r in tgt_rows), default=0)
        if tgt_rows:
            tgt_ids = {SKIN_ID_FLAG | r[0] for r in tgt_rows}
            pixels = int(np.count_nonzero(np.isin(id_arr, list(tgt_ids))))
            total_pixels += pixels
            multi_rows = [r for r in tgt_rows if r[12] > 1]
            multi_pixels = int(np.count_nonzero(
                np.isin(id_arr, [SKIN_ID_FLAG | r[0] for r in multi_rows]))) \
                if multi_rows else 0
            motion_rows = [r for r in tgt_rows if skin_draw_moved(r)]
            motion_draws = len(motion_rows)
            total_motion_draws += motion_draws
            motion_pixels = int(np.count_nonzero(
                np.isin(id_arr, [SKIN_ID_FLAG | r[0] for r in motion_rows]))) \
                if motion_rows else 0
            # Same-row visible multibone palette motion: the witness rows are
            # derived from boneCount > 1 AND skin_draw_moved and must carry
            # actual id pixels OF THAT SAME ROW - an occluded moving multibone
            # draw must never combine with a visible moving single-bone draw
            # and a stationary visible multibone draw into one witness.
            moved_multi_rows = [r for r in tgt_rows
                                if r[12] > 1 and skin_draw_moved(r)]
            visible_moved_multi = sum(
                1 for r in moved_multi_rows
                if int(np.count_nonzero(
                    np.isin(id_arr, [SKIN_ID_FLAG | r[0]]))) > 0)
            total_visible_moved_multi += visible_moved_multi
            if cls == "inside":
                saw_inside_draw = True
                if multi_rows and multi_pixels > 0:
                    saw_strict_witness = True
                if visible_moved_multi:
                    saw_motion_witness = True
            if first_app is None:
                first_app = dict(play=play, dev=dev)
            last_app = dict(play=play, dev=dev)
        report_samples.append({
            "play": play, "dev": dev, "class": cls,
            "skin_draws": len(rows), "target_draws": len(tgt_rows),
            "target_ordinals": [r[0] for r in tgt_rows],
            "max_target_bones": max_bones,
            "target_pixels": pixels,
            "target_palette_motion_draws": motion_draws,
            "target_palette_motion_pixels": motion_pixels,
            "target_visible_moved_multi_draws": visible_moved_multi,
            "rigid_same_owner_draws": len(same_owner_rigid),
        })
    require("before" in classes, f"actor_no_sample_before:{label}:{target}")
    require("inside" in classes, f"actor_no_sample_inside:{label}:{target}")
    require("after" in classes, f"actor_no_sample_after:{label}:{target}")
    require(saw_inside_draw,
            f"actor_no_inside_target_draw:{label}:{target}")
    require(saw_strict_witness,
            f"actor_no_strict_interior_witness:{label}:{target}")
    require(saw_motion_witness,
            f"actor_no_visible_joint_motion:{label}:{target}")
    require(len(gens_inside) <= 1,
            f"actor_generation_change_inside_interval:{label}:{target}:"
            f"{sorted(gens_inside)}")
    # Same-owner rigid attachments match the sampled skin level generation of
    # the interval (the single generation proven above). This runs after the
    # generation gate so a skin generation change inside the interval is
    # still reported as such.
    sampled_gen = next(iter(gens_inside)) if gens_inside else None
    for play, ordinal, rigid_gen in rigid_gen_rows:
        require(sampled_gen is not None and rigid_gen == sampled_gen,
                f"actor_rigid_generation_mismatch:{label}:{target}:"
                f"f{play}:draw{ordinal}:{rigid_gen}!={sampled_gen}")
    return {
        "object": target, "add_frame": dev_a, "remove_frame": dev_r,
        "lifetime": life_a,
        "generation": sorted(gens_inside)[0] if gens_inside else None,
        "first_appearance": first_app, "last_appearance": last_app,
        "total_target_pixels": total_pixels,
        "total_target_palette_motion_draws": total_motion_draws,
        "total_visible_moved_multi_draws": total_visible_moved_multi,
        "rigid_same_owner_draws": rigid_same_owner_total,
        "samples": report_samples,
    }


# ---------------------------------------------------------------------------
# Full pair verification.
# ---------------------------------------------------------------------------

def verify(raw, r4, vk, actor=False):
    """Full N6.2 skin Cordon verification on raw, r4 and vk: the complete
    N6.1 rigid chain retained (with the wall/occlusion/sector pins replaced
    by the actor route contract when actor=True), plus the skin marker,
    receipt, pixel, history and coverage chain and, in actor mode, the
    LEVELACTOR lifecycle proof for NPCs 34022 and 8417."""
    require(len({p.resolve() for p in (r4, vk)}) == 2, "two distinct run folders required")
    if actor:
        walk = check_actor_routes(r4, vk)
        frame_count = ACTOR_FRAME_COUNT
        completed = ACTOR_COMPLETED_FRAMES
        samples = ACTOR_SAMPLES
        flash_frames = ACTOR_FLASH_FRAMES
        sector_fn, pin_sector = None, False
    else:
        walk = n5.check_walk_routes(r4, vk)
        frame_count = FRAME_COUNT
        completed = COMPLETED_FRAMES
        samples = WALL_SAMPLES
        flash_frames = FLASH_FRAMES
        sector_fn, pin_sector = n5.n5_sector, True

    (reference, _, _, summary_r4) = live.read_run(
        r4, "r4",
        frame_count=frame_count,
        completed_frames=completed,
        samples=samples,
        validate_route=False,
        sector_fn=sector_fn,
        pin_sector=pin_sector,
    )
    (stream, _, _, summary_vk) = live.read_run(
        vk, "vk",
        frame_count=frame_count,
        completed_frames=completed,
        samples=samples,
        validate_route=False,
        sector_fn=sector_fn,
        pin_sector=pin_sector,
    )
    require(summary_r4["log_sha256"] != summary_vk["log_sha256"], "distinct runs required")
    live.agreement(reference, stream, frame_count=frame_count)
    devs = [f["dev"] for f in reference]

    log_r4 = (r4 / "game.log").read_text(errors="replace")
    log_vk = (vk / "game.log").read_text(errors="replace")

    trees_r4 = foliage.tree_rows(log_r4, "r4", devs, frame_count=frame_count)
    trees_vk = foliage.tree_rows(log_vk, "vk", devs, frame_count=frame_count)
    require(trees_r4 == trees_vk, "LEVELTREE rows differ between R4 and Vulkan")
    foliage.check_tree_frames(trees_r4, reference, "r4", frame_count=frame_count)
    foliage.check_tree_frames(trees_vk, stream, "vk", frame_count=frame_count)

    binds_r4, _ = check_binds(raw, log_r4, "r4", foliage=True)
    binds_vk, kinds_vk = check_binds(raw, log_vk, "vk", foliage=True)
    require(binds_r4 == binds_vk, "LEVELMAT bind rows differ between R4 and Vulkan")
    kind_of_shader = {row["shader"]: row["kind"] for row in binds_vk}

    skies_r4 = atmo.sky_rows(log_r4, "r4", devs, frame_count=frame_count)
    skies_vk = atmo.sky_rows(log_vk, "vk", devs, frame_count=frame_count)
    require(skies_r4 == skies_vk, "LEVELSKY rows differ between R4 and Vulkan")
    vps_r4 = atmo.vp_rows(log_r4, "r4", devs, frame_count=frame_count)
    vps_vk = atmo.vp_rows(log_vk, "vk", devs, frame_count=frame_count)
    require(vps_r4 == vps_vk, "CORDONVP rows differ between R4 and Vulkan")
    for i, row in enumerate(vps_r4):
        atmo.vp_matrix(row, "r4", i)
    for i, row in enumerate(vps_vk):
        atmo.vp_matrix(row, "vk", i)
    for i, row in enumerate(skies_r4):
        atmo.sky_vals(row, "r4", i)
    for i, row in enumerate(skies_vk):
        atmo.sky_vals(row, "vk", i)

    rigids_r4, keys_r4, issues_r4 = rigid.rigid_marker_rows(
        log_r4, "r4", devs, frame_count, control=True)
    rigids_vk, keys_vk, issues_vk = rigid.rigid_marker_rows(
        log_vk, "vk", devs, frame_count, control=False)
    rigid.check_rigid_marker_frames(rigids_r4, keys_r4, issues_r4, "r4")
    rigid.check_rigid_marker_frames(rigids_vk, keys_vk, issues_vk, "vk")
    rigid.compare_rigid_markers(rigids_r4, rigids_vk, "LEVELRIGID")
    rigid.compare_rigid_markers(keys_r4, keys_vk, "LEVELRIGIDKEY")
    # LEVELRIGIDISSUE rows are never compared (the N6.1 rule, retained).

    skins_r4, skinissues_r4 = skin_marker_rows(
        log_r4, "r4", devs, frame_count, control=True)
    skins_vk, skinissues_vk = skin_marker_rows(
        log_vk, "vk", devs, frame_count, control=False)
    check_skin_marker_frames(skins_r4, skinissues_r4, rigids_r4, "r4")
    check_skin_marker_frames(skins_vk, skinissues_vk, rigids_vk, "vk")
    compare_skin_markers(skins_r4, skins_vk)
    # LEVELSKINISSUE rows are never compared: the R4 control really issues a
    # verified subset of the skin selection in actual issue order.

    samples_static, pm = foliage.check_samples(
        raw, [r4, vk], [reference, stream], trees_vk,
        kind_of_shader, atmosphere=True, samples=samples, rigid=True, skin=True,
    )

    sky_samples = {}
    total = dict(checked=0, rim_excluded=0, max_rgb_delta=0, sky_pixels=0)
    environments = set()
    for i in samples:
        run, id_arr, _ = load_capture(r4 / "world" / f"f{i}", WIDTH, HEIGHT,
                                      foliage=True, rigid=True, skin=True)
        probe = atmo.sky_probe(
            run.raw_bytes["color"], id_arr,
            atmo.vp_matrix(vps_r4[i], "r4", i), atmo.sky_vals(skies_r4[i], "r4", i),
            f"play {i}",
        )
        sky_samples[i] = probe
        environments.add(skies_r4[i]["words"])
        total["checked"] += probe["checked"]
        total["rim_excluded"] += probe["rim_excluded"]
        total["max_rgb_delta"] = max(total["max_rgb_delta"], probe["max_rgb_delta"])
        total["sky_pixels"] += probe["sky_pixels"]
    require(total["checked"] > 0, "no aggregate sky probes outside the rim")

    if actor:
        occlusion = None
    else:
        occlusion = rigid.check_occlusion_turnover(r4, skin=True)

    rigid_report = rigid.check_rigid_samples(
        r4, vk, (rigids_r4, keys_r4), (rigids_vk, keys_vk),
        samples=samples, skin=True)
    skin_report = check_skin_samples(r4, vk, skins_r4, skins_vk, samples=samples)

    actor_report = None
    if actor:
        events_r4, unloads_r4 = parse_actor_rows(log_r4, "r4")
        events_vk, unloads_vk = parse_actor_rows(log_vk, "vk")
        compare_actor_events(events_r4, events_vk)
        targets = {}
        for target in ACTOR_OBJECTS:
            rep_r4 = check_actor_target(
                r4, reference, samples, skins_r4, events_r4, unloads_r4,
                target, "r4")
            rep_vk = check_actor_target(
                vk, stream, samples, skins_vk, events_vk, unloads_vk,
                target, "vk")
            require(rep_r4["add_frame"] == rep_vk["add_frame"]
                    and rep_r4["remove_frame"] == rep_vk["remove_frame"]
                    and rep_r4["lifetime"] == rep_vk["lifetime"],
                    f"actor_pair_lifecycle_mismatch:{target}")
            targets[str(target)] = {"r4": rep_r4, "vk": rep_vk}
        actor_report = dict(objects=targets, actor_rows=len(events_r4),
                            unload_rows_r4=len(unloads_r4),
                            unload_rows_vk=len(unloads_vk))

    return dict(
        ok=True,
        actor=actor,
        runs={"r4": summary_r4, "vk": summary_vk},
        play_frames=len(reference),
        flash_frames=flash_frames,
        completed_frames=completed,
        exact_ordered_frames=len(reference),
        capture_samples=len(samples),
        capture_files=len(samples) * len(CAPTURE_NAMES),
        walk=walk,
        bind_rows=len(binds_vk),
        bind_kinds=kinds_vk,
        leveltree_rows=len(trees_vk),
        levelsky_rows=len(skies_vk),
        cordonvp_rows=len(vps_vk),
        levelrigid_rows=len(rigids_vk),
        levelrigidkey_rows=len(keys_vk),
        levelrigidissue_rows=len(issues_r4),
        levelskin_rows=len(skins_vk),
        levelskinissue_rows=len(skinissues_r4),
        rigid_counts={"r4": rigid.rigid_marker_counts(rigids_r4, keys_r4, issues_r4),
                      "vk": rigid.rigid_marker_counts(rigids_vk, keys_vk, issues_vk)},
        skin_counts={"r4": skin_marker_counts(skins_r4, skinissues_r4),
                     "vk": skin_marker_counts(skins_vk, skinissues_vk)},
        sky_oracle=dict(per_sample=sky_samples, total=total,
                        distinct_environments=len(environments)),
        occlusion_turnover=occlusion,
        rigid=rigid_report,
        skin=skin_report,
        actor_lifecycle=actor_report,
        samples=samples_static,
        **pm,
    )


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path,
                        help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("--actor", action="store_true",
                        help="supplemental stock cordon-actor.imr actor route "
                             "(no wall/occlusion/sector pins, LEVELACTOR lifecycle)")
    args = parser.parse_args(argv)
    try:
        report = verify(args.raw, args.r4, args.vk, actor=args.actor)
        rigid.require_pathless(report)
        payload = json.dumps(report, indent=2, allow_nan=False)
    except (ValueError, OSError) as exc:
        reason = rigid.scrub_paths(str(exc), args.raw, args.r4, args.vk)
        payload = json.dumps(dict(ok=False, error=reason), indent=2, allow_nan=False)
        rigid.require_pathless(json.loads(payload), "failure")
        print(payload)
        print(f"FAIL: {reason}", file=sys.stderr)
        return 1
    print(payload)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
