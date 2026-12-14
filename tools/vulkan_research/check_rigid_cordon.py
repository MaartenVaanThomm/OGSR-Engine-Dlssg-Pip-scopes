"""Verify N6 rigid Cordon pairs (R4 vs Vulkan), strict main view.

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code), December 2026. CPU only.

Extends the N5 wall-push Cordon chain without changing it: every N5 check is
retained — level_walk route validation with the exact N4 play 1769 doorway
widths, the N3 live CORDONLIVE stream (2551 plays, 10 flash frames, 2561
completed), LEVELTREE / LEVELSKY / CORDONVP / LEVELMAT agreement, the sampled
static/foliage/sky capture checks (15 samples) and the occlusion visibility
turnover for visuals 2064/2060 — and adds the N6 M1 rigid draw stream.

Prior credits, preserved: N5 wall-push chain by Gemini 4 Hydrogen Medium
(check_walk_cordon.py); N4.2 surface and N4.3 foliage receipts by Mistral
Large 4 (mistral-large-4-0); N4.4 atmosphere by Mistral Large 4; N3 live
chain by GPT-6.3 Astra (Codex). The rigid receipt grammar is
ogsr_engine/Include/level_rigid.h (author MiMo-V2.6-Pro), inspected from DX12
commit 06b78850d together with
tools/renderer_research/level_live/level_live.py (author Mistral Large 4,
rigid mode by Mistral Large 4); the N6 rigid checker is by MiMo-V2.6-Pro.
N6.2 additive skin= parameterization (check_run_samples,
check_rigid_samples, check_occlusion_turnover) by MiMo-V2.6-Pro (Xiaomi,
T3 Code) for the skin pair checker; the defaults keep the N6.1 behaviour
unchanged.

N6.1 rigid checks against the actual Vulkan engine contract
(ogsr_engine/Include/vk_rigid.h, ogsr_engine/Include/level_rigid.h and
ogsr_engine/Layers/xrRenderPC_R4/cordon_rigid.h at 567bd4c84), fail closed
(ValueError) with no silent threshold. Contract fix by MiMo-V2.6-Pro (Xiaomi,
T3 Code), 14 December 2026:

- Both game.log files carry exactly one canonical
  LEVELRIGID <dev> main <total> <selected> <multi> <other> <history> <digest16>
  row per CORDONLIVE record (2551), in device order, main view only, and a
  complete exact LEVELRIGIDKEY <dev> main <selected> <hash16> stream on both
  streams (the producer logs one KEY row with every LEVELRIGID row, so the
  stream is mandatory, never optional). Log prefixes are allowed; malformed
  rows, duplicate, missing or reordered rows, leading-zero counts, uppercase
  digests and trailing suffixes reject. Explicit "LEVELRIGID error" /
  "LEVELRIGIDKEY error" / "LEVELRIGIDISSUE error" lines reject, and any
  "LEVELIVE error" producer failure line rejects.
- The R4 folder is the matched opaque control (-r4_rigid_control): exactly
  one "LEVELOPAQUE control=1" marker and a complete ordered
  LEVELRIGIDISSUE <dev> main <issued> <hash16> stream (one row per CORDONLIVE
  record, 2551). The Vulkan route (-vk_rigid) log carries neither; any
  LEVELOPAQUE or LEVELRIGIDISSUE row there rejects.
- LEVELRIGIDISSUE counts what R4 really issued (priority 0, pass 0) in the
  actual issue order: a verified subset of the selected stream. Per frame
  issued <= selected, the count is zero iff the hash is the empty FNV-1a64
  cbf29ce484222325, and the aggregate issued count over the run is nonzero
  and reported ("report counts"). The hash covers the issued rows as R4
  issued them. It is NEVER compared with LEVELRIGIDKEY, never with the
  sampled receipts and never across launches: R4 submits through maps keyed
  by process-local addresses, so two legitimate launches both verify while
  hashing and ordering differently.
- Per frame: total == selected+multi+other, selected <= 4096 (the dynamic
  bound; CORDONLIVE draws count static geometry only), history <= selected,
  zero selected requires the empty digest. A KEY row's count equals the
  LEVELRIGID selected count and is zero iff its hash is the empty FNV. The
  LEVELRIGID and LEVELRIGIDKEY rows of the two logs agree exactly (every
  field including digest16/hash16) for every frame, in order. LEVELRIGIDISSUE
  rows are compared against nothing.
- Each sampled capture carries main.issued, main.trees, main.rigid and the
  three planes (main.id.raw, main.color.raw, main.depth.raw); all six files
  are byte-exact across the pair.
- main.rigid is the raw level_rigid.h receipt: little-endian uint32 words,
  exactly 46 per selected draw, no header (dense ordinal, object, lifetime,
  modelLo, modelHi, child, bone, meshLo, meshHi, first, count, vertices,
  history 0/1, generation, world[16], previous[16] float bits). Parsed fail
  closed with the exact size checked against the marker's selected count
  before any unpack (no unbounded allocation): dense ordinals 0..selected-1,
  object/child/bone < 65535, lifetime > 0, model nonzero,
  0 < vertices <= 65536, count > 0 and a multiple of 3, first+count within
  the uint32 domain, history 0/1, one uniform nonzero generation per
  capture, finite affine world/previous matrices (row-major
  [3,7,11,15] = 0,0,0,1 bit patterns), history=0 keeping previous bitwise
  identical to world, and no duplicate (object,lifetime,model,child) object
  identity per view. The recomputed FNV-1a64 over the rows equals the
  LEVELRIGID digest16, the history count equals the LEVELRIGID history
  field, and the LEVELRIGIDKEY hash equals the FNV-1a64 over the ordered
  26-word per-draw key projection (ordinal, object, lifetime, modelLo,
  modelHi, child, bone, first, count, vertices, world[16]) - the sample
  receipt projection. Every run's sampled captures are verified against that
  run's own rows, so each run proves its receipts and pixel gates on its own.
- High-bit id pixels (0x80000000 | rigid ordinal) mix with the static
  planes: the ordinal must resolve to a real draw of the same frame
  (< selected), rigid pixels are foreground (opaque alpha 255, solid finite
  depth) and are excluded from the static receipt lookups; without the high
  bit an id pixel is a static visual id exactly as in N5. Hostile ids
  reject.
- History continuity is proven only where possible: between adjacent sampled
  captures (dev_b == dev_a + 1) with no unknown intermediate views in
  between, per object identity key (generation, object, lifetime, model,
  child, bone, mesh). A persistent key must carry history=1 and reuse the
  previous capture's world bit-for-bit as its previous matrix; a new key
  must not claim history; the generation may not regress between captures.
- Run coverage is nonzero and real per run: at least one rigid foreground
  pixel, one moving history draw (history=1 with previous != world), one
  moving draw actually visible in its capture's id plane, and one proven
  adjacent-frame history reuse.

The JSON report is strict (allow_nan=False) and pathless (no filesystem
paths in any key or value); verification failures print the same strict
pathless JSON with ok=false and exit 1, usage errors exit 2.

Usage:

    python -B check_rigid_cordon.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER
"""

from pathlib import Path
import argparse
import hashlib
import json
import math
import re
import struct
import sys

import numpy as np

from check_static_world import ROOT, level_catalog, require
import check_live_cordon as live
import check_foliage_cordon as foliage
import check_atmosphere_cordon as atmo
from check_surface_cordon import check_binds, load_capture
from check_world_planes import lstat_regular_file
import check_walk_cordon as n5

# N5 chain constants and helpers, reused unchanged (check_walk_cordon.py by
# Gemini 4 Hydrogen Medium).
WIDTH, HEIGHT = n5.WIDTH, n5.HEIGHT
FRAME_COUNT = n5.FRAME_COUNT
FLASH_FRAMES = n5.FLASH_FRAMES
COMPLETED_FRAMES = n5.COMPLETED_FRAMES
SAMPLES = n5.SAMPLES
n5_sector = n5.n5_sector
check_walk_routes = n5.check_walk_routes

UINT32_MAX = 0xFFFFFFFF
# level_rigid.h receipt grammar: 46 uint32 LE words per draw, no header.
RIGID_WORDS_PER_ROW = 46
RIGID_ROW_BYTES = RIGID_WORDS_PER_ROW * 4
RIGID_KEY_WORDS = 26
# Size caps before any read or unpack (no unbounded allocation).
RIGID_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate rigid dump
MAX_RIGID_DRAWS = 4096  # level_rigid.h detail::kMaxDraws
MAX_RIGID_VERTICES = 65536  # level_rigid.h detail::kMaxVertices
RIGID_ID_FLAG = 0x80000000  # id.raw high bit: low 31 bits are a rigid ordinal
RIGID_ID_MASK = 0x7FFFFFFF
# N6.2 skin ids (level_skin.h): 0xc0000000 | ordinal, a namespace above the
# rigid flag; low 30 bits are a skin draw ordinal.
SKIN_ID_FLAG = 0xC0000000
# FNV-1a64 offset basis: digest/hash of an empty word sequence.
EMPTY_FNV64 = "cbf29ce484222325"
AFFINE_ONE = 0x3F800000  # float32 1.0 bit pattern; [3,7,11] must be +0.0

# ASCII-only on purpose (\d would also accept Unicode decimal digits).
# fullmatch forbids any suffix; the per-line marker count forbids a prefix
# containing another marker. LEVELOPAQUE is the matched opaque control
# marker (cordon_rigid.h markMatchedView: "LEVELOPAQUE control=1").
RIGID_LINE_RE = re.compile(
    r"LEVELRIGID ([0-9]+) main ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) ([0-9a-f]{16})")
RIGID_KEY_LINE_RE = re.compile(
    r"LEVELRIGID(ISSUE|KEY) ([0-9]+) main ([0-9]+) ([0-9a-f]{16})")
MARKER_TOKEN_RE = re.compile(r"LEVELRIGID(?:ISSUE|KEY)?|LEVELOPAQUE")

# Strict pathless report helpers: no report string may carry a filesystem
# path; failure text is scrubbed before it enters the JSON.
_PATH_TOKEN_RE = re.compile(r"(?:[A-Za-z]:)?[\\/][^\s'\"]*")
_PATH_START_RE = re.compile(r"^[A-Za-z]:")


def _canonical_uint32(token, label, i, field):
    """Canonical bounded ASCII uint32: no leading zeros, within uint32."""
    require(token == "0" or not token.startswith("0"),
            f"{label}: LEVELRIGID {field} leading zero at {i}")
    value = int(token)
    require(value <= UINT32_MAX, f"{label}: LEVELRIGID {field} not uint32 at {i}")
    return value


def rigid_marker_rows(text, label, devs, frame_count=None, control=False):
    """Strictly parse the rigid marker streams of one game.log: exactly one
    marker per physical line, LEVELRIGID and LEVELRIGIDKEY mandatory (one row
    per CORDONLIVE in device order, view main, in both logs), LEVELRIGIDISSUE
    mandatory in the matched opaque control (control=True) and strictly
    absent otherwise, exactly one "LEVELOPAQUE control=1" marker in the
    control and none otherwise. Rejects malformed, duplicate, missing or
    reordered rows, explicit "<marker> error" lines and any "LEVELIVE error"
    producer failure line. The KEY row count is the selected count; the ISSUE
    row count is the really issued count (a subset of selected)."""
    if frame_count is None:
        frame_count = len(devs)
    require(len(devs) == frame_count, f"{label}: dev count {len(devs)}")
    rigids, keys, issues, opaque = [], [], [], []
    for i, line in enumerate(text.splitlines()):
        require("LEVELIVE error" not in line,
                f"{label}: explicit LEVELIVE error line at {i}")
        tokens = MARKER_TOKEN_RE.findall(line)
        if not tokens:
            continue
        require(len(tokens) == 1, f"{label}: multiple rigid markers on line {i}")
        marker = tokens[0]
        start = line.index(marker)
        tail = line[start:]
        rest = tail[len(marker):]
        if marker == "LEVELOPAQUE":
            require(tail == "LEVELOPAQUE control=1",
                    f"{label}: malformed LEVELOPAQUE line at {i}")
            opaque.append(i)
            continue
        require(not re.fullmatch(r" error.*", rest),
                f"{label}: explicit {marker} error line at {i}")
        if marker == "LEVELRIGID":
            match = RIGID_LINE_RE.fullmatch(tail)
            require(match, f"{label}: malformed LEVELRIGID line at {i}")
            dev, total, selected, multi, other, history, digest = match.groups()
            rigids.append(dict(
                dev=_canonical_uint32(dev, label, i, "dev"),
                total=_canonical_uint32(total, label, i, "total"),
                selected=_canonical_uint32(selected, label, i, "selected"),
                multi=_canonical_uint32(multi, label, i, "multi"),
                other=_canonical_uint32(other, label, i, "other"),
                history=_canonical_uint32(history, label, i, "history"),
                digest=digest))
        else:
            match = RIGID_KEY_LINE_RE.fullmatch(tail)
            require(match, f"{label}: malformed {marker} line at {i}")
            tag, dev, count, hash16 = match.groups()
            row = dict(
                dev=_canonical_uint32(dev, label, i, "dev"),
                count=_canonical_uint32(count, label, i, "count"),
                hash16=hash16)
            (keys if tag == "KEY" else issues).append(row)
    require(len(rigids) == frame_count, f"{label}: LEVELRIGID stream length {len(rigids)}")
    require(len(keys) == frame_count, f"{label}: LEVELRIGIDKEY stream length {len(keys)}")
    if control:
        require(len(issues) == frame_count,
                f"{label}: LEVELRIGIDISSUE stream length {len(issues)}")
        require(len(opaque) == 1,
                f"{label}: LEVELOPAQUE control=1 count {len(opaque)}")
    else:
        require(not issues, f"{label}: LEVELRIGIDISSUE rows in non-control log")
        require(not opaque, f"{label}: LEVELOPAQUE rows in non-control log")
    for name, rows in (("LEVELRIGID", rigids), ("LEVELRIGIDKEY", keys),
                       ("LEVELRIGIDISSUE", issues)):
        for i, (row, dev) in enumerate(zip(rows, devs)):
            require(row["dev"] == dev, f"{label}: {name} dev/order mismatch at {i}")
    return rigids, keys, issues


def check_rigid_marker_frames(rigids, keys, issues, label):
    """Per-frame rigid marker invariants for every CORDONLIVE frame of one
    stream: total == selected+multi+other, selected bounded by the 4096
    dynamic limit, history bounded by selected, zero selected requires the
    empty digest. The mandatory KEY rows match the LEVELRIGID selected count
    and carry the empty hash iff their count is zero. The control's ISSUE rows
    are a verified subset of the selection in actual issue order: issued <=
    selected, empty hash iff zero issued, and a nonzero aggregate issued count
    over the whole stream. The ISSUE hash is NEVER compared with the KEY hash
    or any receipt: R4 really issues a subset of the structural selection in
    an order that can differ between launches (cordon_rigid.h commitControl,
    vk_rigid.h matchIssued)."""
    require(rigids, f"{label}: LEVELRIGID stream empty")
    require(keys, f"{label}: LEVELRIGIDKEY stream empty")
    require(len(keys) == len(rigids),
            f"{label}: LEVELRIGIDKEY stream length {len(keys)}")
    require(len(issues) in (0, len(rigids)),
            f"{label}: LEVELRIGIDISSUE stream length {len(issues)}")
    for i, r in enumerate(rigids):
        require(r["total"] == r["selected"] + r["multi"] + r["other"],
                f"{label}: levelrigid sum mismatch at {i}")
        require(r["selected"] <= MAX_RIGID_DRAWS,
                f"{label}: levelrigid selected exceeds 4096 at {i}")
        require(r["history"] <= r["selected"],
                f"{label}: levelrigid history exceeds selected at {i}")
        if r["selected"] == 0:
            require(r["digest"] == EMPTY_FNV64,
                    f"{label}: levelrigid zero selected digest at {i}")
    for i, (k, r) in enumerate(zip(keys, rigids)):
        require(k["count"] == r["selected"],
                f"{label}: LEVELRIGIDKEY selected mismatch at {i}")
        require((k["count"] == 0) == (k["hash16"] == EMPTY_FNV64),
                f"{label}: LEVELRIGIDKEY count/hash iff at {i}")
    for i, (issue, r) in enumerate(zip(issues, rigids)):
        require(issue["count"] <= r["selected"],
                f"{label}: LEVELRIGIDISSUE issued exceeds selected at {i}")
        require((issue["count"] == 0) == (issue["hash16"] == EMPTY_FNV64),
                f"{label}: LEVELRIGIDISSUE count/hash iff at {i}")
    if issues:
        require(sum(row["count"] for row in issues) > 0,
                f"{label}: LEVELRIGIDISSUE aggregate count zero")


def rigid_marker_counts(rigids, keys, issues):
    """Report counts of one log's rigid streams for the JSON report: row
    counts per marker and the summed count fields (the ISSUE aggregate is the
    really issued rigid calls of the run)."""
    return dict(
        frames=len(rigids),
        total=sum(r["total"] for r in rigids),
        selected=sum(r["selected"] for r in rigids),
        multi=sum(r["multi"] for r in rigids),
        other=sum(r["other"] for r in rigids),
        history=sum(r["history"] for r in rigids),
        levelrigidkey_rows=len(keys),
        key_selected=sum(k["count"] for k in keys),
        levelrigidissue_rows=len(issues),
        issued=sum(i["count"] for i in issues),
        issue_frames_below_selected=sum(
            1 for i, r in zip(issues, rigids) if i["count"] < r["selected"]),
        issue_zero_frames=sum(1 for i in issues if i["count"] == 0))


def compare_rigid_markers(rows_a, rows_b, name):
    """Exact ordered agreement of one marker stream between the two logs,
    every field including the digest, for every frame. Used for LEVELRIGID
    and LEVELRIGIDKEY only: LEVELRIGIDISSUE rows are never compared across
    logs or launches (R4 really issues a subset in an order that can differ
    between legitimate launches)."""
    require(len(rows_a) == len(rows_b),
            f"{name} rows differ between R4 and Vulkan (stream length)")
    for i, (a, b) in enumerate(zip(rows_a, rows_b)):
        require(a == b, f"{name} rows differ between R4 and Vulkan at frame {i}")


def fnv_words(rows):
    """FNV-1a64 over little-endian uint32 words in row order: the digest
    defined by level_rigid.h receipt()."""
    payload = b"".join(struct.pack(f"<{len(row)}I", *row) for row in rows)
    return level_catalog.fnv1a64(payload)


def rigid_key_hash(rows):
    """FNV-1a64 over the ordered 26-word per-draw key projection (ordinal,
    object, lifetime, modelLo, modelHi, child, bone, first, count, vertices,
    world[16]) - the LEVELRIGIDKEY/LEVELRIGIDISSUE hash input."""
    projection = [
        (r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[9], r[10], r[11]) + tuple(r[14:30])
        for r in rows
    ]
    return fnv_words(projection)


def _f32_bits_finite(word):
    return math.isfinite(struct.unpack("<f", struct.pack("<I", word))[0])


def parse_rigid_receipt(data, label):
    """Parse the whole main.rigid grammar fail closed: concatenated
    little-endian uint32 words, exactly 46 per draw, no header. Structural
    rules per level_rigid.h: dense ordinals, object/child/bone < 65535,
    lifetime > 0, model nonzero, 0 < vertices <= 65536, count > 0 and a
    multiple of 3, first+count within the uint32 domain, history 0/1, one
    uniform nonzero generation per capture, finite affine world/previous
    matrices, history=0 keeps previous bitwise identical to world, and no
    duplicate (object,lifetime,model,child) object identity per view."""
    require(len(data) <= RIGID_MAX_BYTES, f"rigid_oversize:{label}:{len(data)}")
    require(len(data) % 4 == 0, f"rigid_size_not_word_aligned:{label}:{len(data)}")
    require(len(data) % RIGID_ROW_BYTES == 0,
            f"rigid_size_not_row_aligned:{label}:{len(data)}")
    words = struct.unpack(f"<{len(data) // 4}I", data)
    rows = []
    seen_keys = set()
    for idx in range(len(words) // RIGID_WORDS_PER_ROW):
        row = words[idx * RIGID_WORDS_PER_ROW:(idx + 1) * RIGID_WORDS_PER_ROW]
        tag = f"{label}:draw{idx}"
        require(row[0] == idx, f"rigid_non_dense_ordinal:{tag}:{row[0]}")
        object_id, lifetime = row[1], row[2]
        model = row[3] | (row[4] << 32)
        child, bone = row[5], row[6]
        first, count, vertices, history, gen = row[9], row[10], row[11], row[12], row[13]
        require(object_id < 65535, f"rigid_object_out_of_range:{tag}:{object_id}")
        require(lifetime != 0, f"rigid_zero_lifetime:{tag}")
        require(model != 0, f"rigid_zero_model:{tag}")
        require(child < 65535 and bone < 65535,
                f"rigid_child_bone_out_of_range:{tag}:{child},{bone}")
        require(0 < vertices <= MAX_RIGID_VERTICES,
                f"rigid_vertices_out_of_range:{tag}:{vertices}")
        require(count > 0 and count % 3 == 0,
                f"rigid_count_not_positive_multiple_of_3:{tag}:{count}")
        require(first + count <= UINT32_MAX + 1,
                f"rigid_first_count_uint32_overflow:{tag}:{first}+{count}")
        require(history in (0, 1), f"rigid_history_not_0_or_1:{tag}:{history}")
        require(gen != 0, f"rigid_zero_generation:{tag}")
        if rows:
            require(gen == rows[0][13],
                    f"rigid_generation_mismatch:{tag}:{gen}!={rows[0][13]}")
        world, previous = row[14:30], row[30:46]
        require(all(_f32_bits_finite(w) for w in world)
                and all(_f32_bits_finite(w) for w in previous),
                f"rigid_nonfinite_matrix:{tag}")
        require(world[3] == 0 and world[7] == 0 and world[11] == 0
                and world[15] == AFFINE_ONE, f"rigid_world_not_affine:{tag}")
        require(previous[3] == 0 and previous[7] == 0 and previous[11] == 0
                and previous[15] == AFFINE_ONE, f"rigid_previous_not_affine:{tag}")
        require(history != 0 or tuple(previous) == tuple(world),
                f"rigid_no_history_previous_differs:{tag}")
        key = (object_id, lifetime, model, child)
        require(key not in seen_keys, f"rigid_duplicate_draw_key:{tag}")
        seen_keys.add(key)
        rows.append(tuple(row))
    return rows


def check_rigid_receipt(data, rrow, krow, label):
    """Reconcile one sampled main.rigid receipt with its run's LEVELRIGID and
    LEVELRIGIDKEY rows: exact size vs the selected count before any unpack,
    full grammar, history count, the FNV digest against the marker and the
    26-word key projection hash against the KEY row (the sample receipt
    projection). The LEVELRIGIDISSUE rows never take part: the issue hash
    covers a different, launch-dependent subset in actual issue order."""
    selected = rrow["selected"]
    require(selected <= MAX_RIGID_DRAWS,
            f"levelrigid_selected_exceeds_limit:{label}:{selected}")
    require(krow is not None, f"levelrigidkey_missing:{label}")
    require(len(data) == selected * RIGID_ROW_BYTES,
            f"levelrigid_receipt_size_mismatch:{label}:{len(data)}!={selected * RIGID_ROW_BYTES}")
    rows = parse_rigid_receipt(data, label)
    history = sum(1 for r in rows if r[12] == 1)
    require(history == rrow["history"],
            f"levelrigid_history_mismatch:{label}:{history}!={rrow['history']}")
    digest = fnv_words(rows)
    require(digest == rrow["digest"],
            f"levelrigid_digest_mismatch:{label}:{digest}!={rrow['digest']}")
    khash = rigid_key_hash(rows)
    require(krow["count"] == selected,
            f"levelrigidkey_selected_mismatch:{label}:{krow['count']}!={selected}")
    require(khash == krow["hash16"],
            f"levelrigidkey_hash_mismatch:{label}:{khash}!={krow['hash16']}")
    return rows


def check_history_continuity(entries):
    """Validate history continuity where it is provable and return the number
    of proven adjacent reuses. entries: (play, dev, rows) for the sampled
    captures of one run. Adjacent captures (dev_b == dev_a + 1) have no
    unknown intermediate views, so the draw key (generation, object, lifetime,
    model, child, bone, mesh) is object identity: a persistent key must carry
    history=1 and reuse the previous capture's world bit-for-bit as its
    previous matrix, a new key must not claim history, and the generation may
    not regress between captures. Gaps between sampled captures never
    compare."""
    ordered = sorted(entries, key=lambda e: e[1])
    proven = 0
    for (play_a, dev_a, rows_a), (play_b, dev_b, rows_b) in zip(ordered, ordered[1:]):
        gen_a = rows_a[0][13] if rows_a else None
        gen_b = rows_b[0][13] if rows_b else None
        if gen_a is not None and gen_b is not None:
            require(gen_b >= gen_a,
                    f"rigid_generation_regression:play{play_a}->play{play_b}:{gen_b}<{gen_a}")
        if dev_b != dev_a + 1:
            continue
        prev_world = {(r[13],) + tuple(r[1:9]): tuple(r[14:30]) for r in rows_a}
        for r in rows_b:
            key = (r[13],) + tuple(r[1:9])
            if key in prev_world:
                require(r[12] == 1,
                        f"rigid_history_missing_for_persistent_key:play{play_b}:draw{r[0]}")
                require(tuple(r[30:46]) == prev_world[key],
                        f"rigid_history_without_adjacent_proof:play{play_b}:draw{r[0]}")
                proven += 1
            else:
                require(r[12] == 0,
                        f"rigid_history_on_new_key:play{play_b}:draw{r[0]}")
    return proven


def check_run_samples(folder, rigids, keys, samples=SAMPLES,
                      width=WIDTH, height=HEIGHT, skin=False):
    """Validate one run's sampled rigid captures independently against that
    run's own LEVELRIGID/LEVELRIGIDKEY rows (the samples of each real run
    verify on their own, without any cross-run comparison). Per sample:
    main.issued, main.trees, main.rigid and the three planes present with
    exact sizes, main.rigid reconciles with the run's LEVELRIGID row and the
    LEVELRIGIDKEY row (digest + sample receipt projection), and the high-bit
    id pixels resolve to real rigid draws of the same frame with opaque alpha
    and solid depth. Across the run: history continuity where possible and
    nonzero real visible rigid motion coverage. With skin=True (N6.2,
    MiMo-V2.6-Pro) skin ids (0xc0000000 | ordinal) are a separate namespace
    and are excluded from the rigid decode (check_skin_cordon validates
    them); the default keeps the strict N6.1 behaviour unchanged."""
    require(samples, "no rigid samples")
    require(max(samples) < len(rigids), "rigid samples beyond marker stream")
    require(len(keys) == len(rigids), "rigid key stream length")
    names = ("main.issued", "main.trees", "main.rigid",
             "main.id.raw", "main.color.raw", "main.depth.raw")
    world = folder / "world"
    require({p.name for p in world.iterdir()} == {f"f{i}" for i in samples},
            "capture set")
    plane_bytes = width * height * 4
    totals = dict(rigid_pixels=0, moving_draws=0, visible_moving_draws=0)
    entries = []
    per_sample = {}
    for i in samples:
        label = f"play {i}"
        rrow = rigids[i]
        krow = keys[i]
        require(rrow["selected"] <= MAX_RIGID_DRAWS,
                f"levelrigid_selected_exceeds_limit:{label}:{rrow['selected']}")
        cap = world / f"f{i}"
        got = {}
        for name in names:
            path = cap / name
            st, err = lstat_regular_file(path)
            require(err is None and st is not None, f"{label}: {name} missing")
            if name.endswith(".raw"):
                require(st.st_size == plane_bytes,
                        f"{label}: {name} wrong size {st.st_size}")
            else:
                require(st.st_size <= RIGID_MAX_BYTES,
                        f"{label}: {name} exceeds size cap")
            got[name] = path.read_bytes()
        rows = check_rigid_receipt(got["main.rigid"], rrow, krow, label)
        id_arr = np.frombuffer(got["main.id.raw"], dtype="<u4")
        color = np.frombuffer(got["main.color.raw"], dtype=np.uint8).reshape(-1, 4)
        depth = np.frombuffer(got["main.depth.raw"], dtype="<f4")
        if skin:
            # Skin ids carry both high bits; take them out of the rigid
            # namespace before the rigid ordinal decode.
            rigid_mask = (id_arr >= RIGID_ID_FLAG) & (id_arr < SKIN_ID_FLAG)
        else:
            rigid_mask = id_arr >= RIGID_ID_FLAG
        ordinals = id_arr[rigid_mask] & RIGID_ID_MASK
        max_ordinal = int(ordinals.max()) if ordinals.size else -1
        require(max_ordinal < rrow["selected"],
                f"rigid_id_ordinal_out_of_range:{label}:max={max_ordinal}"
                f":selected={rrow['selected']}")
        alpha_bad = int(np.count_nonzero(color[rigid_mask][:, 3] != 255))
        require(alpha_bad == 0, f"rigid_alpha_not_255:{label}:pixels={alpha_bad}")
        rigid_depth = depth[rigid_mask]
        depth_bad = int(np.count_nonzero(
            (~np.isfinite(rigid_depth)) | (rigid_depth < 0.0) | (rigid_depth > 1.0)
            | (rigid_depth == np.float32(1.0))))
        require(depth_bad == 0, f"rigid_depth_invalid:{label}:pixels={depth_bad}")
        visible_ordinals = {int(o) for o in ordinals.tolist()}
        moving = [r for r in rows if r[12] == 1 and tuple(r[14:30]) != tuple(r[30:46])]
        visible_moving = sum(1 for r in moving if r[0] in visible_ordinals)
        totals["rigid_pixels"] += int(rigid_mask.sum())
        totals["moving_draws"] += len(moving)
        totals["visible_moving_draws"] += visible_moving
        entries.append((i, rrow["dev"], rows))
        per_sample[i] = dict(
            dev=rrow["dev"],
            draws=len(rows),
            history=rrow["history"],
            moving_draws=len(moving),
            visible_moving_draws=visible_moving,
            rigid_pixels=int(rigid_mask.sum()),
            visible_rigid_ordinals=len(visible_ordinals),
            digest=fnv_words(rows),
            key_hash=rigid_key_hash(rows),
            sha256={name: hashlib.sha256(got[name]).hexdigest()
                    for name in names},
        )
    proven = check_history_continuity(entries)
    require(totals["rigid_pixels"] > 0, "no_rigid_foreground_across_run")
    require(totals["moving_draws"] > 0, "no_moving_history_across_run")
    require(totals["visible_moving_draws"] > 0,
            "no_visible_rigid_motion_across_run")
    require(proven > 0, "no_adjacent_history_proof_across_run")
    return dict(samples=per_sample,
                totals=dict(totals, adjacent_history_proofs=proven))


def check_rigid_samples(r4, vk, rows_r4, rows_vk, samples=SAMPLES,
                        width=WIDTH, height=HEIGHT, skin=False):
    """Validate the sampled rigid captures of one R4 vs Vulkan pair. The six
    capture files are byte-exact across the pair (strict paired stream), and
    each run's samples are then verified independently against that run's own
    LEVELRIGID/LEVELRIGIDKEY rows (check_run_samples), so a single run
    proves its receipt projection and pixel gates on its own. skin= is passed
    through to check_run_samples (N6.2, MiMo-V2.6-Pro)."""
    require(samples, "no rigid samples")
    names = ("main.issued", "main.trees", "main.rigid",
             "main.id.raw", "main.color.raw", "main.depth.raw")
    for i in samples:
        label = f"play {i}"
        for name in names:
            path_r4 = r4 / "world" / f"f{i}" / name
            path_vk = vk / "world" / f"f{i}" / name
            st_r4, err_r4 = lstat_regular_file(path_r4)
            st_vk, err_vk = lstat_regular_file(path_vk)
            require(err_r4 is None and st_r4 is not None
                    and err_vk is None and st_vk is not None,
                    f"{label}: {name} missing")
            require(path_r4.read_bytes() == path_vk.read_bytes(),
                    f"{label}: {name} bytes differ across pair")
    report_r4 = check_run_samples(r4, rows_r4[0], rows_r4[1],
                                  samples=samples, width=width, height=height,
                                  skin=skin)
    report_vk = check_run_samples(vk, rows_vk[0], rows_vk[1],
                                  samples=samples, width=width, height=height,
                                  skin=skin)
    return dict(runs={"r4": report_r4, "vk": report_vk},
                paired_capture_files=len(samples) * len(names))


def _visual_occlusion_state(folder, play, visual_id, skin=False):
    """N5 occlusion probe on a rigid-aware capture load: the N6 captures also
    carry main.rigid (and, with skin=True, main.skin) and mix high-bit rigid
    and skin ids into the id plane."""
    run, id_arr, _ = load_capture(folder / "world" / f"f{play}", WIDTH, HEIGHT,
                                  foliage=True, rigid=True, skin=skin)
    pixels = int(np.count_nonzero(id_arr == (visual_id + 1)))
    issued = any(row[1] == visual_id for row in run.rows)
    return dict(pixels=pixels, issued=issued)


def check_occlusion_turnover(folder, skin=False):
    """N5 occlusion visibility turnover for visuals 2064 and 2060, retained
    verbatim with the rigid-aware capture load."""
    v2064 = {p: _visual_occlusion_state(folder, p, 2064, skin=skin) for p in (1900, 1972)}
    require(v2064[1900]["pixels"] > 0 and v2064[1900]["issued"], "visual 2064 not visible at play 1900")
    require(v2064[1972]["pixels"] == 0 and not v2064[1972]["issued"], "visual 2064 not occluded at play 1972")

    v2060 = {p: _visual_occlusion_state(folder, p, 2060, skin=skin) for p in (1972, 2125, 2500)}
    require(v2060[1972]["pixels"] > 0 and v2060[1972]["issued"], "visual 2060 not visible at play 1972")
    require(v2060[2125]["pixels"] == 0 and not v2060[2125]["issued"], "visual 2060 not occluded at play 2125")
    require(v2060[2500]["pixels"] > 0 and v2060[2500]["issued"], "visual 2060 not visible again at play 2500")

    return {"2064": v2064, "2060": v2060}


def verify(raw, r4, vk):
    """Full N6 rigid Cordon verification on raw, r4 and vk: the complete N5
    wall-push chain retained, plus the rigid marker/receipt/id/history chain."""
    require(len({p.resolve() for p in (r4, vk)}) == 2, "two distinct run folders required")
    walk = check_walk_routes(r4, vk)

    (reference, _, _, summary_r4) = live.read_run(
        r4, "r4",
        frame_count=FRAME_COUNT,
        completed_frames=COMPLETED_FRAMES,
        samples=SAMPLES,
        validate_route=False,
        sector_fn=n5_sector,
    )
    (stream, _, _, summary_vk) = live.read_run(
        vk, "vk",
        frame_count=FRAME_COUNT,
        completed_frames=COMPLETED_FRAMES,
        samples=SAMPLES,
        validate_route=False,
        sector_fn=n5_sector,
    )
    require(summary_r4["log_sha256"] != summary_vk["log_sha256"], "distinct runs required")
    live.agreement(reference, stream, frame_count=FRAME_COUNT)
    devs = [f["dev"] for f in reference]

    log_r4 = (r4 / "game.log").read_text(errors="replace")
    log_vk = (vk / "game.log").read_text(errors="replace")

    trees_r4 = foliage.tree_rows(log_r4, "r4", devs, frame_count=FRAME_COUNT)
    trees_vk = foliage.tree_rows(log_vk, "vk", devs, frame_count=FRAME_COUNT)
    require(trees_r4 == trees_vk, "LEVELTREE rows differ between R4 and Vulkan")
    foliage.check_tree_frames(trees_r4, reference, "r4", frame_count=FRAME_COUNT)
    foliage.check_tree_frames(trees_vk, stream, "vk", frame_count=FRAME_COUNT)

    binds_r4, _ = check_binds(raw, log_r4, "r4", foliage=True)
    binds_vk, kinds_vk = check_binds(raw, log_vk, "vk", foliage=True)
    require(binds_r4 == binds_vk, "LEVELMAT bind rows differ between R4 and Vulkan")
    kind_of_shader = {row["shader"]: row["kind"] for row in binds_vk}

    skies_r4 = atmo.sky_rows(log_r4, "r4", devs, frame_count=FRAME_COUNT)
    skies_vk = atmo.sky_rows(log_vk, "vk", devs, frame_count=FRAME_COUNT)
    require(skies_r4 == skies_vk, "LEVELSKY rows differ between R4 and Vulkan")
    vps_r4 = atmo.vp_rows(log_r4, "r4", devs, frame_count=FRAME_COUNT)
    vps_vk = atmo.vp_rows(log_vk, "vk", devs, frame_count=FRAME_COUNT)
    require(vps_r4 == vps_vk, "CORDONVP rows differ between R4 and Vulkan")
    for i, row in enumerate(vps_r4):
        atmo.vp_matrix(row, "r4", i)
    for i, row in enumerate(vps_vk):
        atmo.vp_matrix(row, "vk", i)
    for i, row in enumerate(skies_r4):
        atmo.sky_vals(row, "r4", i)
    for i, row in enumerate(skies_vk):
        atmo.sky_vals(row, "vk", i)

    rigids_r4, keys_r4, issues_r4 = rigid_marker_rows(
        log_r4, "r4", devs, FRAME_COUNT, control=True)
    rigids_vk, keys_vk, issues_vk = rigid_marker_rows(
        log_vk, "vk", devs, FRAME_COUNT, control=False)
    check_rigid_marker_frames(rigids_r4, keys_r4, issues_r4, "r4")
    check_rigid_marker_frames(rigids_vk, keys_vk, issues_vk, "vk")
    compare_rigid_markers(rigids_r4, rigids_vk, "LEVELRIGID")
    compare_rigid_markers(keys_r4, keys_vk, "LEVELRIGIDKEY")
    # LEVELRIGIDISSUE rows are never compared: the R4 control really issues a
    # verified subset of the selection in actual issue order, whose hash and
    # order can differ between launches and from the canonical KEY stream.

    samples, pm = foliage.check_samples(
        raw, [r4, vk], [reference, stream], trees_vk,
        kind_of_shader, atmosphere=True, samples=SAMPLES, rigid=True,
    )

    sky_samples = {}
    total = dict(checked=0, rim_excluded=0, max_rgb_delta=0, sky_pixels=0)
    environments = set()
    for i in SAMPLES:
        run, id_arr, _ = load_capture(r4 / "world" / f"f{i}", WIDTH, HEIGHT,
                                      foliage=True, rigid=True)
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

    occlusion = check_occlusion_turnover(r4)
    rigid_report = check_rigid_samples(r4, vk, (rigids_r4, keys_r4),
                                       (rigids_vk, keys_vk), samples=SAMPLES)

    return dict(
        ok=True,
        runs={"r4": summary_r4, "vk": summary_vk},
        play_frames=len(reference),
        flash_frames=FLASH_FRAMES,
        completed_frames=COMPLETED_FRAMES,
        exact_ordered_frames=len(reference),
        capture_samples=len(SAMPLES),
        capture_files=len(SAMPLES) * 6,
        walk=walk,
        bind_rows=len(binds_vk),
        bind_kinds=kinds_vk,
        leveltree_rows=len(trees_vk),
        levelsky_rows=len(skies_vk),
        cordonvp_rows=len(vps_vk),
        levelrigid_rows=len(rigids_vk),
        levelrigidkey_rows=len(keys_vk),
        levelrigidissue_rows=len(issues_r4),
        rigid_counts={"r4": rigid_marker_counts(rigids_r4, keys_r4, issues_r4),
                      "vk": rigid_marker_counts(rigids_vk, keys_vk, issues_vk)},
        sky_oracle=dict(per_sample=sky_samples, total=total,
                        distinct_environments=len(environments)),
        occlusion_turnover=occlusion,
        rigid=rigid_report,
        samples=samples,
        **pm,
    )


def scrub_paths(text, *roots):
    """Replace run folder paths and any path-looking token with @PATH@ so the
    failure JSON is as pathless as the success report."""
    for root in roots:
        forms = dict.fromkeys((str(root), str(Path(root)), str(Path(root).resolve())))
        for form in forms:
            if form:
                text = text.replace(form, "@PATH@")
    return _PATH_TOKEN_RE.sub("@PATH@", text)


def require_pathless(obj, where="report"):
    """Strict pathless check: no report string may contain a filesystem path."""
    if isinstance(obj, str):
        require(not _PATH_TOKEN_RE.search(obj) and not _PATH_START_RE.match(obj),
                f"report path string at {where}")
    elif isinstance(obj, dict):
        for key, value in obj.items():
            require_pathless(key, f"{where}.key")
            require_pathless(value, f"{where}.{key}")
    elif isinstance(obj, (list, tuple)):
        for n, value in enumerate(obj):
            require_pathless(value, f"{where}[{n}]")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path,
                        help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    args = parser.parse_args(argv)
    try:
        report = verify(args.raw, args.r4, args.vk)
        require_pathless(report)
        payload = json.dumps(report, indent=2, allow_nan=False)
    except (ValueError, OSError) as exc:
        reason = scrub_paths(str(exc), args.raw, args.r4, args.vk)
        payload = json.dumps(dict(ok=False, error=reason), indent=2, allow_nan=False)
        require_pathless(json.loads(payload), "failure")
        print(payload)
        print(f"FAIL: {reason}", file=sys.stderr)
        return 1
    print(payload)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
