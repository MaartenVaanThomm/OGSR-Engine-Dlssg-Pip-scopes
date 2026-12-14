#!/usr/bin/env python3
"""Independent CPU validator for the N7 M1 static gloss stream (LEVELGBGLOSS).

Author: GLM 5.3 Flash (Z.ai, T3 Code)

Compares one native deferred live dump (--dump) of a sampled static-gloss run
against one earlier deferred zero-gloss control root (--control) of the same
level -- never the prior SDR pair -- and validates one decorated engine log
(--log) that carries, in this order:

  LEVELTEX begin/image/ready   the texture catalog inventory the gloss image
                               ids resolve against: dense ordered ids, the
                               upload-verified hash equal to the source hash,
                               exact counts, and no error rows anywhere
  LEVELIVE view                the frozen sampled view grammar (see inputs.py)
  LEVELLIGHT / LEVELLIGHTDATA  one summary per accepted view; the sampled
                               views' receipt chunks carry the wetness float
                               at word 55 that Foliage pixels interpolate
  LEVELGBMAT                   the static material words (grammar and
                               placement only here; materials.py owns their
                               pixel semantics)
  LEVELGBGLOSS                 after LEVELGBMAT, sampled views only: the
                               ordered gloss bindings, 1..4 consecutive draw
                               records per line, each record 8 lowercase hex8
                               words [mode, images[0..3], floatBits(scale),
                               floatBits(dry), floatBits(wet)]

Both roots use the flat f<play>/<view>.* deferred layout (id, depth, color,
issued, trees, rigid, skin, main.hands plus the deferred position/albedo/
accum/scene planes) with exactly the same file set on both sides.
Byte-identical across the pair: the geometry receipts, id, depth, packed
position and accumulation planes, and the albedo RGB; the control albedo
alpha must be zero everywhere and the new alpha zero outside static pixels.
Every static pixel (0 < id < 0x80000000) resolves visual = id - 1 to exactly
one issued draw and its gloss byte must match that draw's record: Flat writes
the constant 2, TerrainFlat 0 (0.001f through UNORM8), Foliage the binary32
lerp of dry/wet with the logged wetness clamped and rounded to UNORM8 (at
most 1 code of slack for rounding ties); Bump/Detail/DetailBump/Terrain
pixels cannot be recomputed offline, so only their distributions are
recorded. The run needs at least one visible constant-mode static pixel with
positive gloss, at least one textured-mode static pixel with nonzero gloss,
and static scene RGB that changes against the control over the run.

Python 3.11 standard library + NumPy. No D3D/DXGI/Vulkan or engine APIs.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import sys
from pathlib import Path

import numpy as np

from materials import (
    ERROR_MARKERS as BASE_ERROR_MARKERS,
    MAX_LINE,
    RECEIPT_MAX_BYTES as ISSUED_MAX_BYTES,
    STATIC_ID_MAX,
    InputError,
    ParseError,
    Report,
    fnv1a64_words,
    parse_issued,
    parse_light_row,
    parse_material_row,
    parse_view_row,
    _hex8,
    _num,
    _parse_frames,
    _parse_size,
    _u32,
    _view_token,
    PREFIX_RE,
)
from deferred import (
    PLANE_BPP,
    RECEIPT_MAX_BYTES,
    _common_prefix,
    _folder_views,
    _list_live_dir,
    _lstat_regular,
    _read_exact,
    _stream_equal_hash,
)

TOOL = "level_lighting_gloss"
AUTHOR = "GLM 5.3 Flash (Z.ai, T3 Code)"
CONTRACT = "N7 M1 static gloss v1 (LEVELGBGLOSS)"
ANCESTOR = "c3c6988ca"
PARITY_NOTE = ("Validates the LEVELGBGLOSS rows, the constant-mode gloss bytes and the "
               "pair invariants against the earlier deferred zero-gloss control; it "
               "proves no independent correctness of the textured UV sampling, the "
               "material source assignment, per-light behaviour or image parity.")

ERROR_MARKERS = tuple(BASE_ERROR_MARKERS) + ("LEVELTEX", "LEVELGBGLOSS")

GLOSS_WORDS = 8
GLOSS_MAX_RECORDS = 4
LIGHT_CHUNK_WORDS = 16
LIGHT_WORD_WETNESS = 55
LIGHT_WORDS_MIN = LIGHT_WORD_WETNESS + 1
GATHER_MAX = 1 << 20  # caps per-view gathered words/records far above any real view

MODE_FLAT = 1
MODE_FOLIAGE = 2
MODE_BUMP = 3
MODE_DETAIL = 4
MODE_DETAILBUMP = 5
MODE_TERRAIN = 6
MODE_TERRAINFLAT = 7
MODE_NAMES = {MODE_FLAT: "flat", MODE_FOLIAGE: "foliage", MODE_BUMP: "bump",
              MODE_DETAIL: "detail", MODE_DETAILBUMP: "detailbump",
              MODE_TERRAIN: "terrain", MODE_TERRAINFLAT: "terrainflat"}
# Required texture stages per mode in slot order; empty means no stage.
STAGE_SLOTS = {MODE_FLAT: (), MODE_FOLIAGE: (), MODE_BUMP: (1,),
               MODE_DETAIL: (1, 3), MODE_DETAILBUMP: (1, 4),
               MODE_TERRAIN: (6, 7, 8, 9), MODE_TERRAINFLAT: ()}
SCALE_MODES = (MODE_DETAIL, MODE_DETAILBUMP, MODE_TERRAIN)
CONSTANT_POSITIVE_MODES = (MODE_FLAT, MODE_FOLIAGE)  # TerrainFlat constant is 0
FLAT_BYTE = 2
TERRAINFLAT_BYTE = 0
FOLIAGE_SLACK = 1
UNUSED = 0xFFFFFFFF

U64_MAX = (1 << 63) - 1
U32_RE = re.compile(r"(?:0|[1-9][0-9]*)")
HEX16_RE = re.compile(r"[0-9a-f]{16}")
DEC_RE = re.compile(r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?")
RECEIPT_SUFFIXES = ("trees", "rigid", "skin")


U32_MAX_CHECK = 0xFFFFFFFF


def _f32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits & U32_MAX_CHECK))[0]


def _hex16(token: str, what: str) -> str:
    if not HEX16_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not lowercase 16-hex")
    return token


def _canonical(token: str, what: str, ceiling: int) -> int:
    if not U32_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a canonical decimal")
    value = int(token)
    if value > ceiling:
        raise ParseError(f"{what} {token!r} exceeds the {ceiling} bound")
    return value


def _decimal(token: str, what: str) -> float:
    if not DEC_RE.fullmatch(token):
        raise ParseError(f"{what} {token!r} is not a plain decimal float")
    value = float(token)
    if not math.isfinite(value):
        raise ParseError(f"{what} {token!r} is not finite")
    return value


# --------------------------------------------------------------------------- rows
def parse_gloss_row(tokens):
    """LEVELGBGLOSS dev view firstOrdinal 1..4 records of 8 lowercase hex8 words."""
    records = (len(tokens) - 4) // GLOSS_WORDS
    if len(tokens) < 5 or (len(tokens) - 4) % GLOSS_WORDS or \
            not 1 <= records <= GLOSS_MAX_RECORDS:
        raise ParseError(f"gloss row carries {len(tokens) - 4} words, expected "
                         f"{GLOSS_WORDS}..{GLOSS_MAX_RECORDS * GLOSS_WORDS} in whole records")
    row = {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "first": _u32(tokens[3], "first record ordinal"),
        "records": [],
    }
    for index in range(records):
        words = [int(_hex8(tokens[4 + index * GLOSS_WORDS + word],
                           f"gloss record {index} word {word}"), 16)
                 for word in range(GLOSS_WORDS)]
        row["records"].append({
            "mode": words[0],
            "images": words[1:5],
            "scale": words[5],
            "dry": words[6],
            "wet": words[7],
        })
    return row


def parse_lightdata_row(tokens):
    """LEVELLIGHTDATA dev view wordOffset 1..16 lowercase hex8 words."""
    if not 5 <= len(tokens) <= 4 + LIGHT_CHUNK_WORDS:
        raise ParseError(f"light data row carries {len(tokens) - 4} words, "
                         f"expected 1..{LIGHT_CHUNK_WORDS}")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "offset": _u32(tokens[3], "word offset"),
        "words": [int(_hex8(token, f"data word {i}"), 16)
                  for i, token in enumerate(tokens[4:])],
    }


def parse_tex_begin(tokens):
    # LEVELTEX begin native=<u32> shaders=<u32> textures=<u32> aniso=<u32>
    # bias=<decimal>: the row's format string carries the field names.
    if len(tokens) != 7:
        raise ParseError(f"tex begin row has {len(tokens)} tokens, expected 7")

    def keyed(token, key, what):
        if not token.startswith(key + "="):
            raise ParseError(f"{what} expects {key}=..., got {token!r}")
        return token.split("=", 1)[1]

    return {
        "native": _u32(keyed(tokens[2], "native", "tex begin"), "native"),
        "shaders": _u32(keyed(tokens[3], "shaders", "tex begin"), "shaders"),
        "textures": _u32(keyed(tokens[4], "textures", "tex begin"), "textures"),
        "aniso": _u32(keyed(tokens[5], "aniso", "tex begin"), "aniso"),
        "bias": _decimal(keyed(tokens[6], "bias", "tex begin"), "bias"),
    }


def parse_tex_image(tokens):
    # LEVELTEX image <id> <name...> <format> <w> <h> <mips> <bytes> <src> <ver>:
    # the name is one or more tokens (engine texture names may contain spaces),
    # so the fixed fields are anchored at both ends of the row.
    if len(tokens) < 11:
        raise ParseError(f"tex image row has {len(tokens)} tokens, expected at "
                         f"least 11")
    name = " ".join(tokens[3:-7])
    if not name:
        raise ParseError("tex image row carries an empty texture name")
    if not all(32 <= ord(character) <= 126 for character in name):
        raise ParseError(f"texture name {name!r} is not printable ascii")
    if name != name.lower() or name.endswith(".dds"):
        raise ParseError(f"texture name {name!r} is not normalized")
    if tokens[-2] != tokens[-1]:
        raise ParseError(f"texture {name!r}: verified hash {tokens[-1]} != "
                         f"source hash {tokens[-2]}")
    return {
        "id": _u32(tokens[2], "image id"),
        "name": name,
        "format": tokens[-7],
        "width": _u32(tokens[-6], "width"),
        "height": _u32(tokens[-5], "height"),
        "mips": _u32(tokens[-4], "mips"),
        "bytes": _canonical(tokens[-3], "bytes", U64_MAX),
        "source": _hex16(tokens[-2], "source hash"),
    }


def parse_tex_ready(tokens):
    if len(tokens) != 5:
        raise ParseError(f"tex ready row has {len(tokens)} tokens, expected 5")
    return {
        "count": _u32(tokens[2], "count"),
        "mips": _canonical(tokens[3], "total mips", U64_MAX),
        "bytes": _canonical(tokens[4], "total bytes", U64_MAX),
    }


def parse_tex_unload(tokens):
    if len(tokens) != 3:
        raise ParseError(f"tex unload row has {len(tokens)} tokens, expected 3")
    return {"count": _u32(tokens[2], "count")}


# --------------------------------------------------------------------------- log scan
class Block:
    """One accepted LEVELIVE view row and the data rows after it."""

    def __init__(self, row, index):
        self.row = row
        self.index = index
        self.key = (row["dev"], row["view"])
        self.light_seen = False
        self.light_words = []
        self.light_chunks = 0
        self.light_last_len = None
        self.words = []
        self.chunks = 0
        self.last_chunk_len = None
        self.gloss = []
        self.gloss_chunks = 0
        self.last_gloss_records = None
        self.broken = False

    def target(self):
        row = self.row
        return f"dev {row['dev']} {row['view']} (play {row['play']})"


def scan_log(path, frames, rep):
    """Parse the log.

    Returns (views, materials, gloss, lights, tex): the LEVELIVE rows in log
    order, per sampled view key the material words, the gloss records and the
    lighting receipt words, plus the LEVELTEX inventory. Every problem goes
    to rep.
    """
    views = []
    materials = {}
    gloss = {}
    lights = {}
    tex = {"begin": None, "images": [], "ready": None, "unload": None,
           "ready_line": None}
    tex_phase = 0  # 0 pre-begin, 1 collecting images, 2 ready, 3 unloaded
    try:
        handle = open(path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
        return views, materials, gloss, lights, tex
    block = None
    seen_keys = set()
    previous_dev = None
    pending_pip = None
    frameset = set(frames)
    try:
        with handle:
            for lineno, raw in enumerate(handle, 1):
                line = raw.rstrip("\r\n")
                match = PREFIX_RE.match(line)
                body = line[match.end():] if match else line
                if not body.startswith("LEVEL"):
                    continue
                if len(body) > MAX_LINE:
                    rep.fail("line_oversize", f"line {lineno}: {len(body)} characters",
                             "log")
                    continue
                tokens = body.split()
                marker = tokens[0]
                where = f"log:line {lineno}"
                if marker not in ERROR_MARKERS:
                    continue
                if len(tokens) >= 2 and tokens[1] == "error":
                    rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
                    continue
                if marker == "LEVELTEX":
                    tex_phase = _scan_tex(tokens, where, lineno, tex, tex_phase, rep)
                    continue
                if marker == "LEVELIVE":
                    if len(tokens) < 2:
                        rep.fail("line_malformed", f"{where}: bare LEVELIVE", where)
                        continue
                    sub = tokens[1]
                    if sub == "present":
                        continue
                    if sub != "view":
                        rep.fail("line_malformed",
                                 f"{where}: unknown LEVELIVE {sub!r}", where)
                        continue
                    try:
                        row = parse_view_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue
                    row["line"] = lineno
                    if tex["begin"] is not None and tex["ready"] is None:
                        rep.fail("tex_after_view",
                                 f"{where}: LEVELIVE view before LEVELTEX ready", where)
                    if block is not None:
                        _finalize(block, frameset, materials, gloss, lights, rep)
                    key = (row["dev"], row["view"])
                    if key in seen_keys:
                        rep.fail("view_duplicate",
                                 f"{where}: dev {row['dev']} {row['view']} already logged",
                                 where)
                        block = None
                        continue
                    seen_keys.add(key)
                    if previous_dev is not None and row["dev"] < previous_dev:
                        rep.fail("view_order",
                                 f"{where}: dev {row['dev']} after dev {previous_dev}",
                                 where)
                    previous_dev = row["dev"]
                    if row["view"] == "pip":
                        if pending_pip is not None:
                            rep.fail("view_order", f"{where}: two pip views without a main",
                                     where)
                        pending_pip = (row["dev"], row["play"])
                    else:
                        if pending_pip is not None and pending_pip != (row["dev"], row["play"]):
                            rep.fail("view_order",
                                     f"{where}: main {(row['dev'], row['play'])} does not "
                                     f"match pending pip {pending_pip}", where)
                        pending_pip = None
                    views.append(row)
                    block = Block(row, len(views) - 1)
                    continue
                if marker == "LEVELLIGHT":
                    if block is None:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELLIGHT without a current view", where)
                        continue
                    try:
                        row = parse_light_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        continue
                    if (row["dev"], row["view"]) != block.key:
                        rep.fail("summary_key_mismatch",
                                 f"{where}: summary key {(row['dev'], row['view'])} != "
                                 f"current {block.key}", block.target())
                        continue
                    if block.light_seen:
                        rep.fail("light_duplicate",
                                 f"{where}: second LEVELLIGHT for this view",
                                 block.target())
                        continue
                    block.light_seen = True
                    continue
                if marker == "LEVELLIGHTDATA":
                    if block is None:
                        continue
                    if len(tokens) >= 4:
                        try:
                            key = (_u32(tokens[1], "dev"), _view_token(tokens[2], "view"))
                        except ParseError:
                            key = None
                        if key == block.key and block.chunks:
                            rep.fail("data_out_of_order",
                                     f"{where}: LEVELLIGHTDATA after LEVELGBMAT started",
                                     block.target())
                            block.broken = True
                            continue
                        if key == block.key and block.row["play"] in frameset \
                                and not block.broken:
                            _gather_lightdata(tokens, block, rep, where)
                    continue
                if marker == "LEVELGBMAT":
                    if block is None:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELGBMAT without a current view", where)
                        continue
                    try:
                        row = parse_material_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        block.broken = True
                        continue
                    if (row["dev"], row["view"]) != block.key:
                        rep.fail("data_key_mismatch",
                                 f"{where}: chunk key {(row['dev'], row['view'])} != "
                                 f"current {block.key}", block.target())
                        block.broken = True
                        continue
                    if block.row["play"] not in frameset:
                        rep.fail("data_unexpected",
                                 f"{where}: LEVELGBMAT on unsampled play "
                                 f"{block.row['play']}", block.target())
                        block.broken = True
                        continue
                    if not block.light_seen:
                        rep.fail("data_before_summary",
                                 f"{where}: LEVELGBMAT before the LEVELLIGHT summary",
                                 block.target())
                        block.broken = True
                        continue
                    if block.broken:
                        continue
                    if block.last_chunk_len is not None and block.last_chunk_len < 16:
                        rep.fail("data_short_not_last",
                                 f"{where}: chunk after a short chunk", block.target())
                        block.broken = True
                        continue
                    if row["offset"] != len(block.words):
                        rep.fail("data_offset",
                                 f"{where}: offset {row['offset']} != expected "
                                 f"{len(block.words)}", block.target())
                        block.broken = True
                        continue
                    if len(block.words) + len(row["words"]) > GATHER_MAX:
                        rep.fail("data_oversize",
                                 f"{where}: material words exceed {GATHER_MAX}",
                                 block.target())
                        block.broken = True
                        continue
                    block.words.extend(row["words"])
                    block.chunks += 1
                    block.last_chunk_len = len(row["words"])
                    continue
                if marker == "LEVELGBGLOSS":
                    if block is None:
                        rep.fail("row_out_of_order",
                                 f"{where}: LEVELGBGLOSS without a current view", where)
                        continue
                    try:
                        row = parse_gloss_row(tokens)
                    except ParseError as error:
                        rep.fail("line_malformed", f"{where}: {error}", where)
                        block.broken = True
                        continue
                    if (row["dev"], row["view"]) != block.key:
                        rep.fail("data_key_mismatch",
                                 f"{where}: gloss key {(row['dev'], row['view'])} != "
                                 f"current {block.key}", block.target())
                        block.broken = True
                        continue
                    if block.row["play"] not in frameset:
                        rep.fail("gloss_unexpected",
                                 f"{where}: LEVELGBGLOSS on unsampled play "
                                 f"{block.row['play']}", block.target())
                        block.broken = True
                        continue
                    if not block.light_seen:
                        rep.fail("data_before_summary",
                                 f"{where}: LEVELGBGLOSS before the LEVELLIGHT summary",
                                 block.target())
                        block.broken = True
                        continue
                    if block.broken:
                        continue
                    if len(block.words) != block.row["draws"] or \
                            (block.row["draws"] and not block.chunks):
                        rep.fail("gloss_before_materials",
                                 f"{where}: gloss rows before the view's material words "
                                 f"are complete", block.target())
                        block.broken = True
                        continue
                    if block.last_gloss_records is not None and \
                            block.last_gloss_records < GLOSS_MAX_RECORDS:
                        rep.fail("gloss_short_not_last",
                                 f"{where}: gloss chunk after a short chunk",
                                 block.target())
                        block.broken = True
                        continue
                    if row["first"] != len(block.gloss):
                        rep.fail("gloss_offset",
                                 f"{where}: first record {row['first']} != expected "
                                 f"{len(block.gloss)}", block.target())
                        block.broken = True
                        continue
                    if len(block.gloss) + len(row["records"]) > GATHER_MAX:
                        rep.fail("gloss_oversize",
                                 f"{where}: gloss records exceed {GATHER_MAX}",
                                 block.target())
                        block.broken = True
                        continue
                    block.gloss.extend(row["records"])
                    block.gloss_chunks += 1
                    block.last_gloss_records = len(row["records"])
                    continue
            if block is not None:
                _finalize(block, frameset, materials, gloss, lights, rep)
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
    _finalize_tex(tex, rep)
    return views, materials, gloss, lights, tex


def _scan_tex(tokens, where, lineno, tex, phase, rep):
    """One grammatical LEVELTEX row; returns the new phase. Structural checks
    (counts, hash equality already rejected at parse time) go to finalize."""
    sub = tokens[1]
    try:
        if sub == "begin":
            row = parse_tex_begin(tokens)
        elif sub == "image":
            row = parse_tex_image(tokens)
        elif sub == "ready":
            row = parse_tex_ready(tokens)
        elif sub == "unload":
            row = parse_tex_unload(tokens)
        else:
            raise ParseError(f"unknown LEVELTEX {sub!r}")
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", where)
        tex["broken"] = True
        return phase
    if sub == "begin":
        if phase != 0:
            rep.fail("tex_row_out_of_order", f"{where}: second LEVELTEX begin", where)
            tex["broken"] = True
            return phase
        tex["begin"] = row
        return 1
    if sub == "image":
        if phase != 1:
            rep.fail("tex_row_out_of_order",
                     f"{where}: LEVELTEX image outside the begin..ready window", where)
            tex["broken"] = True
            return phase
        if row["id"] != len(tex["images"]):
            rep.fail("tex_id_order",
                     f"{where}: image id {row['id']} != expected {len(tex['images'])} "
                     f"(dense ordered ids required)", where)
            tex["broken"] = True
            return phase
        if row["width"] < 1 or row["height"] < 1 or row["mips"] < 1 or row["bytes"] < 1:
            rep.fail("tex_image_range", f"{where}: image {row['id']} carries a zero "
                     f"extent, mip or byte count", where)
            tex["broken"] = True
            return phase
        tex["images"].append(row)
        return phase
    if sub == "ready":
        if phase != 1:
            rep.fail("tex_row_out_of_order",
                     f"{where}: LEVELTEX ready without a collecting begin", where)
            tex["broken"] = True
            return phase
        tex["ready"] = row
        tex["ready_line"] = lineno
        return 2
    if phase != 2:  # unload
        rep.fail("tex_row_out_of_order",
                 f"{where}: LEVELTEX unload outside the post-ready window", where)
        tex["broken"] = True
        return phase
    tex["unload"] = row
    return 3


def _finalize_tex(tex, rep):
    if tex.pop("broken", False):
        return
    if tex["begin"] is None:
        rep.fail("tex_missing", "no LEVELTEX begin row in the log", "log")
        return
    if tex["ready"] is None:
        rep.fail("tex_incomplete", "no LEVELTEX ready row after LEVELTEX begin", "log")
        return
    images = len(tex["images"])
    if tex["ready"]["count"] != images:
        rep.fail("tex_counts_mismatch",
                 f"LEVELTEX ready count {tex['ready']['count']} != {images} image rows",
                 "log")
    if tex["begin"]["textures"] != images:
        rep.fail("tex_counts_mismatch",
                 f"LEVELTEX begin textures {tex['begin']['textures']} != {images} "
                 f"image rows", "log")
    mips = sum(image["mips"] for image in tex["images"])
    total = sum(image["bytes"] for image in tex["images"])
    if tex["ready"]["mips"] != mips:
        rep.fail("tex_counts_mismatch",
                 f"LEVELTEX ready mips {tex['ready']['mips']} != image sum {mips}", "log")
    if tex["ready"]["bytes"] != total:
        rep.fail("tex_counts_mismatch",
                 f"LEVELTEX ready bytes {tex['ready']['bytes']} != image sum {total}",
                 "log")
    if tex["unload"] is not None and tex["unload"]["count"] != images:
        rep.fail("tex_counts_mismatch",
                 f"LEVELTEX unload count {tex['unload']['count']} != {images} image rows",
                 "log")


def _gather_lightdata(tokens, block, rep, where):
    try:
        row = parse_lightdata_row(tokens)
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", block.target())
        block.broken = True
        return
    if block.light_last_len is not None and block.light_last_len < LIGHT_CHUNK_WORDS:
        rep.fail("lightdata_short_not_last",
                 f"{where}: light data chunk after a short chunk", block.target())
        block.broken = True
        return
    if row["offset"] != len(block.light_words):
        rep.fail("lightdata_offset",
                 f"{where}: offset {row['offset']} != expected "
                 f"{len(block.light_words)}", block.target())
        block.broken = True
        return
    if len(block.light_words) + len(row["words"]) > GATHER_MAX:
        rep.fail("lightdata_oversize",
                 f"{where}: light data words exceed {GATHER_MAX}", block.target())
        block.broken = True
        return
    block.light_words.extend(row["words"])
    block.light_chunks += 1
    block.light_last_len = len(row["words"])


def _finalize(block, frameset, materials, gloss, lights, rep):
    if block.row["play"] not in frameset:
        return
    target = block.target()
    if block.broken:
        return
    if not block.light_seen:
        rep.fail("light_missing", "no LEVELLIGHT row after the sampled view", target)
        return
    draws = block.row["draws"]
    if not block.words and draws != 0:
        rep.fail("data_missing", "sampled view has no LEVELGBMAT chunk", target)
        return
    if len(block.words) != draws:
        rep.fail("data_count_mismatch",
                 f"{len(block.words)} material words for {draws} draws", target)
        return
    if not block.gloss and draws != 0:
        rep.fail("gloss_missing", "sampled view has no LEVELGBGLOSS chunk", target)
        return
    if len(block.gloss) != draws:
        rep.fail("gloss_count_mismatch",
                 f"{len(block.gloss)} gloss records for {draws} draws", target)
        return
    if len(block.light_words) < LIGHT_WORDS_MIN:
        rep.fail("wetness_missing",
                 f"light receipt carries {len(block.light_words)} words, needs "
                 f"{LIGHT_WORDS_MIN} for the wetness word {LIGHT_WORD_WETNESS}", target)
        return
    key = block.key
    materials[key] = list(block.words)
    gloss[key] = list(block.gloss)
    lights[key] = list(block.light_words)


# --------------------------------------------------------------------------- records
def _validate_records(records, image_count, target, rep):
    """One level_gloss::validate over every record; True when all pass."""
    for index, record in enumerate(records):
        mode = record["mode"]
        slots = STAGE_SLOTS.get(mode)
        if slots is None:
            rep.fail("record_mode",
                     f"gloss record {index}: mode word {mode} is unknown", target)
            return False
        for slot in range(4):
            image = record["images"][slot]
            if slot < len(slots):
                if image == UNUSED or image >= image_count:
                    rep.fail("record_images",
                             f"gloss record {index} ({MODE_NAMES[mode]}): image slot "
                             f"{slot} carries {image:#010x}, expected a catalog id "
                             f"below {image_count}", target)
                    return False
            elif image != UNUSED:
                rep.fail("record_images",
                         f"gloss record {index} ({MODE_NAMES[mode]}): unused slot "
                         f"{slot} carries {image:#010x}, expected the unused sentinel",
                         target)
                return False
        scale = _f32(record["scale"])
        if mode in SCALE_MODES:
            if not math.isfinite(scale) or scale <= 0.0:
                rep.fail("record_scale",
                         f"gloss record {index} ({MODE_NAMES[mode]}): scale {scale!r} "
                         f"is not finite > 0", target)
                return False
        elif scale != 1.0:
            rep.fail("record_scale",
                     f"gloss record {index} ({MODE_NAMES[mode]}): scale {scale!r} "
                     f"is not exactly 1", target)
            return False
        dry = _f32(record["dry"])
        wet = _f32(record["wet"])
        if mode == MODE_FOLIAGE:
            for name, value in (("dry", dry), ("wet", wet)):
                if not math.isfinite(value) or value < 0.0 or value > 1.0:
                    rep.fail("record_dry_wet",
                             f"gloss record {index} (foliage): {name} {value!r} is not "
                             f"finite within [0, 1]", target)
                    return False
        elif dry != 0.0 or wet != 0.0:
            rep.fail("record_dry_wet",
                     f"gloss record {index} ({MODE_NAMES[mode]}): dry/wet "
                     f"{dry!r}/{wet!r} is not exactly zero", target)
            return False
    return True


# --------------------------------------------------------------------------- roots
def check_roots(dump_root, control_root, frames, pipset, rep):
    """Exact file-set check of both roots; returns {(play, view): paths} or None."""
    for what, root in (("dump", dump_root), ("control", control_root)):
        children = _list_live_dir(root, rep, None, what)
        if children is None:
            return None
        want_folders = sorted(f"f{play}" for play in frames)
        got = sorted(name for name in children
                     if name.startswith("f") and name[1:].isdigit())
        other = sorted(name for name in children
                       if not (name.startswith("f") and name[1:].isdigit()))
        if got != want_folders or other:
            prefix = "" if what == "dump" else "control_"
            missing = [name for name in want_folders if name not in got]
            extra = [name for name in got if name not in want_folders] + other
            if missing:
                rep.fail(prefix + "frame_dir_missing",
                         f"{what} root: missing folders {missing}", None)
            if extra:
                rep.fail(prefix + "extra_frame",
                         f"{what} root: unexpected entries {extra}", None)
            return None
    out = {}
    for play in frames:
        views_in_play = ["pip", "main"] if play in pipset else ["main"]
        dump_by_view = _folder_views(dump_root, play, views_in_play, True, rep)
        control_by_view = _folder_views(control_root, play, views_in_play, True, rep)
        if dump_by_view is None or control_by_view is None:
            return None
        for view in views_in_play:
            out[(play, view)] = {"dump": dump_by_view[view], "control": control_by_view[view]}
    return out


def _receipt_pair(dump_paths, control_paths, name, cap, rep, target):
    """Stream-compare one opaque receipt across the pair; returns its stats."""
    dump_entry, dump_problem = _lstat_regular(dump_paths[name])
    control_entry, control_problem = _lstat_regular(control_paths[name])
    if dump_problem is not None or control_problem is not None:
        rep.fail("raw_stat_error",
                 f"{name}: dump {dump_problem or 'ok'}, control {control_problem or 'ok'}",
                 target)
        return None
    if dump_entry.st_size > cap:
        rep.fail("receipt_oversize",
                 f"{name}: {dump_entry.st_size} bytes exceeds {cap}", target)
        return None
    if control_entry.st_size != dump_entry.st_size:
        rep.fail("receipt_byte_mismatch",
                 f"{name}: control {control_entry.st_size} bytes, dump "
                 f"{dump_entry.st_size} bytes", target)
        return None
    digest = hashlib.sha256()
    if not _stream_equal_hash(dump_paths[name], control_paths[name],
                              dump_entry.st_size, digest, rep, target, name):
        return None
    return {"bytes": dump_entry.st_size, "sha256": digest.hexdigest(), "identical": True}


def _plane_pair(dump_paths, control_paths, view, suffix, pixels, rep, target):
    """Read one fixed-size plane from both sides; returns (dump, control) bytes."""
    name = f"{view}.{suffix}"
    want = pixels * PLANE_BPP[suffix]
    data = _read_exact(dump_paths[name], name, want, rep, target)
    control = _read_exact(control_paths[name], f"control {name}", want, rep, target)
    if data is None or control is None:
        return None, None
    return data, control


# --------------------------------------------------------------------------- per-view
def _expected_foliage_byte(record, wetness):
    """The UNORM8 byte of the binary32 dry/wet lerp at the logged wetness."""
    dry = np.float32(_f32(record["dry"]))
    wet = np.float32(_f32(record["wet"]))
    gloss = dry + np.float32(wetness) * (wet - dry)
    gloss = float(np.clip(gloss, np.float32(0.0), np.float32(1.0)))
    return int(np.rint(np.float32(gloss) * np.float32(255.0)))


def _scene_structure(data, which, rep, target):
    """Finite nonnegative RGB and alpha exactly 1 on a scene plane."""
    scene = np.frombuffer(data, dtype="<f2").reshape(-1, 4).astype(np.float32)
    if not bool(np.isfinite(scene).all()):
        rep.fail("scene_nonfinite", f"{which} scene carries non-finite halves", target)
        return False
    if bool((scene[:, :3] < 0.0).any()):
        rep.fail("scene_negative_rgb",
                 f"{which} scene carries negative RGB components", target)
        return False
    if not bool((scene[:, 3] == 1.0).all()):
        rep.fail("scene_alpha_not_one",
                 f"{which} scene carries {int((scene[:, 3] != 1.0).sum())} pixels "
                 f"with alpha != 1", target)
        return False
    return True


def _analyze_view(play, view, view_row, words, records, light_words, paths,
                  image_count, width, height, pixels, rep):
    """Full pair check of one sampled view; returns its stats dict."""
    target = f"f{play}/{view}"
    dump_paths = paths["dump"]
    control_paths = paths["control"]
    stats = {"play": play, "view": view, "device_frame": view_row["dev"],
             "draws": view_row["draws"]}

    # Receipts: geometry receipts byte-identical, issued additionally parsed.
    receipts = {}
    for suffix in RECEIPT_SUFFIXES:
        receipt = _receipt_pair(dump_paths, control_paths, f"{view}.{suffix}",
                                RECEIPT_MAX_BYTES, rep, target)
        if receipt is None:
            return stats
        receipts[f"{view}.{suffix}"] = receipt
    if view == "main":
        receipt = _receipt_pair(dump_paths, control_paths, "main.hands",
                                RECEIPT_MAX_BYTES, rep, target)
        if receipt is None:
            return stats
        receipts["main.hands"] = receipt
    issued_name = f"{view}.issued"
    issued = _receipt_pair(dump_paths, control_paths, issued_name,
                           ISSUED_MAX_BYTES, rep, target)
    if issued is None:
        return stats
    receipts[issued_name] = issued
    rows = parse_issued(_read_exact(dump_paths[issued_name], issued_name,
                                    ISSUED_MAX_BYTES, rep, target,
                                    cap=ISSUED_MAX_BYTES), target, rep)
    if rows is None:
        return stats
    issued["rows"] = len(rows)
    if len(rows) != view_row["draws"]:
        rep.fail("receipt_count_mismatch",
                 f"{len(rows)} issued rows != {view_row['draws']} draws", target)
        return stats
    recomputed = fnv1a64_words(rows)
    if recomputed != view_row["digest"]:
        rep.fail("digest_recompute_mismatch",
                 f"recomputed {recomputed} != view {view_row['digest']}", target)
        return stats
    visuals = [row[1] for row in rows]
    seen = set()
    for visual in visuals:
        if visual in seen:
            rep.fail("ambiguous_visual",
                     f"visual {visual} appears twice in the issued receipt", target)
            return stats
        seen.add(visual)
    stats["issued"] = {"rows": len(rows), "unique_visuals": len(seen),
                       "digest": recomputed}
    stats["receipts"] = receipts

    # Byte-identical planes and the compared planes.
    planes = {}
    for suffix in ("id.raw", "depth.raw", "position.raw", "accum.raw"):
        data, control = _plane_pair(dump_paths, control_paths, view, suffix,
                                    pixels, rep, target)
        if data is None:
            return stats
        if data != control:
            rep.fail("pair_byte_mismatch",
                     f"{view}.{suffix}: first byte difference at offset "
                     f"{_common_prefix(data, control)}", target)
            return stats
        planes[suffix] = data
    for suffix in ("color.raw", "albedo.raw", "scene.raw"):
        data, control = _plane_pair(dump_paths, control_paths, view, suffix,
                                    pixels, rep, target)
        if data is None:
            return stats
        planes[suffix] = data
        planes[f"control.{suffix}"] = control
    stats["identical"] = {suffix: True for suffix in
                          ("id.raw", "depth.raw", "position.raw", "accum.raw")}

    # Wetness word 55 of the sampled view's lighting receipt.
    if len(light_words) < LIGHT_WORDS_MIN:
        rep.fail("wetness_missing",
                 f"light receipt carries {len(light_words)} words, needs "
                 f"{LIGHT_WORDS_MIN} for the wetness word {LIGHT_WORD_WETNESS}", target)
        return stats
    wetness = _f32(light_words[LIGHT_WORD_WETNESS])
    if not math.isfinite(wetness):
        rep.fail("wetness_nonfinite",
                 f"wetness word {LIGHT_WORD_WETNESS} is not finite", target)
        return stats
    stats["wetness"] = _num(wetness, 9)
    stats["wetness_bits"] = f"{light_words[LIGHT_WORD_WETNESS]:08x}"

    if not _validate_records(records, image_count, target, rep):
        return stats
    bindings_histogram = {}
    for record in records:
        name = MODE_NAMES.get(record["mode"], f"unknown {record['mode']}")
        bindings_histogram[name] = bindings_histogram.get(name, 0) + 1
    stats["bindings"] = {
        "records": len(records),
        "mode_histogram": bindings_histogram,
        "distinct_images": sorted({image for record in records
                                   for image in record["images"]
                                   if image != UNUSED}),
    }

    ids = np.frombuffer(planes["id.raw"], dtype="<u4")
    static = (ids > np.uint32(0)) & (ids < np.uint32(STATIC_ID_MAX))
    static_count = int(static.sum())
    stats["static_pixels"] = static_count
    stats["background_pixels"] = int((ids == np.uint32(0)).sum())
    stats["nonstatic_pixels"] = int((ids >= np.uint32(STATIC_ID_MAX)).sum())

    alb = np.frombuffer(planes["albedo.raw"], dtype=np.uint8).reshape(-1, 4)
    alb_ctrl = np.frombuffer(planes["control.albedo.raw"], dtype=np.uint8).reshape(-1, 4)
    rgb_equal = bool(np.array_equal(alb[:, :3], alb_ctrl[:, :3]))
    stats["albedo_rgb_identical"] = rgb_equal
    if not rgb_equal:
        difference = np.flatnonzero((alb[:, :3] != alb_ctrl[:, :3]).any(axis=1))
        rep.fail("albedo_rgb_mismatch",
                 f"{len(difference)} pixels changed albedo RGB, first at "
                 f"{int(difference[0])}", target)
    control_alpha_max = int(alb_ctrl[:, 3].max())
    stats["control_alpha_max"] = control_alpha_max
    if control_alpha_max:
        rep.fail("control_alpha_not_zero",
                 f"control albedo alpha reaches {control_alpha_max}, must be zero "
                 f"everywhere", target)
    outside_alpha = alb[~static, 3]
    outside_alpha_max = int(outside_alpha.max()) if outside_alpha.size else 0
    stats["outside_static_alpha_max"] = outside_alpha_max
    if outside_alpha_max:
        rep.fail("alpha_outside_static",
                 f"{int((alb[~static, 3] != 0).sum())} non-static pixels carry "
                 f"nonzero new albedo alpha, max {outside_alpha_max}", target)

    if static_count:
        lut = {visual: ordinal for ordinal, visual in enumerate(visuals)}
        clean = (ids[static] - np.uint32(1)).astype(np.int64)
        uniq, inverse = np.unique(clean, return_inverse=True)
        missing = [value for value in uniq.tolist() if value not in lut]
        if missing:
            rep.fail("unresolved_static_id",
                     f"{len(missing)} static visuals have no issued draw, "
                     f"e.g. {missing[:4]}", target)
            return stats
        ordinals = np.array([lut[value] for value in uniq.tolist()],
                            dtype=np.int64)[inverse]
        modes = np.array([record["mode"] for record in records], dtype=np.int64)
        pix_modes = modes[ordinals]
        alpha = alb[:, 3].astype(np.int64)

        flat = pix_modes == MODE_FLAT
        terrain_flat = pix_modes == MODE_TERRAINFLAT
        foliage = pix_modes == MODE_FOLIAGE
        textured = (pix_modes == MODE_BUMP) | (pix_modes == MODE_DETAIL) | \
            (pix_modes == MODE_DETAILBUMP) | (pix_modes == MODE_TERRAIN)

        flat_wrong = int((alpha[static][flat] != FLAT_BYTE).sum())
        stats["flat_wrong"] = flat_wrong
        if flat_wrong:
            rep.fail("flat_byte_mismatch",
                     f"{flat_wrong} flat pixels do not carry the constant "
                     f"{FLAT_BYTE}", target)
        terrain_wrong = int((alpha[static][terrain_flat] != TERRAINFLAT_BYTE).sum())
        stats["terrainflat_wrong"] = terrain_wrong
        if terrain_wrong:
            rep.fail("terrainflat_byte_mismatch",
                     f"{terrain_wrong} terrain-flat pixels do not carry "
                     f"{TERRAINFLAT_BYTE} (0.001f through UNORM8)", target)

        foliage_expected = np.full(len(records), -1, dtype=np.int64)
        for ordinal, record in enumerate(records):
            if record["mode"] == MODE_FOLIAGE:
                foliage_expected[ordinal] = _expected_foliage_byte(record, wetness)
        foliage_got = alpha[static][foliage]
        foliage_want = foliage_expected[ordinals[foliage]]
        deviation = np.abs(foliage_got - foliage_want)
        foliage_wrong = int((deviation > FOLIAGE_SLACK).sum())
        stats["foliage_wrong"] = foliage_wrong
        stats["foliage_max_deviation"] = int(deviation.max()) if len(deviation) else 0
        if foliage_wrong:
            rep.fail("foliage_byte_mismatch",
                     f"{foliage_wrong} foliage pixels deviate from the binary32 "
                     f"lerp byte by more than {FOLIAGE_SLACK} code "
                     f"(max deviation {int(deviation.max())})", target)

        textured_alpha = alpha[static][textured]
        stats["textured"] = {
            "pixels": int(textured.sum()),
            "nonzero": int((textured_alpha != 0).sum()),
            "min": int(textured_alpha.min()) if len(textured_alpha) else None,
            "max": int(textured_alpha.max()) if len(textured_alpha) else None,
            "histogram": {int(value): int(count) for value, count in
                          zip(*np.unique(textured_alpha, return_counts=True))}
            if len(textured_alpha) else {},
        }
        stats["constant"] = {
            "pixels": int((flat | foliage | terrain_flat).sum()),
            "positive": int((alpha[static][(flat | foliage)] > 0).sum()),
        }
        stats["mode_histogram"] = {MODE_NAMES.get(int(mode), f"unknown {mode}"):
                                   int((pix_modes == mode).sum())
                                   for mode in np.unique(pix_modes).tolist()}
    else:
        stats["flat_wrong"] = 0
        stats["terrainflat_wrong"] = 0
        stats["foliage_wrong"] = 0
        stats["foliage_max_deviation"] = 0
        stats["textured"] = {"pixels": 0, "nonzero": 0, "min": None, "max": None,
                             "histogram": {}}
        stats["constant"] = {"pixels": 0, "positive": 0}
        stats["mode_histogram"] = {}

    # Scene: structure on both sides, static RGB change against the control.
    scene_ok = _scene_structure(planes["scene.raw"], "dump", rep, target)
    scene_ok = _scene_structure(planes["control.scene.raw"], "control", rep,
                                target) and scene_ok
    new_scene = np.frombuffer(planes["scene.raw"], dtype="<u2").reshape(-1, 4)
    control_scene = np.frombuffer(planes["control.scene.raw"], dtype="<u2").reshape(-1, 4)
    if static_count:
        changed = int(((new_scene[static, :3] != control_scene[static, :3])
                       .any(axis=1)).sum())
    else:
        changed = 0
    stats["scene_changed_static_rgb"] = changed
    stats["complete"] = True

    color = np.frombuffer(planes["color.raw"], dtype=np.uint8).reshape(-1, 4)
    color_ctrl = np.frombuffer(planes["control.color.raw"], dtype=np.uint8).reshape(-1, 4)
    stats["color_changed_rgb"] = int(((color[:, :3] != color_ctrl[:, :3]).any(axis=1)).sum())
    return stats


# --------------------------------------------------------------------------- analysis
def analyze(log_path, dump_dir, control_dir, frames, pip, width, height):
    rep = Report()
    views, materials, gloss, lights, tex = scan_log(Path(log_path), frames, rep)
    image_count = len(tex["images"]) \
        if tex["ready"] is not None and not tex.get("broken") else 0
    paths = check_roots(Path(dump_dir), Path(control_dir), frames, set(pip), rep)

    pipset = set(pip)
    frameset = set(frames)
    expected = []
    for play in frames:
        if play in pipset:
            expected.append((play, "pip"))
        expected.append((play, "main"))
    sampled_keys = [(row["play"], row["view"]) for row in views
                    if row["play"] in frameset]
    if sampled_keys != expected:
        rep.fail("pair_view_sequence",
                 f"sampled LEVELIVE views {sampled_keys} != expected {expected}",
                 "pair")

    rows_by_key = {(row["dev"], row["view"]): row for row in views}
    view_stats = []
    if paths is not None:
        for play, view in expected:
            key = next((key for key, row in rows_by_key.items()
                        if row["play"] == play and row["view"] == view), None)
            if key is None or key not in materials or key not in gloss \
                    or (play, view) not in paths:
                continue
            stats = _analyze_view(play, view, rows_by_key[key], materials[key],
                                  gloss[key], lights.get(key, []),
                                  paths[(play, view)], image_count,
                                  width, height, width * height, rep)
            view_stats.append(stats)

    totals = {
        "views": len(view_stats),
        "static_pixels": sum(view.get("static_pixels", 0) for view in view_stats),
        "constant_positive": sum(view.get("constant", {}).get("positive", 0)
                                 for view in view_stats),
        "textured_nonzero": sum(view.get("textured", {}).get("nonzero", 0)
                                for view in view_stats),
        "scene_changed_static_rgb": sum(view.get("scene_changed_static_rgb", 0)
                                        for view in view_stats),
        "color_changed_rgb": sum(view.get("color_changed_rgb", 0)
                                 for view in view_stats),
    }
    expected_views = len(expected)
    if len(view_stats) == expected_views and \
            all(view.get("complete") for view in view_stats) and not rep.failures:
        if totals["static_pixels"] == 0:
            rep.fail("no_static_pixels", "no static pixel in any sampled view", "run")
        else:
            if totals["constant_positive"] == 0:
                rep.fail("no_positive_constant_gloss",
                         "no visible constant-mode static pixel with positive gloss",
                         "run")
            if totals["textured_nonzero"] == 0:
                rep.fail("no_textured_gloss",
                         "no visible textured-mode static pixel with nonzero gloss",
                         "run")
        if totals["scene_changed_static_rgb"] == 0:
            rep.fail("static_scene_unchanged",
                     "no static pixel changed scene RGB against the zero-gloss "
                     "control over the run", "run")

    ready = tex["ready"]
    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "ancestor": ANCESTOR,
        "parity_claimed": False,
        "note": PARITY_NOTE,
        "mode": "dump_against_zero_gloss_control",
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"log": str(log_path), "dump": str(dump_dir),
                   "control": str(control_dir), "frames": list(frames),
                   "pip": list(pip), "size": f"{width}x{height}",
                   "sampled_views": expected_views},
        "textures": {
            "begin": None if tex["begin"] is None else {
                "native": tex["begin"]["native"],
                "shaders": tex["begin"]["shaders"],
                "textures": tex["begin"]["textures"],
                "aniso": tex["begin"]["aniso"],
                "bias": _num(tex["begin"]["bias"]),
            },
            "images": len(tex["images"]),
            "ready": None if ready is None else {
                "count": ready["count"], "mips": ready["mips"], "bytes": ready["bytes"],
            },
            "unload": None if tex["unload"] is None else {"count": tex["unload"]["count"]},
            "source_verified_equal": True,
        },
        "requirements": {
            "sampled_views": len(view_stats),
            "static_pixels": totals["static_pixels"],
            "constant_positive_pixels": totals["constant_positive"],
            "textured_nonzero_pixels": totals["textured_nonzero"],
            "scene_changed_static_rgb": totals["scene_changed_static_rgb"],
        },
        "views": view_stats,
        "totals": totals,
        "failures": rep.failures,
        "warnings": rep.warnings,
    }


# --------------------------------------------------------------------------- CLI
def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Independent CPU validation of the N7 M1 LEVELGBGLOSS static gloss "
                    "stream: one deferred dump and one log against one earlier deferred "
                    "zero-gloss control root.")
    ap.add_argument("--log", required=True,
                    help="engine log with LEVELTEX/LEVELIVE/LEVELGBMAT/LEVELGBGLOSS rows")
    ap.add_argument("--dump", required=True, help="native deferred gloss live root")
    ap.add_argument("--control", required=True,
                    help="earlier deferred zero-gloss live root of the same level")
    ap.add_argument("--frames", required=True,
                    help="comma-separated sampled plays, e.g. 80,250,251")
    ap.add_argument("--pip", default="",
                    help="comma-separated sampled pip plays, subset of --frames")
    ap.add_argument("--size", required=True, help="native size WxH, e.g. 2560x1440")
    ap.add_argument("--output", help="write the JSON report here instead of stdout")
    args = ap.parse_args(argv)
    try:
        frames = _parse_frames(args.frames)
        pip = _parse_frames(args.pip) if args.pip.strip() else []
        if set(pip) - set(frames):
            raise InputError("--pip plays must be a subset of --frames")
        width, height = _parse_size(args.size)
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    report = analyze(args.log, args.dump, args.control, frames, pip, width, height)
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
          f"{len(report['warnings'])} warnings, {len(report['views'])} sampled views)",
          file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())
