#!/usr/bin/env python3
"""Independent CPU validator for the N7 M1 static material stream.

Author: Muse Code (Muse Spark, T3 Code)

Checks one decorated level-live engine log (--log) against one native
deferred live dump root (--dump) for the sampled plays. The log carries the
frozen LEVELIVE view grammar (see inputs.py) plus one LEVELLIGHT summary per
accepted view and the sampled static material receipt as ordered LEVELGBMAT
chunks::

  LEVELGBMAT <dev> <main|pip> <firstWordDecimal> <1..16 lowercase hex8 words>

Each word is the float32 bits of one per-draw material factor m. The dump
carries, per sampled view, ``<view>.id.raw`` (R32_UINT), ``<view>.position.raw``
(RGBA16F) and ``<view>.issued`` (dense decimal ten-word LF rows: ordinal,
visual, material, vb, ib, stride, baseVertex, vertexCount, firstIndex,
indexCount).

Every static pixel (``0 < id < 0x80000000``) identifies ``visual = id - 1`` and
must resolve to exactly one issued draw. The expected packed nibble comes from
the logged factor through the FXC packing rule ``trunc(m * 23.25f) & 31`` in
float32, and must equal the nibble stored in the float32 bits of the half
alpha of ``position.raw``::

  got = ((bits >> 21) & 15) + ((bits >> 31) << 4)

All static pixels are compared exactly; there are no tolerances. The run also
requires at least one visible static pixel with a nonzero nibble, and rejects
a word stream that still matches after a rotation by one (an insensitive
check) or that is all zero on both sides.

Python 3.11 standard library + NumPy. No D3D/DXGI/Vulkan or engine APIs.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import stat
import struct
import sys
from pathlib import Path

import numpy as np

TOOL = "level_lighting_materials"
AUTHOR = "Muse Code (Muse Spark, T3 Code)"
CONTRACT = "N7 M1 static material stream (LEVELGBMAT)"
ANCESTOR = "8719b5a5c"
PARITY_NOTE = ("Validates the sampled static material words against the dump's "
               "id/position planes and issued receipts; it proves no original "
               "material source assignment, surface behaviour or image parity.")

MAX_DIM = 16384
MAX_PIXELS = 33554432
MAX_FRAMES = 16
MAX_LINE = 4096
RECEIPT_MAX_BYTES = 1 << 24  # 16 MiB, far above any legitimate text receipt
ISSUED_WORDS = 10
CHUNK_WORDS = 16
U32_MAX = 0xFFFFFFFF
STATIC_ID_MAX = 0x80000000
FXC_SCALE = np.float32(23.25)
M_MAX = 4.0 / 3.0

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = (1 << 64) - 1

PREFIX_RE = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[\d+\] +")
U32_RE = re.compile(r"(?:0|[1-9][0-9]*)")
HEX16_RE = re.compile(r"[0-9a-f]{16}")
HEX8_RE = re.compile(r"[0-9a-f]{8}")
VIEW_TOKEN = ("main", "pip")
ERROR_MARKERS = ("LEVELIVE", "LEVELSKIN", "LEVELHANDS", "LEVELLIGHT",
                 "LEVELLIGHTDATA", "LEVELLIGHTBOOT", "LEVELGBMAT",
                 "LEVELSKINISSUE", "LEVELHANDSISSUE")


class InputError(Exception):
    """Bad caller input (CLI arguments). Exit code 2."""


class ParseError(ValueError):
    """One malformed row token sequence."""


class Report:
    def __init__(self):
        self.failures = []
        self.warnings = []

    def fail(self, code, detail, target=None):
        self.failures.append({"code": code, "target": target, "detail": detail})

    def warn(self, code, detail, target=None):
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


def _sector(token: str) -> int:
    if token == "-1":
        return -1
    return _u32(token, "sector")


def parse_view_row(tokens):
    if len(tokens) != 27 or tokens[1] != "view":
        raise ParseError(f"view row has {len(tokens)} tokens, expected 27")
    return {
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


def parse_material_row(tokens):
    if not 5 <= len(tokens) <= 4 + CHUNK_WORDS:
        raise ParseError(f"material row carries {len(tokens) - 4} words, "
                         f"expected 1..{CHUNK_WORDS}")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "offset": _u32(tokens[3], "word offset"),
        "words": [int(_hex8(token, f"data word {i}"), 16)
                  for i, token in enumerate(tokens[4:])],
    }


def fnv1a64_words(rows) -> str:
    state = FNV_OFFSET
    for row in rows:
        for value in row:
            for shift in (0, 8, 16, 24):
                state ^= (value >> shift) & 0xFF
                state = (state * FNV_PRIME) & MASK64
    return f"{state:016x}"


def _num(value, digits=6):
    if value is None:
        return None
    number = float(value)
    if not math.isfinite(number):
        return None
    return round(number, digits)


# --------------------------------------------------------------------------- log scan
class Block:
    """One accepted LEVELIVE view row and the lighting/material rows after it."""

    def __init__(self, row, index):
        self.row = row
        self.index = index
        self.key = (row["dev"], row["view"])
        self.light_seen = False
        self.words = []
        self.chunks = 0
        self.last_chunk_len = None
        self.broken = False
        self.data_after_gbmat = False

    def target(self):
        row = self.row
        return f"dev {row['dev']} {row['view']} (play {row['play']})"


def scan_log(path, frames, rep):
    """Parse the log. Returns (views, materials); every problem goes to rep.

    views: LEVELIVE rows in log order. materials: {(dev, view): [words]}
    for sampled views only, in strict chunk order.
    """
    views = []
    materials = {}
    try:
        handle = open(path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
        return views, materials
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
                if marker not in ERROR_MARKERS and marker != "LEVELGBMAT":
                    continue
                if len(tokens) >= 2 and tokens[1] == "error":
                    if marker in ERROR_MARKERS or marker == "LEVELGBMAT":
                        rep.fail("marker_error", f"{where}: {' '.join(tokens)}", where)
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
                    if block is not None:
                        _finalize(block, frameset, materials, rep)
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
                if marker in ("LEVELSKIN", "LEVELHANDS", "LEVELLIGHTBOOT",
                              "LEVELSKINISSUE", "LEVELHANDSISSUE"):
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
                    if block.last_chunk_len is not None and block.last_chunk_len < CHUNK_WORDS:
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
                    block.words.extend(row["words"])
                    block.chunks += 1
                    block.last_chunk_len = len(row["words"])
                    continue
            if block is not None:
                _finalize(block, frameset, materials, rep)
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
    return views, materials


def _finalize(block, frameset, materials, rep):
    if block.row["play"] not in frameset:
        return
    target = block.target()
    if block.broken:
        return
    if not block.light_seen:
        rep.fail("light_missing", "no LEVELLIGHT row after the sampled view", target)
        return
    if not block.words and block.row["draws"] != 0:
        rep.fail("data_missing", "sampled view has no LEVELGBMAT chunk", target)
        return
    if len(block.words) != block.row["draws"]:
        rep.fail("data_count_mismatch",
                 f"{len(block.words)} material words for {block.row['draws']} draws",
                 target)
        return
    materials[block.key] = list(block.words)


# --------------------------------------------------------------------------- dump access
def _safe_child(directory, name, rep, target):
    path = directory / name
    try:
        link = os.lstat(path)
    except OSError as error:
        rep.fail("raw_stat_error", f"{name}: {error}", target)
        return None, None
    if stat.S_ISLNK(link.st_mode):
        rep.fail("symlink_raw", f"{name}: symlink", target)
        return None, None
    try:
        resolved = path.resolve()
    except OSError as error:
        rep.fail("raw_stat_error", f"{name}: {error}", target)
        return None, None
    try:
        real_dir = directory.resolve()
    except OSError as error:
        rep.fail("raw_stat_error", f"{directory}: {error}", target)
        return None, None
    if resolved.parent != real_dir:
        rep.fail("path_outside_dir", f"{name} resolves outside the live root", target)
        return None, None
    return path, link


def check_dump_root(root, frames, pipset, width, height, rep):
    """Stat the dump root; returns {(play, view): {name: path}} or None."""
    pixels = width * height
    try:
        entry = os.lstat(root)
    except OSError as error:
        rep.fail("dir_missing", f"dump root {root}: {error}", "dump")
        return None
    if stat.S_ISLNK(entry.st_mode):
        rep.fail("dir_missing", f"dump root {root} is a symlink", "dump")
        return None
    if not stat.S_ISDIR(entry.st_mode):
        rep.fail("dir_not_regular", f"dump root {root} is not a directory", "dump")
        return None
    try:
        children = {child.name: child for child in os.scandir(root)}
    except OSError as error:
        rep.fail("dir_missing", f"dump root {root}: {error}", "dump")
        return None
    want = {f"f{play}" for play in frames}
    for name, child in children.items():
        try:
            is_link = child.is_symlink()
        except OSError as error:
            rep.fail("raw_stat_error", f"{name}: {error}", "dump")
            return None
        if is_link or not name.startswith("f") or name not in want:
            rep.fail("extra_frame" if not is_link and name.startswith("f") else "symlink_raw",
                     f"unexpected dump root entry {name}", "dump")
            return None
        if not child.is_dir(follow_symlinks=False):
            rep.fail("frame_dir_missing", f"{name} is not a directory", f"f{name}")
            return None
    missing = [name for name in want if name not in children]
    if missing:
        rep.fail("frame_dir_missing", f"missing frame directories {sorted(missing)}",
                 "dump")
        return None
    out = {}
    for play in frames:
        folder = root / f"f{play}"
        views = ["main"] + (["pip"] if play in pipset else [])
        for view in views:
            for suffix in ("id.raw", "position.raw", "issued"):
                name = f"{view}.{suffix}"
                target = f"f{play}/{view}"
                path, entry = _safe_child(folder, name, rep, target)
                if path is None:
                    return None
                if not stat.S_ISREG(entry.st_mode):
                    rep.fail("raw_stat_error",
                             f"{target}/{name}: not a regular file", target)
                    return None
                if suffix == "issued":
                    if entry.st_size == 0:
                        rep.fail("issued_empty", f"{target}/{name} is empty", target)
                        return None
                    if entry.st_size > RECEIPT_MAX_BYTES:
                        rep.fail("issued_oversize",
                                 f"{target}/{name}: {entry.st_size} bytes exceeds "
                                 f"{RECEIPT_MAX_BYTES}", target)
                        return None
                else:
                    want_bytes = pixels * (4 if suffix == "id.raw" else 8)
                    if entry.st_size != want_bytes:
                        rep.fail("raw_size_mismatch",
                                 f"{target}/{name}: {entry.st_size} bytes on disk, "
                                 f"expected {want_bytes}", target)
                        return None
                try:
                    data = path.read_bytes()
                except OSError as error:
                    rep.fail("raw_read_error", f"{target}/{name}: {error}", target)
                    return None
                if len(data) != entry.st_size:
                    rep.fail("raw_read_error",
                             f"{target}/{name}: read {len(data)} bytes, stat said "
                             f"{entry.st_size}", target)
                    return None
                out.setdefault((play, view), {})[suffix] = data
    return out


# --------------------------------------------------------------------------- issued receipts
def parse_issued(data, target, rep):
    """Strict dense ten-word decimal LF receipt; returns the row list or None."""
    if b"\r" in data:
        rep.fail("issued_malformed", "carriage return in receipt", target)
        return None
    if not data.endswith(b"\n"):
        rep.fail("issued_malformed", "missing trailing LF", target)
        return None
    try:
        text = data[:-1].decode("ascii")
    except UnicodeDecodeError:
        rep.fail("issued_malformed", "non-ascii receipt", target)
        return None
    rows = []
    for index, line in enumerate(text.split("\n")):
        if not line:
            rep.fail("issued_malformed", f"blank row {index}", target)
            return None
        parts = line.split(" ")
        if len(parts) != ISSUED_WORDS:
            rep.fail("issued_malformed",
                     f"row {index} has {len(parts)} words, expected {ISSUED_WORDS}",
                     target)
            return None
        values = []
        for token in parts:
            try:
                values.append(_u32(token, "receipt word"))
            except ParseError as error:
                rep.fail("issued_malformed", f"row {index}: {error}", target)
                return None
        if values[0] != index:
            rep.fail("issued_non_dense_ordinal",
                     f"row {index} carries ordinal {values[0]}", target)
            return None
        rows.append(tuple(values))
    return rows


# --------------------------------------------------------------------------- per-view validation
def _validate_view(play, view, words, files, view_row, rep):
    """Pixel-exact material check of one sampled view; returns the sample dict."""
    target = f"f{play}/{view}"
    rows = parse_issued(files["issued"], target, rep)
    if rows is None:
        return None
    if len(rows) != view_row["draws"]:
        rep.fail("receipt_count_mismatch",
                 f"{len(rows)} issued rows != {view_row['draws']} draws", target)
        return None
    recomputed = fnv1a64_words(rows)
    if recomputed != view_row["digest"]:
        rep.fail("digest_recompute_mismatch",
                 f"recomputed {recomputed} != view {view_row['digest']}", target)
        return None
    visuals = [row[1] for row in rows]
    seen = set()
    for visual in visuals:
        if visual in seen:
            rep.fail("ambiguous_visual",
                     f"visual {visual} appears twice in the issued receipt", target)
            return None
        seen.add(visual)
    if view_row["width"] * view_row["height"] != len(files["id.raw"]) // 4:
        rep.fail("size_mismatch",
                 f"view {view_row['width']}x{view_row['height']} != --size plane",
                 target)
        return None

    word_array = np.array(words, dtype="<u4")
    m = word_array.view("<f4").astype(np.float64)
    if not bool(np.isfinite(m).all()):
        bad = int((~np.isfinite(m)).sum())
        rep.fail("material_nonfinite", f"{bad} non-finite material factors", target)
        return None
    if bool(((m < 0.0) | (m > M_MAX)).any()):
        bad = int(((m < 0.0) | (m > M_MAX)).sum())
        rep.fail("material_out_of_range",
                 f"{bad} material factors outside [0, 4/3]", target)
        return None
    m32 = word_array.view("<f4")
    with np.errstate(invalid="ignore"):
        q = (m32 * FXC_SCALE).astype(np.int32) & 31

    ids = np.frombuffer(files["id.raw"], dtype="<u4")
    static = (ids > np.uint32(0)) & (ids < np.uint32(STATIC_ID_MAX))
    static_count = int(static.sum())
    clean = (ids[static] - np.uint32(1)).astype(np.int64)
    lut = dict(zip(visuals, (int(v) for v in q)))
    missing = set(np.unique(clean).tolist()) - seen if static_count else set()
    if missing:
        rep.fail("unresolved_static_id",
                 f"{len(missing)} static visuals have no issued draw, "
                 f"e.g. {sorted(missing)[:4]}", target)
        return None
    uniq, inverse = (np.unique(clean, return_inverse=True) if static_count
                     else (np.array([], dtype=np.int64), np.array([], dtype=np.int64)))
    expected = np.array([lut[v] for v in uniq.tolist()],
                        dtype=np.int64)[inverse] if static_count else np.array([], dtype=np.int64)

    pos = np.frombuffer(files["position.raw"], dtype="<f2").reshape(-1, 4)
    alpha_f32 = pos[static, 3].astype("<f4").view("<u4").astype(np.int64)
    got = ((alpha_f32 >> 21) & 15) + ((alpha_f32 >> 31) << 4)

    wrong = int((got != expected).sum()) if static_count else 0
    nonzero = int((expected != 0).sum()) if static_count else 0
    rolled = np.roll(q, 1)
    rolled_lut = dict(zip(visuals, (int(v) for v in rolled)))
    expected_rolled = (np.array([rolled_lut[v] for v in uniq.tolist()],
                                dtype=np.int64)[inverse] if static_count
                       else np.array([], dtype=np.int64))
    wrong_rotated = int((expected_rolled != got).sum()) if static_count else 0

    if wrong:
        first = np.flatnonzero(got != expected)[:4].tolist()
        rep.fail("corrupt_material",
                 f"{wrong} static pixels mismatch the logged words, "
                 f"e.g. pixel {first}", target)
    histogram = {int(k): int(c) for k, c in zip(*np.unique(got, return_counts=True))} \
        if static_count else {}
    sample = {
        "play": play,
        "view": view,
        "device_frame": view_row["dev"],
        "draws": len(rows),
        "digest": recomputed,
        "static_pixels": static_count,
        "background_pixels": int((ids == np.uint32(0)).sum()),
        "nonstatic_pixels": int(((ids >= np.uint32(STATIC_ID_MAX))).sum()),
        "visible_visuals": len(uniq),
        "wrong": wrong,
        "wrong_if_zero": nonzero,
        "wrong_if_rotated": wrong_rotated,
        "material_histogram": histogram,
        "m_min": _num(float(np.min(m))) if len(m) else None,
        "m_max": _num(float(np.max(m))) if len(m) else None,
        "ok": wrong == 0,
    }
    sample["values_digest"] = hashlib.sha256(word_array.tobytes()).hexdigest()
    return sample


# --------------------------------------------------------------------------- analysis
def _parse_frames(text):
    out = []
    for part in text.split(","):
        part = part.strip()
        if not part.isdigit():
            raise InputError(f"--frames must be a comma-separated list of "
                             f"non-negative integers, got {part!r}")
        value = int(part)
        if value >= U32_MAX:
            raise InputError(f"--frames entry {part!r} reaches UINT32_MAX")
        out.append(value)
    if not out:
        raise InputError("--frames must not be empty")
    if len(out) > MAX_FRAMES:
        raise InputError(f"--frames carries {len(out)} plays, at most {MAX_FRAMES}")
    if len(set(out)) != len(out):
        raise InputError("--frames must not repeat a play")
    return out


def _parse_size(text):
    match = re.match(r"^(\d+)x(\d+)$", text.strip())
    if not match or int(match.group(1)) <= 0 or int(match.group(2)) <= 0:
        raise InputError(f"--size must look like WxH with positive integers, got {text!r}")
    width, height = int(match.group(1)), int(match.group(2))
    if width > MAX_DIM or height > MAX_DIM:
        raise InputError(f"--size {width}x{height} exceeds the {MAX_DIM} native axis bound")
    if width * height > MAX_PIXELS:
        raise InputError(f"--size {width}x{height} exceeds the {MAX_PIXELS} native pixel bound")
    return width, height


def analyze(log_path, dump_path, frames, pip, width, height):
    rep = Report()
    views, materials = scan_log(Path(log_path), frames, rep)
    files = check_dump_root(Path(dump_path), frames, set(pip), width, height, rep)

    pipset = set(pip)
    expected = []
    for play in frames:
        if play in pipset:
            expected.append((play, "pip"))
        expected.append((play, "main"))
    sampled_keys = [(row["play"], row["view"]) for row in views if row["play"] in set(frames)]
    if sampled_keys != expected:
        rep.fail("pair_view_sequence",
                 f"sampled LEVELIVE views {sampled_keys} != expected {expected}",
                 "pair")

    rows_by_key = {(row["dev"], row["view"]): row for row in views}
    samples = []
    if files is not None:
        for play, view in expected:
            target = f"f{play}/{view}"
            key = next((key for key, row in rows_by_key.items()
                        if row["play"] == play and row["view"] == view), None)
            if key is None or key not in materials or (play, view) not in files:
                continue
            sample = _validate_view(play, view, materials[key], files[(play, view)],
                                    rows_by_key[key], rep)
            if sample is not None:
                samples.append(sample)

    total_wrong_rotated = sum(sample["wrong_if_rotated"] for sample in samples)
    total_nonzero = sum(sample["wrong_if_zero"] for sample in samples)
    total_static = sum(sample["static_pixels"] for sample in samples)
    if samples and not rep.failures:
        if total_static == 0:
            rep.fail("no_static_pixels", "no static pixel in any sampled view", "run")
        elif total_nonzero == 0:
            rep.fail("all_zero_material",
                     "every visible static pixel maps to material 0", "run")
        elif total_wrong_rotated == 0:
            rep.fail("rotated_words_match",
                     "words rotated by one still match every static pixel", "run")

    histogram = {}
    for sample in samples:
        for key, count in sample["material_histogram"].items():
            histogram[key] = histogram.get(key, 0) + count
    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "mode": "log_against_dump",
        "parity_claimed": False,
        "note": PARITY_NOTE,
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"log": str(log_path), "dump": str(dump_path),
                   "frames": list(frames), "pip": list(pip),
                   "size": f"{width}x{height}",
                   "sampled_views": len(expected)},
        "requirements": {"sampled_views": len(samples),
                         "static_pixels": total_static,
                         "distinct_nibbles": sorted(histogram)},
        "material_histogram": histogram,
        "samples": samples,
        "failures": rep.failures,
        "warnings": rep.warnings,
    }


# --------------------------------------------------------------------------- CLI
def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Independent CPU validation of the N7 M1 LEVELGBMAT static "
                    "material stream in one log against one deferred dump.")
    ap.add_argument("--log", required=True, help="engine log with LEVELGBMAT rows")
    ap.add_argument("--dump", required=True, help="native deferred live root")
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
    report = analyze(args.log, args.dump, frames, pip, width, height)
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
