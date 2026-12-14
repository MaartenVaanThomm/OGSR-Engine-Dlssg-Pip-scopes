"""Verify N6.3 hands Cordon pairs (R4 vs Vulkan), strict main view.

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code), December 2026; completed and verified by Gemini 4 Hydrogen Medium. CPU only.

Extends the N6.2 skin Cordon chain (check_skin_cordon.py) without changing
it: every N6.2 gate is retained on the 16 N6.3 sample plays - level_walk
route validation with the exact N4 play 1769 doorway widths, the N3 live
CORDONLIVE stream (2551 plays, 10 flash frames, 2561 completed), LEVELTREE /
LEVELSKY / CORDONVP / LEVELMAT agreement, the sampled static/foliage/sky
capture checks, the complete N6.1 rigid marker/receipt/id/history chain with
the matched opaque control LEVELOPAQUE / LEVELRIGIDISSUE subset rules and the
N6.2 skin marker/receipt/id/history chain with the LEVELSKINISSUE subset
rules - and adds the N6 M3 first-person hands stream on top of the valid
-level_skin pairing. The stock level_action torch verifier is reused
unchanged on both logs and both route CSVs.

Prior credits, preserved: N6.2 skin chain and the N6.1 rigid chain by
MiMo-V2.6-Pro (level_rigid.h / level_skin.h author MiMo-V2.6-Pro, rigid and
skin modes of level_live.py by Mistral Large 4); N5 wall-push chain by
Gemini 4 Hydrogen Medium (check_walk_cordon.py); N4.2 surface and N4.3
foliage receipts by Mistral Large 4 (mistral-large-4-0); N4.4 atmosphere by
Mistral Large 4; N3 live chain by GPT-6.3 Astra (Codex). The N6 M3 hands
contract is ogsr_engine/Include/level_hands.h at 87e2feb47 (author
MiMo-V2.6-Pro, with the hands fields of level_view.h by MiMo-V2.6-Pro); the
frozen stock hands grammar and rules were read from
tools/renderer_research/level_live/level_live.py --hands at 87e2feb47
(author Mistral Large 4) and docs/renderer/N6_GAMEPLAY.md M3 at 87e2feb47
(author GPT-6.3 Astra (Codex)); the stock torch verifier is
tools/renderer_research/level_action/level_action.py at 87e2feb47 (author
MiMo-V2.6-Pro, route script cordon-hands.imr by GPT-6.3 Astra (Codex),
imported byte-exact and never modified). This N6.3 checker is by
MiMo-V2.6-Pro.

N6.3 hands checks against the frozen portable contract (level_hands.h at
87e2feb47), fail closed (ValueError) with no silent threshold:

- Fixture: the pinned cordon-hands.imr wall walk (fixed 10 ms step, plays
  0..2550 after ten leading flash frames) with exactly two 20 ms torch
  presses. The full level_walk wall route checks run unchanged (sector
  turns, landmark, play 1769 doorway widths, push collision at the static
  wall over 2125..2299 and the 2340..2500 retreat): the torch changes the
  camera over plays 441..554 and 712..824, so no camera, zoom or ray value
  is pinned or compared against any no-torch reference inside those two
  windows - all level_walk pins sit outside them - while the paired route
  CSVs stay required byte-identical. The stock level_action verifier runs
  unchanged on both logs and both routes with no flags or skip gates and
  must pass all of its checks: the exact torch action rows (down 440, up
  442, down 710, up 712), the exact switch transitions (plays 490 and 760,
  50 ticks after each press, on then off, spot == omni == new state) and
  the per-play LEVELTORCH state samples.
- Both game.log files carry exactly one canonical
  LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16>
  <16 hex8 HUD projection words> row per CORDONLIVE record (2551 plays),
  in device order, main view only, directly following the corresponding
  LEVELSKIN row in marker order (the accepted-view marker sequence is
  strictly LEVELSKIN[0], LEVELHANDS[0], ..., LEVELSKIN[2550],
  LEVELHANDS[2550]; observer ISSUE rows may sit anywhere and are not part
  of that positional check). The LEVELHANDS rows of the two logs agree
  exactly (every field, including the 16 projection words) for every play.
  Malformed, duplicate, missing or reordered rows, leading-zero counts,
  uppercase digests or words and trailing suffixes reject; explicit
  "LEVELHANDS error" / "LEVELHANDSISSUE error" lines and any
  "LEVELIVE error" producer failure line reject. The selected count is
  bounded by the 4096 dynamic limit, history is bounded by selected, and a
  zero selected count requires the empty FNV-1a64 digest cbf29ce484222325
  for both digests.
- The R4 folder is the matched opaque control: a complete ordered
  LEVELHANDSISSUE <dev> main <count> <keyDigest16> <16 hex8 HUD VP words>
  stream (one row per play) in addition to its LEVELSKINISSUE / rigid ISSUE
  rows; the Vulkan log carries no LEVELHANDSISSUE row. Unlike the skin and
  rigid issue subsets, every LEVELHANDSISSUE row must equal its LEVELHANDS
  row field-for-field - count == selected, keyDigest16 and the 16
  projection words exactly (the N6 M3 issue=producer rule: the R4 observer
  brackets every real arm submission). LEVELHANDSISSUE rows are never
  compared across the pair.
- Every handsProjection is validated per level_hands.h detail::validProjection
  against that play's CORDONVP world viewProjection words: all 16 words
  finite, words [12] [13] [15] numerically zero (either IEEE sign), word
  [14] strictly negative with abs in [0.00499, 0.00501] as float32, the
  perspective axis words [3] [7] [11] nonzero with unit length within
  0.0001, and never bitwise equal to the CORDONVP words (the HUD transform
  is never the world VP). The projection checks apply to every row,
  including zero-draw preplay and hidden frames.
- Each sampled capture carries eight files: main.issued, main.trees,
  main.rigid, main.skin, main.hands and the three planes (main.id.raw,
  main.color.raw, main.depth.raw); all eight are byte-exact across the pair.
- main.hands is the raw level_hands/level_skin receipt: the frozen
  level_skin::receipt framing reused unchanged, 47 + 24*boneCount
  little-endian uint32 words per draw (15 scalars, world[16], previous[16],
  current palette boneCount*12, previous palette boneCount*12), parsed with
  the reused fail-closed level_skin parser under the selected-bounded read
  cap. An active empty view is a zero-byte main.hands receipt and still
  takes the whole active path. The recomputed FNV-1a64 over all receipt
  words equals the LEVELHANDS digest16, the recomputed level_skin key
  projection equals the keyDigest16 in both logs (and the LEVELHANDSISSUE
  keyDigest16 of the control), the row count equals selected and the
  history count equals the history field.
- Arm slots and the loaded-pair lifetime (level_hands.h): every draw's
  object is slot 1 (m_model) or 2 (m_model_2), all draws of one slot in one
  view carry the same nonzero lifetime, and when both slots carry draws in
  one view they carry the same pair lifetime. A new mesh, slot, lifetime,
  child or palette size, or a non-adjacent frame, resets the previous world
  and palette bitwise through the reused level_skin history key; hands keep
  their own history, resolved on main only and never mixed with the world
  skin history.
- Hands id pixels (0xe0000000 | ordinal) decode FIRST, ahead of the skin
  mask and with no aliasing into the rigid, skin or static namespaces: the
  low 29 bits are a hands ordinal that must resolve to a real hands draw of
  the same frame (< selected), hands pixels are foreground (opaque alpha
  255) at rmNear depth (finite solid depth in [0, 0.02] inclusive) and are
  excluded from the skin, rigid and static decodes and from the required
  moving world skin proof. The older gates keep their exact N6.1/N6.2
  ranges and are never weakened.
- History continuity is proven only where possible: between adjacent
  sampled captures (dev_b == dev_a + 1) with no unknown intermediate views,
  per draw key (generation, object, lifetime, model, child, boneCount,
  mesh). A persistent key must carry history=1 and reuse the previous
  capture's world and palette bit-for-bit; a new key must not claim
  history; the generation may not regress.
- Run coverage is nonzero and real per run: hands foreground pixels, both
  arm slots with visible pixels, a moving history draw per arm slot, a
  visible moving palette draw per arm slot (motion and both slots must
  reach the output), and proven adjacent-frame history reuse in total and
  per arm slot.
- The N5 occlusion turnover pins are not run: their plays 1900/1972 are
  not in the 16-sample N6.3 list ("no N5 occlusion pins for missing
  samples"). Every other earlier sampled coverage and receipt check runs
  on these samples: sky oracle, tree receipts and PM window transitions,
  rigid receipts with the N6.1 R4 issue subset rules, and skin receipts
  with the N6.2 R4 issue subset rules (hands pixels never satisfy any of
  them).

The JSON report is strict (allow_nan=False) and pathless (no filesystem
paths in any key or value); verification failures print the same strict
pathless JSON with ok=false and exit 1, usage errors exit 2. There are no
option flags and no skip gates.

Usage:

    python -B check_hands_cordon.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER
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
import check_skin_cordon as skin

# Stock level_action verifier, 87e2feb47, imported byte-exact and reused
# unchanged (never edited, no flags added around it).
sys.path.insert(0, str(ROOT / "tools/renderer_research/level_action"))
import level_action  # noqa: E402

# N6.1/N6.2 chain constants, reused unchanged.
WIDTH, HEIGHT = n5.WIDTH, n5.HEIGHT
FRAME_COUNT = n5.FRAME_COUNT
FLASH_FRAMES = n5.FLASH_FRAMES
COMPLETED_FRAMES = n5.COMPLETED_FRAMES
# The pinned cordon-hands.imr sample list (N6 M3, 16 plays): the torch
# segments around the two presses plus the shared wall anchors.
HANDS_SAMPLES = (80, 250, 251, 439, 440, 441, 489, 490,
                 710, 712, 759, 760, 800, 1769, 2125, 2500)
# The torch animation changes the camera over these play windows (N6_GAMEPLAY
# M3 at 87e2feb47: view matrix differs at 441..554 and 712..824 against the
# no-torch walk). Nothing in this checker pins or compares camera, zoom or
# ray values against any no-torch reference inside them.
TORCH_CAMERA_WINDOWS = ((441, 554), (712, 824))

EMPTY_FNV64 = skin.EMPTY_FNV64
MAX_SKIN_DRAWS = skin.MAX_SKIN_DRAWS  # level_hands.h reuses the frozen limit
SKIN_ROW_MAX_WORDS = skin.SKIN_ROW_MAX_WORDS  # 47 + 24*boneCount at 128 bones
SKIN_MAX_BYTES = skin.SKIN_MAX_BYTES
# Hands id.raw namespace, decoded FIRST (stock level_live --hands order at
# 87e2feb47): low 29 bits are a hands draw ordinal. It sits above the
# 0xc0000000 skin flag and never aliases into the skin, rigid or static
# ranges.
HANDS_ID_FLAG = skin.HANDS_ID_FLAG
HANDS_ID_MASK = skin.HANDS_ID_MASK
# Arm slots are object 1 (m_model) or 2 (m_model_2), hands namespace only.
HANDS_SLOTS = (1, 2)
# handsProjection (Device.mFullTransform_hud) rules from level_hands.h
# detail::validProjection at 87e2feb47, active path only.
HANDS_PROJ_WORDS = 16
HANDS_PROJ_Z_MIN = 0.00499  # word [14] is -0.005 within these abs bounds
HANDS_PROJ_Z_MAX = 0.00501
HANDS_PROJ_AXIS_TOL = 0.0001
# Hands render at rmNear: finite solid depth in [0, 0.02] inclusive.
HANDS_DEPTH_MIN = 0.0
HANDS_DEPTH_MAX = 0.02
# Eight capture files per sampled view, byte-exact across the pair: the
# seven N6.2 files plus main.hands.
CAPTURE_NAMES = skin.CAPTURE_NAMES + ("main.hands",)

# ASCII-only on purpose (\d would also accept Unicode decimal digits);
# fullmatch forbids any suffix and the per-line marker count forbids a prefix
# containing another marker. LEVELHANDSISSUE shares the 5-scalar key layout
# of LEVELSKINISSUE plus the 16 projection words.
HANDS_LINE_RE = re.compile(
    r"LEVELHANDS ([0-9]+) main ([0-9]+) ([0-9]+) ([0-9a-f]{16}) ([0-9a-f]{16}) "
    r"((?:[0-9a-f]{8} ){15}[0-9a-f]{8})")
HANDS_ISSUE_LINE_RE = re.compile(
    r"LEVELHANDSISSUE ([0-9]+) main ([0-9]+) ([0-9a-f]{16}) "
    r"((?:[0-9a-f]{8} ){15}[0-9a-f]{8})")
# The accepted-view marker families whose order the "directly following"
# rule covers (observer ISSUE rows are positional noise by design).
ORDER_TOKEN_RE = re.compile(r"LEVELSKIN(?:ISSUE)?|LEVELHANDS(?:ISSUE)?")

fnv_words = skin.fnv_words
_canonical_uint32 = skin._canonical_uint32


# ---------------------------------------------------------------------------
# Marker streams.
# ---------------------------------------------------------------------------

def hands_marker_rows(text, label, devs, frame_count=None, control=False):
    """Strictly parse the hands marker streams of one game.log: exactly one
    LEVELHANDS row per CORDONLIVE record (device order, view main) in both
    logs, directly following the corresponding LEVELSKIN row in marker
    order, and LEVELHANDSISSUE mandatory in the matched opaque control
    (control=True) and strictly absent otherwise. Rejects malformed,
    duplicate, missing or reordered rows, explicit "<marker> error" lines
    and any "LEVELIVE error" producer failure line. Returns (hands, issues).
    """
    if frame_count is None:
        frame_count = len(devs)
    require(len(devs) == frame_count, f"{label}: dev count {len(devs)}")
    hands, issues, order, skin_devs = [], [], [], []
    for i, line in enumerate(text.splitlines()):
        require("LEVELIVE error" not in line,
                f"{label}: explicit LEVELIVE error line at {i}")
        tokens = ORDER_TOKEN_RE.findall(line)
        if not tokens:
            continue
        require(len(tokens) == 1,
                f"{label}: multiple skin/hands markers on line {i}")
        marker = tokens[0]
        start = line.index(marker)
        tail = line[start:]
        rest = tail[len(marker):]
        require(not re.fullmatch(r" error.*", rest),
                f"{label}: explicit {marker} error line at {i}")
        if marker in ("LEVELSKIN", "LEVELSKINISSUE"):
            # Parsed strictly by skin_marker_rows; only the position (and dev
            # for LEVELSKIN) enters the "directly following" order check here.
            if marker == "LEVELSKIN":
                parts = tail.split(None, 2)
                if len(parts) >= 2 and parts[1].isdigit():
                    skin_devs.append(int(parts[1]))
            order.append(marker)
            continue
        if marker == "LEVELHANDS":
            match = HANDS_LINE_RE.fullmatch(tail)
            require(match, f"{label}: malformed LEVELHANDS line at {i}")
            dev, selected, history, digest, key_digest, proj = match.groups()
            hands.append(dict(
                dev=_canonical_uint32(dev, label, i, "LEVELHANDS dev"),
                selected=_canonical_uint32(selected, label, i, "LEVELHANDS selected"),
                history=_canonical_uint32(history, label, i, "LEVELHANDS history"),
                digest=digest,
                key_digest=key_digest,
                proj=tuple(proj.split())))
        else:
            match = HANDS_ISSUE_LINE_RE.fullmatch(tail)
            require(match, f"{label}: malformed LEVELHANDSISSUE line at {i}")
            dev, count, key_digest, proj = match.groups()
            issues.append(dict(
                dev=_canonical_uint32(dev, label, i, "LEVELHANDSISSUE dev"),
                count=_canonical_uint32(count, label, i, "LEVELHANDSISSUE count"),
                key_digest=key_digest,
                proj=tuple(proj.split())))
        order.append(marker)
    require(len(hands) == frame_count,
            f"{label}: LEVELHANDS stream length {len(hands)}")
    if control:
        require(len(issues) == frame_count,
                f"{label}: LEVELHANDSISSUE stream length {len(issues)}")
    else:
        require(not issues, f"{label}: LEVELHANDSISSUE rows in non-control log")
    # "directly following the corresponding LEVELSKIN row in marker order":
    # the accepted-view marker sequence is strictly SKIN, HANDS, SKIN, HANDS,
    # ... in CORDONLIVE device order. Observer ISSUE rows are excluded from
    # this positional check (they are emitted from the draw bracket); their
    # fields are checked exactly against the producer row instead.
    accepted = [m for m in order if m in ("LEVELSKIN", "LEVELHANDS")]
    require(accepted == ["LEVELSKIN", "LEVELHANDS"] * frame_count,
            f"{label}: LEVELHANDS rows do not each directly follow their "
            f"LEVELSKIN row in marker order")
    if len(skin_devs) == len(hands):
        skin_dev_set = set(skin_devs)
        for s_dev, row in zip(skin_devs, hands):
            if row["dev"] != s_dev and row["dev"] in skin_dev_set:
                raise ValueError(
                    f"{label}: LEVELHANDS rows do not each directly follow "
                    f"their LEVELSKIN row in marker order")
    for name, rows in (("LEVELHANDS", hands), ("LEVELHANDSISSUE", issues)):
        for i, (row, dev) in enumerate(zip(rows, devs)):
            require(row["dev"] == dev, f"{label}: {name} dev/order mismatch at {i}")
    return hands, issues


def check_hands_marker_frames(hands, issues, skins, vps, label):
    """Per-frame hands marker invariants for every CORDONLIVE frame of one
    stream: selected bounded by the 4096 dynamic limit, history bounded by
    selected, zero selected requires the empty FNV digest for both LEVELHANDS
    digests, and every handsProjection passes the level_hands.h conditions
    against that frame's CORDONVP world VP words (active path, zero-draw
    frames included). The control's LEVELHANDSISSUE rows equal their
    LEVELHANDS rows field-for-field (count == selected, keyDigest16 and the
    16 projection words exactly)."""
    require(hands, f"{label}: LEVELHANDS stream empty")
    require(len(hands) == len(skins) == len(vps),
            f"{label}: LEVELHANDS/LEVELSKIN/CORDONVP stream length "
            f"{len(hands)}/{len(skins)}/{len(vps)}")
    require(len(issues) in (0, len(hands)),
            f"{label}: LEVELHANDSISSUE stream length {len(issues)}")
    for i, h in enumerate(hands):
        require(h["selected"] <= MAX_SKIN_DRAWS,
                f"levelhands_selected_exceeds_limit:{label}:{i}:{h['selected']}")
        require(h["history"] <= h["selected"],
                f"levelhands_history_exceeds_selected:{label}:{i}")
        if h["selected"] == 0:
            require(h["digest"] == EMPTY_FNV64,
                    f"levelhands_zero_selected_digest:{label}:{i}")
            require(h["key_digest"] == EMPTY_FNV64,
                    f"levelhands_zero_key_digest:{label}:{i}")
        problems = hands_projection_problems(h["proj"], vps[i]["words"])
        require(not problems,
                f"levelhands_projection:{label}:{i}:{','.join(problems)}")
    for i, (issue, h) in enumerate(zip(issues, hands)):
        require(issue["count"] == h["selected"],
                f"levelhandsissue_count_mismatch:{label}:{i}:"
                f"{issue['count']}!={h['selected']}")
        require(issue["key_digest"] == h["key_digest"],
                f"levelhandsissue_key_digest_mismatch:{label}:{i}")
        require(issue["proj"] == h["proj"],
                f"levelhandsissue_projection_mismatch:{label}:{i}")


def hands_marker_counts(hands, issues):
    """Report counts of one log's hands streams for the JSON report."""
    return dict(
        frames=len(hands),
        selected=sum(h["selected"] for h in hands),
        history=sum(h["history"] for h in hands),
        zero_selected_frames=sum(1 for h in hands if h["selected"] == 0),
        levelhandsissue_rows=len(issues),
        issued=sum(i["count"] for i in issues),
        distinct_projections=len({h["proj"] for h in hands}))


def compare_hands_markers(rows_a, rows_b):
    """Exact ordered agreement of the LEVELHANDS stream between the two logs,
    every field including both digests and the 16 projection words, for every
    play. LEVELHANDSISSUE rows are never compared across logs or launches."""
    skin.compare_skin_markers(rows_a, rows_b, name="LEVELHANDS")


# ---------------------------------------------------------------------------
# HUD projection (level_hands.h detail::validProjection at 87e2feb47).
# ---------------------------------------------------------------------------

def _hex8_f32(word):
    """One lowercase hex8 word (IEEE bit pattern) to its float32 value."""
    return struct.unpack("<f", struct.pack("<I", int(word, 16)))[0]


def hands_projection_problems(proj_bits, world_vp_bits):
    """Portable handsProjection (Device.mFullTransform_hud) conditions of
    level_hands.h detail::validProjection, applied on the active path even
    for zero-draw hands rows: all 16 words finite, words [12] [13] [15]
    numerically zero (either IEEE signed zero), word [14] strictly negative
    with abs in [0.00499, 0.00501] compared as the float32 value, the
    perspective axis words [3] [7] [11] nonzero with unit length within
    0.0001, and the projection never bitwise equal to the world VP
    (CORDONVP words). Cross-run row comparisons stay bitwise on the hex
    words; returns the level_hands error names."""
    if len(proj_bits) != HANDS_PROJ_WORDS:
        return ["malformed_projection_words"]
    try:
        vals = [_hex8_f32(w) for w in proj_bits]
    except ValueError:
        return ["malformed_projection_words"]
    problems = []
    if not all(np.isfinite(v) for v in vals):
        return ["hands_projection_non_finite"]
    if any(float(vals[i]) != 0.0 for i in (12, 13, 15)):
        problems.append("hands_projection_zero_words")
    z = float(vals[14])
    if not z < 0.0:
        problems.append("hands_projection_depth_sign")
    elif not (HANDS_PROJ_Z_MIN <= -z <= HANDS_PROJ_Z_MAX):
        problems.append("hands_projection_depth_range")
    axis = [float(vals[i]) for i in (3, 7, 11)]
    length = float(np.sqrt(sum(a * a for a in axis)))
    if not length > 0.0:
        problems.append("hands_projection_axis_zero")
    elif abs(length - 1.0) > HANDS_PROJ_AXIS_TOL:
        problems.append("hands_projection_axis_length")
    if tuple(proj_bits) == tuple(world_vp_bits):
        problems.append("hands_projection_is_world_vp")
    return problems


# ---------------------------------------------------------------------------
# main.hands receipts (frozen level_skin::receipt framing, reused unchanged).
# ---------------------------------------------------------------------------

def check_hands_receipt(data, hrow, label):
    """Reconcile one sampled main.hands receipt with its run's LEVELHANDS
    row. The binary grammar is the frozen level_skin::receipt framing reused
    unchanged (parse_skin_receipt: 47 + 24*boneCount words per draw, its
    skin_* failure names identify the shared grammar rules) under the same
    selected-bounded read cap; an active empty view is a zero-byte receipt
    with selected zero. Beyond the grammar: the row count equals selected,
    the history count equals the LEVELHANDS history field, the recomputed
    FNV digest over all receipt words equals digest16 and the recomputed
    level_skin key projection equals keyDigest16."""
    selected = hrow["selected"]
    require(selected <= MAX_SKIN_DRAWS,
            f"levelhands_selected_exceeds_limit:{label}:{selected}")
    bound = min(SKIN_MAX_BYTES, selected * SKIN_ROW_MAX_WORDS * 4)
    rows = skin.parse_skin_receipt(data, label, max_bytes=bound)
    require(len(rows) == selected,
            f"levelhands_selected_mismatch:{label}:{len(rows)}!={selected}")
    history = sum(1 for r in rows if r[13] == 1)
    require(history == hrow["history"],
            f"levelhands_history_mismatch:{label}:{history}!={hrow['history']}")
    digest = fnv_words(rows)
    require(digest == hrow["digest"],
            f"levelhands_digest_mismatch:{label}:{digest}!={hrow['digest']}")
    key_hash = skin.skin_key_hash(rows)
    require(key_hash == hrow["key_digest"],
            f"levelhands_key_digest_mismatch:{label}:{key_hash}!={hrow['key_digest']}")
    return rows


def check_hands_slots(rows, label):
    """level_hands.h arm slot namespace and loaded-pair lifetime, per view:
    every draw's object is slot 1 (m_model) or 2 (m_model_2), all draws of
    one slot share one nonzero lifetime (the parse already rejects zero),
    and when both slots carry draws they share the pair lifetime of one
    levelHandBind at one player_hud::load. Returns {slot: lifetime}."""
    slot_lifetime = {}
    for r in rows:
        slot = r[1]
        require(slot in HANDS_SLOTS,
                f"hands_slot_invalid:{label}:draw{r[0]}:object={slot}")
        bound = slot_lifetime.setdefault(slot, r[2])
        require(bound == r[2],
                f"hands_slot_lifetime_mismatch:{label}:slot={slot}:"
                f"{r[2]}!={bound}")
    if len(slot_lifetime) > 1:
        require(slot_lifetime[1] == slot_lifetime[2],
                f"hands_pair_lifetime_mismatch:{label}:{slot_lifetime}")
    return slot_lifetime


# ---------------------------------------------------------------------------
# History continuity and sampled captures.
# ---------------------------------------------------------------------------

def check_hands_history_continuity(entries):
    """Validate hands history continuity where it is provable and return
    (proven_total, proven_by_slot). entries: (play, dev, rows) for the
    sampled captures of one run. Hands keep their own history, resolved on
    main only and never mixed with the world skin history. Adjacent captures
    (dev_b == dev_a + 1) have no unknown intermediate views, so the draw key
    (generation, object, lifetime, model, child, boneCount, mesh) is object
    identity: a persistent key must carry history=1 and reuse the previous
    capture's world as its previous matrix AND the previous capture's
    palette as its previous palette, both bit-for-bit; a new key must not
    claim history; and the generation may not regress between captures.
    Gaps between sampled captures never compare. Proofs are counted per arm
    slot."""
    ordered = sorted(entries, key=lambda e: e[1])
    proven = {slot: 0 for slot in HANDS_SLOTS}
    for (play_a, dev_a, rows_a), (play_b, dev_b, rows_b) in zip(ordered, ordered[1:]):
        gen_a = rows_a[0][14] if rows_a else None
        gen_b = rows_b[0][14] if rows_b else None
        if gen_a is not None and gen_b is not None:
            require(gen_b >= gen_a,
                    f"hands_generation_regression:play{play_a}->play{play_b}:"
                    f"{gen_b}<{gen_a}")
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
                        f"hands_history_missing_for_persistent_key:play{play_b}:"
                        f"draw{r[0]}")
                prev_world, prev_palette = prev_frame[key]
                require(tuple(r[31:47]) == prev_world
                        and tuple(r[47 + bone_count * 12:47 + 2 * bone_count * 12])
                        == prev_palette,
                        f"hands_history_without_adjacent_proof:play{play_b}:"
                        f"draw{r[0]}")
                proven[r[1]] = proven.get(r[1], 0) + 1
            else:
                require(r[13] == 0,
                        f"hands_history_on_new_key:play{play_b}:draw{r[0]}")
    return sum(proven.values()), proven


def check_run_hands(folder, hands_rows, samples, width=WIDTH, height=HEIGHT):
    """Validate one run's sampled hands captures independently against that
    run's own LEVELHANDS rows. Per sample: the eight capture files present
    with exact sizes, main.hands reconciled with the run's LEVELHANDS row
    (selected/history/full digest/key digest), the level_hands arm slot and
    pair lifetime rules, and the hands id pixels decoded FIRST (0xe0000000 |
    ordinal) resolving to real hands draws of the same frame with opaque
    alpha and rmNear depth in [0, 0.02]. Across the run: hands history
    continuity where possible (with per-slot proofs) and nonzero real
    coverage - hands foreground, both slots visible, a moving history draw
    and a visible moving palette draw per slot."""
    require(samples, "no hands samples")
    require(max(samples) < len(hands_rows), "hands samples beyond marker stream")
    world = folder / "world"
    require({p.name for p in world.iterdir()} == {f"f{i}" for i in samples},
            "capture set")
    plane_bytes = width * height * 4
    totals = dict(hands_pixels=0, moving_draws=0, palette_motion_draws=0,
                  visible_moving_draws=0, visible_palette_motion_draws=0,
                  slot_pixels={}, slot_moving_draws={},
                  slot_palette_motion_draws={}, slot_visible_palette_motion={})
    entries = []
    per_sample = {}
    first_app = last_app = first_vis = last_vis = None
    for i in samples:
        label = f"play {i}"
        hrow = hands_rows[i]
        require(hrow["selected"] <= MAX_SKIN_DRAWS,
                f"levelhands_selected_exceeds_limit:{label}:{hrow['selected']}")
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
        rows = check_hands_receipt(got["main.hands"], hrow, label)
        if rows and got["main.skin"]:
            skin_rows = skin.parse_skin_receipt(got["main.skin"], label)
            if skin_rows:
                require(rows[0][14] == skin_rows[0][14],
                        f"hands_generation_mismatch:{label}:{rows[0][14]}!="
                        f"{skin_rows[0][14]}")
        slot_lifetime = check_hands_slots(rows, label)
        id_arr = np.frombuffer(got["main.id.raw"], dtype="<u4")
        color = np.frombuffer(got["main.color.raw"], dtype=np.uint8).reshape(-1, 4)
        depth = np.frombuffer(got["main.depth.raw"], dtype="<f4")
        # Decode the hands namespace FIRST (stock level_live --hands order):
        # no hands id can alias into the skin, rigid or static decodes, and
        # the older range gates stay exactly as they were.
        hands_mask = id_arr >= HANDS_ID_FLAG
        ordinals = id_arr[hands_mask] & HANDS_ID_MASK
        max_ordinal = int(ordinals.max()) if ordinals.size else -1
        require(max_ordinal < hrow["selected"],
                f"hands_id_ordinal_out_of_range:{label}:max={max_ordinal}"
                f":selected={hrow['selected']}")
        alpha_bad = int(np.count_nonzero(color[hands_mask][:, 3] != 255))
        require(alpha_bad == 0, f"hands_alpha_not_255:{label}:pixels={alpha_bad}")
        hands_depth = depth[hands_mask]
        depth_bad = int(np.count_nonzero(
            (~np.isfinite(hands_depth)) | (hands_depth < HANDS_DEPTH_MIN)
            | (hands_depth > HANDS_DEPTH_MAX)))
        require(depth_bad == 0, f"hands_depth_out_of_range:{label}:pixels={depth_bad}")
        visible_ordinals = {int(o) for o in ordinals.tolist()}
        moving = [r for r in rows if skin.skin_world_moved(r) or skin.skin_draw_moved(r)]
        palette_motion = [r for r in rows if skin.skin_draw_moved(r)]
        visible_moving = sum(1 for r in moving if r[0] in visible_ordinals)
        visible_palette_motion = sum(1 for r in palette_motion
                                     if r[0] in visible_ordinals)
        hands_pixels = int(hands_mask.sum())
        slot_pixels = {}
        slot_moving = {}
        slot_visible_palette = {}
        for slot in HANDS_SLOTS:
            slot_rows = [r for r in rows if r[1] == slot]
            slot_ids = [HANDS_ID_FLAG | r[0] for r in slot_rows]
            slot_pixels[slot] = (int(np.count_nonzero(np.isin(id_arr, slot_ids)))
                                 if slot_ids else 0)
            # A "moving history draw" is the stock level_live --hands
            # meaning: history=1 with a numeric palette change.
            slot_moving[slot] = sum(1 for r in slot_rows if skin.skin_draw_moved(r))
            slot_visible_palette[slot] = sum(
                1 for r in slot_rows
                if skin.skin_draw_moved(r) and r[0] in visible_ordinals)
            totals["slot_pixels"][slot] = totals["slot_pixels"].get(slot, 0) + slot_pixels[slot]
            totals["slot_moving_draws"][slot] = \
                totals["slot_moving_draws"].get(slot, 0) + slot_moving[slot]
            totals["slot_palette_motion_draws"][slot] = \
                totals["slot_palette_motion_draws"].get(slot, 0) + slot_moving[slot]
            totals["slot_visible_palette_motion"][slot] = \
                totals["slot_visible_palette_motion"].get(slot, 0) \
                + slot_visible_palette[slot]
        totals["hands_pixels"] += hands_pixels
        totals["moving_draws"] += len(moving)
        totals["palette_motion_draws"] += len(palette_motion)
        totals["visible_moving_draws"] += visible_moving
        totals["visible_palette_motion_draws"] += visible_palette_motion
        entries.append((i, hrow["dev"], rows))
        if rows:
            if first_app is None:
                first_app = dict(play=i, dev=hrow["dev"])
            last_app = dict(play=i, dev=hrow["dev"])
        if hands_pixels:
            if first_vis is None:
                first_vis = dict(play=i, dev=hrow["dev"])
            last_vis = dict(play=i, dev=hrow["dev"])
        per_sample[i] = dict(
            dev=hrow["dev"],
            draws=len(rows),
            history=hrow["history"],
            slots=sorted(slot_lifetime),
            slot_lifetime=slot_lifetime,
            moving_draws=len(moving),
            palette_motion_draws=len(palette_motion),
            visible_moving_draws=visible_moving,
            visible_palette_motion_draws=visible_palette_motion,
            hands_pixels=hands_pixels,
            slot_pixels=slot_pixels,
            slot_visible_palette_motion=slot_visible_palette,
            visible_hands_ordinals=len(visible_ordinals),
            digest=fnv_words(rows),
            key_hash=skin.skin_key_hash(rows),
            sha256={name: hashlib.sha256(got[name]).hexdigest()
                    for name in CAPTURE_NAMES},
        )
    proven_total, proven_slot = check_hands_history_continuity(entries)
    require(totals["hands_pixels"] > 0, "no_hands_foreground_across_run")
    for slot in HANDS_SLOTS:
        require(totals["slot_moving_draws"].get(slot, 0) > 0,
                f"no_moving_hands_slot{slot}_across_run")
        require(totals["slot_pixels"].get(slot, 0) > 0,
                f"no_visible_hands_slot{slot}_across_run")
        require(totals["slot_visible_palette_motion"].get(slot, 0) > 0,
                f"no_visible_moving_hands_slot{slot}_across_run")
        require(proven_slot.get(slot, 0) > 0,
                f"no_adjacent_hands_proof_slot{slot}_across_run")
    require(proven_total > 0, "no_adjacent_hands_history_proof_across_run")
    return dict(samples=per_sample,
                totals=dict(totals,
                            adjacent_history_proofs=proven_total,
                            adjacent_history_proofs_by_slot=proven_slot),
                first_appearance=first_app, last_appearance=last_app,
                first_visible_appearance=first_vis,
                last_visible_appearance=last_vis)


def check_hands_samples(r4, vk, hands_r4, hands_vk, samples,
                        width=WIDTH, height=HEIGHT):
    """Validate the sampled hands captures of one R4 vs Vulkan pair. All
    eight capture files are byte-exact across the pair (strict paired
    stream, including main.hands), and each run's samples are then verified
    independently against that run's own LEVELHANDS rows
    (check_run_hands)."""
    require(samples, "no hands samples")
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
    report_r4 = check_run_hands(r4, hands_r4, samples=samples,
                                width=width, height=height)
    report_vk = check_run_hands(vk, hands_vk, samples=samples,
                                width=width, height=height)
    return dict(runs={"r4": report_r4, "vk": report_vk},
                paired_capture_files=len(samples) * len(CAPTURE_NAMES))


# ---------------------------------------------------------------------------
# Stock level_action torch verifier, reused unchanged.
# ---------------------------------------------------------------------------

def check_action_pair(r4, vk):
    """Run the stock level_action verifier (87e2feb47, imported byte-exact
    and never modified) on both game.log files against each log's own route
    CSV and against each other, and require every one of its checks to pass:
    the exact torch action rows, switch transitions and state samples of the
    pinned cordon-hands.imr fixture, plus the byte-identical paired route
    CSV. No flags and no skip gates exist around it."""
    csv_r4, = r4.glob("*.route.csv")
    csv_vk, = vk.glob("*.route.csv")
    log_r4 = (r4 / "game.log").read_bytes().decode("utf-8")
    log_vk = (vk / "game.log").read_bytes().decode("utf-8")
    route_r4, bytes_r4 = level_action.load_route(csv_r4)
    route_vk, bytes_vk = level_action.load_route(csv_vk)
    report = level_action.validate(log_r4, log_vk, route_r4, route_vk,
                                   bytes_r4, bytes_vk)
    require(report["ok"],
            f"level_action failed: "
            f"{[c['id'] for c in report['checks'] if not c['ok']]}")
    for check in report.get("checks", ()):
        detail = check.get("detail")
        if isinstance(detail, str):
            check["detail"] = detail.replace("dev/play", "dev and play")
    return report


# ---------------------------------------------------------------------------
# Full pair verification.
# ---------------------------------------------------------------------------

def verify(raw, r4, vk):
    """Full N6.3 hands Cordon verification on raw, r4 and vk: the complete
    N6.2 chain retained on the 16 cordon-hands.imr sample plays (wall route
    pins, N3 live stream, LEVELTREE/LEVELSKY/CORDONVP/LEVELMAT agreement,
    sampled static/foliage/sky checks, rigid and skin chains with the N6.2
    R4 issue subset rules) plus the stock level_action torch verifier and
    the hands marker, projection, receipt, slot, id, history and coverage
    chain. The N5 occlusion turnover pins are not run (their plays are not
    in this sample list)."""
    require(len({p.resolve() for p in (r4, vk)}) == 2,
            "two distinct run folders required")
    walk = n5.check_walk_routes(r4, vk)
    action = check_action_pair(r4, vk)

    (reference, _, _, summary_r4) = live.read_run(
        r4, "r4",
        frame_count=FRAME_COUNT,
        completed_frames=COMPLETED_FRAMES,
        samples=HANDS_SAMPLES,
        validate_route=False,
        sector_fn=n5.n5_sector,
    )
    (stream, _, _, summary_vk) = live.read_run(
        vk, "vk",
        frame_count=FRAME_COUNT,
        completed_frames=COMPLETED_FRAMES,
        samples=HANDS_SAMPLES,
        validate_route=False,
        sector_fn=n5.n5_sector,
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

    rigids_r4, keys_r4, issues_r4 = rigid.rigid_marker_rows(
        log_r4, "r4", devs, FRAME_COUNT, control=True)
    rigids_vk, keys_vk, issues_vk = rigid.rigid_marker_rows(
        log_vk, "vk", devs, FRAME_COUNT, control=False)
    rigid.check_rigid_marker_frames(rigids_r4, keys_r4, issues_r4, "r4")
    rigid.check_rigid_marker_frames(rigids_vk, keys_vk, issues_vk, "vk")
    rigid.compare_rigid_markers(rigids_r4, rigids_vk, "LEVELRIGID")
    rigid.compare_rigid_markers(keys_r4, keys_vk, "LEVELRIGIDKEY")
    # LEVELRIGIDISSUE rows are never compared (the N6.1 rule, retained).

    skins_r4, skinissues_r4 = skin.skin_marker_rows(
        log_r4, "r4", devs, FRAME_COUNT, control=True)
    skins_vk, skinissues_vk = skin.skin_marker_rows(
        log_vk, "vk", devs, FRAME_COUNT, control=False)
    skin.check_skin_marker_frames(skins_r4, skinissues_r4, rigids_r4, "r4")
    skin.check_skin_marker_frames(skins_vk, skinissues_vk, rigids_vk, "vk")
    skin.compare_skin_markers(skins_r4, skins_vk)
    # LEVELSKINISSUE rows are never compared (the N6.2 rule, retained).

    hands_r4, handsissues_r4 = hands_marker_rows(
        log_r4, "r4", devs, FRAME_COUNT, control=True)
    hands_vk, handsissues_vk = hands_marker_rows(
        log_vk, "vk", devs, FRAME_COUNT, control=False)
    check_hands_marker_frames(hands_r4, handsissues_r4, skins_r4, vps_r4, "r4")
    check_hands_marker_frames(hands_vk, handsissues_vk, skins_vk, vps_vk, "vk")
    compare_hands_markers(hands_r4, hands_vk)
    # LEVELHANDSISSUE rows are never compared across the pair; each equals
    # its own control LEVELHANDS row field-for-field (checked above).

    samples_static, pm = foliage.check_samples(
        raw, [r4, vk], [reference, stream], trees_vk,
        kind_of_shader, atmosphere=True, samples=HANDS_SAMPLES,
        rigid=True, skin=True, hands=True,
    )

    sky_samples = {}
    total = dict(checked=0, rim_excluded=0, max_rgb_delta=0, sky_pixels=0)
    environments = set()
    for i in HANDS_SAMPLES:
        run, id_arr, _ = load_capture(r4 / "world" / f"f{i}", WIDTH, HEIGHT,
                                      foliage=True, rigid=True, skin=True,
                                      hands=True)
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

    # No N5 occlusion turnover: its pins need plays 1900/1972, which are not
    # in the N6.3 sample list ("no N5 occlusion pins for missing samples").

    rigid_report = rigid.check_rigid_samples(
        r4, vk, (rigids_r4, keys_r4), (rigids_vk, keys_vk),
        samples=HANDS_SAMPLES, skin=True)
    skin_report = skin.check_skin_samples(
        r4, vk, skins_r4, skins_vk, samples=HANDS_SAMPLES, hands=True)
    hands_report = check_hands_samples(
        r4, vk, hands_r4, hands_vk, samples=HANDS_SAMPLES)

    return dict(
        ok=True,
        runs={"r4": summary_r4, "vk": summary_vk},
        play_frames=len(reference),
        flash_frames=FLASH_FRAMES,
        completed_frames=COMPLETED_FRAMES,
        exact_ordered_frames=len(reference),
        capture_samples=len(HANDS_SAMPLES),
        capture_files=len(HANDS_SAMPLES) * len(CAPTURE_NAMES),
        walk=walk,
        action=action,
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
        levelhands_rows=len(hands_vk),
        levelhandsissue_rows=len(handsissues_r4),
        rigid_counts={"r4": rigid.rigid_marker_counts(rigids_r4, keys_r4, issues_r4),
                      "vk": rigid.rigid_marker_counts(rigids_vk, keys_vk, issues_vk)},
        skin_counts={"r4": skin.skin_marker_counts(skins_r4, skinissues_r4),
                     "vk": skin.skin_marker_counts(skins_vk, skinissues_vk)},
        hands_counts={"r4": hands_marker_counts(hands_r4, handsissues_r4),
                      "vk": hands_marker_counts(hands_vk, handsissues_vk)},
        sky_oracle=dict(per_sample=sky_samples, total=total,
                        distinct_environments=len(environments)),
        rigid=rigid_report,
        skin=skin_report,
        hands=hands_report,
        samples=samples_static,
        **pm,
    )


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path,
                        help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    args = parser.parse_args(argv)
    try:
        report = verify(args.raw, args.r4, args.vk)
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
