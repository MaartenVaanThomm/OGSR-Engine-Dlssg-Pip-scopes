#!/usr/bin/env python3
"""Independent offline validator for the N7 M1 lighting input log rows.

Author: DeepSeek V4.1 Flash (T3 Code)

Reads two real engine logs that carry the decorated level-live view grammar and
validates the lighting input rows of the frozen N7 M1 contract (the private
`n7-lighting.txt`, held outside the repository, and its published form in
`ogsr_engine/Include/level_lighting.h`):

  LEVELIVE view <dev> <play> <main|pip> <sector> <generation> <w> <h> <draws>
               <digest16> <16 hex8 VP words>
  LEVELSKIN <dev> <main|pip> <selected> <history> <digest16> <keyDigest16>
  LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16> <16 hex8 words>
  LEVELLIGHT <dev> <main|pip> <point> <spot> <shadowed> <digest16>
  LEVELLIGHTDATA <dev> <main|pip> <wordOffset> <8hex> ...   (16 words per chunk)
  LEVELLIGHTBOOT <dev> main

One LEVELLIGHT summary follows every accepted view, after that view's LEVELSKIN
row and, for main, its LEVELHANDS row where those rows exist. The sampled plays
also carry the full receipt as ordered LEVELLIGHTDATA chunks: exactly 58 + 16 *
count little-endian u32 words in the frozen receipt order, 16 words per chunk
with only the last chunk shorter. The receipt itself is decoded and re-validated on the CPU from
the words alone (structure, groups, ranges, invRange2, digest, generation and
the view/projection product against the LEVELIVE VP), and the matched views of
both runs must agree exactly. No dump directories, no sample files, no D3D,
DXGI, Vulkan or engine APIs; Python 3.11 standard library only.

LEVELLIGHTBOOT is the single sanctioned exception, and only on the first
accepted view of a generation (play UINT32_MAX, sector -1, main, unsampled,
LEVELIVE VP [3,7,11,15] exactly 0,0,0,1, no DATA). It exists because the
startup view still has the identity projection and a pure-rotation full
transform, so no perspective lighting stream can be validated there. It is
accepted only when both logs carry it at their own first view; no other view
qualifies, regardless of device number.

The report states plain contract facts only. Identical input words prove that
the two runs logged the same lighting candidates; they do not prove rendered
shading, shadowing or submission parity.
"""
from __future__ import annotations

import argparse
import json
import math
import re
import struct
import sys
from pathlib import Path

TOOL = "level_lighting_inputs"
AUTHOR = "DeepSeek V4.1 Flash (T3 Code)"
CONTRACT = "N7 M1 lighting input contract v1"
PARITY_NOTE = ("Validates the logging contract and cross-run identity of the lighting "
               "input stream; it does not prove rendered shading, shadowing, submitted "
               "counts or final image parity.")

U32_MAX = 0xFFFFFFFF
MAX_LIGHTS = 1024
HEAD_WORDS = 58
LIGHT_WORDS = 16
CHUNK_WORDS = 16
MAX_WORDS = HEAD_WORDS + LIGHT_WORDS * MAX_LIGHTS
MAX_LINE = 4096
MAX_FRAMES = 16

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = (1 << 64) - 1

UNIT_TOL = 1e-4
INV_REL_TOL = 1e-5
VP_REL_TOL = 1e-5

PREFIX_RE = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[[0-9]+\] +")
U32_RE = re.compile(r"(?:0|[1-9][0-9]*)")
HEX16_RE = re.compile(r"[0-9a-f]{16}")
HEX8_RE = re.compile(r"[0-9a-f]{8}")
VIEW_TOKEN = "main", "pip"
MARKER_PREFIXES = ("LEVELIVE", "LEVELSKIN", "LEVELHANDS", "LEVELLIGHT")
GROUP_NAMES = ("shadowed", "point", "spot")
KIND_NAMES = {1: "point", 2: "spot", 3: "omni_face"}


class InputError(Exception):
    """Bad caller input (CLI arguments). Exit code 2."""


class ParseError(ValueError):
    """One malformed row token sequence."""


# --------------------------------------------------------------------------- helpers
def u32_to_f32(word: int) -> float:
    return struct.unpack("<f", struct.pack("<I", word & U32_MAX))[0]


def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def fnv1a64_words(words) -> int:
    state = FNV_OFFSET
    for word in words:
        for shift in (0, 8, 16, 24):
            state ^= (word >> shift) & 0xFF
            state = (state * FNV_PRIME) & MASK64
    return state


def _num(value, digits=9):
    if value is None:
        return None
    number = float(value)
    if not math.isfinite(number):
        return None
    return round(number, digits)


def _rng(values):
    if not values:
        return None
    return {"min": _num(min(values)), "max": _num(max(values))}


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


def _sector(token: str) -> int:
    if token == "-1":
        return -1
    return _u32(token, "sector")


class Report:
    def __init__(self):
        self.failures = []
        self.warnings = []

    def fail(self, code, detail, target=None):
        self.failures.append({"code": code, "target": target, "detail": detail})

    def warn(self, code, detail, target=None):
        self.warnings.append({"code": code, "target": target, "detail": detail})


# --------------------------------------------------------------------------- row parsers
def parse_view_row(tokens):
    if len(tokens) != 27:
        raise ParseError(f"view row has {len(tokens)} tokens, expected 27")
    row = {
        "dev": _u32(tokens[2], "dev"),
        "play": _u32(tokens[3], "play"),
        "view": _view_token(tokens[4], "view"),
        "sector": _sector(tokens[5]),
        "generation": _u32(tokens[6], "generation"),
        "width": _u32(tokens[7], "width"),
        "height": _u32(tokens[8], "height"),
        "draws": _u32(tokens[9], "draws"),
        "digest": _hex16(tokens[10], "view digest"),
        "vp": [_hex8(tokens[11 + i], f"VP word {i}") for i in range(16)],
    }
    return row


def parse_skin_row(tokens):
    if len(tokens) != 7:
        raise ParseError(f"skin row has {len(tokens)} tokens, expected 7")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "selected": _u32(tokens[3], "selected"),
        "history": _u32(tokens[4], "history"),
    }


def parse_hands_row(tokens):
    if len(tokens) != 23:
        raise ParseError(f"hands row has {len(tokens)} tokens, expected 23")
    if tokens[2] != "main":
        raise ParseError(f"hands row view {tokens[2]!r} is not main")
    return {"dev": _u32(tokens[1], "dev"), "view": "main"}


def parse_light_row(tokens):
    if len(tokens) != 7:
        raise ParseError(f"light row has {len(tokens)} tokens, expected 7")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "point": _u32(tokens[3], "point count"),
        "spot": _u32(tokens[4], "spot count"),
        "shadowed": _u32(tokens[5], "shadowed count"),
        "digest": _hex16(tokens[6], "light digest"),
    }


def parse_boot_row(tokens):
    if len(tokens) != 3:
        raise ParseError(f"boot row has {len(tokens)} tokens, expected 3")
    if tokens[2] != "main":
        raise ParseError(f"boot row view {tokens[2]!r} is not main")
    return {"dev": _u32(tokens[1], "dev"), "view": "main"}


def parse_data_row(tokens):
    if not 4 <= len(tokens) <= 4 + CHUNK_WORDS:
        raise ParseError(f"data row carries {len(tokens) - 4} words, expected 1..{CHUNK_WORDS}")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "offset": _u32(tokens[3], "word offset"),
        "words": [int(_hex8(token, f"data word {i}"), 16) for i, token in enumerate(tokens[4:])],
    }


# --------------------------------------------------------------------------- stream decode
def decode_stream(words):
    """Frozen receipt word layout -> scalar/light dict (no validation)."""
    count = words[1]
    index = HEAD_WORDS
    lights = []
    for _ in range(count):
        chunk = words[index:index + LIGHT_WORDS]
        index += LIGHT_WORDS
        lights.append({
            "position": [u32_to_f32(chunk[0]), u32_to_f32(chunk[1]), u32_to_f32(chunk[2])],
            "inv_range2": u32_to_f32(chunk[3]),
            "direction": [u32_to_f32(chunk[4]), u32_to_f32(chunk[5]), u32_to_f32(chunk[6])],
            "cos_half": u32_to_f32(chunk[7]),
            "color": [u32_to_f32(chunk[8]), u32_to_f32(chunk[9]), u32_to_f32(chunk[10])],
            "specular": u32_to_f32(chunk[11]),
            "kind": chunk[12],
            "shadow": chunk[13],
            "range": u32_to_f32(chunk[14]),
            "lod": u32_to_f32(chunk[15]),
        })
    return {
        "generation": words[0],
        "count": count,
        "view": [u32_to_f32(w) for w in words[2:18]],
        "projection": [u32_to_f32(w) for w in words[18:34]],
        "ambient": [u32_to_f32(w) for w in words[34:38]],
        "environment": [u32_to_f32(w) for w in words[38:42]],
        "sun_color": [u32_to_f32(w) for w in words[42:46]],
        "sun_direction": [u32_to_f32(w) for w in words[46:50]],
        "fog": [u32_to_f32(w) for w in words[50:54]],
        "rain": u32_to_f32(words[54]),
        "wetness": u32_to_f32(words[55]),
        "fog_density": u32_to_f32(words[56]),
        "sun_active": words[57],
        "lights": lights,
    }


def _unit_error(values):
    length = math.sqrt(sum(float(v) * float(v) for v in values))
    return abs(length - 1.0)


def validate_stream(stream):
    """Independent CPU re-implementation of the frozen active validate() rules.

    Returns a list of (code, detail) violations; empty means valid. The order
    mirrors level_lighting::validateImpl so a non-finite scalar stops the run
    before any ordered range comparison can see NaN.
    """
    errors = []

    def bad(code, detail=""):
        errors.append((code, detail))

    if stream["generation"] == 0:
        bad("active_generation_zero", "generation must be > 0 when active")
    if stream["count"] > MAX_LIGHTS:
        bad("light_count_exceeds_limit", f"count {stream['count']} > {MAX_LIGHTS}")
    for i, value in enumerate(stream["view"]):
        if not math.isfinite(value):
            bad("non_finite_matrix", f"view[{i}] is not finite")
    for i, value in enumerate(stream["projection"]):
        if not math.isfinite(value):
            bad("non_finite_matrix", f"projection[{i}] is not finite")
    for name in ("ambient", "environment", "sun_color", "sun_direction", "fog"):
        for i, value in enumerate(stream[name]):
            if not math.isfinite(value):
                bad("non_finite_env_scalar", f"{name}[{i}] is not finite")
    for name in ("rain", "wetness", "fog_density"):
        if not math.isfinite(stream[name]):
            bad("non_finite_weather_scalar", f"{name} is not finite")
    for ordinal, light in enumerate(stream["lights"]):
        for key in ("inv_range2", "cos_half", "specular", "range", "lod"):
            if not math.isfinite(light[key]):
                bad("non_finite_light_scalar", f"light {ordinal} {key} is not finite")
        for key in ("position", "direction", "color"):
            for i, value in enumerate(light[key]):
                if not math.isfinite(value):
                    bad("non_finite_light_scalar", f"light {ordinal} {key}[{i}] is not finite")
    if errors:
        return errors

    view = stream["view"]
    if not (view[3] == 0.0 and view[7] == 0.0 and view[11] == 0.0 and view[15] == 1.0):
        bad("view_not_affine", "view tail [3,7,11,15] is not 0,0,0,1")
    else:
        for i in range(3):
            err = _unit_error(view[4 * i:4 * i + 3])
            if err > UNIT_TOL:
                bad("view_axes_not_orthonormal", f"view row {i} length error {err:.3g}")
        for i in range(3):
            for j in range(i + 1, 3):
                dot = sum(view[4 * i + k] * view[4 * j + k] for k in range(3))
                if abs(dot) > UNIT_TOL:
                    bad("view_axes_not_orthonormal", f"view rows {i},{j} dot {dot:.3g}")

    proj = stream["projection"]
    if abs(proj[11] - 1.0) > UNIT_TOL:
        bad("projection_not_perspective", f"projection[11] = {proj[11]!r} is not 1")
    if proj[15] != 0.0:
        bad("projection_not_perspective", "projection[15] is not zero")
    if not proj[0] > 0.0:
        bad("projection_not_perspective", "projection[0] is not positive")
    if not proj[5] > 0.0:
        bad("projection_not_perspective", "projection[5] is not positive")
    if not proj[14] < 0.0:
        bad("projection_not_perspective", "projection[14] is not negative")

    if stream["sun_active"] > 1:
        bad("illegal_sun_active", f"sunActive {stream['sun_active']} is not 0 or 1")
    elif stream["sun_active"] == 1:
        err = _unit_error(stream["sun_direction"])
        if err > UNIT_TOL:
            bad("sun_direction_not_unit", f"sun direction length error {err:.3g}")

    previous_group = None
    previous_range = None
    for ordinal, light in enumerate(stream["lights"]):
        kind = light["kind"]
        tag = f"light {ordinal}"
        if kind not in KIND_NAMES:
            bad("illegal_light_kind", f"{tag} kind {kind}")
            continue
        if light["shadow"] > 1:
            bad("illegal_light_shadow", f"{tag} shadow {light['shadow']}")
        if not (light["color"][0] >= 0.0 and light["color"][1] >= 0.0 and light["color"][2] >= 0.0):
            bad("negative_light_rgb", f"{tag} colour {light['color']}")
        if not light["specular"] >= 0.0:
            bad("negative_light_specular", f"{tag} specular {light['specular']!r}")
        if not light["range"] > 0.0:
            bad("non_positive_light_range", f"{tag} range {light['range']!r}")
        if not light["inv_range2"] > 0.0:
            bad("non_positive_inv_range2", f"{tag} invRange2 {light['inv_range2']!r}")
        scaled = f32(0.95 * f32(light["range"]))
        expected = f32(1.0 / f32(scaled * scaled))
        if not math.isfinite(expected) or abs(light["inv_range2"] - expected) > INV_REL_TOL * expected:
            bad("inv_range2_formula_mismatch",
                f"{tag} invRange2 {light['inv_range2']!r} != {expected!r}")
        if not (0.0 <= light["lod"] <= 1.0):
            bad("light_lod_out_of_range", f"{tag} lod {light['lod']!r}")
        if kind == 1:
            if light["shadow"] != 0:
                bad("point_light_shadowed", f"{tag} point light is shadowed")
            if light["lod"] != 1.0:
                bad("point_lod_not_one", f"{tag} point lod {light['lod']!r}")
            if not all(v == 0.0 for v in light["direction"]):
                bad("point_direction_nonzero", f"{tag} point direction {light['direction']}")
            if light["cos_half"] != 0.0:
                bad("point_cos_half_nonzero", f"{tag} point cosHalf {light['cos_half']!r}")
        else:
            if kind == 3 and light["shadow"] != 1:
                bad("omni_face_unshadowed", f"{tag} OmniFace is not shadowed")
            err = _unit_error(light["direction"])
            if err > UNIT_TOL:
                bad("light_direction_not_unit", f"{tag} direction length error {err:.3g}")
            if not (-1.0 <= light["cos_half"] <= 1.0):
                bad("cos_half_out_of_range", f"{tag} cosHalf {light['cos_half']!r}")
        group = 0 if light["shadow"] == 1 else (1 if kind == 1 else 2)
        if previous_group is not None:
            if group < previous_group:
                bad("light_groups_out_of_order",
                    f"{tag} group {GROUP_NAMES[group]} follows {GROUP_NAMES[previous_group]}")
            elif group == previous_group and light["range"] > previous_range:
                bad("light_range_increases_in_group",
                    f"{tag} range {light['range']!r} > {previous_range!r} in group "
                    f"{GROUP_NAMES[group]}")
        previous_group = group
        previous_range = light["range"]
    return errors


def check_view_projection(view_words, projection_words, vp_words):
    """Row-vector VP == view * projection (Fmatrix::mul(mProject, mView)).

    Computed in double from the logged float32 inputs against the float32 VP.
    The per-element tolerance 1e-5 * (sum|terms| + |S|) is at least sixteen
    times the worst-case scalar float32 accumulation error (~6e-7 relative),
    so it stays a float32 rounding bound and still rejects a transposed,
    reordered or wrong-camera product.
    """
    view = [u32_to_f32(w) for w in view_words]
    projection = [u32_to_f32(w) for w in projection_words]
    vp = [u32_to_f32(w) for w in vp_words]
    worst_error = 0.0
    worst_ratio = 0.0
    bad = []
    for i in range(4):
        for j in range(4):
            total = 0.0
            magnitude = 0.0
            for k in range(4):
                term = view[4 * i + k] * projection[4 * k + j]
                total += term
                magnitude += abs(term)
            got = vp[4 * i + j]
            error = abs(got - total)
            allowed = VP_REL_TOL * (magnitude + abs(total))
            worst_error = max(worst_error, error)
            if allowed > 0.0:
                worst_ratio = max(worst_ratio, error / allowed)
            elif error > 0.0:
                worst_ratio = math.inf
            if not error <= allowed:
                bad.append((i, j, error, allowed, total, got))
    return worst_error, worst_ratio, bad


# --------------------------------------------------------------------------- log scan
class Block:
    """One accepted view row and the lighting rows that follow it."""

    def __init__(self, row, index):
        self.row = row
        self.index = index
        self.key = (row["dev"], row["view"])
        self.skin_seen = False
        self.hands_seen = False
        self.light_seen = False
        self.light_ok = False
        self.summary = None
        self.boot = None
        self.words = []
        self.chunks = 0
        self.last_chunk_len = None
        self.data_open = False
        self.data_closed = False
        self.overflow = False
        self.count_flagged = False

    def target(self, side):
        row = self.row
        return f"{side}:dev {row['dev']} {row['view']} (play {row['play']})"


def _target(side, block):
    return block.target(side)


def scan_log(path, side, frames, rep):
    """Parse one log. Returns the scan dict; every problem goes to `rep`."""
    out = {
        "side": side,
        "path": str(path),
        "exists": False,
        "views": [],
        "summaries": {},          # (dev, view) -> summary/boot record
        "words": {},              # (dev, view) -> receipt words of a sampled view
        "samples": [],
        "boot": None,
        "active_keys": [],         # (play, view) with play != UINT32_MAX
        "main_plays": [],
        "edge_views": 0,
    }
    try:
        handle = open(path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", side)
        return out
    out["exists"] = True
    block = None
    seen_views = set()
    previous_dev = None
    pending_pip = None
    try:
        with handle:
            for lineno, raw in enumerate(handle, 1):
                line = raw.rstrip("\r\n")
                match = PREFIX_RE.match(line)
                body = line[match.end():] if match else line
                if not body.startswith(MARKER_PREFIXES):
                    continue
                if len(body) > MAX_LINE:
                    rep.fail("line_oversize", f"line {lineno}: {len(body)} characters", side)
                    continue
                tokens = body.split()
                marker = tokens[0]
                where = f"{side}:line {lineno}"

                if marker == "LEVELIVE":
                    if len(tokens) < 2:
                        rep.fail("line_malformed", f"{where}: bare LEVELIVE", where)
                        continue
                    sub = tokens[1]
                    if sub == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    if sub == "present":
                        continue
                    if sub != "view":
                        rep.fail("line_malformed", f"{where}: unknown LEVELIVE {sub!r}", where)
                        continue
                    try:
                        row = parse_view_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue
                    row["line"] = lineno
                    if block is not None:
                        _finalize(block, side, frames, rep, out)
                    seen_key = (row["dev"], row["view"])
                    if seen_key in seen_views:
                        rep.fail("view_duplicate",
                                 f"{where}: dev {row['dev']} {row['view']} already logged",
                                 where)
                        block = None
                        continue
                    seen_views.add(seen_key)
                    if previous_dev is not None and row["dev"] < previous_dev:
                        rep.fail("view_order",
                                 f"{where}: dev {row['dev']} after dev {previous_dev}", where)
                    previous_dev = row["dev"]
                    if row["view"] == "pip":
                        if pending_pip is not None:
                            rep.fail("view_order", f"{where}: two pip views without a main", where)
                        pending_pip = (row["dev"], row["play"])
                    else:
                        if pending_pip is not None and pending_pip != (row["dev"], row["play"]):
                            rep.fail("view_order",
                                     f"{where}: main {(row['dev'], row['play'])} does not match "
                                     f"pending pip {pending_pip}", where)
                        pending_pip = None
                        if row["play"] != U32_MAX:
                            if out["main_plays"] and row["play"] <= out["main_plays"][-1]:
                                rep.fail("view_order",
                                         f"{where}: main play {row['play']} is not increasing",
                                         where)
                            out["main_plays"].append(row["play"])
                    if row["play"] == U32_MAX:
                        out["edge_views"] += 1
                    else:
                        out["active_keys"].append((row["play"], row["view"]))
                    out["views"].append(row)
                    block = Block(row, len(out["views"]) - 1)
                    continue

                if marker in ("LEVELSKINISSUE", "LEVELHANDSISSUE"):
                    # Success rows are the legacy R4 issue stream (owned by the
                    # level_live gate) and carry no lighting information; only a
                    # failed control capture is an error here.
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                    continue

                if marker == "LEVELSKIN":
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    try:
                        row = parse_skin_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue
                    if block is None or (row["dev"], row["view"]) != block.key:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELSKIN does not belong to the current view", where)
                        continue
                    if block.skin_seen:
                        rep.fail("row_duplicate", f"{where}: second LEVELSKIN for this view", where)
                        continue
                    if block.light_seen or block.boot is not None or block.data_open:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELSKIN after the lighting rows", where)
                        continue
                    block.skin_seen = True
                    continue

                if marker == "LEVELHANDS":
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    try:
                        row = parse_hands_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue
                    if block is None or row["dev"] != block.key[0] or block.key[1] != "main":
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELHANDS does not belong to the current main view",
                                 where)
                        continue
                    if block.hands_seen:
                        rep.fail("row_duplicate", f"{where}: second LEVELHANDS for this view", where)
                        continue
                    if block.light_seen or block.boot is not None or block.data_open:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELHANDS after the lighting rows", where)
                        continue
                    block.hands_seen = True
                    continue

                if marker == "LEVELLIGHTBOOT":
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    if block is None:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELLIGHTBOOT without a current view", where)
                        continue
                    try:
                        row = parse_boot_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue
                    if block.light_seen or block.boot is not None:
                        rep.fail("light_duplicate",
                                 f"{where}: second lighting summary for this view", _target(side, block))
                        continue
                    if block.data_open:
                        rep.fail("row_out_of_order", f"{where}: boot row after data", where)
                        continue
                    if row["dev"] != block.key[0]:
                        rep.fail("summary_key_mismatch",
                                 f"{where}: boot dev {row['dev']} != current dev {block.key[0]}",
                                 _target(side, block))
                        continue
                    block.boot = {"dev": row["dev"], "line": lineno}
                    _check_boot_placement(block, side, frames, rep)
                    continue

                if marker == "LEVELLIGHT":
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    if block is None:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELLIGHT without a current view", where)
                        continue
                    try:
                        row = parse_light_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        block.light_seen = True
                        block.light_ok = False
                        continue
                    if block.boot is not None:
                        rep.fail("boot_and_light",
                                 f"{where}: LEVELLIGHT on a LEVELLIGHTBOOT view", _target(side, block))
                        continue
                    if block.light_seen:
                        rep.fail("light_duplicate",
                                 f"{where}: second LEVELLIGHT for this view", _target(side, block))
                        continue
                    if (row["dev"], row["view"]) != block.key:
                        rep.fail("summary_key_mismatch",
                                 f"{where}: summary key {(row['dev'], row['view'])} != current "
                                 f"{block.key}", _target(side, block))
                        continue
                    block.light_seen = True
                    block.light_ok = True
                    block.summary = row
                    continue

                if marker == "LEVELLIGHTDATA":
                    if len(tokens) >= 2 and tokens[1] == "error":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                        continue
                    if block is None:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELLIGHTDATA without a current view", where)
                        continue
                    try:
                        row = parse_data_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue
                    if block.boot is not None:
                        rep.fail("data_for_boot",
                                 f"{where}: boot view carries LEVELLIGHTDATA", _target(side, block))
                        continue
                    if not block.light_seen or not block.light_ok:
                        rep.fail("data_before_summary",
                                 f"{where}: LEVELLIGHTDATA before a valid LEVELLIGHT", _target(side, block))
                        block.data_closed = True
                        continue
                    if block.data_closed:
                        rep.fail("data_out_of_order",
                                 f"{where}: LEVELLIGHTDATA after the chunks were closed",
                                 _target(side, block))
                        continue
                    if (row["dev"], row["view"]) != block.key:
                        rep.fail("data_key_mismatch",
                                 f"{where}: chunk key {(row['dev'], row['view'])} != current "
                                 f"{block.key}", _target(side, block))
                        continue
                    if block.last_chunk_len is not None and block.last_chunk_len < CHUNK_WORDS:
                        rep.fail("data_short_not_last",
                                 f"{where}: chunk after a short chunk", _target(side, block))
                        block.data_closed = True
                        continue
                    if row["offset"] != len(block.words):
                        rep.fail("data_offset",
                                 f"{where}: offset {row['offset']} != expected {len(block.words)}",
                                 _target(side, block))
                        block.data_closed = True
                        continue
                    if len(block.words) + len(row["words"]) > MAX_WORDS:
                        rep.fail("data_oversize",
                                 f"{where}: more than {MAX_WORDS} receipt words (count limit "
                                 f"{MAX_LIGHTS})", _target(side, block))
                        block.overflow = True
                        block.data_closed = True
                        continue
                    block.words.extend(row["words"])
                    block.chunks += 1
                    block.last_chunk_len = len(row["words"])
                    block.data_open = True
                    if (len(block.words) >= 2 and block.words[1] > MAX_LIGHTS
                            and not block.count_flagged):
                        rep.fail("light_count_exceeds_limit",
                                 f"{where}: receipt count {block.words[1]} > {MAX_LIGHTS}",
                                 _target(side, block))
                        block.count_flagged = True
                        block.overflow = True
                        block.data_closed = True
                    continue
            if block is not None:
                _finalize(block, side, frames, rep, out)
            if pending_pip is not None:
                rep.fail("view_order",
                         f"{side}: pip view {pending_pip} has no following main view", side)
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", side)
    return out


def _check_boot_placement(block, side, frames, rep):
    row = block.row
    target = _target(side, block)
    if block.index != 0:
        rep.fail("boot_not_first",
                 f"LEVELLIGHTBOOT on view {block.index}, only the first accepted view qualifies",
                 target)
    if row["play"] != U32_MAX:
        rep.fail("boot_play", f"LEVELLIGHTBOOT on play {row['play']}, expected UINT32_MAX", target)
    if row["play"] in frames:
        rep.fail("boot_sampled", "LEVELLIGHTBOOT on a sampled play", target)
    if row["sector"] != -1:
        rep.fail("boot_sector", f"LEVELLIGHTBOOT sector {row['sector']}, expected -1", target)
    if row["view"] != "main":
        rep.fail("boot_view", "LEVELLIGHTBOOT is main only", target)
    vp = [u32_to_f32(int(word, 16)) for word in row["vp"]]
    tail = (vp[3], vp[7], vp[11], vp[15])
    if not (tail[0] == 0.0 and tail[1] == 0.0 and tail[2] == 0.0 and tail[3] == 1.0):
        rep.fail("boot_vp_tail",
                 f"startup VP tail {tail} is not exactly 0,0,0,1", target)


def _finalize(block, side, frames, rep, out):
    row = block.row
    target = _target(side, block)
    sampled = row["play"] in frames
    if block.boot is not None:
        if out["boot"] is not None:
            rep.fail("boot_duplicate", "second LEVELLIGHTBOOT in one log", target)
        else:
            out["boot"] = dict(block.boot, play=row["play"], view=row["view"],
                               sector=row["sector"], generation=row["generation"])
        out["summaries"][block.key] = {"boot": True, "dev": block.boot["dev"],
                                       "play": row["play"], "view": row["view"]}
        return
    if not block.light_seen:
        rep.fail("light_missing", "no LEVELLIGHT row after the accepted view", target)
        return
    if not block.light_ok:
        return
    summary = block.summary
    out["summaries"][block.key] = {
        "boot": False,
        "dev": summary["dev"],
        "play": row["play"],
        "view": summary["view"],
        "point": summary["point"],
        "spot": summary["spot"],
        "shadowed": summary["shadowed"],
        "digest": summary["digest"],
    }
    if block.overflow:
        return
    if not sampled:
        if block.words:
            rep.fail("data_unexpected",
                     f"{block.chunks} LEVELLIGHTDATA chunk(s) on an unsampled play", target)
        return
    if not block.words:
        rep.fail("data_missing", "sampled view has no LEVELLIGHTDATA chunk", target)
        return
    total = len(block.words)
    count = block.words[1]
    if count > MAX_LIGHTS:
        rep.fail("light_count_exceeds_limit", f"count {count} > {MAX_LIGHTS}", target)
        return
    expected = HEAD_WORDS + LIGHT_WORDS * count
    if total != expected:
        rep.fail("data_total_mismatch",
                 f"{total} receipt words for count {count}, expected {expected}", target)
        return
    out["words"][block.key] = list(block.words)
    _evaluate(block, side, rep, out)


def _evaluate(block, side, rep, out):
    row = block.row
    summary = block.summary
    target = _target(side, block)
    words = block.words
    stream = decode_stream(words)
    failures_before = len(rep.failures)

    computed_digest = fnv1a64_words(words)
    if f"{computed_digest:016x}" != summary["digest"]:
        rep.fail("digest_mismatch",
                 f"recomputed {computed_digest:016x} != row {summary['digest']}", target)

    groups = {"shadowed": 0, "point": 0, "spot": 0}
    for light in stream["lights"]:
        group = 0 if light["shadow"] == 1 else (1 if light["kind"] == 1 else 2)
        groups[GROUP_NAMES[group]] += 1
    for name in GROUP_NAMES:
        if summary[name] != groups[name]:
            rep.fail("group_count_mismatch",
                     f"{name} {summary[name]} != decoded {groups[name]}", target)
    if summary["point"] + summary["spot"] + summary["shadowed"] != stream["count"]:
        rep.fail("group_count_mismatch",
                 f"summary groups {summary['point']}+{summary['spot']}+{summary['shadowed']} "
                 f"!= receipt count {stream['count']}", target)

    if stream["generation"] != row["generation"]:
        rep.fail("generation_mismatch",
                 f"stream generation {stream['generation']} != view generation "
                 f"{row['generation']}", target)

    violations = validate_stream(stream)
    for code, detail in violations[:8]:
        rep.fail("stream_invalid", f"{code}: {detail}" if detail else code, target)
    if len(violations) > 8:
        rep.fail("stream_invalid",
                 f"{len(violations) - 8} further violations suppressed", target)

    vp_words = [int(word, 16) for word in row["vp"]]
    worst_error, worst_ratio, bad = check_view_projection(
        words[2:18], words[18:34], vp_words)
    if bad:
        first = bad[0]
        rep.fail("view_projection_mismatch",
                 f"view*projection[{first[0]}][{first[1]}] {first[4]!r} != VP {first[5]!r} "
                 f"(error {first[2]:.3g} > {first[3]:.3g}; {len(bad)} elements)", target)

    inv_worst = 0.0
    for light in stream["lights"]:
        scaled = f32(0.95 * f32(light["range"]))
        expected = f32(1.0 / f32(scaled * scaled))
        if expected > 0.0:
            inv_worst = max(inv_worst, abs(light["inv_range2"] - expected) / expected)

    ranges = {name: [] for name in GROUP_NAMES}
    for light in stream["lights"]:
        group = 0 if light["shadow"] == 1 else (1 if light["kind"] == 1 else 2)
        ranges[GROUP_NAMES[group]].append(light["range"])

    out["samples"].append({
        "play": row["play"],
        "view": row["view"],
        "device_frame": row["dev"],
        "generation": stream["generation"],
        "lights": stream["count"],
        "groups": groups,
        "summary": {"point": summary["point"], "spot": summary["spot"],
                    "shadowed": summary["shadowed"], "digest": summary["digest"]},
        "sun_active": stream["sun_active"],
        "weather": {"rain": _num(stream["rain"]),
                    "wetness": _num(stream["wetness"]),
                    "fog_density": _num(stream["fog_density"])},
        "environment": {
            "ambient": [_num(v) for v in stream["ambient"]],
            "environment": [_num(v) for v in stream["environment"]],
            "sun_color": [_num(v) for v in stream["sun_color"]],
            "sun_direction": [_num(v) for v in stream["sun_direction"]],
            "fog": [_num(v) for v in stream["fog"]],
            "sun_direction_length_error": _num(_unit_error(stream["sun_direction"]), 9),
        },
        "key_ranges": {
            "all": _rng([light["range"] for light in stream["lights"]]),
            **{name: _rng(values) for name, values in ranges.items()},
        },
        "words": len(words),
        "chunks": block.chunks,
        "digest": f"{computed_digest:016x}",
        "vp_max_abs_error": _num(worst_error, 12),
        "vp_max_scaled_error": (None if not math.isfinite(worst_ratio)
                                else _num(worst_ratio, 6)),
        "inv_range2_max_rel_error": _num(inv_worst, 12),
        "ok": len(rep.failures) == failures_before,
    })


# --------------------------------------------------------------------------- analysis
def _summary_tuple(record):
    return (record["point"], record["spot"], record["shadowed"], record["digest"])


def analyze(native_path, control_path, frames, last):
    rep = Report()
    native = scan_log(native_path, "native", frames, rep)
    control = scan_log(control_path, "control", frames, rep)

    for scan in (native, control):
        if not scan["exists"]:
            continue
        if last is not None:
            expected = list(range(last + 1))
            if scan["main_plays"] != expected:
                got = scan["main_plays"]
                detail = (f"{len(got)} main plays from {got[0] if got else '-'} to "
                          f"{got[-1] if got else '-'}; expected exactly 0..{last}")
                rep.fail("main_play_gap", detail, scan["side"])
        generations = {view["generation"] for view in scan["views"]}
        if len(generations) > 1:
            rep.fail("generation_not_single", f"generations {sorted(generations)}",
                     scan["side"])

    pair = {"active_views": 0, "summaries_matched": 0, "word_sets_compared": 0,
            "word_sets_matched": 0, "mismatches": []}
    native_keys = [(view["play"], view["view"]) for view in native["views"]
                   if view["play"] != U32_MAX]
    control_keys = [(view["play"], view["view"]) for view in control["views"]
                    if view["play"] != U32_MAX]
    pair["active_views"] = len(native_keys)
    if native_keys != control_keys:
        limit = min(len(native_keys), len(control_keys))
        first = next((i for i in range(limit) if native_keys[i] != control_keys[i]), limit)
        pair["mismatches"].append({"kind": "view_sequence", "index": first,
                                   "native": native_keys[first:first + 3],
                                   "control": control_keys[first:first + 3]})
        rep.fail("pair_view_sequence",
                 f"active view sequences differ at index {first}: native "
                 f"{native_keys[first:first + 3]} vs control {control_keys[first:first + 3]}",
                 "pair")

    native_by_play = {(view["play"], view["view"]): view for view in native["views"]}
    control_by_play = {(view["play"], view["view"]): view for view in control["views"]}
    native_sum = {key: value for key, value in native["summaries"].items()}
    control_sum = {key: value for key, value in control["summaries"].items()}
    for key in native_keys:
        view = native_by_play.get(key)
        other_view = control_by_play.get(key)
        if view is None or other_view is None:
            continue
        mine = native_sum.get((view["dev"], view["view"]))
        theirs = control_sum.get((other_view["dev"], other_view["view"]))
        if mine is None or theirs is None:
            continue
        if mine.get("boot") or theirs.get("boot"):
            continue
        if _summary_tuple(mine) == _summary_tuple(theirs):
            pair["summaries_matched"] += 1
        else:
            pair["mismatches"].append({"kind": "summary", "play": key[0], "view": key[1],
                                       "native": _summary_tuple(mine),
                                       "control": _summary_tuple(theirs)})
            rep.fail("pair_summary_mismatch",
                     f"play {key[0]} {key[1]}: native {_summary_tuple(mine)} vs control "
                     f"{_summary_tuple(theirs)}", "pair")

    control_samples = {(sample["play"], sample["view"]): sample
                       for sample in control["samples"]}

    matched_word_keys = set()
    for key in native_keys:
        view = native_by_play.get(key)
        other_view = control_by_play.get(key)
        if view is None or other_view is None or view["play"] not in frames:
            continue
        left = native["words"].get((view["dev"], view["view"]))
        right = control["words"].get((other_view["dev"], other_view["view"]))
        if left is None or right is None:
            continue
        pair["word_sets_compared"] += 1
        if left == right:
            pair["word_sets_matched"] += 1
            matched_word_keys.add(key)
        else:
            index = next((i for i in range(min(len(left), len(right)))
                          if left[i] != right[i]), min(len(left), len(right)))
            pair["mismatches"].append({"kind": "words", "play": key[0], "view": key[1],
                                       "index": index,
                                       "native": f"{left[index]:08x}" if index < len(left) else None,
                                       "control": f"{right[index]:08x}" if index < len(right) else None})
            rep.fail("pair_words_mismatch",
                     f"play {key[0]} {key[1]}: sampled receipt differs at word {index}", "pair")

    native_boot = native["boot"]
    control_boot = control["boot"]
    if (native_boot is None) != (control_boot is None):
        rep.fail("boot_agreement",
                 f"native boot {native_boot} vs control boot {control_boot}", "pair")

    sampled = native["samples"]
    with_lights = [sample for sample in sampled if sample["lights"] > 0]
    with_sun = [sample for sample in sampled if sample["sun_active"] == 1]
    if not sampled:
        rep.fail("no_samples", "no sampled view was decoded", "native")
    else:
        if not with_lights:
            rep.fail("no_local_lights", "no sampled view carries a local light", "native")
        if not with_sun:
            rep.fail("no_active_sun", "no sampled view has an active sun", "native")

    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "mode": "pair_contract_validation",
        "parity_claimed": False,
        "note": PARITY_NOTE,
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"native_log": str(native_path), "control_log": str(control_path),
                   "frames": list(frames), "last": last,
                   "sampled_plays": len(frames), "fnv_checked": True},
        "requirements": {"sampled_views": len(sampled),
                         "views_with_lights": len(with_lights),
                         "views_with_active_sun": len(with_sun),
                         "lights_total": sum(sample["lights"] for sample in sampled)},
        "boot": {"native": native_boot, "control": control_boot,
                 "agreement": native_boot is not None and control_boot is not None},
        "pair": pair,
        "streams": {scan["side"]: _stream_summary(scan) for scan in (native, control)},
        "samples": [{**sample,
                     "pair_summary": _summary_matches(sample, control_samples),
                     "pair_words": (sample["play"], sample["view"]) in matched_word_keys}
                    for sample in sampled],
        "failures": rep.failures,
        "warnings": rep.warnings,
    }


def _summary_matches(sample, control_samples):
    other = control_samples.get((sample["play"], sample["view"]))
    if other is None:
        return None
    return other["summary"] == sample["summary"]


def _stream_summary(scan):
    return {
        "views": len(scan["views"]),
        "active_views": len(scan["active_keys"]),
        "edge_views": scan["edge_views"],
        "main_plays": {"count": len(scan["main_plays"]),
                       "first": scan["main_plays"][0] if scan["main_plays"] else None,
                       "last": scan["main_plays"][-1] if scan["main_plays"] else None},
        "summaries": sum(1 for record in scan["summaries"].values()
                         if not record.get("boot")),
        "boot": scan["boot"],
        "samples": len(scan["samples"]),
        "lights_total": sum(sample["lights"] for sample in scan["samples"]),
        "max_lights": max((sample["lights"] for sample in scan["samples"]), default=None),
        "distinct_digests": len({sample["digest"] for sample in scan["samples"]}),
    }


# --------------------------------------------------------------------------- CLI
def _parse_frames(text):
    out = []
    for part in text.split(","):
        part = part.strip()
        if not part or not part.isdigit():
            raise InputError(f"--frames must be comma-separated non-negative integers, "
                             f"got {part!r}")
        value = int(part)
        if value >= U32_MAX:
            raise InputError("--frames values must stay below UINT32_MAX (the edge marker)")
        out.append(value)
    if not out:
        raise InputError("--frames must not be empty")
    if len(out) > MAX_FRAMES:
        raise InputError(f"--frames accepts at most {MAX_FRAMES} plays")
    if len(set(out)) != len(out):
        raise InputError("--frames must not repeat a play")
    return out


def _parse_last(text):
    if not text.isdigit():
        raise InputError(f"--last must be a non-negative integer, got {text!r}")
    value = int(text)
    if value >= U32_MAX:
        raise InputError("--last must stay below UINT32_MAX")
    return value


def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Independent CPU validation of the N7 M1 lighting input rows in two "
                    "decorated level-live engine logs.")
    ap.add_argument("--log", required=True, help="native log with LEVELLIGHT rows")
    ap.add_argument("--other-log", required=True,
                    help="opaque R4 control log of the same run")
    ap.add_argument("--frames", required=True,
                    help="comma-separated sampled plays, e.g. 80,250,251,800,1775")
    ap.add_argument("--last", help="require the main plays to be exactly 0..last")
    ap.add_argument("--output", help="write the JSON report here instead of stdout")
    args = ap.parse_args(argv)
    try:
        frames = _parse_frames(args.frames)
        last = _parse_last(args.last) if args.last is not None else None
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    report = analyze(args.log, args.other_log, frames, last)
    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if args.output:
        try:
            Path(args.output).write_text(text, encoding="utf-8")
        except OSError as error:
            print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
            return 1
    else:
        sys.stdout.write(text)
    print(f"status: {report['status']} ({len(report['failures'])} failures, "
          f"{len(report['warnings'])} warnings, {len(report['samples'])} sampled views)",
          file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())