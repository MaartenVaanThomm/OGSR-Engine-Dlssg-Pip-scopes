#!/usr/bin/env python3
"""Independent offline validator for the N7 M4 C sprite particle log rows.

Author: Nemotron 3 Ultra (NVIDIA, T3 Code)

Reads one real engine log that carries the decorated level-live particle grammar
and validates the sprite input and issued draw evidence against the public pins
(docs/renderer/evidence/2026-12-15-n7-sprites.json):

  LEVELPART <dev> <play> <main|pip> <drawCount> <fog0> <fog1> <fog2> <fog3>
  LEVELPARTDRAW <dev> <play> <main|pip> <phase> <ordinal> <blend> <quads>
                <imageHash16> <vertexHash16>

One LEVELPART row per accepted sampled view (pins freeze the sequence), followed by
exactly drawCount LEVELPARTDRAW rows in logged order. The pins file provides
the expected views (dev/play/view/fog exact), the phase summaries and the
exact draw rows.

Phases 1/2/3 are Additive/Sorted/Distortion. Blends 1/2/3 are Add/AlphaAdd/Alpha.
Phase 1 (Additive) permits permutation of entire contiguous groups with same
blend+imageHash; internal order, hashes, sizes and multiplicities are preserved.
Phases 2 and 3 compare in exact order including ordinals.

With --dump <native live root>, additionally verify f<play>/<view>.particles
binary receipts for phase 1+2 only: raw repeated little-endian
struct.pack('<IIIIQQ', phase, ordinal, blend, quads, image_hash, vertex_hash)
in actual log order, no header.

With --distortion (requires --dump), verify receipts for all three phases
(phase 1+2+3 appended in order, same <IIIIQQ> record format).

JSON report mode: status, failures, per-view + totals of quads, draws, issued,
additive order differences. Exit 0 valid / 1 malformed or mismatch incl missing
receipt / 2 bad CLI or pins. Avoid input overwrite. PowerShell 7 py -3.11 -B.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path
from typing import Any

TOOL = "level_sprites"
AUTHOR = "Nemotron 3 Ultra (NVIDIA, T3 Code)"
CONTRACT = "N7 M4 C sprite particle contract v1"
PARITY_NOTE = ("Validates the logging contract and cross-run identity of the sprite "
               "particle input stream; it does not prove rendered blending, submission "
               "parity or final image parity. Additive phase order differences are "
               "reported but do not fail validation when groups match.")

U32_MAX = 0xFFFFFFFF
MAX_DRAWS = 4096
MAX_QUADS_PER_DRAW = 16384
MAX_TOTAL_QUADS = 65536
MAX_LINE = 4096

PREFIX_RE = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[[0-9]+\] +")
U32_RE = re.compile(r"(?:0|[1-9][0-9]*)")
HEX16_RE = re.compile(r"[0-9a-f]{16}")
HEX8_RE = re.compile(r"[0-9a-f]{8}")
VIEW_TOKEN = ("main", "pip")
PHASE_NAMES = {1: "Additive", 2: "Sorted", 3: "Distortion"}
BLEND_NAMES = {1: "Add", 2: "AlphaAdd", 3: "Alpha"}

DEFAULT_VIEWS = [
    (80, "main"),
    (250, "pip"),
    (250, "main"),
    (251, "pip"),
    (251, "main"),
    (800, "main"),
    (1775, "main"),
]
PREFIX_VIEWS = DEFAULT_VIEWS[:5]


class InputError(Exception):
    """Bad caller input (CLI arguments). Exit code 2."""


class ParseError(ValueError):
    """One malformed row token sequence."""


class Report:
    def __init__(self):
        self.failures: list[dict[str, Any]] = []
        self.warnings: list[dict[str, Any]] = []

    def fail(self, code: str, detail: str, target: str | None = None):
        self.failures.append({"code": code, "target": target, "detail": detail})

    def warn(self, code: str, detail: str, target: str | None = None):
        self.warnings.append({"code": code, "target": target, "detail": detail})


def _u32(token: str, what: str) -> int:
    if not U32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical uint32")
    value = int(token)
    if value > U32_MAX:
        raise ParseError(f"{what} {token!r} exceeds uint32")
    return value


def _hex16(token: str, what: str) -> str:
    if not HEX16_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not lowercase 16-hex")
    return token


def _hex8(token: str, what: str) -> str:
    if not HEX8_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not lowercase 8-hex")
    return token


def _view_token(token: str, what: str) -> str:
    if token not in VIEW_TOKEN:
        raise ParseError(f"{what} {token!r} is not main|pip")
    return token


def _phase_token(token: str, what: str) -> int:
    if not U32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical uint32")
    value = int(token)
    if value < 1 or value > 3:
        raise ParseError(f"{what} {token!r} is not a valid phase 1..3")
    return value


def _blend_token(token: str, what: str) -> int:
    if not U32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical uint32")
    value = int(token)
    if value < 1 or value > 3:
        raise ParseError(f"{what} {token!r} is not a valid blend 1..3")
    return value


def _ordinal_token(token: str, what: str) -> int:
    if not U32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical uint32")
    value = int(token)
    if value >= 65536:
        raise ParseError(f"{what} {token!r} exceeds 65535")
    return value


def _quads_token(token: str, what: str) -> int:
    if not U32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical uint32")
    value = int(token)
    if value == 0 or value > MAX_QUADS_PER_DRAW:
        raise ParseError(f"{what} {token!r} must be 1..{MAX_QUADS_PER_DRAW}")
    return value


def parse_part_row(tokens: list[str]) -> dict[str, Any]:
    if len(tokens) != 9:
        raise ParseError(f"part row has {len(tokens)} tokens, expected 9")
    return {
        "dev": _u32(tokens[1], "dev"),
        "play": _u32(tokens[2], "play"),
        "view": _view_token(tokens[3], "view"),
        "draw_count": _u32(tokens[4], "draw count"),
        "fog": [_hex8(tokens[5 + i], f"fog word {i}") for i in range(4)],
    }


def parse_part_draw_row(tokens: list[str]) -> dict[str, Any]:
    if len(tokens) != 10:
        raise ParseError(f"part draw row has {len(tokens)} tokens, expected 10")
    return {
        "dev": _u32(tokens[1], "dev"),
        "play": _u32(tokens[2], "play"),
        "view": _view_token(tokens[3], "view"),
        "phase": _phase_token(tokens[4], "phase"),
        "ordinal": _ordinal_token(tokens[5], "ordinal"),
        "blend": _blend_token(tokens[6], "blend"),
        "quads": _quads_token(tokens[7], "quads"),
        "image_hash": _hex16(tokens[8], "image hash"),
        "vertex_hash": _hex16(tokens[9], "vertex hash"),
    }


def load_pins(pins_path: Path) -> dict[str, Any]:
    try:
        with pins_path.open("r", encoding="utf-8") as f:
            data = json.load(f)
    except (OSError, json.JSONDecodeError) as e:
        raise InputError(f"pins file {pins_path}: {e}")
    if "views" not in data:
        raise InputError("pins file missing 'views' array")
    return data


def find_pin_view(pins: dict[str, Any], play: int, view: str) -> dict[str, Any] | None:
    for v in pins["views"]:
        if v["play"] == play and v["view"] == view:
            return v
    return None


def build_draw_key(draw: dict[str, Any]) -> tuple:
    """Key for exact comparison: (phase, ordinal, blend, quads, image_hash, vertex_hash)."""
    return (
        draw["phase"],
        draw["ordinal"],
        draw["blend"],
        draw["quads"],
        draw["image_hash"],
        draw["vertex_hash"],
    )


def build_additive_group_key(draw: dict[str, Any]) -> tuple:
    """Key for additive group comparison: (blend, image_hash)."""
    return (draw["blend"], draw["image_hash"])


def validate_blend_for_phase(phase: int, blend: int, target: str, rep: Report) -> bool:
    if phase == 1:
        if blend not in (1, 2):
            rep.fail("blend_invalid_for_phase",
                     f"phase {phase} ({PHASE_NAMES[phase]}) blend {blend} ({BLEND_NAMES.get(blend, '?')}) not Add/AlphaAdd",
                     target)
            return False
    else:
        if blend != 3:
            rep.fail("blend_invalid_for_phase",
                     f"phase {phase} ({PHASE_NAMES[phase]}) blend {blend} ({BLEND_NAMES.get(blend, '?')}) not Alpha",
                     target)
            return False
    return True


def _group_signature(draws: list[dict]) -> tuple:
    """Signature of an additive group: ordered tuple of (blend, quads, image_hash, vertex_hash) per draw.
    Ordinal and phase are ignored for cross-log comparison."""
    return tuple((d["blend"], d["quads"], d["image_hash"], d["vertex_hash"]) for d in draws)


def compare_additive_groups(logged: list[dict], pinned: list[dict], target: str, rep: Report) -> list[dict]:
    """
    Compare logged additive draws (phase 1) against pinned additive draws.
    Permits permutation of entire contiguous groups with same (blend, image_hash).
    Fails closed unless unordered multiset of group signatures matches exactly.
    Returns list of order difference reports (only when multisets match).
    """
    differences = []

    # Group logged draws by contiguous (blend, image_hash)
    logged_groups = []
    if logged:
        current_group = [logged[0]]
        current_key = build_additive_group_key(logged[0])
        for draw in logged[1:]:
            key = build_additive_group_key(draw)
            if key == current_key:
                current_group.append(draw)
            else:
                logged_groups.append((current_key, current_group))
                current_group = [draw]
                current_key = key
        logged_groups.append((current_key, current_group))

    # Group pinned draws by contiguous (blend, image_hash)
    pinned_groups = []
    if pinned:
        current_group = [pinned[0]]
        current_key = build_additive_group_key(pinned[0])
        for draw in pinned[1:]:
            key = build_additive_group_key(draw)
            if key == current_key:
                current_group.append(draw)
            else:
                pinned_groups.append((current_key, current_group))
                current_group = [draw]
                current_key = key
        pinned_groups.append((current_key, current_group))

    # Build multiset of group signatures for both sides
    logged_signatures = [_group_signature(g[1]) for g in logged_groups]
    pinned_signatures = [_group_signature(g[1]) for g in pinned_groups]

    # Sort signatures to compare as multisets (preserving duplicates via count)
    from collections import Counter
    logged_multiset = Counter(logged_signatures)
    pinned_multiset = Counter(pinned_signatures)

    # Fail closed if multisets don't match exactly
    if logged_multiset != pinned_multiset:
        rep.fail("additive_group_multiset_mismatch",
                 f"additive group multiset mismatch: logged {len(logged_groups)} groups, "
                 f"pinned {len(pinned_groups)} groups; signatures differ",
                 target)
        return differences  # Empty - validation fails via rep.fail

    # Multisets match - now report positional differences (permitted permutations)
    # Compare group sequences positionally
    if len(logged_groups) != len(pinned_groups):
        differences.append({
            "kind": "additive_group_count_mismatch",
            "logged_groups": len(logged_groups),
            "pinned_groups": len(pinned_groups),
        })
        return differences

    for i, ((lg_key, lg_draws), (pg_key, pg_draws)) in enumerate(zip(logged_groups, pinned_groups)):
        if lg_key != pg_key:
            differences.append({
                "kind": "additive_group_key_mismatch",
                "group_index": i,
                "logged_key": {"blend": lg_key[0], "image_hash": lg_key[1]},
                "pinned_key": {"blend": pg_key[0], "image_hash": pg_key[1]},
            })
            continue

        # Compare draws within group - must match exactly including ordinals and order
        if len(lg_draws) != len(pg_draws):
            differences.append({
                "kind": "additive_group_size_mismatch",
                "group_index": i,
                "logged_count": len(lg_draws),
                "pinned_count": len(pg_draws),
            })
            continue

        for j, (ld, pd) in enumerate(zip(lg_draws, pg_draws)):
            if build_draw_key(ld) != build_draw_key(pd):
                differences.append({
                    "kind": "additive_draw_mismatch",
                    "group_index": i,
                    "draw_index": j,
                    "logged": {k: ld[k] for k in ("phase", "ordinal", "blend", "quads", "image_hash", "vertex_hash")},
                    "pinned": {k: pd[k] for k in ("phase", "ordinal", "blend", "quads", "image_hash", "vertex_hash")},
                })

    return differences


def verify_receipt_file(receipt_path: Path, logged_draws: list[dict], target: str, rep: Report,
                        include_phase3: bool = False) -> bool:
    """Verify f<play>/<view>.particles binary receipt.
    If include_phase3 is True, verify all three phases (1+2+3).
    Otherwise verify phase 1+2 only.
    """
    if not receipt_path.exists():
        rep.fail("receipt_missing", f"receipt file not found: {receipt_path}", target)
        return False

    try:
        data = receipt_path.read_bytes()
    except OSError as e:
        rep.fail("receipt_unreadable", f"receipt file {receipt_path}: {e}", target)
        return False

    # Parse receipt: repeated '<IIIIQQ' = phase, ordinal, blend, quads, image_hash, vertex_hash
    RECORD_SIZE = 4 + 4 + 4 + 4 + 8 + 8  # 32 bytes
    if len(data) % RECORD_SIZE != 0:
        rep.fail("receipt_malformed", f"receipt size {len(data)} not multiple of {RECORD_SIZE}", target)
        return False

    receipt_count = len(data) // RECORD_SIZE
    phases = (1, 2, 3) if include_phase3 else (1, 2)
    expected_draws = [d for d in logged_draws if d["phase"] in phases]
    if receipt_count != len(expected_draws):
        phase_desc = "1+2+3" if include_phase3 else "1+2"
        rep.fail("receipt_count_mismatch",
                 f"receipt has {receipt_count} records, expected {len(expected_draws)} (phase {phase_desc} only)",
                 target)
        return False

    ok = True
    for i, (expected_draw, offset) in enumerate(zip(expected_draws, range(0, len(data), RECORD_SIZE))):
        record = data[offset:offset + RECORD_SIZE]
        phase, ordinal, blend, quads, image_hash, vertex_hash = struct.unpack('<IIIIQQ', record)

        if phase != expected_draw["phase"]:
            rep.fail("receipt_phase_mismatch",
                     f"record {i}: phase {phase} != expected {expected_draw['phase']}",
                     target)
            ok = False
        if ordinal != expected_draw["ordinal"]:
            rep.fail("receipt_ordinal_mismatch",
                     f"record {i}: ordinal {ordinal} != expected {expected_draw['ordinal']}",
                     target)
            ok = False
        if blend != expected_draw["blend"]:
            rep.fail("receipt_blend_mismatch",
                     f"record {i}: blend {blend} != expected {expected_draw['blend']}",
                     target)
            ok = False
        if quads != expected_draw["quads"]:
            rep.fail("receipt_quads_mismatch",
                     f"record {i}: quads {quads} != expected {expected_draw['quads']}",
                     target)
            ok = False
        if image_hash != int(expected_draw["image_hash"], 16):
            rep.fail("receipt_image_hash_mismatch",
                     f"record {i}: image_hash {image_hash:016x} != expected {expected_draw['image_hash']}",
                     target)
            ok = False
        if vertex_hash != int(expected_draw["vertex_hash"], 16):
            rep.fail("receipt_vertex_hash_mismatch",
                     f"record {i}: vertex_hash {vertex_hash:016x} != expected {expected_draw['vertex_hash']}",
                     target)
            ok = False

    return ok


def scan_log(log_path: Path, expected_views: list[tuple[int, str]], rep: Report) -> dict[str, Any]:
    """Parse one log. Returns the scan dict; every problem goes to `rep`."""
    out = {
        "path": str(log_path),
        "exists": False,
        "views": [],           # list of (play, view) in order
        "part_rows": {},       # (dev, play, view) -> part row
        "draws": {},           # (dev, play, view) -> list of draw rows
        "draw_counts": {},     # (dev, play, view) -> expected draw count from PART row
        "seen_keys": set(),    # (dev, play, view) tuples
    }

    try:
        handle = open(log_path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        rep.fail("log_unreadable", f"{log_path}: {error}", "log")
        return out

    out["exists"] = True
    current_key = None
    draws_remaining = 0
    current_part_row = None
    expected_set = set(expected_views)

    try:
        with handle:
            for lineno, raw in enumerate(handle, 1):
                line = raw.rstrip("\r\n")
                match = PREFIX_RE.match(line)
                body = line[match.end():] if match else line
                if not body.startswith(("LEVELPART", "LEVELPARTDRAW")):
                    continue
                if len(body) > MAX_LINE:
                    rep.fail("line_oversize", f"line {lineno}: {len(body)} characters", "log")
                    continue
                tokens = body.split()
                marker = tokens[0]
                where = f"log:line {lineno}"

                if marker == "LEVELPART":
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    try:
                        row = parse_part_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue

                    key = (row["dev"], row["play"], row["view"])
                    if key in out["seen_keys"]:
                        rep.fail("view_duplicate",
                                 f"{where}: dev {row['dev']} play {row['play']} {row['view']} already logged",
                                 where)
                        current_key = None
                        draws_remaining = 0
                        continue

                    if (row["play"], row["view"]) not in expected_set:
                        rep.fail("view_not_expected",
                                 f"{where}: play {row['play']} {row['view']} not in pins sequence",
                                 where)
                        current_key = None
                        draws_remaining = 0
                        continue

                    if row["draw_count"] > MAX_DRAWS:
                        rep.fail("draw_count_exceeds_limit",
                                 f"{where}: draw count {row['draw_count']} > {MAX_DRAWS}",
                                 where)
                        current_key = None
                        draws_remaining = 0
                        continue

                    out["seen_keys"].add(key)
                    out["views"].append((row["play"], row["view"]))
                    out["part_rows"][key] = row
                    out["draw_counts"][key] = row["draw_count"]
                    out["draws"][key] = []
                    current_key = key
                    current_part_row = row
                    draws_remaining = row["draw_count"]
                    continue

                if marker == "LEVELPARTDRAW":
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    if current_key is None:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELPARTDRAW without a current LEVELPART",
                                 where)
                        continue
                    try:
                        row = parse_part_draw_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue

                    key = (row["dev"], row["play"], row["view"])
                    if key != current_key:
                        rep.fail("draw_key_mismatch",
                                 f"{where}: draw key {key} != current part key {current_key}",
                                 where)
                        continue

                    if draws_remaining <= 0:
                        rep.fail("draw_count_exceeded",
                                 f"{where}: more LEVELPARTDRAW rows than declared draw_count",
                                 where)
                        continue

                    out["draws"][key].append(row)
                    draws_remaining -= 1
                    if draws_remaining == 0:
                        current_key = None
                        current_part_row = None
                    continue

    except OSError as error:
        rep.fail("log_unreadable", f"{log_path}: {error}", "log")

    # Check for incomplete draw sequences
    for key, draws in out["draws"].items():
        expected = out["draw_counts"].get(key, 0)
        if len(draws) != expected:
            dev, play, view = key
            rep.fail("draw_count_mismatch",
                     f"dev {dev} play {play} {view}: expected {expected} draws, got {len(draws)}",
                     f"log:dev {dev} play {play} {view}")

    return out


def analyze(log_path: Path, pins: dict[str, Any], prefix_mode: bool,
            dump_root: Path | None, distortion: bool, rep: Report) -> dict[str, Any]:
    expected_views = PREFIX_VIEWS if prefix_mode else DEFAULT_VIEWS
    scan = scan_log(log_path, expected_views, rep)

    # Check view sequence matches expected (pins freeze the sequence)
    if scan["views"] != expected_views:
        rep.fail("view_sequence_mismatch",
                 f"logged views {scan['views']} != expected {expected_views}",
                 "log")

    # Validate each expected view against pins
    per_view_results = []
    total_quads = 0
    total_draws = 0
    total_issued = 0
    total_additive_diffs = 0

    for play, view in expected_views:
        pin_view = find_pin_view(pins, play, view)
        if pin_view is None:
            rep.fail("pin_view_missing", f"no pin entry for play {play} {view}", f"pins:play {play} {view}")
            continue

        # Find the matching logged view (by dev/play/view)
        logged_key = None
        for key in scan["part_rows"]:
            if key[1] == play and key[2] == view:
                logged_key = key
                break

        if logged_key is None:
            rep.fail("view_missing_in_log", f"expected view play {play} {view} not found in log",
                     f"log:play {play} {view}")
            continue

        dev = logged_key[0]
        part_row = scan["part_rows"][logged_key]
        logged_draws = scan["draws"].get(logged_key, [])

        target = f"log:dev {dev} play {play} {view}"
        pin_target = f"pins:play {play} {view}"

        # Validate dev matches pin
        if part_row["dev"] != pin_view["dev"]:
            rep.fail("dev_mismatch",
                     f"log dev {part_row['dev']} != pins dev {pin_view['dev']}",
                     target)

        # Validate fog matches pin (exact 4 hex8 words)
        if part_row["fog"] != pin_view["fog"]:
            rep.fail("fog_mismatch",
                     f"log fog {part_row['fog']} != pins fog {pin_view['fog']}",
                     target)

        # Validate draw count matches pin phases total
        pin_total_draws = sum(p["native"] for p in pin_view["phases"])
        if len(logged_draws) != pin_total_draws:
            rep.fail("draw_count_mismatch_vs_pins",
                     f"log has {len(logged_draws)} draws, pins expects {pin_total_draws} "
                     f"(phase 1:{pin_view['phases'][0]['native']} "
                     f"phase 2:{pin_view['phases'][1]['native']} "
                     f"phase 3:{pin_view['phases'][2]['native']})",
                     target)

        # Validate phase ordering: 1..3 ascending
        last_phase = 0
        last_ordinal_in_phase = 0
        for draw in logged_draws:
            phase = draw["phase"]
            if phase < last_phase:
                rep.fail("phase_not_ascending",
                         f"phase {phase} follows phase {last_phase}",
                         target)
            if phase == last_phase:
                if draw["ordinal"] <= last_ordinal_in_phase:
                    rep.fail("ordinal_not_strict_in_phase",
                             f"phase {phase} ordinal {draw['ordinal']} not > previous {last_ordinal_in_phase}",
                             target)
                last_ordinal_in_phase = draw["ordinal"]
            else:
                last_ordinal_in_phase = draw["ordinal"]
                last_phase = phase

        # Validate blend per phase
        for draw in logged_draws:
            validate_blend_for_phase(draw["phase"], draw["blend"], target, rep)

        # Validate positive quad counts and bounds (already done in parser)
        # Validate total quads bound
        view_quads = sum(d["quads"] for d in logged_draws)
        if view_quads > MAX_TOTAL_QUADS:
            rep.fail("total_quads_exceeds_limit",
                     f"view total quads {view_quads} > {MAX_TOTAL_QUADS}",
                     target)

        # Split draws by phase
        logged_by_phase = {1: [], 2: [], 3: []}
        for draw in logged_draws:
            if draw["phase"] in logged_by_phase:
                logged_by_phase[draw["phase"]].append(draw)

        # Build pinned draws by phase
        pinned_by_phase = {1: [], 2: [], 3: []}
        for draw in pin_view["draws"]:
            phase = draw[0]
            if phase in pinned_by_phase:
                pinned_by_phase[phase].append({
                    "phase": draw[0],
                    "ordinal": draw[1],
                    "blend": draw[2],
                    "quads": draw[3],
                    "image_hash": draw[4],
                    "vertex_hash": draw[5],
                })

        # Compare phase 2 and 3: EXACT including ordinals and order
        additive_diffs = []
        for phase in (2, 3):
            logged_phase = logged_by_phase[phase]
            pinned_phase = pinned_by_phase[phase]
            if len(logged_phase) != len(pinned_phase):
                rep.fail(f"phase{phase}_draw_count_mismatch",
                         f"phase {phase}: logged {len(logged_phase)} draws, pins {len(pinned_phase)}",
                         target)
            else:
                for i, (ld, pd) in enumerate(zip(logged_phase, pinned_phase)):
                    if build_draw_key(ld) != build_draw_key(pd):
                        rep.fail(f"phase{phase}_draw_mismatch",
                                 f"phase {phase} draw {i}: logged {build_draw_key(ld)} != pins {build_draw_key(pd)}",
                                 target)

        # Compare phase 1: additive groups permit permutation
        phase1_diffs = compare_additive_groups(logged_by_phase[1], pinned_by_phase[1], target, rep)
        additive_diffs.extend(phase1_diffs)
        total_additive_diffs += len(phase1_diffs)

        # Verify receipt file if --dump provided
        receipt_ok = False
        if dump_root is not None:
            receipt_path = dump_root / f"f{play}" / f"{view}.particles"
            receipt_ok = verify_receipt_file(receipt_path, logged_draws, target, rep, include_phase3=distortion)

        # Count draws for issued: phase 1+2 normally, phase 1+2+3 with --distortion
        if distortion:
            issued_draws = len(logged_by_phase[1]) + len(logged_by_phase[2]) + len(logged_by_phase[3])
        else:
            issued_draws = len(logged_by_phase[1]) + len(logged_by_phase[2])

        # Collect per-view stats
        per_view_results.append({
            "play": play,
            "view": view,
            "dev": dev,
            "draws": len(logged_draws),
            "quads": view_quads,
            "issued": issued_draws if receipt_ok else 0,
            "phases": {
                "1": len(logged_by_phase[1]),
                "2": len(logged_by_phase[2]),
                "3": len(logged_by_phase[3]),
            },
            "additive_order_differences": phase1_diffs,
        })

        total_draws += len(logged_draws)
        total_quads += view_quads
        if receipt_ok:
            total_issued += issued_draws

    return {
        "per_view": per_view_results,
        "totals": {
            "views": len(expected_views),
            "draws": total_draws,
            "quads": total_quads,
            "issued": total_issued,
            "additive_order_differences": total_additive_diffs,
        },
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Independent CPU validation of the N7 M4 C sprite particle rows "
                    "in a decorated level-live engine log against public pins.")
    ap.add_argument("--log", required=True, help="engine log with LEVELPART rows")
    ap.add_argument("--pins", required=True,
                    help="public pins JSON (docs/renderer/evidence/2026-12-15-n7-sprites.json)")
    ap.add_argument("--output", required=True, help="write the JSON report here")
    ap.add_argument("--dump", help="native live root directory for .particles receipt verification (phase 1+2)")
    ap.add_argument("--distortion", action="store_true",
                    help="verify receipts for all three phases (phase 1+2+3); requires --dump")
    ap.add_argument("--prefix", action="store_true",
                    help="use first 5 views only (main80, pip250, main250, pip251, main251)")
    args = ap.parse_args(argv)

    if args.distortion and not args.dump:
        print("error: --distortion requires --dump", file=sys.stderr)
        return 2

    log_path = Path(args.log)
    pins_path = Path(args.pins)
    output_path = Path(args.output)
    dump_root = Path(args.dump) if args.dump else None

    if not log_path.exists():
        print(f"error: log file not found: {log_path}", file=sys.stderr)
        return 2
    if not pins_path.exists():
        print(f"error: pins file not found: {pins_path}", file=sys.stderr)
        return 2
    if dump_root is not None and not dump_root.exists():
        print(f"error: dump root not found: {dump_root}", file=sys.stderr)
        return 2
    # Avoid input overwrite: protect --pins and --dump descendants from --output alias
    try:
        out_resolved = output_path.resolve()
        if out_resolved == log_path.resolve():
            print(f"error: output path must not overwrite log input", file=sys.stderr)
            return 2
        if out_resolved == pins_path.resolve():
            print(f"error: output path must not overwrite pins input", file=sys.stderr)
            return 2
        if dump_root and out_resolved == dump_root.resolve():
            print(f"error: output path must not overwrite dump root", file=sys.stderr)
            return 2
        if dump_root and dump_root.resolve() in out_resolved.parents:
            print(f"error: output path must not be inside dump root", file=sys.stderr)
            return 2
    except OSError:
        pass  # ignore resolution errors, let write fail naturally

    try:
        pins = load_pins(pins_path)
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    rep = Report()
    analysis = analyze(log_path, pins, args.prefix, dump_root, args.distortion, rep)

    report = {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "mode": "single_log_pins_validation",
        "parity_claimed": False,
        "note": PARITY_NOTE,
        "status": "invalid" if rep.failures else "valid",
        "inputs": {
            "log": str(log_path),
            "pins": str(pins_path),
            "prefix": args.prefix,
            "dump_root": str(dump_root) if dump_root else None,
            "distortion": args.distortion,
        },
        "analysis": analysis,
        "failures": rep.failures,
        "warnings": rep.warnings,
    }

    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    try:
        output_path.write_text(text, encoding="utf-8")
    except OSError as error:
        print(f"error: cannot write output: {error}", file=sys.stderr)
        return 2

    return 1 if rep.failures else 0


if __name__ == "__main__":
    sys.exit(main())