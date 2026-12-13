#!/usr/bin/env python3
"""Offline validator for N3 live level diagnostics (LEVELIVE logs and f<play> dumps).

Python 3.11 + NumPy. CPU only. No D3D/DXGI/Vulkan dependencies.

Validates:

- LEVELIVE view rows: exact field format, canonical decimal uint32 fields,
  sector -1 or uint32, optional pip then main per device frame, main required,
  chronological gapless main plays 0..--last (no duplicates or reordering),
  pip play/dev matched to its main, contiguous device frames inside the play
  span (UINT32_MAX edge rows allowed with loading gaps), single generation > 0,
  bounded dimensions, lowercase 16-hex FNV-1a64 digest, 16 lowercase hex8 VP
  words parsed as big-endian uint32 float32 bit strings (finite), non-stale
  camera across sampled main frames, UINT32_MAX rows only at the edges.
- LEVELIVE present rows (native log only): exactly one after each main view
  and before the next view row, main and optional pip draw counts and digests
  matched against the view rows, import=0, no R4 presents anywhere. The R4
  control log (--other-log) must not contain any LEVELIVE present row.
- Any LEVELIVE error line fails immediately.
- The dump root holds exactly the f<play> folders for --frames (no more, no
  less); each sampled folder holds exactly 4 files per view actually logged at
  that play (main only when no pip was logged, so no pip files then).
- Pair mode (--other-log/--other-dump): all rows with play != UINT32_MAX must
  be exactly equal (keys and values) across both runs.
- Sampled f<play> files validate as N2 (tightly packed width*height*4 raws,
  id/color/depth semantics, LF receipts with dense ordinals from 0) and
  receipts recompute the FNV-1a64 digest; receipt and raw bytes must match
  byte-for-byte across both runs. Unreadable or length-invalid files fail
  through the JSON report without large rereads. One frame is processed at a
  time so many frames never hold many raw arrays simultaneously.
- --require-issue (pair-only): the R4 control log must carry exactly one
  ordered LEVELISSUE <dev> <main|pip> <selectedCount> <digest16>
  <progressiveCount> <progDigest16> <allStaticSubmittedCount> row per
  LEVELIVE view row, in the same (dev, view) order; the native log must not
  carry any LEVELISSUE row. selectedCount/digest16 must match the paired
  LEVELIVE view row exactly (including UINT32_MAX edge frames) and
  selectedCount + progressiveCount <= allStaticSubmittedCount.
- --require-lod (implies --require-issue): each log must additionally carry
  exactly one ordered LEVELLOD <dev> <main|pip> <progressiveCount>
  <progDigest16> row per LEVELIVE view row, in the same (dev, view) order.
  LEVELLOD progressive count/digest must match the R4 LEVELISSUE progressive
  count/digest for the same view, and LEVELLOD rows must match between runs
  for every active play key (play != UINT32_MAX).
- --surface (pair-only; implies --require-lod and --require-issue): N4 M2
  surface mode. Because progressive submissions now overlap the selected
  ones, the issue check becomes selected <= submitted AND
  progressive <= submitted (instead of selected + progressive <= submitted).
  Each log must carry exactly one LEVELTEX begin/ready/unload cycle whose
  ready texture count equals the begin textures count, and exactly one
  ordered LEVELMAT bind <shader> <kind> <base> <mask> <r> <g> <b> <a>
  <scale> <alphaRef> row per shader id 1..shaders-1, positioned after
  LEVELTEX ready and before LEVELTEX unload. Kinds must be 0..3, all six
  image ids in range (< textures), scale finite and > 0, alphaRef finite in
  [0, 1], and the rows must agree exactly between both runs. Every receipt
  material id must resolve to one of those bind rows. Per sampled pixel the
  packed material RGB rule is replaced by: foreground alpha byte exactly
  255, the id visual resolves to a receipt, and diagnostic (kind 0) pixels
  are exactly magenta RGB (255, 0, 255); background stays zero and id/depth
  semantics are unchanged. The report carries per sampled view per-kind
  visible pixel counts (including diagnostic). No colour tolerances.
- --foliage (pair-only; implies --surface and therefore --require-lod and
  --require-issue): N4 M3 foliage mode. Each log must carry exactly one
  ordered LEVELTREE <dev> <main|pip> <batches> <instances> <hash16>
  <zeroTriangles> row per LEVELIVE view row in the same (dev, view) order,
  and the R4 control log must additionally carry exactly one ordered
  LEVELTREEISSUE row per view row (none in the native log). LEVELTREEISSUE
  must match the paired control LEVELTREE row exactly (batches, instances,
  digest, zeroTriangles), and LEVELTREE rows must match between runs for
  every active play key (play != UINT32_MAX); zero batches require the
  empty digest cbf29ce484222325. In this mode every sampled view also holds
  a <view>.trees binary receipt (concatenated little-endian uint32 words,
  exactly the hash input: per batch ordinal, lod bit pattern (-1 =
  0xffffffff), instance count, then 16 uint32 LE float-bit words per
  instance; no header): the whole grammar is parsed, ordinals index the
  ENTIRE matching .issued (all selected draws including non-trees, so they
  need not be dense) and must be strictly increasing, unique and < the
  view's whole selected draw count, counts nonzero, payload floats finite,
  totals and the recomputed FNV-1a64 digest must match the paired LEVELTREE
  row, tree batches must not exceed the view's selected draws (checked for
  every view, including unsampled ones without a .trees receipt), and the
  bytes must be identical across both runs. Explicit
  "LEVELTREE error" / "LEVELTREEISSUE error" lines are rejected even without
  the flag. Without --foliage the run is unchanged and any .trees file in a
  sample directory fails as an extra entry.
- --atmosphere (pair-only; implies --foliage and therefore --surface,
  --require-lod and --require-issue): N4 M4 atmosphere mode. Each log must
  carry exactly one ordered LEVELSKY <dev> <main|pip> <17 lowercase hex8
  words> row per LEVELIVE view row in the same (dev, view) order, the 17
  words being the big-endian uint32 float32 bits of sky[3], fogNear,
  fog[3], fogFar, sun[3], direction[3], ambient[3] (pad fields excluded).
  All words must be finite, sky/fog/sun/ambient components nonnegative,
  fogNear >= 0, fogFar > fogNear and direction nonzero; LEVELSKY rows must
  match bit-for-bit between runs for every active play key. An explicit
  "LEVELSKY error" line is rejected even without the flag. In this mode a
  background pixel (id 0, depth 1) must be opaque (alpha byte exactly 255)
  instead of zero-coloured, all foreground checks (including diagnostic
  magenta) are unchanged, and sampled sky pixels are probed against an
  independent double-precision oracle built from the view VP and the env
  words: row-major VP, NDC (2*(x+0.5)/width-1, 1-2*(y+0.5)/height), unit ray
  towards +w, pixel-centre grid of stride 32. The report carries the checked
  point count and the max per-channel RGBA8 byte difference per sampled view;
  more than 1 code per channel away from the solar rim (cosine > 0.99989
  excluded from the tolerance probe only, never from the exact pair compare
  over the whole frame) fails, and at least one sky pixel must be checked
  across the whole run. Without --atmosphere the run is unchanged.
- --rigid (pair-only; implies --atmosphere and therefore --foliage/--surface/
  --require-lod/--require-issue): N6 M1 rigid mode. Each log must carry exactly
  one ordered LEVELRIGID <dev> <main|pip> <total> <selected> <multi> <other>
  <historyCount> <digest16> and exactly one ordered LEVELRIGIDKEY <dev>
  <main|pip> <selected> <hash16> row per LEVELIVE view row in the same
  (dev, view) order, and the R4 control log must additionally carry exactly
  one ordered LEVELRIGIDISSUE row per view row (none in the native log).
  total must equal selected+multi+other, selected must not exceed the
  4096 dynamic bound (LEVELIVE draws counts static geometry only; checked
  for every view, including UINT32_MAX edge and unsampled ones, and a
  sampled view whose selected exceeds 4096 is rejected before its .rigid
  receipt is decoded), historyCount must not exceed selected, and a zero
  selected count
  requires the empty digest cbf29ce484222325 for both the LEVELRIGID digest
  and the LEVELRIGIDKEY/LEVELRIGIDISSUE hash. LEVELRIGIDKEY must equal
  LEVELRIGIDISSUE field-for-field for the same view in the control, and both
  LEVELRIGID and LEVELRIGIDKEY rows must match between runs for every active
  play key (play != UINT32_MAX). Explicit "LEVELRIGID error" /
  "LEVELRIGIDKEY error" / "LEVELRIGIDISSUE error" lines are rejected even
  without the flag. In this mode every sampled view also holds a <view>.rigid
  binary receipt: concatenated little-endian uint32 words, exactly 46 per
  draw with no header — dense ordinal from 0, object, lifetime, modelLo,
  modelHi, child, bone, meshLo, meshHi, first, count, vertices, history(0/1),
  generation, world[16], previous[16] float bits. The whole grammar is parsed
  fail-closed (size cap before allocation, word alignment, whole-row
  alignment, dense ordinals, B-contract field rules: object/child/bone
  < 65535, lifetime > 0, model nonzero, 0 < vertices <= 65536, count > 0 and
  a multiple of 3, first+count verified in the uint32 domain (the widened
  sum must not wrap past 2^32), history 0/1, generation equal to the view
  generation, finite world/previous matrices, affine row-major
  [3,7,11,15]=0,0,0,1,
  history=0 requires previous bitwise identical to world, no duplicate
  (object,lifetime,model,child) per view). The recomputed FNV-1a64 over the
  46-word rows must equal the paired LEVELRIGID digest, and the recomputed
  FNV-1a64 over the ordered 26-word per-draw key projection (ordinal, object,
  lifetime, modelLo, modelHi, child, bone, first, count, vertices, world[16])
  must equal the paired LEVELRIGIDKEY hash in both logs and the
  LEVELRIGIDISSUE hash in the control; the .rigid bytes must be identical
  across both runs. History is proven only on adjacent sampled device frames
  of the same view (dev_b == dev_a + 1); gaps between sampled frames have
  unknown intermediate views and are never compared across samples. The draw
  key includes the generation and the full mesh hash; a persistent key
  without history=1 is rejected, history=1 on a new key is rejected, and a
  history=1 persistent draw must reuse the previous frame's world as its
  previous matrix bit-for-bit. Across the whole run at least one high-bit
  (0x80000000)
  id.raw foreground pixel, at least one moving history draw (history=1 with
  previous != world) and at least one adjacent-frame history proof are
  required. With --rigid, high-bit foreground ids decode their low 31 bits as
  a rigid ordinal, must be < the view's selected rigid count, require opaque
  alpha (byte 255) and solid depth like any foreground pixel, and are excluded
  from the static receipt lookups; without --rigid they fail as unbound ids.
  The report carries rigid, rigid_errors, rigid_streams and per sampled view
  a rigid block. Without --rigid any .rigid file in a sample directory fails
  as an extra entry and the run is otherwise unchanged.

- --skin (pair-only; implies --rigid and therefore --atmosphere/--foliage/
  --surface/--require-lod/--require-issue): N6 M2 skin mode. Each log must
  carry exactly one ordered LEVELSKIN <dev> <main|pip> <selected> <history>
  <digest16> <keyDigest16> row per LEVELIVE view row in the same (dev, view)
  order, positioned after LEVELRIGIDKEY, and the R4 control log must
  additionally carry exactly one ordered LEVELSKINISSUE <dev> <main|pip>
  <selected> <keyDigest16> row per view row (none in the native log). The
  skin selected count must equal the paired LEVELRIGID multi count for the
  same view, must not exceed the 4096 dynamic bound (checked for every view,
  including UINT32_MAX edge and unsampled ones, and a sampled view whose
  selected exceeds 4096 is rejected before its .skin receipt is decoded),
  history must not exceed selected, and a zero selected count requires the
  empty digest cbf29ce484222325 for both LEVELSKIN digests. LEVELSKINISSUE
  must equal the control LEVELSKIN row field-for-field (selected, keyDigest)
  for the same view, and LEVELSKIN rows must match between runs for every
  active play key (play != UINT32_MAX). Explicit "LEVELSKIN error" /
  "LEVELSKINISSUE error" lines are rejected even without the flag. In this
  mode every sampled view also holds a <view>.skin binary receipt:
  concatenated little-endian uint32 words with no header, variable length
  per draw — ordinal, object, lifetime, modelLo, modelHi, child, meshLo,
  meshHi, first, count, vertices, influences, boneCount, history(0/1),
  generation (15), world[16], previous[16] (47), then the current palette
  (boneCount*12) and the previous palette (boneCount*12). The grammar is
  parsed fail-closed (size cap before allocation, word alignment, no
  truncated row, dense ordinals, object/child < 65535, lifetime > 0, model
  nonzero, 0 < vertices <= 65536, count > 0 and a multiple of 3,
  first+count verified in the uint32 domain, influences 1..4, boneCount
  1..128 (fail closed over 128), history 0/1, generation equal to the view
  generation, finite world/previous matrices and finite palette floats,
  affine row-major [3,7,11,15]=0,0,0,1, history=0 requires previous and
  previous palette bitwise identical to world and current palette, no
  duplicate (object,lifetime,model,child) per view). The recomputed FNV-1a64
  over all receipt words in issue order must equal the paired LEVELSKIN
  digest, and the recomputed FNV-1a64 over the ordered per-draw key
  projection (ordinal, object, lifetime, modelLo, modelHi, child, first,
  count, vertices, influences, boneCount (11), world[16], current palette
  boneCount*12, one FNV stream continued across ordered rows) must equal the
  paired LEVELSKIN keyDigest in both logs and the LEVELSKINISSUE keyDigest
  in the control; the .skin bytes must be identical across both runs.
  History is proven only on adjacent sampled device frames of the same view
  (dev_b == dev_a + 1); the draw key carries the generation and the full
  mesh hash with the bone field replaced by the palette size (boneCount),
  a persistent key without history=1 is rejected, history=1 on a new key is
  rejected, and a history=1 persistent draw must reuse the previous frame's
  world as its previous matrix and its current palette as its previous
  palette, both bit-for-bit. Across the whole run at least one skin
  (0xc0000000) id.raw foreground pixel, at least one moving history draw
  (history=1 with an actual numeric bone palette change: current vs
  previous palette compared as float32 values, so world-only motion and a
  signed-zero bit flip are not motion) and at least one adjacent-frame
  history proof are required. .skin reads are bounded before reading and
  the parser's word-tuple allocation to min(256 MiB, selected *
  (47+128*24)*4) bytes with selected <= 4096, and the parser rejects
  decoding more than 4096 records even when the named count is lower.
  With --skin, skin
  foreground ids (>= 0xc0000000) decode their low 30 bits as a skin ordinal,
  must be < the view's selected skin count, require opaque alpha (byte 255)
  and solid depth like any foreground pixel, and are excluded from both the
  static receipt lookups and the rigid ordinal decode; without --skin they
  fail as unbound ids. The report carries skin, skin_errors, skin_streams
  and per sampled view a skin block. Without --skin any .skin file in a
  sample directory fails as an extra entry and the run is otherwise
  unchanged.

- --hands (pair-only; implies --skin and therefore --rigid and the earlier
  gates): N6 M3 first-person hands mode. Each log must carry exactly one
  ordered LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16>
  <16 hex8 handsProjection words> row per MAIN LEVELIVE view row (pip never
  carries one, UINT32_MAX edge frames included), positioned after LEVELSKIN,
  and the R4 control log must additionally carry exactly one ordered
  LEVELHANDSISSUE <dev> main <selected> <keyDigest16> <16 hex8 real HUD VP
  words> row per main view row (none in the native log). Explicit
  "LEVELHANDS error" / "LEVELHANDSISSUE error" lines are rejected even without
  the flag. The hands selected count must not exceed the 4096 dynamic bound
  (a sampled view whose selected exceeds 4096 is rejected before its
  main.hands receipt is decoded), history must not exceed selected, and a
  zero selected count requires the empty digest cbf29ce484222325 for both
  digests. LEVELHANDSISSUE must equal the control LEVELHANDS row
  field-for-field (selected, keyDigest and the 16 projection words) for the
  same view, and LEVELHANDS rows must match between runs for every active
  play key. Every handsProjection must be all-finite with word indices
  [12],[13],[15] numerically zero (either IEEE signed zero), index [14] a
  negative float with abs in
  [0.00499, 0.00501], the perspective axis words [3],[7],[11] nonzero with
  unit length within 0.0001, and must not equal the view's world VP words.
  In hands mode every sampled MAIN view holds a main.hands binary receipt in
  the same headerless LE grammar as .skin (parsed with the same fail-closed
  parser and read/allocated under the same selected-bounded cap); pip sample
  directories never hold one. The recomputed FNV-1a64 over all receipt words
  must equal the paired LEVELHANDS digest, the recomputed skin-style key
  projection FNV-1a64 must equal the paired keyDigest in both logs and the
  LEVELHANDSISSUE keyDigest in the control, the receipt row count must equal
  selected, the history count must equal the history field, every draw
  object must be arm slot 1 or 2, all draws of one slot in a view share one
  lifetime, and when both slots are present they share the common pair
  lifetime; the .hands bytes must be identical across both runs. History is
  proven only on adjacent sampled device frames (dev_b == dev_a + 1) with
  the same persistent-key rules as skin, tracked in a separate hands
  history independent of the world/PiP skin history. Across the whole run at
  least one hands (0xe0000000) id.raw foreground pixel on main, at least one
  moving history draw per arm slot (1 and 2) and at least one adjacent-frame
  history proof per arm slot (1 and 2) are required. With --hands, hands
  foreground ids
  (>= 0xe0000000) decode their low 29 bits (mask 0x1fffffff) as a hands
  ordinal, taken ahead of the skin mask, must be < the view's selected hands
  count, are forbidden in pip views, require opaque alpha (byte 255) and
  finite solid depth in [0, 0.02] inclusive, and are excluded from the skin,
  rigid and static decodes; hands pixels never count towards the required
  moving world skin proof. The report carries hands, hands_errors,
  hands_streams and per sampled main view a hands block plus
  hands_foreground_pixels. Without --hands any .hands file in a sample
  directory fails as an extra entry and the run is otherwise unchanged.

- Counts are canonical decimal uint32 and digests lowercase 16-hex FNV-1a64
  over little-endian uint32 word sequences; a zero count requires the empty
  digest cbf29ce484222325. Explicit "LEVELISSUE error" / "LEVELLOD error"
  lines are rejected even without the flags. Legacy R4DRAW lines are never
  mixed in. The JSON report carries per-stream, per-view counts, distinct
  digests, mismatches and totals over the play span for both streams.

Author — Mistral Large 4
N6 M1 E rigid mode — Mistral Large 4
N6 M2 E skin mode — Mistral Large 4
N6 M3 E hands mode — Mistral Large 4

"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import stat
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np

UINT32_MAX = 0xFFFFFFFF
MAX_VISUAL = 0xFFFFFFFE
MAX_MATERIAL = 0xFFFFFF
MAX_RENDER_DIM = 16384
MAX_FRAMES = 16
UINT64_MAX = 0xFFFFFFFFFFFFFFFF
# Little-endian RGBA8 magenta with alpha 255: R=255 G=0 B=255 A=255.
MAGENTA_RGBA = 0xFFFF00FF
SURFACE_KIND_MIN = 0
SURFACE_KIND_MAX = 3
FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK64 = 0xFFFFFFFFFFFFFFFF
# FNV-1a64 over zero words is the offset basis itself.
EMPTY_FNV64 = f"{FNV_OFFSET:016x}"  # cbf29ce484222325
# .trees receipts are parsed whole; refuse absurd sizes before allocating.
TREES_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate tree batch dump
LOD_ST = 0xFFFFFFFF  # lod=-1 single-tree bit pattern in the .trees grammar
# .rigid receipts: exactly 46 uint32 LE words per draw (the B receipt layout).
RIGID_WORDS_PER_ROW = 46
RIGID_ROW_BYTES = RIGID_WORDS_PER_ROW * 4
RIGID_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate rigid dump
# Dynamic bound for LEVELRIGID selected counts: LEVELIVE draws counts static
# geometry only, so selected (which includes dynamic draws) is bounded here.
MAX_RIGID_DRAWS = 4096
# High-bit id.raw foreground flag: low 31 bits decode the rigid draw ordinal.
RIGID_ID_FLAG = 0x80000000
RIGID_ID_MASK = 0x7FFFFFFF
# Per-draw key-hash projection length: 10 scalar words + world[16].
RIGID_KEY_WORDS = 26
# .skin receipts are variable-length; refuse absurd sizes before allocating.
SKIN_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate skin dump
# Fixed part of a .skin draw row: 15 scalars + world[16] + previous[16].
SKIN_HEAD_WORDS = 47
# Skin id.raw foreground flag: low 30 bits decode the skin draw ordinal.
SKIN_ID_FLAG = 0xC0000000
SKIN_ID_MASK = 0x3FFFFFFF
# Paired profile limits: 1..4 influences per vertex, 1..128 palette bones.
MAX_INFLUENCES = 4
MAX_SKIN_BONES = 128
# Skin draws per view receipt are bounded by the same 4096 dynamic limit; the
# parser rejects decoding more records even when the named count is lower.
MAX_SKIN_DRAWS = MAX_RIGID_DRAWS
# Largest possible single .skin draw row: 47 head words + 2*128*12 palette.
SKIN_ROW_MAX_WORDS = SKIN_HEAD_WORDS + 2 * MAX_SKIN_BONES * 12
# Hands id.raw foreground flag: low 29 bits decode the hands draw ordinal.
HANDS_ID_FLAG = 0xE0000000
HANDS_ID_MASK = 0x1FFFFFFF
# Hands projection word count (Device.mFullTransform_hud, big-endian bits).
HANDS_PROJ_WORDS = 16
# HUD hands render at rmNear depth: finite solid depth in [0, 0.02].
HANDS_DEPTH_MAX = 0.02
# handsProjection[14] must be about -0.005 (abs in [0.00499, 0.00501]).
HANDS_PROJ_Z_TARGET = 0.005
HANDS_PROJ_Z_TOL = 0.00001
# Perspective axis words [3],[7],[11] must be nonzero unit length within 1e-4.
HANDS_PROJ_AXIS_TOL = 0.0001
# Arm slots are object 1 or 2 in a separate namespace scoped to hands.
HANDS_SLOTS = (1, 2)

HEX8_RE = re.compile(r"^[0-9a-f]{8}$")
HEX16_RE = re.compile(r"^[0-9a-f]{16}$")
CANON_UINT_RE = re.compile(r"^(0|[1-9][0-9]*)$")
LOG_PREFIX_RE = re.compile(
    r"^(?:\[\d{2}\.\d{2}\.\d{2,4}\s+\d{2}:\d{2}:\d{2}\.\d{3}\]\s+\[[^\]]+\]\s+)?(.*)$"
)
R4_PRESENT_RE = re.compile(r"^R4\w*PRESENT\b", re.IGNORECASE)
FOLDER_RE = re.compile(r"^f(0|[1-9][0-9]*)$")

EXPECTED_VIEWS = ("main", "pip")
SAMPLE_VIEWS = ("pip", "main")
SAMPLE_EXTS = ("id.raw", "color.raw", "depth.raw", "issued")


def fnv1a64_words(rows: list[tuple[int, ...]]) -> str:
    h = FNV_OFFSET
    for row in rows:
        for value in row:
            for byte in struct.pack("<I", value & 0xFFFFFFFF):
                h ^= byte
                h = (h * FNV_PRIME) & MASK64
    return f"{h:016x}"


def parse_uint(tok: str) -> int | None:
    """Canonical decimal uint32: no sign, no leading zeros, value <= 2^32-1."""
    if not CANON_UINT_RE.match(tok):
        return None
    v = int(tok)
    if v > UINT32_MAX:
        return None
    return v


def parse_sector(tok: str) -> int | None:
    """Sector is -1 (unknown) or a canonical uint32."""
    if tok == "-1":
        return -1
    return parse_uint(tok)


def parse_uint64(tok: str) -> int | None:
    """Canonical decimal uint64 (LEVELTEX ready totals are %llu)."""
    if not CANON_UINT_RE.match(tok):
        return None
    v = int(tok)
    if v > UINT64_MAX:
        return None
    return v


def parse_g9(tok: str) -> float | None:
    """%.9g-style float token; nan/inf parse but fail the caller's finite check."""
    try:
        return float(tok)
    except ValueError:
        return None


def strip_log_prefix(line: str) -> str:
    line = line.rstrip("\r\n")
    m = LOG_PREFIX_RE.match(line)
    return m.group(1) if m else line


def hex_words_to_f32(words: list[str]) -> np.ndarray | None:
    """VP words are uint32 hex bit strings; 3f800000 is 1.0 (big-endian bits)."""
    if len(words) != 16:
        return None
    vals: list[float] = []
    for w in words:
        if not HEX8_RE.match(w):
            return None
        vals.append(struct.unpack(">f", bytes.fromhex(w))[0])
    return np.array(vals, dtype=np.float32).reshape(4, 4)


@dataclass
class ViewRow:
    dev: int
    play: int
    view: str
    sector: int
    generation: int
    width: int
    height: int
    draws: int
    digest: str
    vp_bits: tuple[str, ...]
    lineno: int
    vp_f32: np.ndarray | None = None


@dataclass
class PresentRow:
    dev: int
    play: int
    main_draws: int
    main_digest: str
    pip_draws: int
    pip_digest: str
    import0: bool
    lineno: int


@dataclass
class IssueRow:
    dev: int
    view: str
    selected: int
    digest: str
    progressive: int
    prog_digest: str
    submitted: int
    lineno: int


@dataclass
class LodRow:
    dev: int
    view: str
    progressive: int
    prog_digest: str
    lineno: int


@dataclass
class TreeRow:
    dev: int
    view: str
    batches: int
    instances: int
    digest: str
    zero_triangles: int
    lineno: int


@dataclass
class SkyRow:
    dev: int
    view: str
    words: tuple[str, ...]  # 17 lowercase hex8 words, pad fields excluded
    lineno: int


@dataclass
class RigidRow:
    dev: int
    view: str
    total: int
    selected: int
    multi: int
    other: int
    history: int
    digest: str
    lineno: int


@dataclass
class RigidKeyRow:
    dev: int
    view: str
    selected: int
    hash16: str
    lineno: int


@dataclass
class SkinRow:
    dev: int
    view: str
    selected: int
    history: int
    digest: str
    key_digest: str
    lineno: int


@dataclass
class HandsRow:
    dev: int
    view: str
    selected: int
    history: int
    digest: str
    key_digest: str
    proj_bits: tuple[str, ...]  # 16 lowercase hex8 handsProjection words
    lineno: int
    proj_f32: np.ndarray | None = None


@dataclass
class HandsIssueRow:
    dev: int
    view: str
    selected: int
    key_digest: str
    vp_bits: tuple[str, ...]  # 16 lowercase hex8 real HUD VP words
    lineno: int


@dataclass
class TexBeginRow:
    native: int
    shaders: int
    textures: int
    aniso: int
    bias: str
    lineno: int


@dataclass
class TexReadyRow:
    names: int
    lineno: int


@dataclass
class MatRow:
    shader: int
    kind: int
    images: tuple[int, ...]
    scale: str
    alpha_ref: str
    lineno: int


@dataclass
class ParsedRun:
    log_path: str
    dump_path: str
    expect_present: bool = True
    require_issue: bool = False
    require_lod: bool = False
    surface: bool = False
    foliage: bool = False
    atmosphere: bool = False
    rigid: bool = False
    skin: bool = False
    hands: bool = False
    errors: list[str] = field(default_factory=list)
    view_rows: list[ViewRow] = field(default_factory=list)
    presents: list[PresentRow] = field(default_factory=list)
    issues: list[IssueRow] = field(default_factory=list)
    lods: list[LodRow] = field(default_factory=list)
    trees: list[TreeRow] = field(default_factory=list)
    tree_issues: list[TreeRow] = field(default_factory=list)
    skies: list[SkyRow] = field(default_factory=list)
    rigids: list[RigidRow] = field(default_factory=list)
    rigid_keys: list[RigidKeyRow] = field(default_factory=list)
    rigid_issues: list[RigidKeyRow] = field(default_factory=list)
    skins: list[SkinRow] = field(default_factory=list)
    skin_issues: list[RigidKeyRow] = field(default_factory=list)
    hands_rows: list[HandsRow] = field(default_factory=list)
    hands_issues: list[HandsIssueRow] = field(default_factory=list)
    tex_begins: list[TexBeginRow] = field(default_factory=list)
    tex_readies: list[TexReadyRow] = field(default_factory=list)
    tex_unloads: list[tuple[int, int]] = field(default_factory=list)  # (names, lineno)
    mats: list[MatRow] = field(default_factory=list)
    frames: dict[int, dict[str, ViewRow]] = field(default_factory=dict)
    # (lineno, kind, dev, view) in log order for view/present rows.
    events: list[tuple[int, str, int, str]] = field(default_factory=list)


def lstat_regular_file(path: Path) -> tuple[os.stat_result | None, str | None]:
    try:
        st = os.lstat(path)
    except OSError as e:
        return None, str(e)
    if stat.S_ISLNK(st.st_mode):
        return None, "symlink"
    if not stat.S_ISREG(st.st_mode):
        return None, "not_regular_file"
    return st, None


def parse_issue_line(msg: str, lineno: int, run: ParsedRun) -> None:
    """LEVELISSUE <dev> <main|pip> <selectedCount> <digest16> <progressiveCount>
    <progDigest16> <allStaticSubmittedCount>. An explicit "LEVELISSUE error"
    line is rejected always, even without --require-issue; structural rules
    apply only when the run requires issue rows. Legacy R4DRAW lines never
    reach this parser."""
    parts = msg.split()
    if not parts or parts[0] != "LEVELISSUE":
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"levelissue_error_line_{lineno}:{msg}")
        return
    if not run.require_issue:
        return
    if len(parts) != 8 or parts[2] not in EXPECTED_VIEWS:
        run.errors.append(f"malformed_levelissue_line_{lineno}")
        return
    dev = parse_uint(parts[1])
    selected = parse_uint(parts[3])
    digest = parts[4]
    progressive = parse_uint(parts[5])
    prog_digest = parts[6]
    submitted = parse_uint(parts[7])
    if (
        dev is None
        or selected is None
        or progressive is None
        or submitted is None
        or not HEX16_RE.match(digest)
        or not HEX16_RE.match(prog_digest)
    ):
        run.errors.append(f"malformed_levelissue_fields_line_{lineno}")
        return
    run.issues.append(
        IssueRow(
            dev=dev,
            view=parts[2],
            selected=selected,
            digest=digest,
            progressive=progressive,
            prog_digest=prog_digest,
            submitted=submitted,
            lineno=lineno,
        )
    )


def parse_lod_line(msg: str, lineno: int, run: ParsedRun) -> None:
    """LEVELLOD <dev> <main|pip> <progressiveCount> <progDigest16>. An explicit
    "LEVELLOD error" line is rejected always, even without --require-lod."""
    parts = msg.split()
    if not parts or parts[0] != "LEVELLOD":
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"levellod_error_line_{lineno}:{msg}")
        return
    if not run.require_lod:
        return
    if len(parts) != 5 or parts[2] not in EXPECTED_VIEWS:
        run.errors.append(f"malformed_levellod_line_{lineno}")
        return
    dev = parse_uint(parts[1])
    progressive = parse_uint(parts[3])
    prog_digest = parts[4]
    if dev is None or progressive is None or not HEX16_RE.match(prog_digest):
        run.errors.append(f"malformed_levellod_fields_line_{lineno}")
        return
    run.lods.append(
        LodRow(
            dev=dev,
            view=parts[2],
            progressive=progressive,
            prog_digest=prog_digest,
            lineno=lineno,
        )
    )


def _parse_tree_row(parts: list[str], lineno: int) -> TreeRow | None:
    """LEVELTREE/LEVELTREEISSUE <dev> <main|pip> <batches> <instances> <hash16>
    <zeroTriangles>; returns None (recorded as malformed) on bad fields."""
    if len(parts) != 7 or parts[2] not in EXPECTED_VIEWS:
        return None
    dev = parse_uint(parts[1])
    batches = parse_uint(parts[3])
    instances = parse_uint(parts[4])
    digest = parts[5]
    zero_triangles = parse_uint(parts[6])
    if (
        dev is None
        or batches is None
        or instances is None
        or zero_triangles is None
        or not HEX16_RE.match(digest)
    ):
        return None
    return TreeRow(
        dev=dev,
        view=parts[2],
        batches=batches,
        instances=instances,
        digest=digest,
        zero_triangles=zero_triangles,
        lineno=lineno,
    )


def parse_tree_line(msg: str, lineno: int, run: ParsedRun, tag: str) -> None:
    """LEVELTREE (both logs) / LEVELTREEISSUE (R4 control only) rows.
    An explicit "<tag> error" line is rejected always, even without --foliage;
    structural rules apply only in foliage mode."""
    parts = msg.split()
    if not parts or parts[0] != tag:
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"{tag.lower()}_error_line_{lineno}:{msg}")
        return
    if not run.foliage:
        return
    row = _parse_tree_row(parts, lineno)
    if row is None:
        run.errors.append(f"malformed_{tag.lower()}_line_{lineno}")
        return
    (run.trees if tag == "LEVELTREE" else run.tree_issues).append(row)


def parse_sky_line(msg: str, lineno: int, run: ParsedRun) -> None:
    """LEVELSKY <dev> <main|pip> <17 lowercase hex8 words: sky[3] fogNear
    fog[3] fogFar sun[3] direction[3] ambient[3], pad fields excluded>.
    An explicit "LEVELSKY error" line is rejected always, even without
    --atmosphere; structural rules apply only in atmosphere mode."""
    parts = msg.split()
    if not parts or parts[0] != "LEVELSKY":
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"levelsky_error_line_{lineno}:{msg}")
        return
    if not run.atmosphere:
        return
    if len(parts) != 20 or parts[2] not in EXPECTED_VIEWS:
        run.errors.append(f"malformed_levelsky_line_{lineno}")
        return
    dev = parse_uint(parts[1])
    if dev is None or not all(HEX8_RE.match(w) for w in parts[3:]):
        run.errors.append(f"malformed_levelsky_fields_line_{lineno}")
        return
    run.skies.append(SkyRow(dev=dev, view=parts[2], words=tuple(parts[3:]), lineno=lineno))


def parse_rigid_line(msg: str, lineno: int, run: ParsedRun, tag: str) -> None:
    """LEVELRIGID <dev> <main|pip> <total> <selected> <multi> <other>
    <historyCount> <digest16> and LEVELRIGIDKEY/LEVELRIGIDISSUE <dev>
    <main|pip> <selected> <hash16>. An explicit "<tag> error" line is rejected
    always, even without --rigid; structural rules apply only in rigid mode."""
    parts = msg.split()
    if not parts or parts[0] != tag:
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"{tag.lower()}_error_line_{lineno}:{msg}")
        return
    if not run.rigid:
        return
    if tag == "LEVELRIGID":
        if len(parts) != 9 or parts[2] not in EXPECTED_VIEWS:
            run.errors.append(f"malformed_levelrigid_line_{lineno}")
            return
        dev = parse_uint(parts[1])
        total = parse_uint(parts[3])
        selected = parse_uint(parts[4])
        multi = parse_uint(parts[5])
        other = parse_uint(parts[6])
        history = parse_uint(parts[7])
        digest = parts[8]
        if (
            dev is None
            or total is None
            or selected is None
            or multi is None
            or other is None
            or history is None
            or not HEX16_RE.match(digest)
        ):
            run.errors.append(f"malformed_levelrigid_fields_line_{lineno}")
            return
        run.rigids.append(
            RigidRow(
                dev=dev,
                view=parts[2],
                total=total,
                selected=selected,
                multi=multi,
                other=other,
                history=history,
                digest=digest,
                lineno=lineno,
            )
        )
        return
    # LEVELRIGIDKEY / LEVELRIGIDISSUE share the same 5-field layout.
    if len(parts) != 5 or parts[2] not in EXPECTED_VIEWS:
        run.errors.append(f"malformed_{tag.lower()}_line_{lineno}")
        return
    dev = parse_uint(parts[1])
    selected = parse_uint(parts[3])
    hash16 = parts[4]
    if dev is None or selected is None or not HEX16_RE.match(hash16):
        run.errors.append(f"malformed_{tag.lower()}_fields_line_{lineno}")
        return
    row = RigidKeyRow(dev=dev, view=parts[2], selected=selected, hash16=hash16, lineno=lineno)
    (run.rigid_keys if tag == "LEVELRIGIDKEY" else run.rigid_issues).append(row)


def parse_skin_line(msg: str, lineno: int, run: ParsedRun, tag: str) -> None:
    """LEVELSKIN <dev> <main|pip> <selected> <history> <digest16> <keyDigest16>
    and LEVELSKINISSUE <dev> <main|pip> <selected> <keyDigest16>. An explicit
    "<tag> error" line is rejected always, even without --skin; structural
    rules apply only in skin mode."""
    parts = msg.split()
    if not parts or parts[0] != tag:
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"{tag.lower()}_error_line_{lineno}:{msg}")
        return
    if not run.skin:
        return
    if tag == "LEVELSKIN":
        if len(parts) != 7 or parts[2] not in EXPECTED_VIEWS:
            run.errors.append(f"malformed_levelskin_line_{lineno}")
            return
        dev = parse_uint(parts[1])
        selected = parse_uint(parts[3])
        history = parse_uint(parts[4])
        digest = parts[5]
        key_digest = parts[6]
        if (
            dev is None
            or selected is None
            or history is None
            or not HEX16_RE.match(digest)
            or not HEX16_RE.match(key_digest)
        ):
            run.errors.append(f"malformed_levelskin_fields_line_{lineno}")
            return
        run.skins.append(
            SkinRow(
                dev=dev,
                view=parts[2],
                selected=selected,
                history=history,
                digest=digest,
                key_digest=key_digest,
                lineno=lineno,
            )
        )
        return
    # LEVELSKINISSUE shares the 5-field layout with LEVELRIGIDKEY/ISSUE.
    if len(parts) != 5 or parts[2] not in EXPECTED_VIEWS:
        run.errors.append(f"malformed_levelskinissue_line_{lineno}")
        return
    dev = parse_uint(parts[1])
    selected = parse_uint(parts[3])
    key_digest = parts[4]
    if dev is None or selected is None or not HEX16_RE.match(key_digest):
        run.errors.append(f"malformed_levelskinissue_fields_line_{lineno}")
        return
    run.skin_issues.append(
        RigidKeyRow(dev=dev, view=parts[2], selected=selected, hash16=key_digest, lineno=lineno)
    )


def parse_hands_line(msg: str, lineno: int, run: ParsedRun, tag: str) -> None:
    """LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16>
    <16 hex8 handsProjection words> and LEVELHANDSISSUE <dev> main <selected>
    <keyDigest16> <16 hex8 HUD VP words>. Hands rows are main-only. An
    explicit "<tag> error" line is rejected always, even without --hands;
    structural rules apply only in hands mode."""
    parts = msg.split()
    if not parts or parts[0] != tag:
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"{tag.lower()}_error_line_{lineno}:{msg}")
        return
    if not run.hands:
        return
    if tag == "LEVELHANDS":
        if len(parts) != 7 + HANDS_PROJ_WORDS or parts[2] != "main":
            run.errors.append(f"malformed_levelhands_line_{lineno}")
            return
        dev = parse_uint(parts[1])
        selected = parse_uint(parts[3])
        history = parse_uint(parts[4])
        digest = parts[5]
        key_digest = parts[6]
        proj = tuple(parts[7:7 + HANDS_PROJ_WORDS])
        if (
            dev is None
            or selected is None
            or history is None
            or not HEX16_RE.match(digest)
            or not HEX16_RE.match(key_digest)
            or not all(HEX8_RE.match(w) for w in proj)
        ):
            run.errors.append(f"malformed_levelhands_fields_line_{lineno}")
            return
        run.hands_rows.append(
            HandsRow(
                dev=dev,
                view=parts[2],
                selected=selected,
                history=history,
                digest=digest,
                key_digest=key_digest,
                proj_bits=proj,
                lineno=lineno,
                proj_f32=hex_words_to_f32(list(proj)),
            )
        )
        return
    # LEVELHANDSISSUE: 4 scalar fields + 16 HUD VP words, main-only.
    if len(parts) != 5 + HANDS_PROJ_WORDS or parts[2] != "main":
        run.errors.append(f"malformed_levelhandsissue_line_{lineno}")
        return
    dev = parse_uint(parts[1])
    selected = parse_uint(parts[3])
    key_digest = parts[4]
    vp = tuple(parts[5:5 + HANDS_PROJ_WORDS])
    if dev is None or selected is None or not HEX16_RE.match(key_digest) \
            or not all(HEX8_RE.match(w) for w in vp):
        run.errors.append(f"malformed_levelhandsissue_fields_line_{lineno}")
        return
    run.hands_issues.append(
        HandsIssueRow(dev=dev, view=parts[2], selected=selected,
                      key_digest=key_digest, vp_bits=vp, lineno=lineno)
    )


def parse_tex_line(msg: str, lineno: int, run: ParsedRun) -> None:
    """LEVELTEX begin native=<u> shaders=<u> textures=<u> aniso=<u> bias=<g>,
    LEVELTEX ready <names> <mips> <bytes>, LEVELTEX unload <names>. An explicit
    "LEVELTEX error" line is rejected always; structural rules apply only in
    surface mode."""
    parts = msg.split()
    if not parts or parts[0] != "LEVELTEX":
        return
    sub = parts[1] if len(parts) > 1 else ""
    if sub == "error":
        run.errors.append(f"leveltex_error_line_{lineno}:{msg}")
        return
    if not run.surface:
        return
    if sub == "begin":
        if len(parts) != 7:
            run.errors.append(f"malformed_leveltex_begin_line_{lineno}")
            return
        kv: dict[str, str] = {}
        for tok in parts[2:]:
            if "=" not in tok:
                run.errors.append(f"malformed_leveltex_begin_line_{lineno}")
                return
            k, v = tok.split("=", 1)
            kv[k] = v
        if set(kv) != {"native", "shaders", "textures", "aniso", "bias"}:
            run.errors.append(f"malformed_leveltex_begin_line_{lineno}")
            return
        native = parse_uint(kv["native"])
        shaders = parse_uint(kv["shaders"])
        textures = parse_uint(kv["textures"])
        aniso = parse_uint(kv["aniso"])
        if native is None or shaders is None or textures is None or aniso is None:
            run.errors.append(f"malformed_leveltex_begin_fields_line_{lineno}")
            return
        if parse_g9(kv["bias"]) is None:
            run.errors.append(f"malformed_leveltex_begin_fields_line_{lineno}")
            return
        run.tex_begins.append(
            TexBeginRow(native, shaders, textures, aniso, kv["bias"], lineno)
        )
        return
    if sub == "ready":
        if len(parts) != 5:
            run.errors.append(f"malformed_leveltex_ready_line_{lineno}")
            return
        names = parse_uint(parts[2])
        mips = parse_uint64(parts[3])
        total = parse_uint64(parts[4])
        if names is None or mips is None or total is None:
            run.errors.append(f"malformed_leveltex_ready_fields_line_{lineno}")
            return
        run.tex_readies.append(TexReadyRow(names, lineno))
        return
    if sub == "unload":
        if len(parts) != 3:
            run.errors.append(f"malformed_leveltex_unload_line_{lineno}")
            return
        names = parse_uint(parts[2])
        if names is None:
            run.errors.append(f"malformed_leveltex_unload_fields_line_{lineno}")
            return
        run.tex_unloads.append((names, lineno))
        return


def parse_mat_line(msg: str, lineno: int, run: ParsedRun) -> None:
    """LEVELMAT bind <shader> <kind> <base> <mask> <r> <g> <b> <a> <scale>
    <alphaRef>. An explicit "LEVELMAT error" line is rejected always;
    structural rules apply only in surface mode."""
    parts = msg.split()
    if not parts or parts[0] != "LEVELMAT":
        return
    if len(parts) >= 2 and parts[1] == "error":
        run.errors.append(f"levelmat_error_line_{lineno}:{msg}")
        return
    if not run.surface:
        return
    if len(parts) != 12 or parts[1] != "bind":
        run.errors.append(f"malformed_levelmat_line_{lineno}")
        return
    shader = parse_uint(parts[2])
    kind = parse_uint(parts[3])
    images = [parse_uint(t) for t in parts[4:10]]
    if shader is None or kind is None or any(i is None for i in images):
        run.errors.append(f"malformed_levelmat_fields_line_{lineno}")
        return
    run.mats.append(
        MatRow(
            shader=shader,
            kind=kind,
            images=tuple(images),
            scale=parts[10],
            alpha_ref=parts[11],
            lineno=lineno,
        )
    )


def parse_log(log_path: Path, run: ParsedRun) -> None:
    _, stat_err = lstat_regular_file(log_path)
    if stat_err == "symlink":
        run.errors.append(f"symlink_log:{log_path}")
        return
    if stat_err is not None:
        run.errors.append(f"missing_log:{log_path}")
        return

    with log_path.open("r", encoding="utf-8", errors="replace") as f:
        for lineno, raw_line in enumerate(f, 1):
            msg = strip_log_prefix(raw_line)
            if msg.startswith("LEVELISSUE"):
                parse_issue_line(msg, lineno, run)
                continue
            if msg.startswith("LEVELLOD"):
                parse_lod_line(msg, lineno, run)
                continue
            if msg.startswith("LEVELTREEISSUE"):
                parse_tree_line(msg, lineno, run, "LEVELTREEISSUE")
                continue
            if msg.startswith("LEVELTREE"):
                parse_tree_line(msg, lineno, run, "LEVELTREE")
                continue
            if msg.startswith("LEVELTEX"):
                parse_tex_line(msg, lineno, run)
                continue
            if msg.startswith("LEVELMAT"):
                parse_mat_line(msg, lineno, run)
                continue
            if msg.startswith("LEVELSKY"):
                parse_sky_line(msg, lineno, run)
                continue
            if msg.startswith("LEVELRIGIDISSUE"):
                parse_rigid_line(msg, lineno, run, "LEVELRIGIDISSUE")
                continue
            if msg.startswith("LEVELRIGIDKEY"):
                parse_rigid_line(msg, lineno, run, "LEVELRIGIDKEY")
                continue
            if msg.startswith("LEVELRIGID"):
                parse_rigid_line(msg, lineno, run, "LEVELRIGID")
                continue
            if msg.startswith("LEVELSKINISSUE"):
                parse_skin_line(msg, lineno, run, "LEVELSKINISSUE")
                continue
            if msg.startswith("LEVELSKIN"):
                parse_skin_line(msg, lineno, run, "LEVELSKIN")
                continue
            if msg.startswith("LEVELHANDSISSUE"):
                parse_hands_line(msg, lineno, run, "LEVELHANDSISSUE")
                continue
            if msg.startswith("LEVELHANDS"):
                parse_hands_line(msg, lineno, run, "LEVELHANDS")
                continue
            if not msg.startswith("LEVELIVE"):
                if R4_PRESENT_RE.match(msg):
                    run.errors.append(f"r4_present_line_{lineno}:{msg}")
                continue
            parts = msg.split()
            if len(parts) < 2:
                run.errors.append(f"malformed_levelive_line_{lineno}")
                continue
            sub = parts[1]
            if sub == "error":
                run.errors.append(f"levelive_error_line_{lineno}:{msg}")
                continue
            if sub == "view":
                # Layout: LEVELIVE view <dev> <play> <main|pip> <sector> <generation>
                #         <width> <height> <draws> <digest> <vp x16>
                if len(parts) != 27 or parts[4] not in EXPECTED_VIEWS:
                    run.errors.append(f"malformed_levelive_view_line_{lineno}")
                    continue
                dev = parse_uint(parts[2])
                play = parse_uint(parts[3])
                sector = parse_sector(parts[5])
                generation = parse_uint(parts[6])
                width = parse_uint(parts[7])
                height = parse_uint(parts[8])
                draws = parse_uint(parts[9])
                digest = parts[10]
                vp_words = parts[11:27]
                if (
                    dev is None
                    or play is None
                    or sector is None
                    or generation is None
                    or width is None
                    or height is None
                    or draws is None
                    or not HEX16_RE.match(digest)
                    or not all(HEX8_RE.match(w) for w in vp_words)
                ):
                    run.errors.append(f"malformed_levelive_view_fields_line_{lineno}")
                    continue
                run.view_rows.append(
                    ViewRow(
                        dev=dev,
                        play=play,
                        view=parts[4],
                        sector=sector,
                        generation=generation,
                        width=width,
                        height=height,
                        draws=draws,
                        digest=digest,
                        vp_bits=tuple(vp_words),
                        lineno=lineno,
                        vp_f32=hex_words_to_f32(vp_words),
                    )
                )
                run.events.append((lineno, "view", dev, parts[4]))
                continue
            if sub == "present":
                if not run.expect_present:
                    run.errors.append(f"unexpected_present_in_control_log_line_{lineno}")
                    continue
                if len(parts) != 9 or parts[8] != "import=0":
                    if len(parts) == 9 and parts[8].startswith("import="):
                        run.errors.append(f"levelive_present_import_not_zero_line_{lineno}:{parts[8]}")
                    else:
                        run.errors.append(f"malformed_levelive_present_line_{lineno}")
                    continue
                dev = parse_uint(parts[2])
                play = parse_uint(parts[3])
                main_draws = parse_uint(parts[4])
                main_digest = parts[5]
                pip_draws = parse_uint(parts[6])
                pip_digest = parts[7]
                if (
                    dev is None
                    or play is None
                    or main_draws is None
                    or not HEX16_RE.match(main_digest)
                    or pip_draws is None
                    or (pip_digest != "-" and not HEX16_RE.match(pip_digest))
                ):
                    run.errors.append(f"malformed_levelive_present_fields_line_{lineno}")
                    continue
                run.presents.append(
                    PresentRow(
                        dev=dev,
                        play=play,
                        main_draws=main_draws,
                        main_digest=main_digest,
                        pip_draws=pip_draws,
                        pip_digest=pip_digest,
                        import0=True,
                        lineno=lineno,
                    )
                )
                run.events.append((lineno, "present", dev, ""))
                continue
            run.errors.append(f"unknown_levelive_subcommand_line_{lineno}:{sub}")


def validate_run(run: ParsedRun, frames: list[int], last: int | None) -> None:
    # Per-frame grouping in log order.
    order: list[int] = []
    for row in run.view_rows:
        if row.dev not in run.frames:
            run.frames[row.dev] = {}
            order.append(row.dev)
        if row.view in run.frames[row.dev]:
            run.errors.append(f"duplicate_view_in_frame:{row.dev}_{row.view}_line_{row.lineno}")
            continue
        run.frames[row.dev][row.view] = row

    # Ordering within a frame: optional pip then main; pip play matches main.
    dev_view_seq: list[tuple[int, str]] = [(r.dev, r.view) for r in run.view_rows]
    last_dev = None
    seen_in_dev: list[str] = []
    for dev, vname in dev_view_seq:
        if dev != last_dev:
            if seen_in_dev and seen_in_dev != ["pip", "main"] and seen_in_dev != ["main"]:
                run.errors.append(f"swapped_view_order:{last_dev}:{seen_in_dev}")
            seen_in_dev = []
            last_dev = dev
        seen_in_dev.append(vname)
    if seen_in_dev and seen_in_dev not in (["pip", "main"], ["main"]):
        run.errors.append(f"swapped_view_order:{last_dev}:{seen_in_dev}")

    for dev in order:
        frame = run.frames[dev]
        if "main" not in frame:
            run.errors.append(f"missing_main_view_frame:{dev}")
            continue
        pip = frame.get("pip")
        if pip is not None and pip.play != frame["main"].play:
            run.errors.append(
                f"pip_play_mismatch_dev:{dev}:{pip.play}!={frame['main'].play}"
            )

    # Contiguous device frames inside the play span; UINT32_MAX edge frames
    # (loading gaps before play 0) are allowed to skip device numbers.
    span_devs = [
        dev for dev in order
        if any(r.play != UINT32_MAX for r in run.frames[dev].values())
    ]
    for prev, cur in zip(span_devs, span_devs[1:]):
        if cur != prev + 1:
            run.errors.append(f"noncontiguous_dev:{prev}->{cur}")

    # Generation: single value per run and nonzero (load generation).
    gens = {r.generation for r in run.view_rows}
    if len(gens) > 1:
        run.errors.append(f"multiple_generations:{sorted(gens)}")
    if 0 in gens:
        run.errors.append("zero_generation")

    # UINT32_MAX rows only before the first or after the last real play row.
    sampled_seen = False
    unsampled_after_sampled = False
    for row in run.view_rows:
        if row.play == UINT32_MAX:
            if sampled_seen:
                unsampled_after_sampled = True
        else:
            if unsampled_after_sampled:
                run.errors.append(f"uint32max_inside_play_range_line_{row.lineno}")
            sampled_seen = True

    # Per-row field checks.
    frame_set = set(frames)
    main_sampled_vps: list[tuple[str, ...]] = []
    for row in run.view_rows:
        tag = f"{row.view}_dev{row.dev}_line{row.lineno}"
        if row.width == 0 or row.height == 0 or row.width > MAX_RENDER_DIM or row.height > MAX_RENDER_DIM:
            run.errors.append(f"invalid_dimensions:{tag}:{row.width}x{row.height}")
        if row.vp_f32 is None:
            run.errors.append(f"invalid_vp_hex:{tag}")
        elif not np.all(np.isfinite(row.vp_f32)):
            run.errors.append(f"nonfinite_vp:{tag}")
        if row.view == "main" and row.play in frame_set:
            main_sampled_vps.append(row.vp_bits)

    # Stale camera: sampled main frames must not all share one VP.
    if len(main_sampled_vps) >= 2 and len(set(main_sampled_vps)) < 2:
        run.errors.append("stale_camera:identical_main_vp_across_sampled_frames")

    # Every --frames play must have a main view row in the log (the log holds
    # ALL play rows; --frames is only the sparse on-disk sample subset).
    logged_plays = {r.play for r in run.view_rows if r.play != UINT32_MAX}
    missing = [f for f in frames if f not in logged_plays]
    if missing:
        run.errors.append(f"missing_sampled_play_in_log:{missing[:8]}")

    # Chronological main sequence: no duplicates, no reordering, and with
    # --last exactly gapless from play 0..last. The gapless check never
    # materializes range(0, last+1), so a huge or invalid --last cannot cause
    # a giant list or loop.
    main_plays = [
        r.play for r in run.view_rows if r.view == "main" and r.play != UINT32_MAX
    ]
    for prev, cur in zip(main_plays, main_plays[1:]):
        if cur <= prev:
            run.errors.append(f"non_chronological_main_plays:{prev}->{cur}")
            break
    if last is not None:
        gapless = (
            bool(main_plays)
            and len(main_plays) == last + 1
            and main_plays[0] == 0
            and main_plays[-1] == last
        )
        if not gapless:
            run.errors.append(
                f"non_gapless_main_plays:missing={first_missing_plays(main_plays, last)}"
            )

    # Present rows (native only): exactly one per frame, positioned after the
    # frame's main view and before the next view row, fields matched.
    if not run.expect_present:
        return
    last_view: tuple[int, int, str] | None = None
    for lineno, kind, dev, vname in run.events:
        if kind == "view":
            last_view = (lineno, dev, vname)
        elif last_view is None or last_view[2] != "main" or last_view[1] != dev:
            run.errors.append(f"present_not_after_main_before_next_view_line_{lineno}")

    present_by_dev: dict[int, PresentRow] = {}
    for p in run.presents:
        if p.dev in present_by_dev:
            run.errors.append(f"duplicate_present_dev:{p.dev}_line_{p.lineno}")
            continue
        present_by_dev[p.dev] = p
    for dev in order:
        p = present_by_dev.pop(dev, None)
        if p is None:
            if "main" in run.frames[dev]:
                run.errors.append(f"dropped_present_dev:{dev}")
            continue
        main = run.frames[dev].get("main")
        pip = run.frames[dev].get("pip")
        if main is not None:
            if p.play != main.play:
                run.errors.append(f"present_play_mismatch_dev:{dev}:{p.play}!={main.play}")
            if p.main_draws != main.draws or p.main_digest != main.digest:
                run.errors.append(f"present_main_mismatch_dev:{dev}")
        if pip is not None:
            if p.pip_draws != pip.draws or p.pip_digest != pip.digest:
                run.errors.append(f"present_pip_mismatch_dev:{dev}")
        else:
            if p.pip_draws != 0 or p.pip_digest != "-":
                run.errors.append(f"present_pip_should_be_absent_dev:{dev}")
    if present_by_dev:
        run.errors.append(f"present_without_view_frame:{sorted(present_by_dev)}")


def parse_receipt(path: Path, label: str, run: ParsedRun) -> list[tuple[int, ...]] | None:
    st, stat_err = lstat_regular_file(path)
    if stat_err == "symlink":
        run.errors.append(f"symlink_receipt:{label}")
        return None
    if stat_err is not None or st is None:
        run.errors.append(f"receipt_read_error:{label}:{stat_err}")
        return None
    if st.st_size == 0:
        run.errors.append(f"empty_receipt:{label}")
        return None
    try:
        raw = path.read_bytes()
    except OSError as e:
        run.errors.append(f"receipt_read_error:{label}:{e}")
        return None
    if b"\r" in raw:
        run.errors.append(f"crlf_in_receipt:{label}")
        return None
    if not raw.endswith(b"\n"):
        run.errors.append(f"missing_trailing_lf_receipt:{label}")
        return None
    try:
        text = raw[:-1].decode("ascii")
    except UnicodeDecodeError:
        run.errors.append(f"non_ascii_receipt:{label}")
        return None
    rows: list[tuple[int, ...]] = []
    for idx, line in enumerate(text.split("\n"), 1):
        if not line:
            run.errors.append(f"blank_row_receipt:{label}_line_{idx}")
            return None
        parts = line.split(" ")
        if len(parts) != 10:
            run.errors.append(f"malformed_receipt:{label}_line_{idx}")
            return None
        vals: list[int] = []
        for tok in parts:
            v = parse_uint(tok)
            if v is None:
                run.errors.append(f"non_uint_receipt:{label}_line_{idx}")
                return None
            vals.append(v)
        if vals[0] != idx - 1:
            run.errors.append(f"non_dense_ordinal_receipt:{label}_line_{idx}:{vals[0]}")
            return None
        rows.append(tuple(vals))
    return rows


def scan_dump_root(dump_path: Path, frames: list[int], label: str, run: ParsedRun) -> None:
    """The dump root must hold exactly the f<play> folders for --frames."""
    try:
        st = os.lstat(dump_path)
    except OSError as e:
        run.errors.append(f"missing_dump_root:{label}:{dump_path}:{e}")
        return
    if stat.S_ISLNK(st.st_mode) or not stat.S_ISDIR(st.st_mode):
        run.errors.append(f"invalid_dump_root:{label}:{dump_path}")
        return
    expected = {f"f{p}" for p in frames}
    found: set[str] = set()
    try:
        with os.scandir(dump_path) as it:
            for entry in it:
                m = FOLDER_RE.match(entry.name)
                if entry.is_symlink():
                    run.errors.append(f"symlink_in_dump_root:{label}:{entry.name}")
                    continue
                if m is None or not entry.is_dir(follow_symlinks=False):
                    run.errors.append(f"unexpected_dump_root_entry:{label}:{entry.name}")
                    continue
                found.add(entry.name)
    except OSError as e:
        run.errors.append(f"dump_root_scan_error:{label}:{e}")
        return
    missing = sorted(expected - found, key=lambda n: int(n[1:]))
    extra = sorted(found - expected, key=lambda n: int(n[1:]))
    if missing:
        run.errors.append(f"missing_sample_folders:{label}:{','.join(missing)}")
    if extra:
        run.errors.append(f"extra_sample_folders:{label}:{','.join(extra)}")


def scan_sample_dir(
    dir_path: Path, expected_files: frozenset[str], label: str, run: ParsedRun
) -> dict[str, Path] | None:
    """Sampled f<play> holds exactly 4 files per view actually logged there."""
    try:
        dst = os.lstat(dir_path)
    except OSError:
        run.errors.append(f"missing_sample_dir:{label}:{dir_path}")
        return None
    if stat.S_ISLNK(dst.st_mode) or not stat.S_ISDIR(dst.st_mode):
        run.errors.append(f"invalid_sample_dir:{label}:{dir_path}")
        return None
    found: dict[str, Path] = {}
    try:
        with os.scandir(dir_path) as it:
            for entry in it:
                if entry.is_symlink():
                    run.errors.append(f"symlink_in_sample_dir:{label}:{entry.name}")
                    continue
                if not entry.is_file(follow_symlinks=False):
                    run.errors.append(f"non_regular_entry_in_sample_dir:{label}:{entry.name}")
                    continue
                found[entry.name] = dir_path / entry.name
    except OSError as e:
        run.errors.append(f"sample_dir_scan_error:{label}:{e}")
        return None
    missing = sorted(expected_files - found.keys())
    extra = sorted(found.keys() - expected_files)
    if missing:
        run.errors.append(f"missing_sample_files:{label}:{','.join(missing)}")
    if extra:
        run.errors.append(f"extra_sample_files:{label}:{','.join(extra)}")
    return found


def read_raw_once(
    path: Path | None,
    expected_bytes: int | None,
    cache: dict[str, bytes | None],
    label: str,
    run: ParsedRun,
    max_bytes: int | None = None,
) -> bytes | None:
    """Read a sample file once; record an error and return None when the file
    is missing, a symlink, unreadable or length-invalid (no large rereads).
    expected_bytes=None skips the length check (small already-parsed text).
    max_bytes, when given, bounds the read before it happens: an oversized
    file is rejected from its stat size without being read."""
    if path is None:
        return None
    key = str(path)
    if key in cache:
        return cache[key]
    st, stat_err = lstat_regular_file(path)
    if stat_err == "symlink":
        run.errors.append(f"symlink_raw:{label}:{path.name}")
        cache[key] = None
        return None
    if stat_err is not None or st is None:
        run.errors.append(f"raw_stat_error:{label}:{path.name}:{stat_err}")
        cache[key] = None
        return None
    if max_bytes is not None and st.st_size > max_bytes:
        run.errors.append(
            f"raw_oversize:{label}:{path.name}:{st.st_size}>{max_bytes}"
        )
        cache[key] = None
        return None
    if expected_bytes is not None and st.st_size != expected_bytes:
        run.errors.append(
            f"raw_size_mismatch:{label}:{path.name}:{st.st_size}!={expected_bytes}"
        )
        cache[key] = None
        return None
    try:
        data = path.read_bytes()
    except OSError as e:
        run.errors.append(f"raw_read_error:{label}:{path.name}:{e}")
        cache[key] = None
        return None
    cache[key] = data
    return data


def parse_trees_binary(data: bytes, total_draws: int, label: str, run: ParsedRun) -> list[tuple[int, int, list[int]]] | None:
    """Parse the whole .trees grammar (fail closed): concatenated little-endian
    uint32 words, exactly the LEVELTREE hash input — per batch ordinal, lod bit
    pattern (-1 = 0xffffffff), instance count, then 16 uint32 LE float-bit words
    per instance, no header. A batch ordinal is the index of the tree's draw in
    the ENTIRE matching .issued receipt (all selected draws, trees interleaved
    with non-trees), so it must be strictly increasing, unique and < total_draws
    (the whole selected draw count of the view, not the tree-only batch count);
    counts nonzero; payload floats finite. Returns the batch list or None."""
    if len(data) > TREES_MAX_BYTES:
        run.errors.append(f"trees_oversize:{label}:{len(data)}")
        return None
    if len(data) % 4 != 0:
        run.errors.append(f"trees_size_not_word_aligned:{label}:{len(data)}")
        return None
    words = struct.unpack(f"<{len(data) // 4}I", data)
    batches: list[tuple[int, int, list[int]]] = []
    i = 0
    n = len(words)
    while i < n:
        if i + 3 > n:
            run.errors.append(f"trees_truncated_batch_header:{label}:word{i}")
            return None
        ordinal, lod, count = words[i], words[i + 1], words[i + 2]
        if count == 0:
            run.errors.append(f"trees_zero_instance_count:{label}:word{i}")
            return None
        end = i + 3 + count * 16
        if end > n:
            run.errors.append(f"trees_truncated_payload:{label}:word{i}")
            return None
        payload = list(words[i + 3:end])
        for w in payload:
            if not np.isfinite(struct.unpack("<f", struct.pack("<I", w))[0]):
                run.errors.append(f"trees_nonfinite_payload:{label}:word{i}")
                return None
        batches.append((ordinal, lod, payload))
        i = end
    prev = -1
    for idx, (ordinal, _, _) in enumerate(batches):
        if ordinal <= prev or ordinal >= total_draws:
            run.errors.append(
                f"trees_ordinal_not_strictly_increasing_in_range:{label}:batch{idx}:{ordinal}:total_draws{total_draws}"
            )
            return None
        prev = ordinal
    return batches


def trees_digest(data: bytes) -> str:
    """FNV-1a64 over the .trees words in file order (the LEVELTREE hash input)."""
    return fnv1a64_words([struct.unpack(f"<{len(data) // 4}I", data)])


def _f32_bits_finite(word: int) -> bool:
    return bool(np.isfinite(struct.unpack("<f", struct.pack("<I", word))[0]))


def parse_rigid_binary(
    data: bytes, generation: int, label: str, run: ParsedRun
) -> list[tuple[int, ...]] | None:
    """Parse the whole .rigid grammar (fail closed): concatenated little-endian
    uint32 words, exactly 46 per draw with no header — dense ordinal from 0,
    object, lifetime, modelLo, modelHi, child, bone, meshLo, meshHi, first,
    count, vertices, history(0/1), generation, world[16], previous[16] float
    bits. Enforces the B-contract structural rules that the receipt can carry:
    dense ordinals, object/child/bone < 65535, lifetime > 0, model nonzero,
    0 < vertices <= 65536, count > 0 and a multiple of 3, history 0/1,
    generation equal to the view generation, finite world/previous matrices,
    affine row-major [3,7,11,15] = 0,0,0,1, history=0 requires previous
    bitwise identical to world, and no duplicate (object,lifetime,model,child)
    per view. Returns the row list or None."""
    if len(data) > RIGID_MAX_BYTES:
        run.errors.append(f"rigid_oversize:{label}:{len(data)}")
        return None
    if len(data) % 4 != 0:
        run.errors.append(f"rigid_size_not_word_aligned:{label}:{len(data)}")
        return None
    if len(data) % RIGID_ROW_BYTES != 0:
        run.errors.append(f"rigid_size_not_row_aligned:{label}:{len(data)}")
        return None
    words = struct.unpack(f"<{len(data) // 4}I", data)
    rows: list[tuple[int, ...]] = []
    seen_keys: set[tuple[int, int, int, int]] = set()
    for idx in range(len(words) // RIGID_WORDS_PER_ROW):
        row = words[idx * RIGID_WORDS_PER_ROW:(idx + 1) * RIGID_WORDS_PER_ROW]
        tag = f"{label}:draw{idx}"
        if row[0] != idx:
            run.errors.append(f"rigid_non_dense_ordinal:{tag}:{row[0]}")
            return None
        object_id, lifetime = row[1], row[2]
        model = row[3] | (row[4] << 32)
        child, bone = row[5], row[6]
        first, count, vertices, history, gen = row[9], row[10], row[11], row[12], row[13]
        if object_id >= 65535:
            run.errors.append(f"rigid_object_out_of_range:{tag}:{object_id}")
            return None
        if lifetime == 0:
            run.errors.append(f"rigid_zero_lifetime:{tag}")
            return None
        if model == 0:
            run.errors.append(f"rigid_zero_model:{tag}")
            return None
        if child >= 65535 or bone >= 65535:
            run.errors.append(f"rigid_child_bone_out_of_range:{tag}:{child},{bone}")
            return None
        if vertices == 0 or vertices > 65536:
            run.errors.append(f"rigid_vertices_out_of_range:{tag}:{vertices}")
            return None
        if count == 0 or count % 3 != 0:
            run.errors.append(f"rigid_count_not_positive_multiple_of_3:{tag}:{count}")
            return None
        # first+count is verified in the uint32 domain: the widened sum of the
        # two uint32 fields must itself fit in uint32 (no wraparound).
        if first + count > UINT32_MAX + 1:
            run.errors.append(f"rigid_first_count_uint32_overflow:{tag}:{first}+{count}")
            return None
        if history not in (0, 1):
            run.errors.append(f"rigid_history_not_0_or_1:{tag}:{history}")
            return None
        if gen != generation:
            run.errors.append(f"rigid_generation_mismatch:{tag}:{gen}!={generation}")
            return None
        world, previous = row[14:30], row[30:46]
        if not all(_f32_bits_finite(w) for w in world) or not all(
            _f32_bits_finite(w) for w in previous
        ):
            run.errors.append(f"rigid_nonfinite_matrix:{tag}")
            return None
        # Affine row-major: entries [3,7,11] are 0.0 bits, [15] is 1.0 bits.
        if world[3] != 0 or world[7] != 0 or world[11] != 0 or world[15] != 0x3F800000:
            run.errors.append(f"rigid_world_not_affine:{tag}")
            return None
        if previous[3] != 0 or previous[7] != 0 or previous[11] != 0 or previous[15] != 0x3F800000:
            run.errors.append(f"rigid_previous_not_affine:{tag}")
            return None
        if history == 0 and tuple(previous) != tuple(world):
            run.errors.append(f"rigid_no_history_previous_differs:{tag}")
            return None
        key = (object_id, lifetime, model, child)
        if key in seen_keys:
            run.errors.append(f"rigid_duplicate_draw_key:{tag}")
            return None
        seen_keys.add(key)
        rows.append(tuple(row))
    return rows


def rigid_key_hash(rows: list[tuple[int, ...]]) -> str:
    """FNV-1a64 over the ordered per-call 26-word key projection of each .rigid
    draw: ordinal, object, lifetime, modelLo, modelHi, child, bone, first,
    count, vertices, world[16] — the LEVELRIGIDKEY/LEVELRIGIDISSUE hash input."""
    projection = [
        (r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[9], r[10], r[11]) + r[14:30]
        for r in rows
    ]
    return fnv1a64_words(projection)


def parse_skin_binary(
    data: bytes, generation: int, label: str, run: ParsedRun,
    max_bytes: int | None = None,
) -> list[tuple[int, ...]] | None:
    """Parse the whole .skin grammar (fail closed): concatenated little-endian
    uint32 words with no header, variable length per draw — ordinal, object,
    lifetime, modelLo, modelHi, child, meshLo, meshHi, first, count, vertices,
    influences, boneCount, history(0/1), generation (15), world[16],
    previous[16] (47), current palette (boneCount*12), previous palette
    (boneCount*12). Enforces the B-contract structural rules: dense ordinals,
    object/child < 65535, lifetime > 0, model nonzero, 0 < vertices <= 65536,
    count > 0 and a multiple of 3, first+count verified in the uint32 domain,
    influences 1..4, boneCount 1..128 (fail closed over 128), history 0/1,
    generation equal to the view generation, finite world/previous matrices
    and finite palette floats, affine row-major [3,7,11,15] = 0,0,0,1,
    history=0 requires previous and previous palette bitwise identical to
    world and current palette, and no duplicate (object,lifetime,model,child)
    per view. At most MAX_SKIN_DRAWS records are decoded even when the named
    selected count is lower. max_bytes, when given, tightens the allocation
    bound to min(SKIN_MAX_BYTES, max_bytes) before any word tuple is built.
    Returns the row list or None."""
    cap = SKIN_MAX_BYTES if max_bytes is None else min(SKIN_MAX_BYTES, max_bytes)
    if len(data) > cap:
        run.errors.append(f"skin_oversize:{label}:{len(data)}")
        return None
    if len(data) % 4 != 0:
        run.errors.append(f"skin_size_not_word_aligned:{label}:{len(data)}")
        return None
    words = struct.unpack(f"<{len(data) // 4}I", data)
    rows: list[tuple[int, ...]] = []
    seen_keys: set[tuple[int, int, int, int]] = set()
    i = 0
    n = len(words)
    idx = 0
    while i < n:
        tag = f"{label}:draw{idx}"
        if idx >= MAX_SKIN_DRAWS:
            run.errors.append(f"skin_too_many_draws:{tag}:>{MAX_SKIN_DRAWS}")
            return None
        if i + SKIN_HEAD_WORDS > n:
            run.errors.append(f"skin_truncated_row:{tag}:word{i}")
            return None
        head = words[i:i + SKIN_HEAD_WORDS]
        ordinal, object_id, lifetime = head[0], head[1], head[2]
        model = head[3] | (head[4] << 32)
        child = head[5]
        first, count, vertices = head[8], head[9], head[10]
        influences, bone_count = head[11], head[12]
        history, gen = head[13], head[14]
        if influences < 1 or influences > MAX_INFLUENCES:
            run.errors.append(f"skin_influences_out_of_range:{tag}:{influences}")
            return None
        if bone_count < 1 or bone_count > MAX_SKIN_BONES:
            run.errors.append(f"skin_bone_count_out_of_range:{tag}:{bone_count}")
            return None
        palette_words = bone_count * 12
        row_len = SKIN_HEAD_WORDS + 2 * palette_words
        if i + row_len > n:
            run.errors.append(f"skin_truncated_palette:{tag}:word{i}")
            return None
        row = words[i:i + row_len]
        if ordinal != idx:
            run.errors.append(f"skin_non_dense_ordinal:{tag}:{ordinal}")
            return None
        if object_id >= 65535:
            run.errors.append(f"skin_object_out_of_range:{tag}:{object_id}")
            return None
        if lifetime == 0:
            run.errors.append(f"skin_zero_lifetime:{tag}")
            return None
        if model == 0:
            run.errors.append(f"skin_zero_model:{tag}")
            return None
        if child >= 65535:
            run.errors.append(f"skin_child_out_of_range:{tag}:{child}")
            return None
        if vertices == 0 or vertices > 65536:
            run.errors.append(f"skin_vertices_out_of_range:{tag}:{vertices}")
            return None
        if count == 0 or count % 3 != 0:
            run.errors.append(f"skin_count_not_positive_multiple_of_3:{tag}:{count}")
            return None
        if first + count > UINT32_MAX + 1:
            run.errors.append(f"skin_first_count_uint32_overflow:{tag}:{first}+{count}")
            return None
        if history not in (0, 1):
            run.errors.append(f"skin_history_not_0_or_1:{tag}:{history}")
            return None
        if gen != generation:
            run.errors.append(f"skin_generation_mismatch:{tag}:{gen}!={generation}")
            return None
        world, previous = row[15:31], row[31:47]
        palette = row[47:47 + palette_words]
        prev_palette = row[47 + palette_words:row_len]
        if not all(_f32_bits_finite(w) for w in world) or not all(
            _f32_bits_finite(w) for w in previous
        ):
            run.errors.append(f"skin_nonfinite_matrix:{tag}")
            return None
        if not all(_f32_bits_finite(w) for w in palette) or not all(
            _f32_bits_finite(w) for w in prev_palette
        ):
            run.errors.append(f"skin_nonfinite_palette:{tag}")
            return None
        if world[3] != 0 or world[7] != 0 or world[11] != 0 or world[15] != 0x3F800000:
            run.errors.append(f"skin_world_not_affine:{tag}")
            return None
        if previous[3] != 0 or previous[7] != 0 or previous[11] != 0 or previous[15] != 0x3F800000:
            run.errors.append(f"skin_previous_not_affine:{tag}")
            return None
        if history == 0 and (tuple(previous) != tuple(world) or tuple(prev_palette) != tuple(palette)):
            run.errors.append(f"skin_no_history_previous_differs:{tag}")
            return None
        key = (object_id, lifetime, model, child)
        if key in seen_keys:
            run.errors.append(f"skin_duplicate_draw_key:{tag}")
            return None
        seen_keys.add(key)
        rows.append(tuple(row))
        i += row_len
        idx += 1
    return rows


def skin_key_digest(rows: list[tuple[int, ...]]) -> str:
    """FNV-1a64 over the ordered per-draw key projection of each .skin draw:
    ordinal, object, lifetime, modelLo, modelHi, child, first, count,
    vertices, influences, boneCount (11), world[16], current palette
    (boneCount*12) — one FNV stream continued across ordered rows. This is the
    LEVELSKIN keyDigest / LEVELSKINISSUE hash input."""
    projection = []
    for r in rows:
        bone_count = r[12]
        projection.append(
            (r[0], r[1], r[2], r[3], r[4], r[5], r[8], r[9], r[10], r[11], r[12])
            + r[15:31]
            + r[47:47 + bone_count * 12]
        )
    return fnv1a64_words(projection)


def skin_draw_moved(row: tuple[int, ...]) -> bool:
    """True when a history=1 .skin draw carries an actual numeric bone
    palette change: the current and previous palettes are decoded as float32
    values and compared numerically, so world-only motion and a signed-zero
    bit flip (0.0 vs -0.0) are not motion. Palettes are finite by the time
    this runs (parse_skin_binary rejects non-finite palette words)."""
    if row[13] != 1:
        return False
    bone_count = row[12]
    cur = np.fromiter(
        (struct.unpack("<f", struct.pack("<I", w))[0] for w in row[47:47 + bone_count * 12]),
        dtype=np.float32, count=bone_count * 12,
    )
    prev = np.fromiter(
        (struct.unpack("<f", struct.pack("<I", w))[0] for w in row[47 + bone_count * 12:]),
        dtype=np.float32, count=bone_count * 12,
    )
    return bool(np.any(cur != prev))


def hands_projection_problems(
    proj_bits: tuple[str, ...], proj_f32: np.ndarray | None, world_vp_bits: tuple[str, ...],
) -> list[str]:
    """Portable handsProjection (Device.mFullTransform_hud) checks, applied
    on the active path even for empty hands: all 16 words finite, word
    indices [12],[13],[15] numerically zero (either IEEE signed zero, since
    the origin is built from a negated dot), index [14] a negative float with
    abs in [0.00499, 0.00501], the perspective axis words [3],[7],[11]
    nonzero with unit length within 0.0001, and the projection must not be
    the world VP. Pair/issue equality stays exact bitwise on the hex words."""
    problems: list[str] = []
    if proj_f32 is None or len(proj_bits) != HANDS_PROJ_WORDS:
        return ["malformed_projection_words"]
    flat = proj_f32.ravel()
    if not np.all(np.isfinite(flat)):
        problems.append("nonfinite_projection")
    else:
        if any(float(flat[i]) != 0.0 for i in (12, 13, 15)):
            problems.append("projection_row3_not_zero")
        z = float(flat[14])
        if z >= 0.0 or not (HANDS_PROJ_Z_TARGET - HANDS_PROJ_Z_TOL
                            <= abs(z) <= HANDS_PROJ_Z_TARGET + HANDS_PROJ_Z_TOL):
            problems.append("projection_z_not_minus_0_005")
        axis = flat[[3, 7, 11]].astype(np.float64)
        norm = float(np.sqrt(np.sum(axis * axis)))
        if norm == 0.0 or abs(norm - 1.0) > HANDS_PROJ_AXIS_TOL:
            problems.append("projection_axis_not_unit")
    if tuple(proj_bits) == tuple(world_vp_bits):
        problems.append("projection_equals_world_vp")
    return problems


SKY_WORD_COUNT = 17  # sky[3] fogNear fog[3] fogFar sun[3] direction[3] ambient[3]
# Solar-rim cosine above which the numerical probe is excluded from the
# byte tolerance (never from the exact pair compare over the whole frame).
SKY_RIM_COSINE = 0.99989
# Pixel-centre sampling grid stride for the sky oracle (no full-frame float alloc).
SKY_GRID_STRIDE = 32


def sky_words_to_f32(words: tuple[str, ...]) -> np.ndarray | None:
    """17 hex8 words -> float32 values (big-endian bit strings); None if malformed."""
    if len(words) != SKY_WORD_COUNT or not all(HEX8_RE.match(w) for w in words):
        return None
    return np.array(
        [struct.unpack(">f", bytes.fromhex(w))[0] for w in words], dtype=np.float32
    )


def sky_env_problems(vals: np.ndarray) -> list[str]:
    """B-side env validation: finite words, nonnegative RGB, fogNear >= 0,
    fogFar > fogNear, nonzero direction. No clamping, fail closed."""
    problems: list[str] = []
    if not np.all(np.isfinite(vals)):
        return ["nonfinite_words"]
    sky, fog_near, fog, fog_far = vals[0:3], vals[3], vals[4:7], vals[7]
    sun, direction, ambient = vals[8:11], vals[11:14], vals[14:17]
    for name, v in (("sky", sky), ("fog", fog), ("sun", sun), ("ambient", ambient)):
        if np.any(v < 0.0):
            problems.append(f"negative_{name}_rgb")
    if fog_near < 0.0:
        problems.append("negative_fog_near")
    if not fog_far > fog_near:
        problems.append("fog_far_not_greater_fog_near")
    if not np.any(direction != 0.0):
        problems.append("zero_direction")
    return problems


def _saturate64(x: np.ndarray | float) -> np.ndarray | float:
    return np.minimum(np.maximum(x, 0.0), 1.0)


def sky_pixel_rgba(
    vp: np.ndarray, vals: np.ndarray, x: int, y: int, width: int, height: int
) -> tuple[int, int, int, int, float]:
    """Independent double-precision sky oracle for one pixel centre.

    Row-major VP, NDC (2*(x+0.5)/width-1, 1-2*(y+0.5)/height), unit ray towards
    +w. Returns (r, g, b, a, cosine) as RGBA8 bytes plus the sun cosine."""
    m = np.asarray(vp, dtype=np.float64).reshape(4, 4)
    ndc_x = 2.0 * (x + 0.5) / width - 1.0
    ndc_y = 1.0 - 2.0 * (y + 0.5) / height
    col3 = m[0:3, 3]
    ray_x = m[0:3, 0] - ndc_x * col3
    ray_y = m[0:3, 1] - ndc_y * col3
    r = np.cross(ray_x, ray_y)
    norm = np.linalg.norm(r)
    if norm > 0.0:
        r = r / norm
    if np.dot(r, col3) < 0.0:
        r = -r
    env = np.asarray(vals, dtype=np.float64)
    sky, fog, sun = env[0:3], env[4:7], env[8:11]
    direction = env[11:14]
    grad_t = float(_saturate64(0.20 + 1.6 * r[1]))
    gradient = fog + (2.0 * sky - fog) * grad_t
    s = -direction / np.linalg.norm(direction)
    cosine = float(_saturate64(np.dot(r, s)))
    t = float(_saturate64((cosine - 0.99992) / (0.99997 - 0.99992)))
    disc = 0.25 * cosine**128 + t * t * (3.0 - 2.0 * t)
    rgb = _saturate64(gradient + sun * disc)
    out = [int(np.floor(c * 255.0 + 0.5)) for c in rgb]
    out = [min(max(c, 0), 255) for c in out]
    return out[0], out[1], out[2], 255, cosine


def validate_atmosphere(primary: ParsedRun, other: ParsedRun) -> list[str]:
    """--atmosphere pair validation: exactly one ordered LEVELSKY row per view
    row in each log, valid env words, and bit-exact LEVELSKY equality across
    runs for every active play key."""
    errors: list[str] = []

    def add(stream: str, code: str, detail: str, view: str = "") -> None:
        errors.append(f"{code}:{detail}" if detail else code)

    for stream, run in (("primary", primary), ("other", other)):
        vseq = [(r.dev, r.view) for r in run.view_rows]
        sseq = [(r.dev, r.view) for r in run.skies]
        _check_row_seq(stream, "levelsky", vseq, sseq, add)
        for s in run.skies:
            tag = f"{stream}:dev{s.dev}_{s.view}_line{s.lineno}"
            vals = sky_words_to_f32(s.words)
            if vals is None:
                add(stream, "levelsky_malformed_words", tag, s.view)
                continue
            for problem in sky_env_problems(vals):
                add(stream, f"levelsky_{problem}", tag, s.view)

    # Bit-exact LEVELSKY comparison for every active play key.
    play_of = {(r.dev, r.view): r.play for r in other.view_rows}
    for sp, so in zip(primary.skies, other.skies):
        play = play_of.get((so.dev, so.view), UINT32_MAX)
        if play == UINT32_MAX:
            continue
        if sp.words != so.words:
            add("primary", "levelsky_pair_mismatch",
                f"play{play}_{sp.view}:dev{sp.dev}_line{sp.lineno}!=dev{so.dev}_line{so.lineno}",
                sp.view)

    return errors


def atmosphere_stream_stats(primary: ParsedRun, other: ParsedRun | None) -> dict[str, Any]:
    """Per-stream, per-view LEVELSKY coverage: view rows, sky rows, distinct
    word sets."""
    streams: dict[str, Any] = {}
    runs = [("primary", primary)] + ([("other", other)] if other is not None else [])
    for stream, run in runs:
        per_view: dict[str, Any] = {}
        for view in EXPECTED_VIEWS:
            skies = [r for r in run.skies if r.view == view]
            per_view[view] = {
                "view_rows": sum(1 for r in run.view_rows if r.view == view),
                "sky_rows": len(skies),
                "distinct_word_sets": len({r.words for r in skies}),
            }
        streams[stream] = per_view
    return streams


def validate_sample_images(
    files: dict[str, Path],
    view: str,
    row: ViewRow,
    receipts: list[tuple[int, ...]],
    label: str,
    run: ParsedRun,
    cache: dict[str, bytes | None],
    surface_kinds: dict[int, int] | None = None,
    atmosphere: bool = False,
    sky_words: tuple[str, ...] | None = None,
    sky_total: dict[str, int] | None = None,
    rigid: bool = False,
    rigid_draws: int = 0,
    rigid_total: dict[str, int] | None = None,
    skin: bool = False,
    skin_draws: int = 0,
    skin_total: dict[str, int] | None = None,
    hands: bool = False,
    hands_draws: int = 0,
    hands_total: dict[str, int] | None = None,
) -> dict[str, Any]:
    meta: dict[str, Any] = {"view": view, "play": row.play, "dev": row.dev}
    expected_bytes = row.width * row.height * 4
    raws: dict[str, bytes] = {}
    for kind in ("id", "color", "depth"):
        fname = f"{view}.{kind}.raw"
        raw = read_raw_once(files.get(fname), expected_bytes, cache, label, run)
        if raw is None:
            continue
        raws[kind] = raw
        meta[kind] = {"bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}

    id_arr: np.ndarray | None = None
    fg: np.ndarray | None = None
    if "id" in raws:
        id_arr = np.frombuffer(raws["id"], dtype="<u4").reshape((row.height, row.width))
        fg = id_arr != 0
        fg_count = int(np.count_nonzero(fg))
        hands_mask = np.zeros(fg.shape, dtype=bool)
        meta["id"]["foreground_pixels"] = fg_count
        if fg_count == 0 and row.draws > 0:
            run.errors.append(f"empty_foreground:{label}:{view}")
        vis_mat: dict[int, int] = {}
        for r in receipts:
            visual, material = r[1], r[2]
            if visual > MAX_VISUAL:
                run.errors.append(f"out_of_range_visual:{label}:{view}:{visual}")
                continue
            if material > MAX_MATERIAL:
                run.errors.append(f"material_over_24_bits:{label}:{view}:{material}")
                continue
            if surface_kinds is not None and material not in surface_kinds:
                run.errors.append(f"receipt_material_unresolved:{label}:{view}:{material}")
            if visual in vis_mat and vis_mat[visual] != material:
                run.errors.append(f"conflicting_material:{label}:{view}:{visual}")
            else:
                vis_mat[visual] = material
        sorted_visuals = sorted(vis_mat.keys())
        expected_ids = np.array([v + 1 for v in sorted_visuals], dtype="<u4")
        expected_colors = np.array(
            [vis_mat[v] | 0xFF000000 for v in sorted_visuals], dtype="<u4"
        )
        if fg_count > 0:
            fg_ids = id_arr[fg]
            # Hands ids (>= 0xe0000000) also carry the skin and rigid high
            # bits, so the hands mask is taken first, ahead of the skin mask.
            hands_mask = (fg_ids >= HANDS_ID_FLAG) if hands else np.zeros(fg_ids.shape, dtype=bool)
            if np.any(hands_mask):
                # Low 29 bits decode the hands draw ordinal.
                ords = (fg_ids[hands_mask] & HANDS_ID_MASK).astype(np.int64)
                if view != "main":
                    # No hands in pip (or any non-main view).
                    run.errors.append(f"hands_id_in_non_main_view:{label}:{view}")
                if hands_draws == 0 or int(ords.max()) >= hands_draws:
                    run.errors.append(
                        f"hands_id_ordinal_out_of_range:{label}:{view}:"
                        f"max={int(ords.max())}:draws={hands_draws}"
                    )
                if hands_total is not None:
                    hands_total["pixels"] += int(np.count_nonzero(hands_mask))
                meta["hands_foreground_pixels"] = int(np.count_nonzero(hands_mask))
            # Skin ids (>= 0xc0000000) also carry the rigid high bit, so the
            # skin mask is taken next and excluded from the rigid decode.
            skin_mask = ((fg_ids >= SKIN_ID_FLAG) & ~hands_mask) if skin else np.zeros(fg_ids.shape, dtype=bool)
            if np.any(skin_mask):
                # Low 30 bits decode the skin draw ordinal.
                ords = (fg_ids[skin_mask] & SKIN_ID_MASK).astype(np.int64)
                if skin_draws == 0 or int(ords.max()) >= skin_draws:
                    run.errors.append(
                        f"skin_id_ordinal_out_of_range:{label}:{view}:"
                        f"max={int(ords.max())}:draws={skin_draws}"
                    )
                if skin_total is not None:
                    skin_total["pixels"] += int(np.count_nonzero(skin_mask))
                meta["skin_foreground_pixels"] = int(np.count_nonzero(skin_mask))
            rigid_mask = ((fg_ids >= RIGID_ID_FLAG) & ~skin_mask & ~hands_mask) if rigid else np.zeros(fg_ids.shape, dtype=bool)
            if np.any(rigid_mask):
                # High-bit ids decode the low 31 bits as a rigid draw ordinal;
                # with --rigid they leave the static receipt lookups entirely.
                ords = (fg_ids[rigid_mask] & RIGID_ID_MASK).astype(np.int64)
                if rigid_draws == 0 or int(ords.max()) >= rigid_draws:
                    run.errors.append(
                        f"rigid_id_ordinal_out_of_range:{label}:{view}:"
                        f"max={int(ords.max())}:draws={rigid_draws}"
                    )
                if rigid_total is not None:
                    rigid_total["pixels"] += int(np.count_nonzero(rigid_mask))
                meta["rigid_foreground_pixels"] = int(np.count_nonzero(rigid_mask))
            static_ids = fg_ids[~rigid_mask & ~skin_mask & ~hands_mask]
            if static_ids.size == 0:
                if expected_ids.size == 0 and static_ids.size == 0 and not np.any(rigid_mask) \
                        and not np.any(hands_mask):
                    run.errors.append(f"unbound_id:{label}:{view}:count={fg_count}")
            else:
                pos = np.searchsorted(expected_ids, static_ids)
                in_bounds = pos < expected_ids.size
                matched = np.zeros(static_ids.shape, dtype=bool)
                matched[in_bounds] = expected_ids[pos[in_bounds]] == static_ids[in_bounds]
                if not np.all(matched):
                    bad = int(np.count_nonzero(~matched))
                    run.errors.append(f"unbound_id:{label}:{view}:count={bad}")
                if "color" in raws:
                    color_u32 = np.frombuffer(raws["color"], dtype="<u4").reshape((row.height, row.width))
                    all_fg_colors = color_u32[fg]
                    if np.any(hands_mask):
                        # Hands foreground pixels must be opaque (alpha 255).
                        hands_alpha_bad = int(
                            np.count_nonzero((all_fg_colors[hands_mask] >> 24) != 0xFF)
                        )
                        if hands_alpha_bad > 0:
                            run.errors.append(
                                f"hands_alpha_not_255:{label}:{view}:pixels={hands_alpha_bad}"
                            )
                    if np.any(skin_mask):
                        # Skin foreground pixels must be opaque (alpha 255).
                        skin_alpha_bad = int(
                            np.count_nonzero((all_fg_colors[skin_mask] >> 24) != 0xFF)
                        )
                        if skin_alpha_bad > 0:
                            run.errors.append(
                                f"skin_alpha_not_255:{label}:{view}:pixels={skin_alpha_bad}"
                            )
                    if np.any(rigid_mask):
                        # Rigid foreground pixels are shaded by the diagnostic
                        # pass; like solids they must be opaque (alpha 255).
                        rigid_alpha_bad = int(
                            np.count_nonzero((all_fg_colors[rigid_mask] >> 24) != 0xFF)
                        )
                        if rigid_alpha_bad > 0:
                            run.errors.append(
                                f"rigid_alpha_not_255:{label}:{view}:pixels={rigid_alpha_bad}"
                            )
                    fg_colors = all_fg_colors[~rigid_mask & ~skin_mask & ~hands_mask]
                    mpos = pos[matched]
                    if surface_kinds is not None:
                        # Surface mode: no packed material RGB; foreground alpha
                        # must be exactly 255 and diagnostic (kind 0) pixels
                        # must be exactly magenta RGB. No colour tolerances.
                        alpha_bad = int(np.count_nonzero((fg_colors[matched] >> 24) != 0xFF))
                        if alpha_bad > 0:
                            run.errors.append(f"fg_alpha_not_255:{label}:{view}:pixels={alpha_bad}")
                        kinds_arr = np.array(
                            [surface_kinds.get(vis_mat[v], -1) for v in sorted_visuals]
                        )
                        diag = kinds_arr[mpos] == 0
                        bad_diag = int(np.count_nonzero(diag & (fg_colors[matched] != MAGENTA_RGBA)))
                        if bad_diag > 0:
                            run.errors.append(f"diagnostic_not_magenta:{label}:{view}:pixels={bad_diag}")
                        counts: dict[int, int] = {}
                        for k in kinds_arr[mpos]:
                            counts[int(k)] = counts.get(int(k), 0) + 1
                        meta["kind_pixel_counts"] = {str(k): counts[k] for k in sorted(counts)}
                    else:
                        mism = fg_colors[matched] != expected_colors[mpos]
                        bad = int(np.count_nonzero(mism))
                        if bad > 0:
                            run.errors.append(f"fg_color_mismatch:{label}:{view}:pixels={bad}")
        if "color" in raws:
            color_u32 = np.frombuffer(raws["color"], dtype="<u4").reshape((row.height, row.width))
            if atmosphere:
                # Atmosphere mode draws the sky as background: id 0 / depth 1
                # pixels must be opaque (alpha byte exactly 255) instead of
                # zero-coloured. Only then; other modes keep the zero check.
                bg_alpha_bad = int(np.count_nonzero((color_u32[~fg] >> 24) != 0xFF))
                if bg_alpha_bad > 0:
                    run.errors.append(f"bg_alpha_not_255:{label}:{view}:pixels={bg_alpha_bad}")
            else:
                bg_nonzero = int(np.count_nonzero(color_u32[~fg] != 0))
                if bg_nonzero > 0:
                    run.errors.append(f"nonzero_bg_color:{label}:{view}:pixels={bg_nonzero}")
        if (
            atmosphere
            and sky_words is not None
            and sky_total is not None
            and id_arr is not None
            and fg is not None
            and "color" in raws
            and row.vp_f32 is not None
        ):
            # Independent double-precision sky oracle on the pixel-centre grid
            # of stride 32 over background pixels only (no full-frame alloc).
            vals = sky_words_to_f32(sky_words)
            if vals is None or np.any(sky_env_problems(vals)):
                run.errors.append(f"sky_oracle_invalid_env:{label}:{view}")
            else:
                color_u32 = np.frombuffer(raws["color"], dtype="<u4").reshape(
                    (row.height, row.width)
                )
                checked = 0
                rim_excluded = 0
                max_diff = 0
                for py in range(0, row.height, SKY_GRID_STRIDE):
                    for px in range(0, row.width, SKY_GRID_STRIDE):
                        if bool(fg[py, px]) or id_arr[py, px] != 0:
                            continue  # sky pixels are background (id 0) only
                        er, eg, eb, _ea, cosine = sky_pixel_rgba(
                            row.vp_f32, vals, px, py, row.width, row.height
                        )
                        actual = int(color_u32[py, px])
                        diffs = (
                            abs((actual & 0xFF) - er),
                            abs(((actual >> 8) & 0xFF) - eg),
                            abs(((actual >> 16) & 0xFF) - eb),
                        )
                        checked += 1
                        if cosine > SKY_RIM_COSINE:
                            # Solar rim: excluded from the tolerance probe only;
                            # the exact pair compare still covers the whole frame.
                            rim_excluded += 1
                        else:
                            max_diff = max(max_diff, *diffs)
                sky_total["checked"] += checked
                if max_diff > 1:
                    run.errors.append(
                        f"sky_oracle_mismatch:{label}:{view}:max_byte_diff={max_diff}"
                    )
                meta["sky_oracle"] = {
                    "checked": checked,
                    "max_byte_diff": max_diff,
                    "rim_excluded": rim_excluded,
                }

    if "depth" in raws:
        depth_arr = np.frombuffer(raws["depth"], dtype="<f4").reshape((row.height, row.width))
        if not np.all(np.isfinite(depth_arr)):
            bad = int(depth_arr.size - np.count_nonzero(np.isfinite(depth_arr)))
            run.errors.append(f"nonfinite_depth:{label}:{view}:pixels={bad}")
        else:
            oob = (depth_arr < 0.0) | (depth_arr > 1.0)
            if np.any(oob):
                bad = int(np.count_nonzero(oob))
                run.errors.append(f"out_of_range_depth:{label}:{view}:pixels={bad}")
            meta["depth"]["min"] = float(np.min(depth_arr))
            meta["depth"]["max"] = float(np.max(depth_arr))
            if id_arr is not None and fg is not None:
                bg_bad = int(np.count_nonzero((~fg) & (depth_arr != np.float32(1.0))))
                if bg_bad > 0:
                    run.errors.append(f"bg_depth_not_one:{label}:{view}:pixels={bg_bad}")
                fg_one = int(np.count_nonzero(fg & (depth_arr == np.float32(1.0))))
                if fg_one > 0:
                    run.errors.append(f"fg_depth_one:{label}:{view}:pixels={fg_one}")
                if hands and np.any(hands_mask):
                    # Hands render at rmNear: finite solid depth in [0, 0.02]
                    # inclusive (finiteness and [0,1] already checked above).
                    hands_depth = depth_arr[fg][hands_mask]
                    hands_depth_bad = int(
                        np.count_nonzero(
                            (hands_depth < np.float32(0.0))
                            | (hands_depth > np.float32(HANDS_DEPTH_MAX))
                        )
                    )
                    if hands_depth_bad > 0:
                        run.errors.append(
                            f"hands_depth_out_of_range:{label}:{view}:pixels={hands_depth_bad}"
                        )
    return meta


def validate_samples(
    frames: list[int],
    primary: ParsedRun,
    other: ParsedRun | None,
    surface: bool = False,
    foliage: bool = False,
    atmosphere: bool = False,
    rigid: bool = False,
    skin: bool = False,
    hands: bool = False,
) -> list[dict[str, Any]]:
    p_kinds, o_kinds = surface_kind_maps(
        primary, other if other is not None else primary
    )
    sky_total = {"checked": 0}
    rigid_total = {"pixels": 0, "moving": 0, "adjacent": 0}
    rigid_sampled: dict[str, list[tuple[int, list[tuple[int, ...]]]]] = {}
    skin_total = {"pixels": 0, "moving": 0, "adjacent": 0}
    skin_sampled: dict[str, list[tuple[int, list[tuple[int, ...]]]]] = {}
    hands_total = {"pixels": 0, "adjacent": 0, "adjacent_slot": {1: 0, 2: 0},
                   "moving_slot": {1: 0, 2: 0}}
    hands_sampled: list[tuple[int, list[tuple[int, ...]]]] = []
    sample_reports: list[dict[str, Any]] = []
    scan_dump_root(Path(primary.dump_path), frames, "primary", primary)
    if other is not None:
        scan_dump_root(Path(other.dump_path), frames, "other", other)
    for play in frames:
        entry: dict[str, Any] = {"play": play}
        # Find the views logged for this sampled play in the primary run.
        rows = [r for r in primary.view_rows if r.play == play]
        if not rows:
            primary.errors.append(f"missing_sampled_play_in_log:{play}")
            sample_reports.append(entry)
            continue
        views: dict[str, ViewRow] = {}
        for r in rows:
            views.setdefault(r.view, r)
        base_exts = (SAMPLE_EXTS + (("trees",) if foliage else ()) + (("rigid",) if rigid else ())
                     + (("skin",) if skin else ()))
        # main.hands exists only for sampled main views, never in pip.
        expected = frozenset(
            f"{view}.{ext}"
            for view in views
            for ext in (base_exts + (("hands",) if hands and view == "main" else ()))
        )
        label = f"f{play}"
        files = scan_sample_dir(Path(primary.dump_path) / f"f{play}", expected, label, primary)
        cache: dict[str, bytes | None] = {}
        for view in SAMPLE_VIEWS:
            row = views.get(view)
            if row is None:
                continue
            ventry = entry.setdefault("views", {}).setdefault(view, {})
            if files is None:
                continue
            receipts: list[tuple[int, ...]] | None = None
            issued_path = files.get(f"{view}.issued")
            if issued_path is not None:
                receipts = parse_receipt(issued_path, label, primary)
            if receipts is not None:
                if len(receipts) != row.draws:
                    primary.errors.append(
                        f"receipt_count_mismatch:{label}:{len(receipts)}!={row.draws}"
                    )
                recomputed = fnv1a64_words(receipts)
                if recomputed != row.digest:
                    primary.errors.append(
                        f"digest_recompute_mismatch:{label}:{recomputed}!={row.digest}"
                    )
                ventry.update(
                    {
                        "digest": row.digest,
                        "recomputed": recomputed,
                        "receipt_rows": len(receipts),
                    }
                )
                srow = next(
                    (s for s in primary.skies if s.dev == row.dev and s.view == view), None
                )
                rrow = next(
                    (r for r in primary.rigids if r.dev == row.dev and r.view == view), None
                )
                skrow = next(
                    (s for s in primary.skins if s.dev == row.dev and s.view == view), None
                )
                hrow = next(
                    (h for h in primary.hands_rows if h.dev == row.dev and h.view == view),
                    None,
                )
                meta = validate_sample_images(files, view, row, receipts, label, primary, cache,
                                              p_kinds if surface else None,
                                              atmosphere=atmosphere,
                                              sky_words=srow.words if srow else None,
                                              sky_total=sky_total,
                                              rigid=rigid,
                                              rigid_draws=rrow.selected if rrow else 0,
                                              rigid_total=rigid_total,
                                              skin=skin,
                                              skin_draws=skrow.selected if skrow else 0,
                                              skin_total=skin_total if skin else None,
                                              hands=hands,
                                              hands_draws=hrow.selected if hrow else 0,
                                              hands_total=hands_total if hands else None)
                ventry.update(meta)
            # Pair comparison: byte-exact receipt and raws against the other run.
            if other is not None:
                other_rows = [r for r in other.view_rows if r.play == play and r.view == view]
                olabel = f"other_f{play}/{view}"
                orow = other_rows[0] if other_rows else None
                other_views = {r.view for r in other.view_rows if r.play == play}
                oexpected = frozenset(
                    f"{v}.{ext}"
                    for v in other_views
                    for ext in (base_exts + (("hands",) if hands and v == "main" else ()))
                )
                ofiles = scan_sample_dir(
                    Path(other.dump_path) / f"f{play}", oexpected, olabel, other
                )
                ocache: dict[str, bytes | None] = {}
                oreceipts: list[tuple[int, ...]] | None = None
                if ofiles is not None:
                    oissued = ofiles.get(f"{view}.issued")
                    if oissued is not None:
                        oreceipts = parse_receipt(oissued, olabel, other)
                if oreceipts is not None and receipts is not None:
                    if oreceipts != receipts:
                        primary.errors.append(f"pair_receipt_mismatch:f{play}/{view}")
                    if fnv1a64_words(oreceipts) != row.digest:
                        other.errors.append(f"digest_recompute_mismatch:{olabel}")
                if ofiles is not None and orow is not None:
                    orow_r = next(
                        (r for r in other.rigids if r.dev == orow.dev and r.view == view), None
                    )
                    orow_s = next(
                        (s for s in other.skins if s.dev == orow.dev and s.view == view), None
                    )
                    orow_h = next(
                        (h for h in other.hands_rows if h.dev == orow.dev and h.view == view),
                        None,
                    )
                    ometa = validate_sample_images(
                        ofiles, view, orow, oreceipts or [], olabel, other, ocache,
                        o_kinds if surface else None,
                        atmosphere=atmosphere,
                        rigid=rigid,
                        rigid_draws=orow_r.selected if orow_r else 0,
                        skin=skin,
                        skin_draws=orow_s.selected if orow_s else 0,
                        hands=hands,
                        hands_draws=orow_h.selected if orow_h else 0,
                    )
                    ventry["other"] = {k: ometa.get(k) for k in ("id", "color", "depth")}
                # Byte-exact compare through the size-guarded one-read cache so
                # unreadable or length-invalid files never cause large rereads.
                expected_bytes = row.width * row.height * 4
                oexpected_bytes = (
                    orow.width * orow.height * 4 if orow is not None else expected_bytes
                )
                if receipts is not None and oreceipts is not None:
                    a_path = files.get(f"{view}.issued") if files else None
                    b_path = ofiles.get(f"{view}.issued") if ofiles else None
                    ba = read_raw_once(a_path, None, cache, label, primary) if a_path else None
                    bb = read_raw_once(b_path, None, ocache, olabel, other) if b_path else None
                    if ba is not None and bb is not None and ba != bb:
                        primary.errors.append(f"pair_receipt_bytes_mismatch:f{play}/{view}")
                for kind in ("id.raw", "color.raw", "depth.raw"):
                    fname = f"{view}.{kind}"
                    a = read_raw_once(
                        files.get(fname) if files else None, expected_bytes, cache, label, primary
                    )
                    b = read_raw_once(
                        ofiles.get(fname) if ofiles else None, oexpected_bytes, ocache, olabel, other
                    )
                    if a is not None and b is not None and a != b:
                        primary.errors.append(f"pair_raw_bytes_mismatch:f{play}/{fname}")
                if foliage:
                    a = read_raw_once(
                        files.get(f"{view}.trees") if files else None, None, cache, label, primary
                    )
                    b = read_raw_once(
                        ofiles.get(f"{view}.trees") if ofiles else None, None, ocache, olabel, other
                    )
                    if a is not None and b is not None and a != b:
                        primary.errors.append(f"pair_trees_bytes_mismatch:f{play}/{view}")
                if rigid:
                    a = read_raw_once(
                        files.get(f"{view}.rigid") if files else None, None, cache, label, primary
                    )
                    b = read_raw_once(
                        ofiles.get(f"{view}.rigid") if ofiles else None, None, ocache, olabel, other
                    )
                    if a is not None and b is not None and a != b:
                        primary.errors.append(f"pair_rigid_bytes_mismatch:f{play}/{view}")
                if skin:
                    a = read_raw_once(
                        files.get(f"{view}.skin") if files else None, None, cache, label, primary
                    )
                    b = read_raw_once(
                        ofiles.get(f"{view}.skin") if ofiles else None, None, ocache, olabel, other
                    )
                    if a is not None and b is not None and a != b:
                        primary.errors.append(f"pair_skin_bytes_mismatch:f{play}/{view}")
                if hands and view == "main":
                    a = read_raw_once(
                        files.get(f"{view}.hands") if files else None, None, cache, label, primary
                    )
                    b = read_raw_once(
                        ofiles.get(f"{view}.hands") if ofiles else None, None, ocache, olabel, other
                    )
                    if a is not None and b is not None and a != b:
                        primary.errors.append(f"pair_hands_bytes_mismatch:f{play}/{view}")
            # Foliage mode: parse the whole .trees grammar and reconcile it with
            # the paired LEVELTREE row (totals and exact digest).
            if foliage and files is not None:
                tdata = read_raw_once(files.get(f"{view}.trees"), None, cache, label, primary)
                if tdata is not None:
                    # Ordinals index the whole selected .issued of this view.
                    batches = parse_trees_binary(tdata, row.draws, label, primary)
                    if batches is not None:
                        trow = next(
                            (t for t in primary.trees if t.dev == row.dev and t.view == view),
                            None,
                        )
                        if trow is None:
                            primary.errors.append(
                                f"leveltree_missing_for_sampled_view:{label}:{view}:dev{row.dev}"
                            )
                        else:
                            tdigest = trees_digest(tdata)
                            instances = sum(len(p) // 16 for _, _, p in batches)
                            if len(batches) != trow.batches:
                                primary.errors.append(
                                    f"leveltree_batches_mismatch:{label}:{view}:"
                                    f"{len(batches)}!={trow.batches}"
                                )
                            if instances != trow.instances:
                                primary.errors.append(
                                    f"leveltree_instances_mismatch:{label}:{view}:"
                                    f"{instances}!={trow.instances}"
                                )
                            if tdigest != trow.digest:
                                primary.errors.append(
                                    f"leveltree_digest_mismatch:{label}:{view}:"
                                    f"{tdigest}!={trow.digest}"
                                )
                            st = sum(1 for _, lod, _ in batches if lod == LOD_ST)
                            ventry["trees"] = {
                                "batches": len(batches),
                                "instances": instances,
                                "st_batches": st,
                                "pm_batches": len(batches) - st,
                                "zero_triangles": trow.zero_triangles,
                                "digest": trow.digest,
                                "recomputed": tdigest,
                                "bytes": len(tdata),
                                "sha256": hashlib.sha256(tdata).hexdigest(),
                            }
            # Rigid mode: parse the whole .rigid grammar and reconcile it with
            # the paired LEVELRIGID/LEVELRIGIDKEY rows (counts, both digests).
            if rigid and files is not None:
                rrow = next(
                    (r for r in primary.rigids if r.dev == row.dev and r.view == view),
                    None,
                )
                krow = next(
                    (k for k in primary.rigid_keys if k.dev == row.dev and k.view == view),
                    None,
                )
                if rrow is not None and rrow.selected > MAX_RIGID_DRAWS:
                    # Reject oversized selected counts before decoding big receipts.
                    primary.errors.append(
                        f"levelrigid_selected_over_limit:{label}:{view}:"
                        f"dev{row.dev}:{rrow.selected}>{MAX_RIGID_DRAWS}"
                    )
                else:
                    rdata = read_raw_once(files.get(f"{view}.rigid"), None, cache, label, primary)
                    if rdata is None:
                        rrows = None
                    else:
                        rrows = parse_rigid_binary(rdata, row.generation, label, primary)
                    if rrows is not None:
                        rigid_sampled.setdefault(view, []).append((row.dev, rrows))
                        if rrow is None:
                            primary.errors.append(
                                f"levelrigid_missing_for_sampled_view:{label}:{view}:dev{row.dev}"
                            )
                        else:
                            rdigest = fnv1a64_words(rrows)
                            khash = rigid_key_hash(rrows)
                            history = sum(1 for r in rrows if r[12] == 1)
                            if len(rrows) != rrow.selected:
                                primary.errors.append(
                                    f"levelrigid_selected_mismatch:{label}:{view}:"
                                    f"{len(rrows)}!={rrow.selected}"
                                )
                            if history != rrow.history:
                                primary.errors.append(
                                    f"levelrigid_history_mismatch:{label}:{view}:"
                                    f"{history}!={rrow.history}"
                                )
                            if rdigest != rrow.digest:
                                primary.errors.append(
                                    f"levelrigid_digest_mismatch:{label}:{view}:"
                                    f"{rdigest}!={rrow.digest}"
                                )
                            if krow is None:
                                primary.errors.append(
                                    f"levelrigidkey_missing_for_sampled_view:{label}:{view}:dev{row.dev}"
                                )
                            else:
                                if krow.selected != len(rrows):
                                    primary.errors.append(
                                        f"levelrigidkey_selected_mismatch:{label}:{view}:"
                                        f"{krow.selected}!={len(rrows)}"
                                    )
                                if khash != krow.hash16:
                                    primary.errors.append(
                                        f"levelrigidkey_hash_mismatch:{label}:{view}:"
                                        f"{khash}!={krow.hash16}"
                                    )
                            ventry["rigid"] = {
                                "draws": len(rrows),
                                "history": history,
                                "digest": rrow.digest,
                                "recomputed": rdigest,
                                "key_hash": khash,
                                "bytes": len(rdata),
                                "sha256": hashlib.sha256(rdata).hexdigest(),
                            }
            # Skin mode: parse the whole variable-length .skin grammar and
            # reconcile it with the paired LEVELSKIN rows (counts, both digests).
            if skin and files is not None:
                krow = next(
                    (s for s in primary.skins if s.dev == row.dev and s.view == view),
                    None,
                )
                if krow is not None and krow.selected > MAX_RIGID_DRAWS:
                    # Reject oversized selected counts before decoding big receipts.
                    primary.errors.append(
                        f"levelskin_selected_over_limit:{label}:{view}:"
                        f"dev{row.dev}:{krow.selected}>{MAX_RIGID_DRAWS}"
                    )
                else:
                    # Bound the .skin read before it happens and the parser's
                    # word-tuple allocation to min(format cap, selected *
                    # (47+128*24)*4); selected <= 4096 is enforced above.
                    selected = krow.selected if krow is not None else MAX_SKIN_DRAWS
                    bound = min(SKIN_MAX_BYTES, selected * SKIN_ROW_MAX_WORDS * 4)
                    sdata = read_raw_once(files.get(f"{view}.skin"), None, cache, label,
                                          primary, max_bytes=bound)
                    if sdata is None:
                        srows = None
                    else:
                        srows = parse_skin_binary(sdata, row.generation, label, primary,
                                                  max_bytes=bound)
                    if srows is not None:
                        skin_sampled.setdefault(view, []).append((row.dev, srows))
                        if krow is None:
                            primary.errors.append(
                                f"levelskin_missing_for_sampled_view:{label}:{view}:dev{row.dev}"
                            )
                        else:
                            sdigest = fnv1a64_words(srows)
                            kdigest = skin_key_digest(srows)
                            history = sum(1 for r in srows if r[13] == 1)
                            if len(srows) != krow.selected:
                                primary.errors.append(
                                    f"levelskin_selected_mismatch:{label}:{view}:"
                                    f"{len(srows)}!={krow.selected}"
                                )
                            if history != krow.history:
                                primary.errors.append(
                                    f"levelskin_history_mismatch:{label}:{view}:"
                                    f"{history}!={krow.history}"
                                )
                            if sdigest != krow.digest:
                                primary.errors.append(
                                    f"levelskin_digest_mismatch:{label}:{view}:"
                                    f"{sdigest}!={krow.digest}"
                                )
                            if kdigest != krow.key_digest:
                                primary.errors.append(
                                    f"levelskin_key_digest_mismatch:{label}:{view}:"
                                    f"{kdigest}!={krow.key_digest}"
                                )
                            ventry["skin"] = {
                                "draws": len(srows),
                                "history": history,
                                "digest": krow.digest,
                                "recomputed": sdigest,
                                "key_digest": krow.key_digest,
                                "recomputed_key": kdigest,
                                "bytes": len(sdata),
                                "sha256": hashlib.sha256(sdata).hexdigest(),
                            }
            # Hands mode: parse the whole main.hands grammar (identical to
            # .skin) and reconcile it with the paired LEVELHANDS row (counts,
            # both digests), enforce arm slots and the common pair lifetime.
            if hands and view == "main" and files is not None:
                hrow = next(
                    (h for h in primary.hands_rows if h.dev == row.dev and h.view == "main"),
                    None,
                )
                if hrow is not None and hrow.selected > MAX_SKIN_DRAWS:
                    # Reject oversized selected counts before decoding big receipts.
                    primary.errors.append(
                        f"levelhands_selected_over_limit:{label}:{view}:"
                        f"dev{row.dev}:{hrow.selected}>{MAX_SKIN_DRAWS}"
                    )
                else:
                    # Same bounded read/allocation as .skin.
                    selected = hrow.selected if hrow is not None else MAX_SKIN_DRAWS
                    bound = min(SKIN_MAX_BYTES, selected * SKIN_ROW_MAX_WORDS * 4)
                    hdata = read_raw_once(files.get(f"{view}.hands"), None, cache, label,
                                          primary, max_bytes=bound)
                    if hdata is None:
                        hrows = None
                    else:
                        hrows = parse_skin_binary(hdata, row.generation, label, primary,
                                                  max_bytes=bound)
                    if hrows is not None:
                        hands_sampled.append((row.dev, hrows))
                        if hrow is None:
                            primary.errors.append(
                                f"levelhands_missing_for_sampled_view:{label}:{view}:dev{row.dev}"
                            )
                        else:
                            hdigest = fnv1a64_words(hrows)
                            kdigest = skin_key_digest(hrows)
                            history = sum(1 for r in hrows if r[13] == 1)
                            if len(hrows) != hrow.selected:
                                primary.errors.append(
                                    f"levelhands_selected_mismatch:{label}:{view}:"
                                    f"{len(hrows)}!={hrow.selected}"
                                )
                            if history != hrow.history:
                                primary.errors.append(
                                    f"levelhands_history_mismatch:{label}:{view}:"
                                    f"{history}!={hrow.history}"
                                )
                            if hdigest != hrow.digest:
                                primary.errors.append(
                                    f"levelhands_digest_mismatch:{label}:{view}:"
                                    f"{hdigest}!={hrow.digest}"
                                )
                            if kdigest != hrow.key_digest:
                                primary.errors.append(
                                    f"levelhands_key_digest_mismatch:{label}:{view}:"
                                    f"{kdigest}!={hrow.key_digest}"
                                )
                            # Arm slots: object is 1 or 2, one lifetime per
                            # slot, and a common pair lifetime when both are
                            # present in the same view (geometry may be shared).
                            slot_lifetime: dict[int, int] = {}
                            for r in hrows:
                                slot = r[1]
                                if slot not in HANDS_SLOTS:
                                    primary.errors.append(
                                        f"hands_object_not_arm_slot:{label}:{view}:"
                                        f"dev{row.dev}:draw{r[0]}:object={slot}"
                                    )
                                    continue
                                if slot in slot_lifetime and slot_lifetime[slot] != r[2]:
                                    primary.errors.append(
                                        f"hands_slot_lifetime_mismatch:{label}:{view}:"
                                        f"dev{row.dev}:slot={slot}"
                                    )
                                slot_lifetime[slot] = r[2]
                            if len(slot_lifetime) > 1 and len(set(slot_lifetime.values())) != 1:
                                primary.errors.append(
                                    f"hands_pair_lifetime_mismatch:{label}:{view}:"
                                    f"dev{row.dev}:{slot_lifetime}"
                                )
                            ventry["hands"] = {
                                "draws": len(hrows),
                                "history": history,
                                "digest": hrow.digest,
                                "recomputed": hdigest,
                                "key_digest": hrow.key_digest,
                                "recomputed_key": kdigest,
                                "slots": sorted(slot_lifetime),
                                "bytes": len(hdata),
                                "sha256": hashlib.sha256(hdata).hexdigest(),
                            }
        sample_reports.append(entry)
    if atmosphere and sky_total["checked"] == 0:
        # Positive sky coverage is required across the whole route; there is
        # no minimum per individual (possibly indoor) view.
        primary.errors.append("no_sky_coverage_across_run")
    if rigid:
        # History proof on adjacent sampled device frames of the same view
        # only (dev_b == dev_a + 1): gaps between sampled frames have unknown
        # intermediate views, so no cross-sample comparison happens there.
        # The draw key carries the generation and the full mesh hash; a
        # persistent key must carry history=1 and reuse the previous frame's
        # world as its previous matrix bit-for-bit, and a new key must not
        # claim history.
        for view, entries in rigid_sampled.items():
            entries.sort(key=lambda e: e[0])
            for (dev_a, rows_a), (dev_b, rows_b) in zip(entries, entries[1:]):
                if dev_b != dev_a + 1:
                    continue
                prev_world = {
                    (r[13],) + r[1:9]: tuple(r[14:30]) for r in rows_a
                }
                for r in rows_b:
                    key = (r[13],) + r[1:9]
                    if key in prev_world:
                        if r[12] != 1:
                            primary.errors.append(
                                f"rigid_history_missing_for_persistent_key:f_view:{view}:"
                                f"dev{dev_b}:draw{r[0]}"
                            )
                        elif tuple(r[30:46]) == prev_world[key]:
                            rigid_total["adjacent"] += 1
                        else:
                            primary.errors.append(
                                f"rigid_history_without_adjacent_proof:f_view:{view}:"
                                f"dev{dev_b}:draw{r[0]}"
                            )
                    elif r[12] == 1:
                        primary.errors.append(
                            f"rigid_history_on_new_key:f_view:{view}:dev{dev_b}:draw{r[0]}"
                        )
        # Run-level proofs: real rigid foreground, moving history, adjacent proof.
        if rigid_total["pixels"] == 0:
            primary.errors.append("no_rigid_foreground_across_run")
        moving = sum(
            1
            for entries in rigid_sampled.values()
            for _, rows in entries
            for r in rows
            if r[12] == 1 and tuple(r[14:30]) != tuple(r[30:46])
        )
        if moving == 0:
            primary.errors.append("no_moving_history_across_run")
        if rigid_total["adjacent"] == 0:
            primary.errors.append("no_adjacent_history_proof_across_run")
    if skin:
        # History proof on adjacent sampled device frames of the same view
        # only (dev_b == dev_a + 1). The draw key carries the generation and
        # the full mesh hash with the bone field replaced by the palette size
        # (boneCount); a persistent key must carry history=1 and reuse the
        # previous frame's world as its previous matrix and its current
        # palette as its previous palette, both bit-for-bit, and a new key
        # must not claim history.
        for view, entries in skin_sampled.items():
            entries.sort(key=lambda e: e[0])
            for (dev_a, rows_a), (dev_b, rows_b) in zip(entries, entries[1:]):
                if dev_b != dev_a + 1:
                    continue
                prev_frame = {
                    (r[14], r[1], r[2], r[3], r[4], r[5], r[12], r[6], r[7]):
                    (tuple(r[15:31]), tuple(r[47:47 + r[12] * 12]))
                    for r in rows_a
                }
                for r in rows_b:
                    key = (r[14], r[1], r[2], r[3], r[4], r[5], r[12], r[6], r[7])
                    if key in prev_frame:
                        if r[13] != 1:
                            primary.errors.append(
                                f"skin_history_missing_for_persistent_key:skin_view:{view}:"
                                f"dev{dev_b}:draw{r[0]}"
                            )
                        else:
                            prev_world, prev_palette = prev_frame[key]
                            cur_palette = tuple(r[47:47 + r[12] * 12])
                            if tuple(r[31:47]) == prev_world and tuple(r[47 + r[12] * 12:]) == prev_palette:
                                skin_total["adjacent"] += 1
                            else:
                                primary.errors.append(
                                    f"skin_history_without_adjacent_proof:skin_view:{view}:"
                                    f"dev{dev_b}:draw{r[0]}"
                                )
                    elif r[13] == 1:
                        primary.errors.append(
                            f"skin_history_on_new_key:skin_view:{view}:dev{dev_b}:draw{r[0]}"
                        )
        # Run-level proofs: real skin foreground, moving history, adjacent proof.
        if skin_total["pixels"] == 0:
            primary.errors.append("no_skin_foreground_across_run")
        # Moving means an actual numeric bone palette change on a history=1
        # draw; world-only motion and signed-zero bit flips do not count.
        moving = sum(
            1
            for entries in skin_sampled.values()
            for _, rows in entries
            for r in rows
            if skin_draw_moved(r)
        )
        if moving == 0:
            primary.errors.append("no_moving_skin_history_across_run")
        if skin_total["adjacent"] == 0:
            primary.errors.append("no_adjacent_skin_history_proof_across_run")
    if hands:
        # Hands history is tracked separately from the world/PiP skin
        # history: same adjacent-sampled-frame proof rules on the hand keys.
        hands_sampled.sort(key=lambda e: e[0])
        hview = "hands_view:main"
        for (dev_a, rows_a), (dev_b, rows_b) in zip(hands_sampled, hands_sampled[1:]):
            if dev_b != dev_a + 1:
                continue
            prev_frame = {
                (r[14], r[1], r[2], r[3], r[4], r[5], r[12], r[6], r[7]):
                (tuple(r[15:31]), tuple(r[47:47 + r[12] * 12]))
                for r in rows_a
            }
            for r in rows_b:
                key = (r[14], r[1], r[2], r[3], r[4], r[5], r[12], r[6], r[7])
                if key in prev_frame:
                    if r[13] != 1:
                        primary.errors.append(
                            f"hands_history_missing_for_persistent_key:{hview}:"
                            f"dev{dev_b}:draw{r[0]}"
                        )
                    else:
                        prev_world, prev_palette = prev_frame[key]
                        if tuple(r[31:47]) == prev_world \
                                and tuple(r[47 + r[12] * 12:]) == prev_palette:
                            hands_total["adjacent"] += 1
                            if r[1] in hands_total["adjacent_slot"]:
                                hands_total["adjacent_slot"][r[1]] += 1
                        else:
                            primary.errors.append(
                                f"hands_history_without_adjacent_proof:{hview}:"
                                f"dev{dev_b}:draw{r[0]}"
                            )
                elif r[13] == 1:
                    primary.errors.append(
                        f"hands_history_on_new_key:{hview}:dev{dev_b}:draw{r[0]}"
                    )
        # Run-level proofs: real hands foreground on main, one moving joint
        # per visible arm slot across the run, and one adjacent proof.
        if hands_total["pixels"] == 0:
            primary.errors.append("no_hands_foreground_across_run")
        for _, rows in hands_sampled:
            for r in rows:
                if skin_draw_moved(r) and r[1] in hands_total["moving_slot"]:
                    hands_total["moving_slot"][r[1]] += 1
        for slot in HANDS_SLOTS:
            if hands_total["moving_slot"][slot] == 0:
                primary.errors.append(f"no_moving_hands_slot{slot}_across_run")
        if hands_total["adjacent"] == 0:
            primary.errors.append("no_adjacent_hands_history_proof_across_run")
        # Two-slot adjacency: the adjacent-frame proof must cover both slots.
        for slot in HANDS_SLOTS:
            if hands_total["adjacent_slot"][slot] == 0:
                primary.errors.append(f"no_adjacent_hands_proof_slot{slot}_across_run")
    return sample_reports


def compare_runs(primary: ParsedRun, other: ParsedRun) -> list[str]:
    errors: list[str] = []
    p_rows = {(r.play, r.view): r for r in primary.view_rows if r.play != UINT32_MAX}
    o_rows = {(r.play, r.view): r for r in other.view_rows if r.play != UINT32_MAX}
    if set(p_rows) != set(o_rows):
        errors.append(
            f"pair_sampled_row_keys_mismatch:only_primary={sorted(set(p_rows)-set(o_rows))[:8]}"
            f"_only_other={sorted(set(o_rows)-set(p_rows))[:8]}"
        )
    for key in sorted(set(p_rows) & set(o_rows)):
        a, b = p_rows[key], o_rows[key]
        fields = (
            "dev",
            "sector",
            "generation",
            "width",
            "height",
            "draws",
            "digest",
            "vp_bits",
        )
        for f in fields:
            if getattr(a, f) != getattr(b, f):
                errors.append(f"pair_row_mismatch:{key[0]}_{key[1]}_{f}:{getattr(a, f)}!={getattr(b, f)}")
                break
    return errors


def _check_row_seq(
    stream: str,
    prefix: str,
    expected: list[tuple[int, str]],
    actual: list[tuple[int, str]],
    add: Any,
) -> None:
    """Exactly one ordered row per view row, in the same (dev, view) order.
    No tolerance and no sorting: sequences are compared positionally."""
    if len(actual) < len(expected):
        add(stream, f"{prefix}_missing", f"{stream}:{expected[len(actual):][:8]}",
            expected[0][1] if expected else "")
    elif len(actual) > len(expected):
        add(stream, f"{prefix}_extra", f"{stream}:{actual[len(expected):][:8]}",
            actual[0][1] if actual else "")
    for i, (e, a) in enumerate(zip(expected, actual)):
        if e != a:
            add(stream, f"{prefix}_order_mismatch", f"{stream}:idx{i}:expected{e}:got{a}", e[1])
            break


def _active_play_pairs(
    primary: ParsedRun,
    other: ParsedRun,
    add: Any,
    code: str,
) -> list[tuple[int, int]] | None:
    """Pair active play rows by their exact ordered active keys (play !=
    UINT32_MAX) on both sides, never by zipping the edge-inclusive row
    sequences against a play lookup from the other side. Returns the paired
    view-row indices (into view_rows and the positionally aligned row lists)
    or None when the active key sequences differ."""
    p_idx = [i for i, r in enumerate(primary.view_rows) if r.play != UINT32_MAX]
    o_idx = [i for i, r in enumerate(other.view_rows) if r.play != UINT32_MAX]
    p_keys = [(primary.view_rows[i].dev, primary.view_rows[i].view) for i in p_idx]
    o_keys = [(other.view_rows[i].dev, other.view_rows[i].view) for i in o_idx]
    if p_keys != o_keys:
        add("primary", f"{code}_active_keys_mismatch",
            f"primary={p_keys[:8]}_other={o_keys[:8]}")
        return None
    return list(zip(p_idx, o_idx))


def validate_surface_run(run: ParsedRun) -> list[str]:
    """Per-log surface structure: one LEVELTEX begin/ready/unload cycle, ready
    texture count equal to begin textures, and complete ordered LEVELMAT bind
    rows for shader ids 1..shaders-1 inside the ready..unload window with valid
    kind, in-range image ids, finite positive scale and alphaRef in [0,1]."""
    errors: list[str] = []
    stream = "primary" if run.expect_present else "other"
    if len(run.tex_begins) != 1:
        errors.append(f"leveltex_begin_count_{stream}:{len(run.tex_begins)}")
        return errors
    if len(run.tex_readies) != 1:
        errors.append(f"leveltex_ready_count_{stream}:{len(run.tex_readies)}")
        return errors
    if len(run.tex_unloads) != 1:
        errors.append(f"leveltex_unload_count_{stream}:{len(run.tex_unloads)}")
        return errors
    begin = run.tex_begins[0]
    ready = run.tex_readies[0]
    unload_names, unload_lineno = run.tex_unloads[0]
    if begin.lineno >= ready.lineno or ready.lineno >= unload_lineno:
        errors.append(f"leveltex_cycle_order_{stream}:begin{begin.lineno}_ready{ready.lineno}_unload{unload_lineno}")
    if ready.names != begin.textures or unload_names != begin.textures:
        errors.append(
            f"leveltex_count_mismatch_{stream}:begin{begin.textures}_ready{ready.names}_unload{unload_names}"
        )
    shaders = begin.shaders
    textures = begin.textures
    expected = max(0, shaders - 1)
    if len(run.mats) != expected:
        errors.append(f"levelmat_count_{stream}:{len(run.mats)}!={expected}")
    for i, m in enumerate(run.mats):
        tag = f"{stream}:shader{m.shader}_line{m.lineno}"
        if m.shader != i + 1:
            errors.append(f"levelmat_order_or_id_{tag}:expected{i + 1}")
        if m.lineno < ready.lineno or m.lineno > unload_lineno:
            errors.append(f"levelmat_outside_ready_unload_{tag}")
        if m.kind < SURFACE_KIND_MIN or m.kind > SURFACE_KIND_MAX:
            errors.append(f"levelmat_kind_range_{tag}:{m.kind}")
        for img in m.images:
            if img >= textures:
                errors.append(f"levelmat_image_out_of_range_{tag}:{img}>={textures}")
                break
        scale = parse_g9(m.scale)
        if scale is None or not np.isfinite(scale) or scale <= 0.0:
            errors.append(f"levelmat_scale_invalid_{tag}:{m.scale}")
        alpha = parse_g9(m.alpha_ref)
        if alpha is None or not np.isfinite(alpha) or alpha < 0.0 or alpha > 1.0:
            errors.append(f"levelmat_alpharef_range_{tag}:{m.alpha_ref}")
    return errors


def validate_surface(primary: ParsedRun, other: ParsedRun) -> list[str]:
    """Surface mode: per-log structure plus exact LEVELMAT agreement between runs."""
    errors = validate_surface_run(primary) + validate_surface_run(other)
    pm = [(m.shader, m.kind, m.images, m.scale, m.alpha_ref) for m in primary.mats]
    om = [(m.shader, m.kind, m.images, m.scale, m.alpha_ref) for m in other.mats]
    if pm != om:
        errors.append(f"levelmat_pair_mismatch:{len(pm)}!={len(om)}")
    return errors


def surface_kind_maps(*runs: ParsedRun) -> list[dict[int, int]]:
    return [{m.shader: m.kind for m in run.mats} for run in runs]


def validate_issue_lod(
    primary: ParsedRun,
    other: ParsedRun,
    require_lod: bool,
    surface: bool = False,
) -> tuple[list[str], dict[tuple[str, str], int]]:
    """--require-issue / --require-lod pair validation. Returns errors and a
    per-(stream, view) mismatch counter used by the report."""
    errors: list[str] = []
    mismatches: dict[tuple[str, str], int] = {}

    def add(stream: str, code: str, detail: str, view: str = "") -> None:
        errors.append(f"{code}:{detail}" if detail else code)
        if view:
            key = (stream, view)
            mismatches[key] = mismatches.get(key, 0) + 1

    # LEVELISSUE is pair-only and belongs to the R4 control stream: no such
    # rows may appear in the native log.
    for r in primary.issues:
        add("primary", "levelissue_not_allowed_in_native",
            f"line_{r.lineno}:dev{r.dev}_{r.view}", r.view)

    # Exactly one ordered LEVELISSUE per LEVELIVE view row in the R4 control,
    # in the same (dev, view) order (all rows, including UINT32_MAX edges).
    view_seq = [(r.dev, r.view) for r in other.view_rows]
    issue_seq = [(r.dev, r.view) for r in other.issues]
    _check_row_seq("other", "levelissue", view_seq, issue_seq, add)

    # Selected count/digest must match the paired LEVELIVE view exactly
    # (including UINT32_MAX edge frames); zero counts require the empty
    # digest. Default: selected+progressive<=submitted. Surface mode:
    # progressive overlaps selected, so require each count <= submitted.
    for vrow, irow in zip(other.view_rows, other.issues):
        tag = f"other:dev{vrow.dev}_{vrow.view}_line{irow.lineno}"
        if irow.selected != vrow.draws or irow.digest != vrow.digest:
            add("other", "levelissue_selected_mismatch",
                f"{tag}:{irow.selected}!={vrow.draws}:{irow.digest}!={vrow.digest}", vrow.view)
        if surface:
            if irow.selected > irow.submitted or irow.progressive > irow.submitted:
                add("other", "levelissue_over_submitted",
                    f"{tag}:selected={irow.selected},progressive={irow.progressive},"
                    f"submitted={irow.submitted}", vrow.view)
        elif irow.selected + irow.progressive > irow.submitted:
            add("other", "levelissue_sum_exceeds_submitted",
                f"{tag}:{irow.selected}+{irow.progressive}>{irow.submitted}", vrow.view)
        if irow.selected == 0 and irow.digest != EMPTY_FNV64:
            add("other", "levelissue_zero_count_digest", f"{tag}:{irow.digest}", vrow.view)
        if irow.progressive == 0 and irow.prog_digest != EMPTY_FNV64:
            add("other", "levelissue_zero_prog_digest", f"{tag}:{irow.prog_digest}", vrow.view)

    if require_lod:
        # Exactly one ordered LEVELLOD per LEVELIVE view row in EACH log.
        for stream, run in (("primary", primary), ("other", other)):
            vseq = [(r.dev, r.view) for r in run.view_rows]
            lseq = [(r.dev, r.view) for r in run.lods]
            _check_row_seq(stream, "levellod", vseq, lseq, add)
            for lrow in run.lods:
                if lrow.progressive == 0 and lrow.prog_digest != EMPTY_FNV64:
                    add(stream, "levellod_zero_prog_digest",
                        f"{stream}:dev{lrow.dev}_{lrow.view}_line{lrow.lineno}:{lrow.prog_digest}",
                        lrow.view)

        # LEVELLOD progressive count/digest must match the R4 LEVELISSUE
        # progressive count/digest for the same view, in both logs.
        for lrow, irow in zip(primary.lods, other.issues):
            tag = f"primary:dev{lrow.dev}_{lrow.view}_line{lrow.lineno}"
            if lrow.progressive != irow.progressive or lrow.prog_digest != irow.prog_digest:
                add("primary", "levellod_prog_mismatch_vs_issue",
                    f"{tag}:{lrow.progressive}!={irow.progressive}:"
                    f"{lrow.prog_digest}!={irow.prog_digest}", lrow.view)
        for lrow, irow in zip(other.lods, other.issues):
            tag = f"other:dev{lrow.dev}_{lrow.view}_line{lrow.lineno}"
            if lrow.progressive != irow.progressive or lrow.prog_digest != irow.prog_digest:
                add("other", "levellod_prog_mismatch_vs_issue",
                    f"{tag}:{lrow.progressive}!={irow.progressive}:"
                    f"{lrow.prog_digest}!={irow.prog_digest}", lrow.view)

        # LEVELLOD rows must match between runs for every active play key,
        # paired by the exact ordered active keys of both runs.
        pairs = _active_play_pairs(primary, other, add, "levellod_pair")
        if pairs is not None:
            for pi, oi in pairs:
                if pi >= len(primary.lods) or oi >= len(other.lods):
                    continue
                lrow_p, lrow_o = primary.lods[pi], other.lods[oi]
                play = primary.view_rows[pi].play
                if lrow_p.progressive != lrow_o.progressive or lrow_p.prog_digest != lrow_o.prog_digest:
                    add("primary", "levellod_pair_mismatch",
                        f"play{play}_{lrow_p.view}:{lrow_p.progressive}!={lrow_o.progressive}:"
                        f"{lrow_p.prog_digest}!={lrow_o.prog_digest}", lrow_p.view)

    return errors, mismatches


def issue_lod_stream_stats(
    primary: ParsedRun,
    other: ParsedRun | None,
    mismatches: dict[tuple[str, str], int],
) -> dict[str, Any]:
    """Per-stream, per-view counts, distinct digests, mismatches and totals
    over the play span."""
    streams: dict[str, Any] = {}
    runs = [("primary", primary)] + ([("other", other)] if other is not None else [])
    for stream, run in runs:
        per_view: dict[str, Any] = {}
        for view in EXPECTED_VIEWS:
            issues = [r for r in run.issues if r.view == view]
            lods = [r for r in run.lods if r.view == view]
            per_view[view] = {
                "view_rows": sum(1 for r in run.view_rows if r.view == view),
                "active_play_rows": sum(
                    1 for r in run.view_rows if r.view == view and r.play != UINT32_MAX
                ),
                "issue_rows": len(issues),
                "lod_rows": len(lods),
                "distinct_selected_digests": sorted({r.digest for r in issues}),
                "distinct_prog_digests": sorted(
                    {r.prog_digest for r in issues} | {r.prog_digest for r in lods}
                ),
                "total_selected": sum(r.selected for r in issues),
                "total_progressive": sum(r.progressive for r in issues),
                "total_submitted": sum(r.submitted for r in issues),
                "mismatches": mismatches.get((stream, view), 0),
            }
        streams[stream] = per_view
    return streams


def validate_foliage(primary: ParsedRun, other: ParsedRun) -> list[str]:
    """--foliage pair validation: one ordered LEVELTREE per view row in each log,
    LEVELTREEISSUE in the R4 control only, observer edge against its own LEVELTREE,
    and reconciliation of active rows across runs."""
    errors: list[str] = []

    def add(stream: str, code: str, detail: str, view: str = "") -> None:
        errors.append(f"{code}:{detail}" if detail else code)

    # LEVELTREEISSUE belongs to the R4 control stream only.
    for r in primary.tree_issues:
        add("primary", "leveltreeissue_not_allowed_in_native",
            f"line_{r.lineno}:dev{r.dev}_{r.view}", r.view)

    # Exactly one ordered LEVELTREE per LEVELIVE view row in EACH log.
    for stream, run in (("primary", primary), ("other", other)):
        vseq = [(r.dev, r.view) for r in run.view_rows]
        tseq = [(r.dev, r.view) for r in run.trees]
        _check_row_seq(stream, "leveltree", vseq, tseq, add)
        # Tree batches are a subset of the selected draws, so their count can
        # never exceed the view row's draws — enforced here for every view,
        # including unsampled ones that have no .trees receipt on disk.
        for vrow, trow in zip(run.view_rows, run.trees):
            if trow.batches > vrow.draws:
                add(stream, "leveltree_batches_exceed_selected",
                    f"{stream}:dev{vrow.dev}_{vrow.view}_line{trow.lineno}:"
                    f"{trow.batches}>{vrow.draws}", trow.view)

    # Exactly one ordered LEVELTREEISSUE per LEVELIVE view row in the control.
    vseq_o = [(r.dev, r.view) for r in other.view_rows]
    iseq = [(r.dev, r.view) for r in other.tree_issues]
    _check_row_seq("other", "leveltreeissue", vseq_o, iseq, add)

    # Observer edge: LEVELTREEISSUE must match the control LEVELTREE row for the
    # same (dev, view) exactly — counts, digest and zero-triangle count.
    for trow, irow in zip(other.trees, other.tree_issues):
        tag = f"other:dev{trow.dev}_{trow.view}_line{irow.lineno}"
        if (irow.batches, irow.instances, irow.digest, irow.zero_triangles) != (
            trow.batches, trow.instances, trow.digest, trow.zero_triangles
        ):
            add("other", "leveltreeissue_mismatch",
                f"{tag}:{irow.batches}/{irow.instances}/{irow.digest}/{irow.zero_triangles}"
                f"!={trow.batches}/{trow.instances}/{trow.digest}/{trow.zero_triangles}",
                trow.view)

    # Zero batches require the empty digest.
    for stream, run in (("primary", primary), ("other", other)):
        for t in run.trees:
            if t.batches == 0 and t.digest != EMPTY_FNV64:
                add(stream, "leveltree_zero_batches_digest",
                    f"{stream}:dev{t.dev}_{t.view}_line{t.lineno}:{t.digest}", t.view)

    # Reconcile LEVELTREE rows across runs for every active play key, paired
    # by the exact ordered active keys of both runs.
    pairs = _active_play_pairs(primary, other, add, "leveltree_pair")
    if pairs is not None:
        for pi, oi in pairs:
            if pi >= len(primary.trees) or oi >= len(other.trees):
                continue
            tp, to = primary.trees[pi], other.trees[oi]
            play = primary.view_rows[pi].play
            if (tp.batches, tp.instances, tp.digest, tp.zero_triangles) != (
                to.batches, to.instances, to.digest, to.zero_triangles
            ):
                add("primary", "leveltree_pair_mismatch",
                    f"play{play}_{tp.view}:{tp.batches}/{tp.instances}/{tp.digest}/"
                    f"{tp.zero_triangles}!={to.batches}/{to.instances}/{to.digest}/"
                    f"{to.zero_triangles}", tp.view)

    return errors


def foliage_stream_stats(primary: ParsedRun, other: ParsedRun | None) -> dict[str, Any]:
    """Per-stream, per-view foliage coverage: rows, batches, instances,
    zero-triangle totals and distinct digests."""
    streams: dict[str, Any] = {}
    runs = [("primary", primary)] + ([("other", other)] if other is not None else [])
    for stream, run in runs:
        per_view: dict[str, Any] = {}
        for view in EXPECTED_VIEWS:
            trees = [r for r in run.trees if r.view == view]
            issues = [r for r in run.tree_issues if r.view == view]
            per_view[view] = {
                "view_rows": sum(1 for r in run.view_rows if r.view == view),
                "tree_rows": len(trees),
                "treeissue_rows": len(issues),
                "total_batches": sum(r.batches for r in trees),
                "total_instances": sum(r.instances for r in trees),
                "total_zero_triangles": sum(r.zero_triangles for r in trees),
                "distinct_digests": sorted({r.digest for r in trees}),
            }
        streams[stream] = per_view
    return streams


def validate_rigid(primary: ParsedRun, other: ParsedRun) -> list[str]:
    """--rigid pair validation: one ordered LEVELRIGID and LEVELRIGIDKEY per
    view row in each log, LEVELRIGIDISSUE in the R4 control only, sum and
    edge same-run checks, key=issue in the control, and exact pair equality
    of LEVELRIGID/LEVELRIGIDKEY rows for every active play key."""
    errors: list[str] = []

    def add(stream: str, code: str, detail: str, view: str = "") -> None:
        errors.append(f"{code}:{detail}" if detail else code)

    # LEVELRIGIDISSUE belongs to the R4 control stream only.
    for r in primary.rigid_issues:
        add("primary", "levelrigidissue_not_allowed_in_native",
            f"line_{r.lineno}:dev{r.dev}_{r.view}", r.view)

    for stream, run in (("primary", primary), ("other", other)):
        vseq = [(r.dev, r.view) for r in run.view_rows]
        _check_row_seq(stream, "levelrigid", vseq,
                       [(r.dev, r.view) for r in run.rigids], add)
        _check_row_seq(stream, "levelrigidkey", vseq,
                       [(r.dev, r.view) for r in run.rigid_keys], add)

        # Same-run edge checks for every view row, including UINT32_MAX edge
        # frames and unsampled views: total = selected+multi+other, selected
        # bounded by the 4096 dynamic limit (LEVELIVE draws is static-only),
        # history bounded by selected, key selected matches, and zero
        # selected requires the empty digest for both rows.
        for vrow, rrow, krow in zip(run.view_rows, run.rigids, run.rigid_keys):
            tag = f"{stream}:dev{vrow.dev}_{vrow.view}_line{rrow.lineno}"
            if rrow.total != rrow.selected + rrow.multi + rrow.other:
                add(stream, "levelrigid_sum_mismatch",
                    f"{tag}:{rrow.total}!={rrow.selected}+{rrow.multi}+{rrow.other}",
                    vrow.view)
            if rrow.selected > MAX_RIGID_DRAWS:
                add(stream, "levelrigid_selected_exceeds_limit",
                    f"{tag}:{rrow.selected}>{MAX_RIGID_DRAWS}", vrow.view)
            if rrow.history > rrow.selected:
                add(stream, "levelrigid_history_exceeds_selected",
                    f"{tag}:{rrow.history}>{rrow.selected}", vrow.view)
            if krow.selected != rrow.selected:
                add(stream, "levelrigidkey_selected_mismatch",
                    f"{tag}:key{krow.selected}!={rrow.selected}", vrow.view)
            if rrow.selected == 0 and rrow.digest != EMPTY_FNV64:
                add(stream, "levelrigid_zero_selected_digest",
                    f"{tag}:{rrow.digest}", vrow.view)
            if krow.selected == 0 and krow.hash16 != EMPTY_FNV64:
                add(stream, "levelrigidkey_zero_digest",
                    f"{stream}:dev{krow.dev}_{krow.view}_line{krow.lineno}:{krow.hash16}",
                    vrow.view)

    # Exactly one ordered LEVELRIGIDISSUE per LEVELIVE view row in the control.
    vseq_o = [(r.dev, r.view) for r in other.view_rows]
    _check_row_seq("other", "levelrigidissue", vseq_o,
                   [(r.dev, r.view) for r in other.rigid_issues], add)

    # key=issue: the control LEVELRIGIDISSUE must equal the control
    # LEVELRIGIDKEY field-for-field for the same view.
    for krow, irow in zip(other.rigid_keys, other.rigid_issues):
        tag = f"other:dev{krow.dev}_{krow.view}_line{irow.lineno}"
        if (irow.selected, irow.hash16) != (krow.selected, krow.hash16):
            add("other", "levelrigidissue_mismatch",
                f"{tag}:{irow.selected}/{irow.hash16}!={krow.selected}/{krow.hash16}",
                krow.view)
        if irow.selected == 0 and irow.hash16 != EMPTY_FNV64:
            add("other", "levelrigidissue_zero_digest", f"{tag}:{irow.hash16}", krow.view)

    # Exact pair equality for every active play key (play != UINT32_MAX),
    # paired by the exact ordered active keys of both runs.
    pairs = _active_play_pairs(primary, other, add, "levelrigid_pair")
    if pairs is not None:
        for pi, oi in pairs:
            if pi >= len(primary.rigids) or oi >= len(other.rigids):
                continue
            rp, ro = primary.rigids[pi], other.rigids[oi]
            play = primary.view_rows[pi].play
            if (rp.total, rp.selected, rp.multi, rp.other, rp.history, rp.digest) != (
                ro.total, ro.selected, ro.multi, ro.other, ro.history, ro.digest
            ):
                add("primary", "levelrigid_pair_mismatch",
                    f"play{play}_{rp.view}:dev{rp.dev}:"
                    f"{rp.total}/{rp.selected}/{rp.multi}/{rp.other}/{rp.history}/{rp.digest}"
                    f"!={ro.total}/{ro.selected}/{ro.multi}/{ro.other}/{ro.history}/{ro.digest}",
                    rp.view)
    pairs = _active_play_pairs(primary, other, add, "levelrigidkey_pair")
    if pairs is not None:
        for pi, oi in pairs:
            if pi >= len(primary.rigid_keys) or oi >= len(other.rigid_keys):
                continue
            kp, ko = primary.rigid_keys[pi], other.rigid_keys[oi]
            play = primary.view_rows[pi].play
            if (kp.selected, kp.hash16) != (ko.selected, ko.hash16):
                add("primary", "levelrigidkey_pair_mismatch",
                    f"play{play}_{kp.view}:dev{kp.dev}:"
                    f"{kp.selected}/{kp.hash16}!={ko.selected}/{ko.hash16}", kp.view)

    return errors


def rigid_stream_stats(primary: ParsedRun, other: ParsedRun | None) -> dict[str, Any]:
    """Per-stream, per-view rigid coverage: rows, totals, history totals and
    distinct digests/hashes."""
    streams: dict[str, Any] = {}
    runs = [("primary", primary)] + ([("other", other)] if other is not None else [])
    for stream, run in runs:
        per_view: dict[str, Any] = {}
        for view in EXPECTED_VIEWS:
            rigids = [r for r in run.rigids if r.view == view]
            keys = [r for r in run.rigid_keys if r.view == view]
            issues = [r for r in run.rigid_issues if r.view == view]
            per_view[view] = {
                "view_rows": sum(1 for r in run.view_rows if r.view == view),
                "rigid_rows": len(rigids),
                "key_rows": len(keys),
                "issue_rows": len(issues),
                "total_selected": sum(r.selected for r in rigids),
                "total_history": sum(r.history for r in rigids),
                "distinct_digests": sorted({r.digest for r in rigids}),
                "distinct_key_hashes": sorted({r.hash16 for r in keys}),
            }
        streams[stream] = per_view
    return streams


def validate_skin(primary: ParsedRun, other: ParsedRun) -> list[str]:
    """--skin pair validation: one ordered LEVELSKIN per view row in each log,
    LEVELSKINISSUE in the R4 control only, selected equal to the paired
    LEVELRIGID multi, sum/edge same-run checks, issue=skin in the control,
    and exact pair equality of LEVELSKIN rows for every active play key."""
    errors: list[str] = []

    def add(stream: str, code: str, detail: str, view: str = "") -> None:
        errors.append(f"{code}:{detail}" if detail else code)

    # LEVELSKINISSUE belongs to the R4 control stream only.
    for r in primary.skin_issues:
        add("primary", "levelskinissue_not_allowed_in_native",
            f"line_{r.lineno}:dev{r.dev}_{r.view}", r.view)

    for stream, run in (("primary", primary), ("other", other)):
        vseq = [(r.dev, r.view) for r in run.view_rows]
        _check_row_seq(stream, "levelskin", vseq,
                       [(r.dev, r.view) for r in run.skins], add)

        # Same-run edge checks for every view row, including UINT32_MAX edge
        # frames and unsampled views: the skin selected count equals the
        # paired LEVELRIGID multi count, is bounded by the 4096 dynamic
        # limit, history is bounded by selected, and zero selected requires
        # the empty digest for both LEVELSKIN digests.
        for vrow, rrow, srow in zip(run.view_rows, run.rigids, run.skins):
            tag = f"{stream}:dev{vrow.dev}_{vrow.view}_line{srow.lineno}"
            if srow.selected != rrow.multi:
                add(stream, "levelskin_selected_not_rigid_multi",
                    f"{tag}:{srow.selected}!={rrow.multi}", vrow.view)
            if srow.selected > MAX_RIGID_DRAWS:
                add(stream, "levelskin_selected_exceeds_limit",
                    f"{tag}:{srow.selected}>{MAX_RIGID_DRAWS}", vrow.view)
            if srow.history > srow.selected:
                add(stream, "levelskin_history_exceeds_selected",
                    f"{tag}:{srow.history}>{srow.selected}", vrow.view)
            if srow.selected == 0 and srow.digest != EMPTY_FNV64:
                add(stream, "levelskin_zero_selected_digest",
                    f"{tag}:{srow.digest}", vrow.view)
            if srow.selected == 0 and srow.key_digest != EMPTY_FNV64:
                add(stream, "levelskin_zero_key_digest",
                    f"{stream}:dev{srow.dev}_{srow.view}_line{srow.lineno}:{srow.key_digest}",
                    vrow.view)

    # Exactly one ordered LEVELSKINISSUE per LEVELIVE view row in the control.
    vseq_o = [(r.dev, r.view) for r in other.view_rows]
    _check_row_seq("other", "levelskinissue", vseq_o,
                   [(r.dev, r.view) for r in other.skin_issues], add)

    # issue=skin: the control LEVELSKINISSUE must equal the control LEVELSKIN
    # row field-for-field (selected, keyDigest) for the same view.
    for srow, irow in zip(other.skins, other.skin_issues):
        tag = f"other:dev{srow.dev}_{srow.view}_line{irow.lineno}"
        if (irow.selected, irow.hash16) != (srow.selected, srow.key_digest):
            add("other", "levelskinissue_mismatch",
                f"{tag}:{irow.selected}/{irow.hash16}!={srow.selected}/{srow.key_digest}",
                srow.view)
        if irow.selected == 0 and irow.hash16 != EMPTY_FNV64:
            add("other", "levelskinissue_zero_digest", f"{tag}:{irow.hash16}", srow.view)

    # Exact pair equality for every active play key (play != UINT32_MAX),
    # paired by the exact ordered active keys of both runs.
    pairs = _active_play_pairs(primary, other, add, "levelskin_pair")
    if pairs is not None:
        for pi, oi in pairs:
            if pi >= len(primary.skins) or oi >= len(other.skins):
                continue
            sp, so = primary.skins[pi], other.skins[oi]
            play = primary.view_rows[pi].play
            if (sp.selected, sp.history, sp.digest, sp.key_digest) != (
                so.selected, so.history, so.digest, so.key_digest
            ):
                add("primary", "levelskin_pair_mismatch",
                    f"play{play}_{sp.view}:dev{sp.dev}:"
                    f"{sp.selected}/{sp.history}/{sp.digest}/{sp.key_digest}"
                    f"!={so.selected}/{so.history}/{so.digest}/{so.key_digest}",
                    sp.view)

    return errors


def validate_hands(primary: ParsedRun, other: ParsedRun) -> list[str]:
    """--hands pair validation: one ordered main-only LEVELHANDS row per
    main view row in each log, LEVELHANDSISSUE in the R4 control only,
    same-run edge and handsProjection checks, issue=producer in the control,
    and exact pair equality of LEVELHANDS rows for every active play key."""
    errors: list[str] = []

    def add(stream: str, code: str, detail: str, view: str = "") -> None:
        errors.append(f"{code}:{detail}" if detail else code)

    # LEVELHANDSISSUE belongs to the R4 control stream only.
    for r in primary.hands_issues:
        add("primary", "levelhandsissue_not_allowed_in_native",
            f"line_{r.lineno}:dev{r.dev}_{r.view}", r.view)

    for stream, run in (("primary", primary), ("other", other)):
        mseq = [(r.dev, r.view) for r in run.view_rows if r.view == "main"]
        _check_row_seq(stream, "levelhands", mseq,
                       [(r.dev, r.view) for r in run.hands_rows], add)

        # Same-run edge checks for every main view row, including UINT32_MAX
        # edge frames and unsampled views: selected bounded by the 4096
        # dynamic limit, history bounded by selected, zero selected requires
        # the empty digest for both digests, and the handsProjection must
        # satisfy the portable HUD projection checks and differ from world VP.
        main_rows = [r for r in run.view_rows if r.view == "main"]
        for vrow, hrow in zip(main_rows, run.hands_rows):
            tag = f"{stream}:dev{vrow.dev}_{vrow.view}_line{hrow.lineno}"
            if hrow.selected > MAX_SKIN_DRAWS:
                add(stream, "levelhands_selected_exceeds_limit",
                    f"{tag}:{hrow.selected}>{MAX_SKIN_DRAWS}", vrow.view)
            if hrow.history > hrow.selected:
                add(stream, "levelhands_history_exceeds_selected",
                    f"{tag}:{hrow.history}>{hrow.selected}", vrow.view)
            if hrow.selected == 0 and hrow.digest != EMPTY_FNV64:
                add(stream, "levelhands_zero_selected_digest",
                    f"{tag}:{hrow.digest}", vrow.view)
            if hrow.selected == 0 and hrow.key_digest != EMPTY_FNV64:
                add(stream, "levelhands_zero_key_digest",
                    f"{tag}:{hrow.key_digest}", vrow.view)
            for problem in hands_projection_problems(
                hrow.proj_bits, hrow.proj_f32, vrow.vp_bits
            ):
                add(stream, f"levelhands_{problem}", tag, vrow.view)

    # Exactly one ordered LEVELHANDSISSUE per main view row in the control.
    mseq_o = [(r.dev, r.view) for r in other.view_rows if r.view == "main"]
    _check_row_seq("other", "levelhandsissue", mseq_o,
                   [(r.dev, r.view) for r in other.hands_issues], add)

    # issue=producer: the control LEVELHANDSISSUE must equal the control
    # LEVELHANDS row field-for-field (selected, keyDigest, projection words).
    for hrow, irow in zip(other.hands_rows, other.hands_issues):
        tag = f"other:dev{hrow.dev}_{hrow.view}_line{irow.lineno}"
        if (irow.selected, irow.key_digest, irow.vp_bits) != (
            hrow.selected, hrow.key_digest, hrow.proj_bits
        ):
            add("other", "levelhandsissue_mismatch",
                f"{tag}:{irow.selected}/{irow.key_digest}!=producer", hrow.view)
        if irow.selected == 0 and irow.key_digest != EMPTY_FNV64:
            add("other", "levelhandsissue_zero_digest", f"{tag}:{irow.key_digest}", hrow.view)

    # Exact pair equality for every active play key (play != UINT32_MAX),
    # paired by the exact ordered active keys of both runs.
    p_idx = [i for i, r in enumerate(primary.view_rows)
             if r.play != UINT32_MAX and r.view == "main"]
    o_idx = [i for i, r in enumerate(other.view_rows)
             if r.play != UINT32_MAX and r.view == "main"]
    p_keys = [(primary.view_rows[i].dev, primary.view_rows[i].view) for i in p_idx]
    o_keys = [(other.view_rows[i].dev, other.view_rows[i].view) for i in o_idx]
    if p_keys != o_keys:
        add("primary", "levelhands_pair_active_keys_mismatch",
            f"primary={p_keys[:8]}_other={o_keys[:8]}")
    else:
        for pi, oi in zip(p_idx, o_idx):
            hp = next((h for h in primary.hands_rows
                       if h.dev == primary.view_rows[pi].dev), None)
            ho = next((h for h in other.hands_rows
                       if h.dev == other.view_rows[oi].dev), None)
            if hp is None or ho is None:
                continue
            play = primary.view_rows[pi].play
            if (hp.selected, hp.history, hp.digest, hp.key_digest, hp.proj_bits) != (
                ho.selected, ho.history, ho.digest, ho.key_digest, ho.proj_bits
            ):
                add("primary", "levelhands_pair_mismatch",
                    f"play{play}_{hp.view}:dev{hp.dev}:"
                    f"{hp.selected}/{hp.history}/{hp.digest}/{hp.key_digest}"
                    f"!={ho.selected}/{ho.history}/{ho.digest}/{ho.key_digest}",
                    hp.view)

    return errors


def hands_stream_stats(primary: ParsedRun, other: ParsedRun | None) -> dict[str, Any]:
    """Per-stream main-only hands coverage: rows, totals, history totals and
    distinct digests/key digests."""
    streams: dict[str, Any] = {}
    runs = [("primary", primary)] + ([("other", other)] if other is not None else [])
    for stream, run in runs:
        rows = run.hands_rows
        issues = run.hands_issues
        streams[stream] = {
            "main_view_rows": sum(1 for r in run.view_rows if r.view == "main"),
            "hands_rows": len(rows),
            "issue_rows": len(issues),
            "total_selected": sum(r.selected for r in rows),
            "total_history": sum(r.history for r in rows),
            "distinct_digests": sorted({r.digest for r in rows}),
            "distinct_key_digests": sorted({r.key_digest for r in rows}),
            "distinct_projections": sorted({r.proj_bits for r in rows}),
        }
    return streams


def skin_stream_stats(primary: ParsedRun, other: ParsedRun | None) -> dict[str, Any]:
    """Per-stream, per-view skin coverage: rows, totals, history totals and
    distinct digests/key digests."""
    streams: dict[str, Any] = {}
    runs = [("primary", primary)] + ([("other", other)] if other is not None else [])
    for stream, run in runs:
        per_view: dict[str, Any] = {}
        for view in EXPECTED_VIEWS:
            skins = [r for r in run.skins if r.view == view]
            issues = [r for r in run.skin_issues if r.view == view]
            per_view[view] = {
                "view_rows": sum(1 for r in run.view_rows if r.view == view),
                "skin_rows": len(skins),
                "issue_rows": len(issues),
                "total_selected": sum(r.selected for r in skins),
                "total_history": sum(r.history for r in skins),
                "distinct_digests": sorted({r.digest for r in skins}),
                "distinct_key_digests": sorted({r.key_digest for r in skins}),
            }
        streams[stream] = per_view
    return streams


def serialize_run(run: ParsedRun) -> dict[str, Any]:
    return {
        "log_path": run.log_path,
        "dump_path": run.dump_path,
        "view_rows": [
            {
                "dev": r.dev,
                "play": r.play,
                "view": r.view,
                "sector": r.sector,
                "generation": r.generation,
                "width": r.width,
                "height": r.height,
                "draws": r.draws,
                "digest": r.digest,
                "vp_bits": list(r.vp_bits),
                "lineno": r.lineno,
            }
            for r in run.view_rows
        ],
        "presents": [
            {
                "dev": p.dev,
                "play": p.play,
                "main_draws": p.main_draws,
                "main_digest": p.main_digest,
                "pip_draws": p.pip_draws,
                "pip_digest": p.pip_digest,
                "lineno": p.lineno,
            }
            for p in run.presents
        ],
        "issues": [
            {
                "dev": r.dev,
                "view": r.view,
                "selected": r.selected,
                "digest": r.digest,
                "progressive": r.progressive,
                "prog_digest": r.prog_digest,
                "submitted": r.submitted,
                "lineno": r.lineno,
            }
            for r in run.issues
        ],
        "lods": [
            {
                "dev": r.dev,
                "view": r.view,
                "progressive": r.progressive,
                "prog_digest": r.prog_digest,
                "lineno": r.lineno,
            }
            for r in run.lods
        ],
        "trees": [
            {
                "dev": r.dev,
                "view": r.view,
                "batches": r.batches,
                "instances": r.instances,
                "digest": r.digest,
                "zero_triangles": r.zero_triangles,
                "lineno": r.lineno,
            }
            for r in run.trees
        ],
        "tree_issues": [
            {
                "dev": r.dev,
                "view": r.view,
                "batches": r.batches,
                "instances": r.instances,
                "digest": r.digest,
                "zero_triangles": r.zero_triangles,
                "lineno": r.lineno,
            }
            for r in run.tree_issues
        ],
        "skies": [
            {
                "dev": r.dev,
                "view": r.view,
                "words": list(r.words),
                "lineno": r.lineno,
            }
            for r in run.skies
        ],
        "rigids": [
            {
                "dev": r.dev,
                "view": r.view,
                "total": r.total,
                "selected": r.selected,
                "multi": r.multi,
                "other": r.other,
                "history": r.history,
                "digest": r.digest,
                "lineno": r.lineno,
            }
            for r in run.rigids
        ],
        "rigid_keys": [
            {
                "dev": r.dev,
                "view": r.view,
                "selected": r.selected,
                "hash16": r.hash16,
                "lineno": r.lineno,
            }
            for r in run.rigid_keys
        ],
        "rigid_issues": [
            {
                "dev": r.dev,
                "view": r.view,
                "selected": r.selected,
                "hash16": r.hash16,
                "lineno": r.lineno,
            }
            for r in run.rigid_issues
        ],
        "skins": [
            {
                "dev": r.dev,
                "view": r.view,
                "selected": r.selected,
                "history": r.history,
                "digest": r.digest,
                "key_digest": r.key_digest,
                "lineno": r.lineno,
            }
            for r in run.skins
        ],
        "skin_issues": [
            {
                "dev": r.dev,
                "view": r.view,
                "selected": r.selected,
                "hash16": r.hash16,
                "lineno": r.lineno,
            }
            for r in run.skin_issues
        ],
        "hands_rows": [
            {
                "dev": r.dev,
                "view": r.view,
                "selected": r.selected,
                "history": r.history,
                "digest": r.digest,
                "key_digest": r.key_digest,
                "proj_bits": list(r.proj_bits),
                "lineno": r.lineno,
            }
            for r in run.hands_rows
        ],
        "hands_issues": [
            {
                "dev": r.dev,
                "view": r.view,
                "selected": r.selected,
                "key_digest": r.key_digest,
                "vp_bits": list(r.vp_bits),
                "lineno": r.lineno,
            }
            for r in run.hands_issues
        ],
        "tex_begins": [
            {
                "native": b.native,
                "shaders": b.shaders,
                "textures": b.textures,
                "aniso": b.aniso,
                "bias": b.bias,
                "lineno": b.lineno,
            }
            for b in run.tex_begins
        ],
        "tex_readies": [
            {"names": r.names, "lineno": r.lineno} for r in run.tex_readies
        ],
        "tex_unloads": [
            {"names": n, "lineno": ln} for n, ln in run.tex_unloads
        ],
        "mats": [
            {
                "shader": m.shader,
                "kind": m.kind,
                "images": list(m.images),
                "scale": m.scale,
                "alpha_ref": m.alpha_ref,
                "lineno": m.lineno,
            }
            for m in run.mats
        ],
        "errors": run.errors,
    }


def first_missing_plays(main_plays: list[int], last: int, limit: int = 8) -> list[int]:
    """First few plays missing from 0..last, computed by walking the (row-bounded)
    play list instead of range(0, last+1), so a huge --last stays cheap."""
    missing: list[int] = []
    expect = 0
    for p in main_plays:
        if p > expect:
            for m in range(expect, min(p, expect + (limit - len(missing)))):
                missing.append(m)
            if len(missing) >= limit:
                return missing
        expect = max(expect, p + 1)
    if expect <= last:
        for m in range(expect, min(last + 1, expect + (limit - len(missing)))):
            missing.append(m)
    return missing


def parse_frames_arg(raw: str) -> list[int]:
    toks = raw.split(",")
    if any(t == "" for t in toks):
        raise ValueError("--frames must not contain empty fields")
    if any(not CANON_UINT_RE.match(t) for t in toks):
        raise ValueError("--frames must be a non-empty comma-separated list of canonical decimal play indices")
    vals = [int(t) for t in toks]
    if any(v >= UINT32_MAX for v in vals):
        raise ValueError("--frames values must be <= 2^32-2 (UINT32_MAX is reserved)")
    if len(set(vals)) != len(vals):
        raise ValueError("--frames must be unique")
    if len(vals) > MAX_FRAMES:
        raise ValueError(f"--frames allows at most {MAX_FRAMES} play frames")
    return vals


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate N3 LEVELIVE live level logs and f<play> dumps.")
    parser.add_argument("--log", required=True, help="Native live engine log file")
    parser.add_argument("--dump", required=True, help="Native live dump root directory")
    parser.add_argument("--other-log", default=None, help="Optional R4 control log for pair comparison")
    parser.add_argument("--other-dump", default=None, help="Optional R4 control dump root for pair comparison")
    parser.add_argument("--frames", required=True, help="Comma-separated sampled play frames")
    parser.add_argument("--last", type=int, default=None, help="Require gapless main plays 0..last")
    parser.add_argument("--require-issue", action="store_true",
                        help="Pair-only: require exactly one ordered LEVELISSUE row per "
                             "LEVELIVE view in the R4 control log, none in the native log")
    parser.add_argument("--require-lod", action="store_true",
                        help="Implies --require-issue; also require exactly one ordered "
                             "LEVELLOD row per LEVELIVE view in each log")
    parser.add_argument("--surface", action="store_true",
                        help="Pair-only N4 M2 surface mode; implies --require-lod and "
                             "--require-issue, validates LEVELTEX/LEVELMAT rows and "
                             "surface per-pixel semantics")
    parser.add_argument("--foliage", action="store_true",
                        help="Pair-only N4 M3 foliage mode; implies --surface (and thus "
                             "--require-lod/--require-issue), validates LEVELTREE rows in "
                             "both logs, LEVELTREEISSUE in the control only, and the "
                             "binary <view>.trees receipts in sampled views")
    parser.add_argument("--atmosphere", action="store_true",
                        help="Pair-only N4 M4 atmosphere mode; implies --foliage (and "
                             "thus --surface/--require-lod/--require-issue), validates "
                             "ordered LEVELSKY rows in both logs with valid finite env "
                             "words and bit-exact pair equality, requires opaque "
                             "background alpha 255, and probes sampled sky pixels "
                             "against an independent double-precision oracle")
    parser.add_argument("--rigid", action="store_true",
                        help="Pair-only N6 M1 rigid mode; implies --atmosphere (and "
                             "thus --foliage/--surface/--require-lod/--require-issue), "
                             "validates ordered LEVELRIGID/LEVELRIGIDKEY rows in both "
                             "logs, LEVELRIGIDISSUE in the control only, and the "
                             "binary <view>.rigid receipts (46 LE words per draw) in "
                             "sampled views, including both FNV recomputations, "
                             "adjacent-frame history proofs and high-bit rigid ids")
    parser.add_argument("--skin", action="store_true",
                        help="Pair-only N6 M2 skin mode; implies --rigid (and thus "
                             "--atmosphere/--foliage/--surface/--require-lod/"
                             "--require-issue), validates ordered LEVELSKIN rows in both "
                             "logs, LEVELSKINISSUE in the control only, and the "
                             "variable-length <view>.skin receipts in sampled views, "
                             "including both FNV recomputations, adjacent-frame history "
                             "and previous-palette proofs and 0xc0000000 skin ids")
    parser.add_argument("--hands", action="store_true",
                        help="Pair-only N6 M3 hands mode; implies --skin (and thus "
                             "--rigid/--atmosphere/--foliage/--surface/--require-lod/"
                             "--require-issue), validates ordered main-only LEVELHANDS "
                             "rows in both logs, LEVELHANDSISSUE in the control only, "
                             "the handsProjection portable checks, and the main.hands "
                             "receipts in sampled main views, including both FNV "
                             "recomputations, per-slot pair lifetime, adjacent-frame "
                             "history and 0xe0000000 hands ids")
    parser.add_argument("--output", default=None, help="Path to write JSON report")
    args = parser.parse_args(argv)

    if (args.other_log is None) != (args.other_dump is None):
        print("Error: --other-log and --other-dump must be provided together", file=sys.stderr)
        return 2
    hands = bool(args.hands)
    skin = bool(args.skin) or hands
    rigid = bool(args.rigid) or skin
    atmosphere = bool(args.atmosphere) or rigid
    foliage = bool(args.foliage) or atmosphere
    surface = bool(args.surface) or foliage
    require_lod = bool(args.require_lod) or surface
    require_issue = bool(args.require_issue) or require_lod
    if require_issue and (args.other_log is None or args.other_dump is None):
        print("Error: --require-issue/--require-lod/--surface/--foliage/--atmosphere/--rigid/"
              "--skin/--hands are pair-only and require --other-log and --other-dump",
              file=sys.stderr)
        return 2
    try:
        frames = parse_frames_arg(args.frames)
    except ValueError as e:
        print(f"Error: {e}", file=sys.stderr)
        return 2
    if args.last is not None and (args.last < 0 or args.last > UINT32_MAX):
        print("Error: --last must be a uint32 in 0..4294967295", file=sys.stderr)
        return 2

    primary = ParsedRun(log_path=args.log, dump_path=args.dump, expect_present=True,
                        require_issue=require_issue, require_lod=require_lod,
                        surface=surface, foliage=foliage, atmosphere=atmosphere,
                        rigid=rigid, skin=skin, hands=hands)
    parse_log(Path(args.log), primary)
    validate_run(primary, frames, args.last)

    other: ParsedRun | None = None
    pair_errors: list[str] = []
    issue_lod_errors: list[str] = []
    surface_errors: list[str] = []
    foliage_errors: list[str] = []
    atmosphere_errors: list[str] = []
    rigid_errors: list[str] = []
    skin_errors: list[str] = []
    hands_errors: list[str] = []
    mismatch_counts: dict[tuple[str, str], int] = {}
    if args.other_log is not None and args.other_dump is not None:
        # The R4 control log carries view rows only; any LEVELIVE present is rejected.
        other = ParsedRun(log_path=args.other_log, dump_path=args.other_dump, expect_present=False,
                          require_issue=require_issue, require_lod=require_lod,
                          surface=surface, foliage=foliage, atmosphere=atmosphere,
                          rigid=rigid, skin=skin, hands=hands)
        parse_log(Path(args.other_log), other)
        validate_run(other, frames, args.last)
        pair_errors = compare_runs(primary, other)
        if require_issue:
            issue_lod_errors, mismatch_counts = validate_issue_lod(
                primary, other, require_lod, surface=surface)
        if surface:
            surface_errors = validate_surface(primary, other)
        if foliage:
            foliage_errors = validate_foliage(primary, other)
        if atmosphere:
            atmosphere_errors = validate_atmosphere(primary, other)
        if rigid:
            rigid_errors = validate_rigid(primary, other)
        if skin:
            skin_errors = validate_skin(primary, other)
        if hands:
            hands_errors = validate_hands(primary, other)

    samples = validate_samples(frames, primary, other, surface=surface, foliage=foliage,
                               atmosphere=atmosphere, rigid=rigid, skin=skin, hands=hands)

    all_errors = list(primary.errors)
    if other is not None:
        all_errors.extend(other.errors)
    all_errors.extend(pair_errors)
    all_errors.extend(issue_lod_errors)
    all_errors.extend(surface_errors)
    all_errors.extend(foliage_errors)
    all_errors.extend(atmosphere_errors)
    all_errors.extend(rigid_errors)
    all_errors.extend(skin_errors)
    all_errors.extend(hands_errors)

    report: dict[str, Any] = {
        "ok": len(all_errors) == 0,
        "frames": frames,
        "last": args.last,
        "require_issue": require_issue,
        "require_lod": require_lod,
        "surface": surface,
        "foliage": foliage,
        "atmosphere": atmosphere,
        "rigid": rigid,
        "skin": skin,
        "hands": hands,
        "primary": serialize_run(primary),
        "samples": samples,
        "pair_errors": pair_errors,
        "surface_errors": surface_errors,
        "foliage_errors": foliage_errors,
        "atmosphere_errors": atmosphere_errors,
        "rigid_errors": rigid_errors,
        "skin_errors": skin_errors,
        "hands_errors": hands_errors,
        "issue_lod": {
            "require_issue": require_issue,
            "require_lod": require_lod,
            "streams": issue_lod_stream_stats(primary, other, mismatch_counts),
        },
        "foliage_streams": foliage_stream_stats(primary, other) if foliage else None,
        "atmosphere_streams": atmosphere_stream_stats(primary, other) if atmosphere else None,
        "rigid_streams": rigid_stream_stats(primary, other) if rigid else None,
        "skin_streams": skin_stream_stats(primary, other) if skin else None,
        "hands_streams": hands_stream_stats(primary, other) if hands else None,
    }
    if other is not None:
        report["other"] = serialize_run(other)
    report["errors"] = all_errors

    payload = json.dumps(report, indent=2, allow_nan=False)
    if args.output:
        out_path = Path(args.output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(payload + "\n", encoding="utf-8")
    else:
        print(payload)

    if all_errors:
        for err in all_errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
