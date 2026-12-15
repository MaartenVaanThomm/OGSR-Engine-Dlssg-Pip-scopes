#!/usr/bin/env python3
"""Offline validator for the N7 M4 priority-one static forward stream rows.

Author: DeepSeek V4.1 Flash (T3 Code); recovered and fixed by Muse Spark
(Muse Code, T3 Code), preserving the DeepSeek credit above.

Reads one decorated engine log together with the two frozen pins documents
(`2026-12-15-n7-forward-stream.json` and `2026-12-15-n7-water-inputs.json`) and
validates, in pins order, the sampled-view forward and water rows of the
`level_live_bridge` grammar:

  LEVELFORWARD <dev> <play> <main|pip> <draws> <heightFog 0|1> <9 hex8 words>
  LEVELFORWARDDRAW <dev> <play> <main|pip> <14 decimal fields>
  LEVELWATER <dev> <play> <main|pip> <underground 0|1> <waterDraws>
  LEVELWATERDRAW <dev> <play> <main|pip> <ordinal> <hash6> <hash7> <hash8> <hash9>
  LEVELWATERSKY <dev> <play> <main|pip> <skyRotation hex8>

The ten LEVELFORWARD settings tokens are the height-fog flag followed by the
nine binary32 words in ambient RGB, hemi RGB, sun-direction XYZ order. The
fourteen draw fields follow `pins.fields` exactly: thirteen unsigned decimal
uint32 values (ordinal kind visual material vb ib stride baseVertex
vertexCount firstIndex indexCount image uvOffset) and the signed decimal
int32 lod, the same layout the engine packs as little-endian 13 uint32 plus
int32 into each 56-byte forward receipt row.

Every draw row is re-hashed on the CPU. `allRowsSHA256` covers all rows in log
order, `vertexRowsSHA256` the kind-1 rows only and `waterRowsSHA256` the kind-2
rows only, each subset keeping the original row ordinal exactly as the pinned
record states. Draw ordinals must be dense from zero, kinds are restricted to
1 (Vertex) and 2 (Water), and the kind-2 ordinals of every view must equal the
pinned water ordinal list of the matching `water-pins` view.

Each sampled view then writes `<dump>/f<play>/<view>.forward`. The default
mode requires that file to reproduce every logged row of the view byte for
byte. With `--vertex-only` the expected file is the kind-1 subset with the
original ordinals, which is exactly what the engine's posted-draw receipt
writes, and the LEVELWATERSKY row is not expected. An empty expectation still
requires the file to exist and be empty. Files are compared by content, never
by timestamp, and nothing here proves rendered pixels, GPU submission order or
image content. Every sampled view must appear as exactly one contiguous block
in pins order (a split or interleaved key is rejected), an unknown LEVEL
marker prefix is a graceful row failure, and a LEVELFORWARDDRAW row carries
exactly marker dev play view plus the 14 pinned fields (18 tokens, no
trailing extras).

Inputs are treated as untrusted: pins documents are schema-checked and
cross-checked for aligned view keys and draw counts before the log is read,
the log line length and relevant-row count are bounded, and the report path is
refused when it aliases one of the three input files. No D3D, DXGI, Vulkan,
engine API or third-party module is touched; Python 3.11 standard library only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import struct
import sys
from pathlib import Path

TOOL = "level_lighting_forward"
AUTHOR = "DeepSeek V4.1 Flash (T3 Code)"
CONTRACT = "N7 M4 priority-one static forward and water input contract v1"
NOTE = ("Byte-level validation of the logged forward/water rows, their pinned "
        "SHA-256 subsets and the per-view forward dump files; it does not prove "
        "rendered pixels, GPU submission order or image content.")

U32_MAX = 0xFFFFFFFF
I32_MIN = -0x80000000
I32_MAX = 0x7FFFFFFF
MAX_DRAWS = 4096          # level_forward::kMaxDraws
MAX_VIEWS = 16            # level_live::kMaxSampleFrames
MAX_LINE = 4096
MAX_JSON_BYTES = 4 * 1024 * 1024
MAX_ROWS = MAX_VIEWS * (MAX_DRAWS + 5)
ROW_BYTES = 14 * 4
SETTINGS_WORDS = 10

EMPTY_SHA256 = hashlib.sha256(b"").hexdigest()

FIELDS = (
    "ordinal", "kind", "visual", "material", "vb", "ib", "stride", "baseVertex",
    "vertexCount", "firstIndex", "indexCount", "image", "uvOffset", "lod",
)
MARKERS = ("LEVELFORWARD", "LEVELFORWARDDRAW", "LEVELWATER", "LEVELWATERDRAW",
           "LEVELWATERSKY")
MARKER_SET = frozenset(MARKERS)
VIEWS = ("main", "pip")
SLOT_KEYS = ("6", "7", "8", "9")
KIND_NAMES = {1: "vertex", 2: "water"}

PREFIX_RE = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[[0-9]+\] +")
U32_RE = re.compile(r"(?:0|[1-9][0-9]*)")
I32_RE = re.compile(r"-?(?:0|[1-9][0-9]*)")
HEX8_RE = re.compile(r"[0-9a-f]{8}")
HEX16_RE = re.compile(r"[0-9a-f]{16}")
SHA256_RE = re.compile(r"[0-9a-f]{64}")
HEX64_ANY_RE = re.compile(r"[0-9A-Fa-f]{64}")


class InputError(Exception):
    """Bad caller input, unusable pins or an I/O failure. Exit code 2."""


class ParseError(ValueError):
    """One malformed log row token sequence."""


# --------------------------------------------------------------------------- helpers
def _reject_constant(name):
    raise ValueError(f"non-finite JSON constant {name!r}")


def _load_json(path, what):
    try:
        raw = Path(path).read_bytes()
    except OSError as error:
        raise InputError(f"{what} {path} is unreadable: {error}") from error
    if len(raw) > MAX_JSON_BYTES:
        raise InputError(f"{what} {path} exceeds {MAX_JSON_BYTES} bytes")
    try:
        doc = json.loads(raw.decode("utf-8-sig"), parse_constant=_reject_constant)
    except (UnicodeDecodeError, ValueError) as error:
        raise InputError(f"{what} {path} is not valid JSON: {error}") from error
    if not isinstance(doc, dict):
        raise InputError(f"{what} {path} is not a JSON object")
    return doc


def _require(doc, key, what):
    if key not in doc:
        raise InputError(f"{what} is missing key {key!r}")
    return doc[key]


def _int(value, what, low=0, high=U32_MAX):
    if isinstance(value, bool) or not isinstance(value, int):
        raise InputError(f"{what} {value!r} is not an integer")
    if value < low or value > high:
        raise InputError(f"{what} {value} is outside {low}..{high}")
    return value


def _text(value, what):
    if not isinstance(value, str) or not value:
        raise InputError(f"{what} {value!r} is not a non-empty string")
    return value


def _view(value, what):
    if value not in VIEWS:
        raise InputError(f"{what} {value!r} is not main|pip")
    return value


def _sha(value, what):
    if not isinstance(value, str) or not SHA256_RE.fullmatch(value):
        raise InputError(f"{what} {value!r} is not a lowercase 64-hex SHA-256")
    return value


def _hex64(value, what):
    if not isinstance(value, str) or not HEX64_ANY_RE.fullmatch(value):
        raise InputError(f"{what} {value!r} is not a 64-hex digest")
    return value.lower()


def _hex16(value, what):
    if not isinstance(value, str) or not HEX16_RE.fullmatch(value):
        raise InputError(f"{what} {value!r} is not a lowercase 16-hex digest")
    return value


def _u32_token(token, what):
    if not U32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical uint32")
    value = int(token)
    if value > U32_MAX:
        raise ParseError(f"{what} {token!r} exceeds uint32")
    return value


def _i32_token(token, what):
    if not I32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical int32")
    if token == "-0":
        raise ParseError(f"{what} {token!r} is not a canonical int32")
    value = int(token)
    if value < I32_MIN or value > I32_MAX:
        raise ParseError(f"{what} {token!r} exceeds int32")
    return value


def _hex8_token(token, what):
    if not HEX8_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not lowercase 8-hex")
    return token


def _hex16_token(token, what):
    if not HEX16_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not lowercase 16-hex")
    return token


def _view_token(token, what):
    if token not in VIEWS:
        raise ParseError(f"{what} {token!r} is not main|pip")
    return token


def _finite_word(token):
    return math.isfinite(struct.unpack("<f", struct.pack("<I", int(token, 16)))[0])


def pack_row(row):
    return struct.pack(
        "<13Ii",
        row["ordinal"], row["kind"], row["visual"], row["material"], row["vb"],
        row["ib"], row["stride"], row["baseVertex"], row["vertexCount"],
        row["firstIndex"], row["indexCount"], row["image"], row["uvOffset"],
        row["lod"],
    )


def _sha_rows(rows):
    digest = hashlib.sha256()
    for row in rows:
        digest.update(pack_row(row))
    return digest.hexdigest()


class Report:
    def __init__(self):
        self.failures = []

    def fail(self, code, detail, target=None):
        self.failures.append({"code": code, "target": target, "detail": detail})


# --------------------------------------------------------------------------- pins
def load_forward_pins(path):
    doc = _load_json(path, "forward pins")
    fields = _require(doc, "fields", "forward pins")
    if not isinstance(fields, list) or tuple(fields) != FIELDS:
        raise InputError(f"forward pins fields {fields!r} do not match the frozen "
                         f"14-field row {list(FIELDS)!r}")
    _text(_require(doc, "settings", "forward pins"), "forward pins settings")
    _text(_require(doc, "record", "forward pins"), "forward pins record")
    route = _hex64(doc["routeSHA256"], "forward pins routeSHA256") \
        if "routeSHA256" in doc else None
    executable = _hex64(doc["executableSHA256"], "forward pins executableSHA256") \
        if "executableSHA256" in doc else None

    inputs = _require(doc, "inputs", "forward pins")
    if not isinstance(inputs, list):
        raise InputError("forward pins inputs is not a list")
    if not inputs:
        raise InputError("forward pins inputs is empty")
    if len(inputs) > MAX_VIEWS:
        raise InputError(f"forward pins carries {len(inputs)} views, more than "
                         f"{MAX_VIEWS}")

    views = []
    seen = set()
    for index, item in enumerate(inputs):
        where = f"forward pins inputs[{index}]"
        if not isinstance(item, dict):
            raise InputError(f"{where} is not an object")
        dev = _int(_require(item, "dev", where), f"{where} dev")
        play = _int(_require(item, "play", where), f"{where} play")
        view = _view(_require(item, "view", where), f"{where} view")
        count = _int(_require(item, "inputs", where), f"{where} inputs")
        if count > MAX_DRAWS:
            raise InputError(f"{where} inputs {count} exceeds {MAX_DRAWS}")
        vertex = _int(_require(item, "vertex", where), f"{where} vertex")
        if vertex > count:
            raise InputError(f"{where} vertex {vertex} exceeds inputs {count}")
        _int(_require(item, "issued", where), f"{where} issued")

        settings = _require(item, "settings", where)
        if not isinstance(settings, list) or len(settings) != SETTINGS_WORDS:
            raise InputError(f"{where} settings is not a {SETTINGS_WORDS}-token list")
        if settings[0] not in ("0", "1"):
            raise InputError(f"{where} settings height-fog flag {settings[0]!r} is "
                             f"not 0|1")
        for word in settings[1:]:
            if not isinstance(word, str) or not HEX8_RE.fullmatch(word):
                raise InputError(f"{where} settings word {word!r} is not lowercase "
                                 f"8-hex")
        for screen_index, word in enumerate(settings[1:], 1):
            if not _finite_word(word):
                raise InputError(f"{where} settings word {screen_index} {word!r} is "
                                 f"not a finite binary32 value")

        hashes = {}
        for name in ("allRowsSHA256", "vertexRowsSHA256", "waterRowsSHA256"):
            hashes[name] = _sha(_require(item, name, where), f"{where} {name}")

        key = (dev, play, view)
        if key in seen:
            raise InputError(f"{where} repeats dev {dev} play {play} {view}")
        seen.add(key)

        views.append({
            "dev": dev, "play": play, "view": view, "inputs": count,
            "vertex": vertex, "settings": list(settings), "hashes": hashes,
        })
    return {"views": views, "route": route, "executable": executable}


def load_water_pins(path, forward):
    doc = _load_json(path, "water pins")
    _text(_require(doc, "algorithm", "water pins"), "water pins algorithm")
    _text(_require(doc, "ordinal", "water pins"), "water pins ordinal")
    generation = _int(_require(doc, "generation", "water pins"),
                      "water pins generation", 1, U32_MAX)
    route = _hex64(doc["routeSHA256"], "water pins routeSHA256") \
        if "routeSHA256" in doc else None
    if forward["route"] is not None and route is not None and route != forward["route"]:
        raise InputError("forward and water pins were recorded on different routes "
                         f"({forward['route']} != {route})")

    slots = _require(doc, "slotHashes", "water pins")
    if not isinstance(slots, dict):
        raise InputError("water pins slotHashes is not an object")
    if sorted(slots) != sorted(SLOT_KEYS):
        raise InputError(f"water pins slotHashes keys {sorted(slots)!r} are not "
                         f"{list(SLOT_KEYS)!r}")
    slot_hashes = {key: _hex16(slots[key], f"water pins slotHashes[{key}]")
                   for key in SLOT_KEYS}

    raw_views = _require(doc, "views", "water pins")
    if not isinstance(raw_views, list):
        raise InputError("water pins views is not a list")
    if len(raw_views) != len(forward["views"]):
        raise InputError(f"water pins carries {len(raw_views)} views but forward "
                         f"pins carries {len(forward['views'])}")

    views = []
    for index, (item, pinned) in enumerate(zip(raw_views, forward["views"])):
        where = f"water pins views[{index}]"
        if not isinstance(item, dict):
            raise InputError(f"{where} is not an object")
        dev = _int(_require(item, "dev", where), f"{where} dev")
        play = _int(_require(item, "play", where), f"{where} play")
        view = _view(_require(item, "view", where), f"{where} view")
        underground = _int(_require(item, "underground", where),
                           f"{where} underground")
        if underground > 1:
            raise InputError(f"{where} underground {underground} is not 0|1")

        water = _require(item, "water", where)
        if not isinstance(water, list):
            raise InputError(f"{where} water is not a list")
        ordinals = []
        for position, value in enumerate(water):
            ordinal = _int(value, f"{where} water[{position}]")
            if ordinals and ordinal <= ordinals[-1]:
                raise InputError(f"{where} water ordinals are not strictly "
                                 f"increasing at index {position}")
            ordinals.append(ordinal)
        if len(ordinals) > MAX_DRAWS:
            raise InputError(f"{where} carries {len(ordinals)} water ordinals, more "
                             f"than {MAX_DRAWS}")

        if (dev, play, view) != (pinned["dev"], pinned["play"], pinned["view"]):
            raise InputError(f"{where} key {(dev, play, view)} is not aligned with "
                             f"forward pins {(pinned['dev'], pinned['play'], pinned['view'])}")
        if pinned["vertex"] + len(ordinals) != pinned["inputs"]:
            raise InputError(f"{where} counts vertex {pinned['vertex']} + water "
                             f"{len(ordinals)} != forward inputs {pinned['inputs']}")
        if ordinals and ordinals[-1] >= pinned["inputs"]:
            raise InputError(f"{where} water ordinal {ordinals[-1]} exceeds inputs "
                             f"{pinned['inputs']}")

        expected = {
            "vertex": EMPTY_SHA256 if pinned["vertex"] == 0 else None,
            "water": EMPTY_SHA256 if not ordinals else None,
            "all": EMPTY_SHA256 if not ordinals and pinned["vertex"] == 0 else None,
        }
        for name, digest in (("vertexRowsSHA256", expected["vertex"]),
                             ("waterRowsSHA256", expected["water"]),
                             ("allRowsSHA256", expected["all"])):
            if digest is not None and pinned["hashes"][name] != digest:
                raise InputError(f"{where} {name} {pinned['hashes'][name]} is not the "
                                 f"empty SHA-256 {digest}")

        if not ordinals and pinned["vertex"] > 0:
            if pinned["hashes"]["allRowsSHA256"] != pinned["hashes"]["vertexRowsSHA256"]:
                raise InputError(f"{where} views without water must hash allRows and "
                                 f"vertexRows identically")
        if pinned["vertex"] == 0 and ordinals:
            if pinned["hashes"]["allRowsSHA256"] != pinned["hashes"]["waterRowsSHA256"]:
                raise InputError(f"{where} views without vertex draws must hash allRows "
                                 f"and waterRows identically")

        views.append({
            "dev": dev, "play": play, "view": view, "underground": underground,
            "water": ordinals,
        })
    return {"views": views, "slotHashes": slot_hashes, "generation": generation,
            "route": route}


# --------------------------------------------------------------------------- rows
def parse_forward_row(tokens):
    if len(tokens) != 6 + SETTINGS_WORDS - 1:
        raise ParseError(f"forward row has {len(tokens)} tokens, expected "
                         f"{6 + SETTINGS_WORDS - 1}")
    fog = tokens[5]
    if fog not in ("0", "1"):
        raise ParseError(f"forward height-fog flag {fog!r} is not 0|1")
    return {
        "dev": _u32_token(tokens[1], "dev"),
        "play": _u32_token(tokens[2], "play"),
        "view": _view_token(tokens[3], "view"),
        "draws": _u32_token(tokens[4], "draw count"),
        "settings": [fog] + [_hex8_token(token, f"settings word {index}")
                             for index, token in enumerate(tokens[6:], 1)],
    }


def parse_draw_row(tokens):
    if len(tokens) != 4 + len(FIELDS):
        raise ParseError(f"draw row has {len(tokens)} tokens, expected "
                         f"{4 + len(FIELDS)}")
    row = {
        "dev": _u32_token(tokens[1], "dev"),
        "play": _u32_token(tokens[2], "play"),
        "view": _view_token(tokens[3], "view"),
    }
    fields = tokens[4:]
    for position, (name, token) in enumerate(zip(FIELDS, fields)):
        if name == "lod":
            row["lod"] = _i32_token(token, "lod")
        else:
            row[name] = _u32_token(token, name)
    return row


def parse_water_row(tokens):
    if len(tokens) != 6:
        raise ParseError(f"water row has {len(tokens)} tokens, expected 6")
    underground = tokens[4]
    if underground not in ("0", "1"):
        raise ParseError(f"water underground flag {underground!r} is not 0|1")
    return {
        "dev": _u32_token(tokens[1], "dev"),
        "play": _u32_token(tokens[2], "play"),
        "view": _view_token(tokens[3], "view"),
        "underground": int(underground),
        "water": _u32_token(tokens[5], "water count"),
    }


def parse_water_draw_row(tokens):
    if len(tokens) != 9:
        raise ParseError(f"water draw row has {len(tokens)} tokens, expected 9")
    return {
        "dev": _u32_token(tokens[1], "dev"),
        "play": _u32_token(tokens[2], "play"),
        "view": _view_token(tokens[3], "view"),
        "ordinal": _u32_token(tokens[4], "ordinal"),
        "hashes": [
            _hex16_token(tokens[5], "hash6"), _hex16_token(tokens[6], "hash7"),
            _hex16_token(tokens[7], "hash8"), _hex16_token(tokens[8], "hash9"),
        ],
    }


def parse_water_sky_row(tokens):
    if len(tokens) != 5:
        raise ParseError(f"water sky row has {len(tokens)} tokens, expected 5")
    return {
        "dev": _u32_token(tokens[1], "dev"),
        "play": _u32_token(tokens[2], "play"),
        "view": _view_token(tokens[3], "view"),
        "sky": _hex8_token(tokens[4], "sky rotation"),
    }


PARSERS = {
    "LEVELFORWARD": parse_forward_row,
    "LEVELFORWARDDRAW": parse_draw_row,
    "LEVELWATER": parse_water_row,
    "LEVELWATERDRAW": parse_water_draw_row,
    "LEVELWATERSKY": parse_water_sky_row,
}


def scan_log(path, report):
    rows = []
    try:
        handle = open(path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        raise InputError(f"log {path} is unreadable: {error}") from error
    try:
        with handle:
            for lineno, raw in enumerate(handle, 1):
                line = raw.rstrip("\r\n")
                match = PREFIX_RE.match(line)
                body = line[match.end():] if match else line
                if not body.startswith(("LEVELFORWARD", "LEVELWATER")):
                    continue
                if len(body) > MAX_LINE:
                    report.fail("line_oversize",
                                f"line {lineno}: {len(body)} characters", str(path))
                    continue
                tokens = body.split()
                marker = tokens[0]
                if marker not in MARKER_SET:
                    report.fail("line_malformed",
                                f"line {lineno}: unknown marker {marker!r}",
                                str(path))
                    continue
                try:
                    row = PARSERS[marker](tokens)
                except ParseError as error:
                    report.fail("line_malformed", f"line {lineno}: {error}",
                                str(path))
                    continue
                row["marker"] = marker
                row["line"] = lineno
                rows.append(row)
                if len(rows) > MAX_ROWS:
                    report.fail("log_oversize",
                                f"more than {MAX_ROWS} forward rows", str(path))
                    return rows
    except OSError as error:
        raise InputError(f"log {path} is unreadable: {error}") from error
    return rows


# --------------------------------------------------------------------------- checks
def _first_difference(left, right):
    limit = min(len(left), len(right))
    for index in range(limit):
        if left[index] != right[index]:
            return index
    return limit


def check_view(index, block, forward, water, slot_hashes, dump_dir, vertex_only,
               report):
    target = f"view {index}: dev {forward['dev']} {forward['view']} (play {forward['play']})"
    expected = ["LEVELFORWARD"] + ["LEVELFORWARDDRAW"] * forward["inputs"]
    expected += ["LEVELWATER"] + ["LEVELWATERDRAW"] * len(water["water"])
    if not vertex_only:
        expected.append("LEVELWATERSKY")

    got = [row["marker"] for row in block]
    if got != expected:
        at = _first_difference(got, expected)
        report.fail("view_rows",
                    f"row sequence differs at position {at}: got "
                    f"{got[at:at + 3]} expected {expected[at:at + 3]} "
                    f"({len(got)} rows vs {len(expected)})", target)

    forward_rows = [row for row in block if row["marker"] == "LEVELFORWARD"]
    draw_rows = [row for row in block if row["marker"] == "LEVELFORWARDDRAW"]
    water_rows = [row for row in block if row["marker"] == "LEVELWATER"]
    water_draw_rows = [row for row in block if row["marker"] == "LEVELWATERDRAW"]
    sky_rows = [row for row in block if row["marker"] == "LEVELWATERSKY"]

    if len(forward_rows) != 1:
        report.fail("forward_rows",
                    f"{len(forward_rows)} LEVELFORWARD rows, expected 1", target)
    for row in forward_rows:
        if row["draws"] != forward["inputs"]:
            report.fail("forward_count",
                        f"logged draw count {row['draws']} != pinned "
                        f"{forward['inputs']}", target)
        if row["settings"] != forward["settings"]:
            at = _first_difference(row["settings"], forward["settings"])
            report.fail("forward_settings",
                        f"settings token {at} {row['settings'][at:at + 1]} != pinned "
                        f"{forward['settings'][at:at + 1]}", target)
        for position, word in enumerate(row["settings"][1:], 1):
            if not _finite_word(word):
                report.fail("settings_nonfinite",
                            f"settings word {position} {word} is not finite", target)

    if len(draw_rows) != forward["inputs"]:
        report.fail("draw_count",
                    f"{len(draw_rows)} LEVELFORWARDDRAW rows != pinned inputs "
                    f"{forward['inputs']}", target)
    if len(draw_rows) > forward["inputs"]:
        draw_rows = draw_rows[:forward["inputs"]]

    counts = {1: 0, 2: 0}
    ordinals = {1: [], 2: []}
    for position, row in enumerate(draw_rows):
        if row["ordinal"] != position:
            report.fail("draw_ordinal",
                        f"row {position} carries ordinal {row['ordinal']}, expected "
                        f"{position}", target)
        kind = row["kind"]
        if kind not in counts:
            report.fail("draw_kind", f"row {position} carries kind {kind}", target)
            continue
        counts[kind] += 1
        ordinals[kind].append(row["ordinal"])

    if counts[1] != forward["vertex"]:
        report.fail("vertex_count",
                    f"{counts[1]} kind-1 rows != pinned vertex {forward['vertex']}",
                    target)
    if counts[2] != len(water["water"]):
        report.fail("water_count",
                    f"{counts[2]} kind-2 rows != pinned water count "
                    f"{len(water['water'])}", target)
    if ordinals[2] != water["water"]:
        at = _first_difference(ordinals[2], water["water"])
        report.fail("water_ordinals",
                    f"kind-2 ordinals differ at index {at}: got "
                    f"{ordinals[2][at:at + 3]} expected {water['water'][at:at + 3]}",
                    target)

    if len(water_rows) != 1:
        report.fail("water_rows",
                    f"{len(water_rows)} LEVELWATER rows, expected 1", target)
    for row in water_rows:
        if row["water"] != len(water["water"]):
            report.fail("water_count",
                        f"logged water count {row['water']} != pinned "
                        f"{len(water['water'])}", target)
        if row["underground"] != water["underground"]:
            report.fail("water_underground",
                        f"logged underground {row['underground']} != pinned "
                        f"{water['underground']}", target)

    if len(water_draw_rows) != len(water["water"]):
        report.fail("water_draw_count",
                    f"{len(water_draw_rows)} LEVELWATERDRAW rows != pinned "
                    f"{len(water['water'])}", target)
    for position, row in enumerate(water_draw_rows[:len(water["water"])]):
        if row["ordinal"] != water["water"][position]:
            report.fail("water_draw_ordinal",
                        f"row {position} carries ordinal {row['ordinal']} != pinned "
                        f"{water['water'][position]}", target)
        for slot, value in zip(SLOT_KEYS, row["hashes"]):
            if value != slot_hashes[slot]:
                report.fail("water_slot_hash",
                            f"row {position} slot {slot} {value} != pinned "
                            f"{slot_hashes[slot]}", target)

    if vertex_only:
        if sky_rows:
            report.fail("sky_unexpected",
                        "LEVELWATERSKY is not expected with --vertex-only", target)
    elif len(sky_rows) != 1:
        report.fail("sky_rows",
                    f"{len(sky_rows)} LEVELWATERSKY rows, expected 1", target)
    for row in sky_rows:
        if not _finite_word(row["sky"]):
            report.fail("sky_nonfinite",
                        f"sky rotation {row['sky']} is not finite", target)

    all_rows = draw_rows
    vertex_rows = [row for row in draw_rows if row["kind"] == 1]
    water_rows_packed = [row for row in draw_rows if row["kind"] == 2]
    digests = {
        "allRowsSHA256": _sha_rows(all_rows),
        "vertexRowsSHA256": _sha_rows(vertex_rows),
        "waterRowsSHA256": _sha_rows(water_rows_packed),
    }
    digest_codes = {
        "allRowsSHA256": "hash_all",
        "vertexRowsSHA256": "hash_vertex",
        "waterRowsSHA256": "hash_water",
    }
    for name, digest in digests.items():
        if digest != forward["hashes"][name]:
            report.fail(digest_codes[name],
                        f"recomputed {digest} != pinned "
                        f"{forward['hashes'][name]}", target)

    if vertex_only:
        expected_bytes = b"".join(pack_row(row) for row in vertex_rows)
    else:
        expected_bytes = b"".join(pack_row(row) for row in all_rows)

    path = Path(dump_dir) / f"f{forward['play']}" / f"{forward['view']}.forward"
    try:
        receipt_size = path.stat().st_size
    except OSError as error:
        report.fail("dump_missing", f"{path} is unreadable: {error}", target)
        receipt_size = None
    actual = None
    if receipt_size is not None:
        if receipt_size > MAX_DRAWS * ROW_BYTES:
            report.fail("dump_oversize",
                        f"{path} carries {receipt_size} bytes", target)
        elif receipt_size % ROW_BYTES:
            report.fail("dump_malformed",
                        f"{path} carries {receipt_size} bytes, not a multiple "
                        f"of {ROW_BYTES}", target)
        else:
            try:
                actual = path.read_bytes()
            except OSError as error:
                report.fail("dump_missing", f"{path} is unreadable: {error}",
                            target)
                actual = None
            if actual is not None and len(actual) != receipt_size:
                report.fail("dump_missing",
                            f"{path} changed size while reading", target)
                actual = None
    if actual is not None:
        if actual != expected_bytes:
            if len(actual) == len(expected_bytes):
                at = next((offset for offset in range(len(actual))
                           if actual[offset] != expected_bytes[offset]), 0)
                detail = (f"{path} differs at byte {at} of {len(actual)} "
                          f"(row {at // ROW_BYTES}, byte {at % ROW_BYTES})")
            else:
                detail = (f"{path} carries {len(actual)} bytes, expected "
                          f"{len(expected_bytes)}")
            report.fail("dump_mismatch", detail, target)

    return {
        "dev": forward["dev"],
        "play": forward["play"],
        "view": forward["view"],
        "inputs": len(all_rows),
        "vertex": len(vertex_rows),
        "water": len(water_rows_packed),
        "underground": water["underground"],
        "bytes": None if actual is None else len(actual),
        "expected_bytes": len(expected_bytes),
        "digests": digests,
        "ok": report.failures[-1]["target"] != target if report.failures else True,
    }


# --------------------------------------------------------------------------- analysis
def analyze(log_path, pins_path, water_pins_path, dump_dir, vertex_only):
    report = Report()
    forward = load_forward_pins(pins_path)
    water = load_water_pins(water_pins_path, forward)

    dump_root = Path(dump_dir)
    if not dump_root.is_dir():
        raise InputError(f"dump root {dump_dir} is not a directory")

    rows = scan_log(log_path, report)

    pinned_keys = [(item["dev"], item["play"], item["view"])
                   for item in forward["views"]]
    # Ordered contiguous runs: each sampled view must occupy exactly one
    # uninterrupted span of rows. Grouping by key would silently merge a
    # split or interleaved view (e.g. a header of the next view landing
    # inside the previous group), so runs are built in log order and the
    # run-key sequence must equal the pins order exactly.
    runs = []
    for row in rows:
        key = (row["dev"], row["play"], row["view"])
        if runs and runs[-1][0] == key:
            runs[-1][1].append(row)
        else:
            runs.append((key, [row]))
    run_keys = [key for key, _ in runs]

    known = set(pinned_keys)
    if run_keys != pinned_keys:
        at = _first_difference(run_keys, pinned_keys)
        report.fail("view_sequence",
                    f"logged view runs differ at position {at}: got "
                    f"{run_keys[at:at + 3]} expected {pinned_keys[at:at + 3]} "
                    f"({len(run_keys)} runs vs {len(pinned_keys)})",
                    str(log_path))
    for key in run_keys:
        if key not in known:
            report.fail("view_unexpected",
                        f"dev {key[0]} play {key[1]} {key[2]} is not pinned",
                        str(log_path))
    if len(run_keys) != len(set(run_keys)):
        seen = set()
        for key in run_keys:
            if key in seen:
                report.fail("view_split",
                            f"dev {key[0]} play {key[1]} {key[2]} rows are "
                            f"split across runs",
                            str(log_path))
            seen.add(key)
    if vertex_only and any(row["marker"] == "LEVELWATERSKY" for row in rows):
        report.fail("sky_unexpected",
                    "LEVELWATERSKY rows are not expected with --vertex-only",
                    str(log_path))

    first_run = {}
    for key, block in runs:
        if key not in first_run:
            first_run[key] = block
    results = []
    for index, key in enumerate(pinned_keys):
        block = first_run.get(key)
        if block is None:
            report.fail("view_missing",
                        f"no forward rows for dev {key[0]} play {key[1]} {key[2]}",
                        f"view {index}")
            continue
        results.append(check_view(index, block, forward["views"][index],
                                  water["views"][index], water["slotHashes"],
                                  dump_dir, vertex_only, report))

    totals = {
        "views": len(forward["views"]),
        "views_logged": len(results),
        "views_ok": sum(1 for item in results if item["ok"]),
        "draw_rows": sum(item["inputs"] for item in results),
        "vertex_rows": sum(item["vertex"] for item in results),
        "water_rows": sum(item["water"] for item in results),
        "dumps": sum(1 for item in results if item["bytes"] is not None),
        "dump_bytes": sum(item["bytes"] or 0 for item in results),
        "hash_sets": 3 * len(results),
    }
    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "note": NOTE,
        "mode": "vertex_only" if vertex_only else "all_rows",
        "status": "failed" if report.failures else "valid",
        "inputs": {
            "log": str(log_path),
            "pins": str(pins_path),
            "water_pins": str(water_pins_path),
            "dump": str(dump_dir),
        },
        "pins": {
            "views": len(forward["views"]),
            "generation": water["generation"],
            "route_sha256": forward["route"] or water["route"],
            "executable_sha256": forward["executable"],
        },
        "views": results,
        "totals": totals,
        "failures": report.failures,
        "failure_count": len(report.failures),
    }


# --------------------------------------------------------------------------- CLI
def _resolve(path):
    try:
        return Path(path).resolve()
    except OSError as error:
        raise InputError(f"cannot resolve {path}: {error}")


def expected_receipts(dump_dir, views):
    return [str(Path(dump_dir) / f"f{item['play']}" / f"{item['view']}.forward")
            for item in views]


def check_output_alias(output, log, pins, water_pins, dump_dir, receipts):
    """Refuse an --output that aliases an input or a receipt.

    resolve() covers missing paths too, so an expected receipt is protected
    even when it does not exist yet; samefile() additionally catches
    hardlink aliases between existing files, and a link output is refused.
    """
    out = _resolve(output)
    for name, value in (("--log", log), ("--pins", pins),
                        ("--water-pins", water_pins)):
        try:
            if out == Path(value).resolve():
                raise InputError(f"--output aliases {name} ({value})")
        except OSError:
            pass
    try:
        dump_real = Path(dump_dir).resolve()
    except OSError:
        dump_real = None
    if dump_real is not None and (out == dump_real
                                  or dump_real in out.parents):
        raise InputError(f"--output {output} is inside the dump root "
                         f"{dump_dir}")
    for receipt in receipts:
        try:
            if out == Path(receipt).resolve():
                raise InputError(f"--output aliases the receipt {receipt}")
        except OSError:
            pass
    if os.path.islink(output):
        raise InputError(f"--output {output} must not be a link")
    if os.path.exists(output):
        for value in (log, pins, water_pins):
            if not os.path.exists(value):
                continue
            try:
                if os.path.samefile(output, value):
                    raise InputError(f"--output aliases {value} (same file)")
            except OSError:
                pass


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Validate the N7 M4 priority-one static forward and water input "
                    "rows of one engine log against the frozen pins and the per-view "
                    "forward dump files.")
    parser.add_argument("--log", required=True, help="engine log with forward rows")
    parser.add_argument("--pins", required=True,
                        help="forward stream pins JSON (fields, settings, inputs)")
    parser.add_argument("--water-pins", required=True,
                        help="water input pins JSON (views, slotHashes)")
    parser.add_argument("--dump", required=True,
                        help="sampled-view dump root holding f<play>/<view>.forward")
    parser.add_argument("--output", required=True,
                        help="write the JSON report here")
    parser.add_argument("--vertex-only", action="store_true",
                        help="expect the kind-1 dump subset and no LEVELWATERSKY row")
    args = parser.parse_args(argv)

    try:
        check_output_alias(args.output, args.log, args.pins, args.water_pins,
                           args.dump, [])
        forward = load_forward_pins(args.pins)
        check_output_alias(args.output, args.log, args.pins, args.water_pins,
                           args.dump,
                           expected_receipts(args.dump, forward["views"]))
        report = analyze(args.log, args.pins, args.water_pins, args.dump,
                         args.vertex_only)
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    try:
        Path(args.output).write_text(text, encoding="utf-8")
    except OSError as error:
        print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
        return 1
    return 1 if report["status"] == "failed" else 0


if __name__ == "__main__":
    sys.exit(main())
