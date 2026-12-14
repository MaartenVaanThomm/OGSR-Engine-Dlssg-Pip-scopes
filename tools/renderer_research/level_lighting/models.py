#!/usr/bin/env python3
"""Independent CPU verifier for the N7 M1 animated surface gate (LEVELMODEL).

Author: GLM 5.3 Flash (Z.ai, T3 Code)

Compares one native deferred live dump (--dump) of a sampled animated-surface
run against one matched deferred neutral live root (--control) of the same
level and validates one decorated engine log (--log) that carries, in this
order per view:

  LEVELIVE view       the frozen sampled view grammar (see materials.py);
                      sampled views appear as the ordered --frames list with
                      pip before main
  LEVELBRDF           exactly one per sampled view, before that view's
                      model rows (word semantics stay direct.py property)
  LEVELMODELGEOM      geometry declarations per pinned source block, including
                      preplay first use: hash16 plus decimal rows/repaired/
                      nonfinite counters. Every declaration row counts against
                      the 4096-declaration and 256 MiB caps (equal hashes do
                      not deduplicate); a re-declaration must repeat the row
                      count while repaired/nonfinite may differ, and a
                      binding's declaration must precede its use in the log
  LEVELMODEL          after the view's LEVELBRDF and before the next view,
                      grouped rigid, skin, hands in that order, dense ordinals
                      within each kind: dev view kind ordinal mode geomHash16
                      nine float-bit words (material, scale, parallax and the
                      six hemisphere weights) and six texture hashes

Byte-identical across the pair: issued, trees, rigid, skin, main.hands,
id.raw, depth.raw and, when present, sky.raw/weather.raw. The compared planes
albedo.raw, position.raw, accum.raw, scene.raw and color.raw must stay
exactly equal outside the animated pixels -- the pixels carrying a
rigid/skin/hands id tag (0x80000000 / 0xc0000000 / 0xe0000000, hands main
only) whose ordinal resolves to an actual receipt draw. Every animated
pixel's position alpha must carry its binding's material code
trunc(float32(material) * 23.25) & 31, Flat/Aref animated pixels carry gloss
byte 2, and the run needs changed albedo RGB plus changed display over
animated pixels and a visible witness for each of rigid, skin and hands.
Receipts are parsed exactly: rigid rows of 46 little-endian uint32 words,
skin and main hands rows of 47 + 24 * boneCount words (level_skin.h layout),
checking truncation, dense ordinals, bounds and counts, including draws with
no visible pixels.

The default calibration runs before the animated alpha checks: identity of
the shared bytes and exactness outside animated pixels is the acceptance
gate, and the animated-pixel rules only interpret calibrated pairs. This tool
validates no image files, decodes no textures and claims no source parity.

Python 3.11 standard library + NumPy. No D3D/DXGI/Vulkan or engine APIs.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import sys
from pathlib import Path

import numpy as np

import direct
import inputs
from deferred import (
    PLANE_BPP,
    RECEIPT_MAX_BYTES,
    WEATHER_SUFFIXES,
    _common_prefix,
    _expected_names,
    _folder_views,
    _list_live_dir,
    _lstat_regular,
    _read_exact,
    _stream_equal_hash,
)
from gbuffer import decode_hemi_mtl, decode_position_plane
from materials import (
    ERROR_MARKERS as BASE_ERROR_MARKERS,
    FXC_SCALE,
    InputError,
    M_MAX,
    MAX_FRAMES,
    MAX_LINE,
    MAX_PIXELS,
    ParseError,
    Report,
    _hex16,
    _hex8,
    _num,
    _parse_frames,
    _parse_size,
    _u32,
    _view_token,
    parse_view_row,
    PREFIX_RE,
)

TOOL = "level_lighting_models"
AUTHOR = "GLM 5.3 Flash (Z.ai, T3 Code)"
CONTRACT = "N7 M1 animated surface calibration gate (LEVELMODEL)"
ANCESTOR = "fb7b5519b"
PARITY_NOTE = ("Validates the LEVELMODEL/LEVELMODELGEOM rows, the rigid/skin/hands "
               "receipt grammar, the pair calibration and the animated-pixel material "
               "and gloss bytes; it proves no image decoding, textured UV sampling "
               "or source parity.")

ERROR_MARKERS = tuple(BASE_ERROR_MARKERS) + ("LEVELBRDF", "LEVELMODEL",
                                             "LEVELMODELGEOM")

KINDS = ("rigid", "skin", "hands")
RIGID_TAG = 0x80000000
SKIN_TAG = 0xC0000000
HANDS_TAG = 0xE0000000
MODE_NAMES = {1: "Flat", 2: "Aref", 3: "Bump", 4: "Classic", 5: "DetailClassic",
              6: "BumpPN", 7: "DetailPN", 8: "Hud", 9: "HudPN"}
STAGE_COUNT = {1: 1, 2: 1, 3: 2, 4: 3, 5: 6, 6: 2, 7: 5, 8: 2, 9: 2}
DETAIL_SCALE_MODES = (5, 7)
PARALLAX_MODES = (4, 5)
FLAT_AREF_MODES = (1, 2)
FLAT_GLOSS_BYTE = 2

RIGID_RECEIPT_WORDS = 46
SKIN_RECEIPT_WORDS = 47
WORDS_PER_BONE = 24
MAX_VERTICES = 65536
MAX_BONES = 128
MAX_INFLUENCES = 4
MAX_DRAWS = 4096
GEOM_MAX_ROWS = 1048576
GEOM_ROW_BYTES = 32
GEOM_BUDGET_BYTES = 1 << 28  # 256 MiB cumulative at 32 B/row
MAX_GEOM_DECLARATIONS = 4096
GATHER_MAX = 1 << 15  # caps per-view gathered LEVELMODEL rows far above any real view
HASH_SAMPLE_LIMIT = 32
IDENTICAL_SUFFIXES = ("issued", "trees", "rigid", "skin")
COMPARED_SUFFIXES = ("position.raw", "accum.raw", "scene.raw", "color.raw")


def _f32(bits: int) -> float:
    return float(np.array([bits & 0xFFFFFFFF], dtype="<u4").view("<f4")[0])


def _material_code(material_bits: int) -> int:
    """trunc(float32(material) * 23.25) & 31 in binary32 arithmetic."""
    value = np.array([material_bits & 0xFFFFFFFF], dtype="<u4").view("<f4")[0]
    return int(np.float32(value * FXC_SCALE)) & 31


# --------------------------------------------------------------------------- rows
def parse_geom_row(tokens):
    """LEVELMODELGEOM <hash16> <rows> <repaired> <nonfinite>."""
    if len(tokens) != 5:
        raise ParseError(f"geom row has {len(tokens)} tokens, expected 5")
    return {
        "hash": _hex16(tokens[1], "geometry hash"),
        "rows": _u32(tokens[2], "geometry rows"),
        "repaired": _u32(tokens[3], "repaired rows"),
        "nonfinite": _u32(tokens[4], "nonfinite rows"),
    }


def parse_model_row(tokens):
    """LEVELMODEL dev view kind ordinal mode geomHash16 9 hex8 words 6 hex16 hashes."""
    if len(tokens) != 22:
        raise ParseError(f"model row has {len(tokens)} tokens, expected 22")
    kind = tokens[3]
    if kind not in KINDS:
        raise ParseError(f"model kind {kind!r} is not rigid|skin|hands")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "kind": kind,
        "ordinal": _u32(tokens[4], "ordinal"),
        "mode": _u32(tokens[5], "mode"),
        "geom": _hex16(tokens[6], "geometry hash"),
        "floats": [int(_hex8(tokens[7 + i], f"float word {i}"), 16)
                   for i in range(9)],
        "tex": [_hex16(tokens[16 + i], f"texture hash {i}") for i in range(6)],
    }


# --------------------------------------------------------------------------- log scan
class Block:
    """One accepted LEVELIVE view row and the model rows that follow it."""

    def __init__(self, row, index):
        self.row = row
        self.index = index
        self.key = (row["dev"], row["view"])
        self.brdf = None
        self.models = {kind: [] for kind in KINDS}
        self.kind_phase = 0
        self.broken = False

    def target(self):
        row = self.row
        return f"dev {row['dev']} {row['view']} (play {row['play']})"


def _accept_geom(tokens, where, geoms, rep):
    try:
        row = parse_geom_row(tokens)
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", where)
        return
    if row["rows"] < 1 or row["rows"] > GEOM_MAX_ROWS:
        rep.fail("geom_rows_range",
                 f"{where}: geometry {row['hash']} carries {row['rows']} rows, "
                 f"expected 1..{GEOM_MAX_ROWS}", where)
        return
    if not (0 <= row["nonfinite"] <= row["repaired"] <= row["rows"]):
        rep.fail("geom_counts_order",
                 f"{where}: geometry {row['hash']} counters rows={row['rows']} "
                 f"repaired={row['repaired']} nonfinite={row['nonfinite']} violate "
                 f"0 <= nonfinite <= repaired <= rows", where)
        return
    prior = geoms["decls"].get(row["hash"])
    if prior is not None:
        # Equal hashes do not deduplicate: every declaration row counts. A
        # re-declaration (level reload) must repeat the row count; repaired and
        # nonfinite may differ even when the sanitized output is identical.
        if prior["rows"] != row["rows"]:
            rep.fail("geom_conflict",
                     f"{where}: geometry {row['hash']} re-declared with "
                     f"{row['rows']} rows, previously {prior['rows']}", where)
            return
    elif geoms["distinct"] < MAX_GEOM_DECLARATIONS:
        geoms["decls"][row["hash"]] = {"rows": row["rows"]}
        geoms["distinct"] += 1
        if len(geoms["sample"]) < HASH_SAMPLE_LIMIT:
            geoms["sample"].append(row["hash"])
    geoms["declarations"] += 1
    geoms["total_rows"] += row["rows"]
    geoms["repaired"] += row["repaired"]
    geoms["nonfinite"] += row["nonfinite"]
    if geoms["declarations"] > MAX_GEOM_DECLARATIONS and not geoms["cap_failed"]:
        rep.fail("geom_declarations_exceeded",
                 f"{geoms['declarations']} geometry declarations exceed "
                 f"{MAX_GEOM_DECLARATIONS}", "log")
        geoms["cap_failed"] = True
    if geoms["total_rows"] * GEOM_ROW_BYTES > GEOM_BUDGET_BYTES and \
            not geoms["budget_failed"]:
        rep.fail("geom_budget",
                 f"{geoms['total_rows']} declared geometry rows at "
                 f"{GEOM_ROW_BYTES} B/row exceed {GEOM_BUDGET_BYTES} bytes", "log")
        geoms["budget_failed"] = True


def scan_log(path, frames, rep):
    """Parse the log. Returns (views, geoms, models, brdfs); problems go to rep.

    views: LEVELIVE rows in log order. geoms: geometry declaration accounting
    with O(1) bounded counters. models: {(dev, view): {kind: [rows]}} and
    brdfs: {(dev, view): row} for sampled views only.
    """
    views = []
    geoms = {"decls": {}, "sample": [], "declarations": 0, "distinct": 0,
             "total_rows": 0, "repaired": 0, "nonfinite": 0,
             "cap_failed": False, "budget_failed": False}
    models = {}
    brdfs = {}
    try:
        handle = open(path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
        return views, geoms, models, brdfs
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
                if marker == "LEVELMODELGEOM":
                    _accept_geom(tokens, where, geoms, rep)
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
                        _finalize_block(block, frameset, models, brdfs, rep)
                    key = (row["dev"], row["view"])
                    if key in seen_keys:
                        rep.fail("view_duplicate",
                                 f"{where}: dev {row['dev']} {row['view']} already "
                                 f"logged", where)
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
                            rep.fail("view_order",
                                     f"{where}: two pip views without a main", where)
                        pending_pip = (row["dev"], row["play"])
                    else:
                        if pending_pip is not None and \
                                pending_pip != (row["dev"], row["play"]):
                            rep.fail("view_order",
                                     f"{where}: main {(row['dev'], row['play'])} does "
                                     f"not match pending pip {pending_pip}", where)
                        pending_pip = None
                    views.append(row)
                    block = Block(row, len(views) - 1)
                    continue
                if block is None:
                    rep.fail("row_out_of_order",
                             f"{where}: {marker} without a current view", where)
                    continue
                if marker == "LEVELBRDF":
                    _accept_brdf(tokens, where, block, frameset, rep)
                    continue
                if marker == "LEVELMODEL":
                    _accept_model(tokens, where, block, frameset, geoms, rep)
                    continue
            if block is not None:
                _finalize_block(block, frameset, models, brdfs, rep)
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
    return views, geoms, models, brdfs


def _accept_brdf(tokens, where, block, frameset, rep):
    try:
        row = direct.parse_brdf_row(tokens)
    except inputs.ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", block.target())
        block.broken = True
        return
    if (row["dev"], row["view"]) != block.key:
        rep.fail("brdf_key_mismatch",
                 f"{where}: brdf key {(row['dev'], row['view'])} != current "
                 f"{block.key}", block.target())
        block.broken = True
        return
    if block.row["play"] not in frameset:
        rep.fail("brdf_unsampled",
                 f"{where}: LEVELBRDF on unsampled play {block.row['play']}",
                 block.target())
        block.broken = True
        return
    if block.brdf is not None:
        rep.fail("brdf_duplicate",
                 f"{where}: second LEVELBRDF for this view", block.target())
        block.broken = True
        return
    block.brdf = row


def _accept_model(tokens, where, block, frameset, geoms, rep):
    try:
        row = parse_model_row(tokens)
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", block.target())
        block.broken = True
        return
    if (row["dev"], row["view"]) != block.key:
        rep.fail("model_key_mismatch",
                 f"{where}: model key {(row['dev'], row['view'])} != current "
                 f"{block.key}", block.target())
        block.broken = True
        return
    if block.row["play"] not in frameset:
        rep.fail("model_unsampled",
                 f"{where}: LEVELMODEL on unsampled play {block.row['play']}",
                 block.target())
        block.broken = True
        return
    if block.brdf is None:
        rep.fail("model_before_brdf",
                 f"{where}: LEVELMODEL before the view's LEVELBRDF", block.target())
        block.broken = True
        return
    if row["kind"] == "hands" and block.row["view"] == "pip":
        rep.fail("model_hands_in_pip",
                 f"{where}: hands model row on a pip view", block.target())
        block.broken = True
        return
    kind = row["kind"]
    phase = KINDS.index(kind)
    if phase < block.kind_phase:
        rep.fail("model_kind_order",
                 f"{where}: {kind} row after a later kind group", block.target())
        block.broken = True
        return
    if phase > block.kind_phase:
        block.kind_phase = phase
    if row["ordinal"] != len(block.models[kind]):
        rep.fail("model_ordinal",
                 f"{where}: {kind} ordinal {row['ordinal']} != expected "
                 f"{len(block.models[kind])}", block.target())
        block.broken = True
        return
    if row["geom"] not in geoms["decls"]:
        rep.fail("model_geom_unknown",
                 f"{where}: geometry hash {row['geom']} used before any "
                 f"LEVELMODELGEOM declaration", block.target())
        block.broken = True
        return
    if sum(len(rows) for rows in block.models.values()) >= GATHER_MAX:
        rep.fail("model_oversize",
                 f"{where}: model rows exceed {GATHER_MAX}", block.target())
        block.broken = True
        return
    block.models[kind].append(row)


def _finalize_block(block, frameset, models, brdfs, rep):
    if block.row["play"] not in frameset or block.broken:
        return
    target = block.target()
    if block.brdf is None:
        rep.fail("brdf_missing", "sampled view has no LEVELBRDF row", target)
        return
    models[block.key] = block.models
    brdfs[block.key] = block.brdf


# --------------------------------------------------------------------------- roots
def check_roots(dump_root, control_root, frames, pipset, rep):
    """Exact file-set check of both roots; returns ({(play, view): paths}, weather)."""
    for what, root in (("dump", dump_root), ("control", control_root)):
        children = _list_live_dir(root, rep, None, what)
        if children is None:
            return None, False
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
            return None, False
    weather = None
    out = {}
    for play in frames:
        views_in_play = ["pip", "main"] if play in pipset else ["main"]
        base = sorted({name for view in views_in_play
                       for name in _expected_names(view)})
        with_weather = sorted(base + [f"{view}.{suffix}" for view in views_in_play
                                      for suffix in WEATHER_SUFFIXES])
        per_root = {}
        for what, root in (("dump", dump_root), ("control", control_root)):
            folder = root / f"f{play}"
            try:
                on_disk = sorted(child.name for child in folder.iterdir())
            except OSError as error:
                rep.fail("frame_dir_missing", f"f{play}: {error}", f"f{play}")
                return None, False
            if on_disk == with_weather:
                per_root[what] = True
            elif on_disk == base:
                per_root[what] = False
            else:
                want = base
                missing = [name for name in want if name not in on_disk]
                extra = [name for name in on_disk if name not in with_weather]
                if missing:
                    rep.fail("missing_file", f"f{play}: missing {missing}", f"f{play}")
                if extra:
                    rep.fail("extra_file", f"f{play}: unexpected {extra}", f"f{play}")
                return None, False
        if per_root["dump"] != per_root["control"]:
            rep.fail("missing_file",
                     f"f{play}: weather planes present on one root only "
                     f"(dump={per_root['dump']}, control={per_root['control']})",
                     f"f{play}")
            return None, False
        play_weather = per_root["dump"]
        if weather is None:
            weather = play_weather
        elif weather != play_weather:
            rep.fail("extra_file",
                     f"f{play}: weather plane presence differs across folders",
                     f"f{play}")
            return None, False
        dump_by_view = _folder_views(dump_root, play, views_in_play, True, rep,
                                     weather=play_weather)
        control_by_view = _folder_views(control_root, play, views_in_play, True, rep,
                                        weather=play_weather)
        if dump_by_view is None or control_by_view is None:
            return None, weather
        for view in views_in_play:
            out[(play, view)] = {"dump": dump_by_view[view],
                                 "control": control_by_view[view]}
    return out, bool(weather)


def _receipt_pair(dump_paths, control_paths, name, cap, rep, target):
    """Stream-compare one receipt across the pair; returns its evidence."""
    dump_entry, dump_problem = _lstat_regular(dump_paths[name])
    control_entry, control_problem = _lstat_regular(control_paths[name])
    if dump_problem is not None or control_problem is not None:
        rep.fail("raw_stat_error",
                 f"{name}: dump {dump_problem or 'ok'}, control "
                 f"{control_problem or 'ok'}", target)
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


# --------------------------------------------------------------------------- receipts
def _parse_rigid_receipt(data, target, rep):
    """Fixed 46-word little-endian uint32 rows; returns the draw list or None."""
    if len(data) % 4 != 0:
        rep.fail("receipt_truncated", f"{target}: rigid receipt is not word aligned",
                 target)
        return None
    words = np.frombuffer(data, dtype="<u4")
    draws_count = int(len(words)) // RIGID_RECEIPT_WORDS
    if draws_count * RIGID_RECEIPT_WORDS != int(len(words)):
        rep.fail("receipt_truncated",
                 f"{target}: rigid receipt is not whole {RIGID_RECEIPT_WORDS}-word "
                 f"rows", target)
        return None
    if draws_count > MAX_DRAWS:
        rep.fail("receipt_bounds",
                 f"{target}: {draws_count} rigid draws exceed {MAX_DRAWS}", target)
        return None
    rows = words.reshape(draws_count, RIGID_RECEIPT_WORDS) if draws_count else \
        np.zeros((0, RIGID_RECEIPT_WORDS), dtype="<u4")
    if draws_count and not bool(np.array_equal(rows[:, 0],
                                               np.arange(draws_count, dtype="<u4"))):
        rep.fail("receipt_ordinal", f"{target}: rigid receipt ordinals are not dense",
                 target)
        return None
    vertices = rows[:, 11].astype(np.int64)
    counts = rows[:, 10].astype(np.int64)
    history = rows[:, 12]
    if draws_count and (bool((vertices < 1).any()) or bool((vertices > MAX_VERTICES).any())
                        or bool((counts < 1).any()) or bool((counts % 3).any())
                        or bool((history > 1).any())):
        rep.fail("receipt_bounds", f"{target}: rigid receipt field out of bounds",
                 target)
        return None
    if draws_count:
        floats = rows[:, 14:46].copy().view("<f4")
        if not bool(np.isfinite(floats).all()):
            rep.fail("receipt_nonfinite",
                     f"{target}: rigid receipt carries non-finite matrix words", target)
            return None
    return [{"vertices": int(value)} for value in vertices]


def _parse_skin_receipt(data, kind, target, rep):
    """47 + 24 * boneCount word little-endian rows; returns the draw list or None."""
    if len(data) % 4 != 0:
        rep.fail("receipt_truncated", f"{target}: {kind} receipt is not word aligned",
                 target)
        return None
    words = np.frombuffer(data, dtype="<u4")
    total = int(len(words))
    offset = 0
    ordinal = 0
    draws = []
    while offset < total:
        if offset + SKIN_RECEIPT_WORDS > total:
            rep.fail("receipt_truncated",
                     f"{target}: {kind} receipt draw {ordinal} header is truncated",
                     target)
            return None
        header = words[offset:offset + SKIN_RECEIPT_WORDS]
        bone_count = int(header[12])
        influences = int(header[11])
        if not 1 <= influences <= MAX_INFLUENCES or not 1 <= bone_count <= MAX_BONES:
            rep.fail("receipt_bounds",
                     f"{target}: {kind} receipt draw {ordinal} carries influences "
                     f"{influences} boneCount {bone_count}", target)
            return None
        row_words = SKIN_RECEIPT_WORDS + WORDS_PER_BONE * bone_count
        if offset + row_words > total:
            rep.fail("receipt_truncated",
                     f"{target}: {kind} receipt draw {ordinal} palette is truncated",
                     target)
            return None
        if int(header[0]) != ordinal:
            rep.fail("receipt_ordinal",
                     f"{target}: {kind} receipt draw {ordinal} carries ordinal "
                     f"{int(header[0])}", target)
            return None
        vertices = int(header[10])
        counts = int(header[9])
        if not 1 <= vertices <= MAX_VERTICES or counts < 1 or counts % 3 != 0 or \
                int(header[13]) > 1:
            rep.fail("receipt_bounds",
                     f"{target}: {kind} receipt draw {ordinal} field out of bounds",
                     target)
            return None
        floats = np.concatenate([words[offset + 15:offset + SKIN_RECEIPT_WORDS],
                                 words[offset + SKIN_RECEIPT_WORDS:offset + row_words]])
        if not bool(np.isfinite(floats.view("<f4")).all()):
            rep.fail("receipt_nonfinite",
                     f"{target}: {kind} receipt draw {ordinal} carries non-finite "
                     f"float words", target)
            return None
        draws.append({"vertices": vertices, "bones": bone_count})
        offset += row_words
        ordinal += 1
    return draws


# --------------------------------------------------------------------------- bindings
def _validate_rows(kind, rows, draws, geoms, target, rep):
    """One level_model_surface::validateBinding per row against its receipt draw.

    Returns (codes, flat_mask, modes) or None: the per-ordinal
    material codes, the Flat/Aref flags and the mode list.
    """
    codes = []
    flat = []
    modes = []
    for index, row in enumerate(rows):
        mode = row["mode"]
        name = MODE_NAMES.get(mode)
        if name is None or STAGE_COUNT.get(mode, 0) == 0:
            rep.fail("model_mode", f"{kind} row {index}: mode {mode} is unknown",
                     target)
            return None
        if kind == "hands":
            if mode not in (8, 9):
                rep.fail("model_kind_mode",
                         f"{kind} row {index}: hands carry mode {mode}, expected Hud "
                         f"or HudPN", target)
                return None
        elif mode in (8, 9):
            rep.fail("model_kind_mode",
                     f"{kind} row {index}: {kind} carries hands mode {mode}", target)
            return None
        material = _f32(row["floats"][0])
        if not math.isfinite(material) or material < 0.0 or material > float(M_MAX):
            rep.fail("model_material",
                     f"{kind} row {index} ({name}): material {material!r} is not "
                     f"finite within [0, 4/3]", target)
            return None
        hemisphere = [_f32(bits) for bits in row["floats"][3:9]]
        if any(not math.isfinite(value) or value < 0.0 for value in hemisphere):
            rep.fail("model_hemisphere",
                     f"{kind} row {index} ({name}): hemisphere weights are not all "
                     f"finite >= 0", target)
            return None
        scale = _f32(row["floats"][1])
        if mode in DETAIL_SCALE_MODES:
            if not math.isfinite(scale) or scale <= 0.0:
                rep.fail("model_scale",
                         f"{kind} row {index} ({name}): scale {scale!r} is not "
                         f"finite > 0", target)
                return None
        elif scale != 0.0:
            rep.fail("model_scale",
                     f"{kind} row {index} ({name}): scale {scale!r} is not exactly 0",
                     target)
            return None
        parallax = _f32(row["floats"][2])
        if mode in PARALLAX_MODES:
            if not math.isfinite(parallax) or parallax < 0.0 or parallax > 0.5:
                rep.fail("model_parallax",
                         f"{kind} row {index} ({name}): parallax {parallax!r} is not "
                         f"finite within [0, 0.5]", target)
                return None
        elif parallax != 0.0:
            rep.fail("model_parallax",
                     f"{kind} row {index} ({name}): parallax {parallax!r} is not "
                     f"exactly 0", target)
            return None
        geom = geoms["decls"].get(row["geom"])
        if row["geom"] == "0" * 16 or geom is None:
            rep.fail("model_geom_unknown",
                     f"{kind} row {index} ({name}): geometry hash {row['geom']} has "
                     f"no prior LEVELMODELGEOM declaration", target)
            return None
        if geom["rows"] < draws[index]["vertices"]:
            rep.fail("model_geom_rows",
                     f"{kind} row {index} ({name}): geometry {row['geom']} declares "
                     f"{geom['rows']} rows, draw carries {draws[index]['vertices']} "
                     f"vertices", target)
            return None
        stages = STAGE_COUNT[mode]
        tex = [int(value, 16) for value in row["tex"]]
        if any(value == 0 for value in tex[:stages]):
            rep.fail("model_slots",
                     f"{kind} row {index} ({name}): used texture slot is zero",
                     target)
            return None
        for slot in range(stages, 6):
            if tex[slot] != 0:
                rep.fail("model_slots",
                         f"{kind} row {index} ({name}): unused texture slot {slot} "
                         f"is nonzero, expected 0000000000000000", target)
                return None
        codes.append(_material_code(row["floats"][0]))
        flat.append(mode in FLAT_AREF_MODES)
        modes.append(mode)
    return (np.array(codes, dtype=np.int64),
            np.array(flat, dtype=bool),
            modes)


# --------------------------------------------------------------------------- per-view
def _analyze_view(play, view, view_row, models, geoms, paths, weather, width, height,
                  pixels, rep):
    """Full pair check of one sampled view; returns its stats dict."""
    target = f"f{play}/{view}"
    dump_paths = paths["dump"]
    control_paths = paths["control"]
    stats = {"play": play, "view": view, "device_frame": view_row["dev"],
             "draws": view_row["draws"]}
    if view_row["width"] != width or view_row["height"] != height:
        rep.fail("size_mismatch",
                 f"view {view_row['width']}x{view_row['height']} != --size "
                 f"{width}x{height}", target)
        return stats

    # Receipts: byte-identical across the pair; rigid/skin/hands additionally parsed.
    receipts = {}
    for suffix in IDENTICAL_SUFFIXES:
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
    rigid_draws = _parse_rigid_receipt(
        _read_exact(dump_paths[f"{view}.rigid"], f"{view}.rigid", RECEIPT_MAX_BYTES,
                    rep, target, cap=RECEIPT_MAX_BYTES), target, rep)
    skin_draws = _parse_skin_receipt(
        _read_exact(dump_paths[f"{view}.skin"], f"{view}.skin", RECEIPT_MAX_BYTES,
                    rep, target, cap=RECEIPT_MAX_BYTES), "skin", target, rep)
    hands_draws = None
    if view == "main":
        hands_draws = _parse_skin_receipt(
            _read_exact(dump_paths["main.hands"], "main.hands", RECEIPT_MAX_BYTES,
                        rep, target, cap=RECEIPT_MAX_BYTES), "hands", target, rep)
    if rigid_draws is None or skin_draws is None or (view == "main" and
                                                     hands_draws is None):
        return stats
    receipt_draws = {"rigid": rigid_draws, "skin": skin_draws, "hands": hands_draws}
    stats["receipts"] = {kind: len(rows) for kind, rows in receipt_draws.items()
                         if rows is not None}
    stats["receipt_files"] = receipts

    # Row counts and per-row binding validation against the actual receipts.
    bindings = {}
    row_stats = {}
    for kind in KINDS:
        rows = models[kind]
        draws = receipt_draws[kind]
        if draws is None:
            draws = []
        if kind == "hands" and view == "pip":
            rows = []
        if len(rows) != len(draws):
            rep.fail("model_count_mismatch",
                     f"{len(rows)} {kind} model rows != {len(draws)} receipt draws",
                     target)
            return stats
        validated = _validate_rows(kind, rows, draws, geoms, target, rep)
        if validated is None:
            return stats
        codes, flat, modes = validated
        bindings[kind] = {"codes": codes, "flat": flat, "modes": modes}
        row_stats[kind] = {
            "rows": len(rows),
            "mode_histogram": {MODE_NAMES[mode]: modes.count(mode)
                               for mode in sorted(set(modes))},
            "distinct_geoms": sorted({row["geom"] for row in rows}),
            "distinct_tex": sorted({value for row in rows for value in row["tex"]
                                    if int(value, 16) != 0}),
        }
    stats["models"] = row_stats

    # Byte-identical planes, then the compared planes.
    planes = {}
    for suffix in ("id.raw", "depth.raw"):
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
    if weather:
        for suffix in WEATHER_SUFFIXES:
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
    for suffix in ("albedo.raw",) + COMPARED_SUFFIXES:
        data, control = _plane_pair(dump_paths, control_paths, view, suffix,
                                    pixels, rep, target)
        if data is None:
            return stats
        planes[suffix] = data
        planes[f"control.{suffix}"] = control
    stats["identical"] = {suffix: True for suffix in
                          ("id.raw", "depth.raw") + (WEATHER_SUFFIXES if weather
                                                     else ())}

    # Animated pixels: pixels of resolved animated draws. The id plane is byte
    # identical across the pair, so the tags are trustworthy on both sides.
    alb = np.frombuffer(planes["albedo.raw"], dtype=np.uint8).reshape(pixels, 4)
    alb_ctrl = np.frombuffer(planes["control.albedo.raw"],
                             dtype=np.uint8).reshape(pixels, 4)
    rgb_changed = (alb[:, :3] != alb_ctrl[:, :3]).any(axis=1)

    ids = np.frombuffer(planes["id.raw"], dtype="<u4")
    background = ids == np.uint32(0)
    static = (ids > np.uint32(0)) & (ids < np.uint32(RIGID_TAG))
    stats["background_pixels"] = int(background.sum())
    stats["static_pixels"] = int(static.sum())
    stats["tagged_pixels"] = int((~background & ~static).sum())

    # Every animated-tagged id ordinal must resolve to an actual receipt draw.
    tags = {"rigid": RIGID_TAG, "skin": SKIN_TAG, "hands": HANDS_TAG}
    resolved_masks = {}
    ordinals = {}
    for kind in KINDS:
        tag = np.uint32(tags[kind])
        if kind == "hands":
            mask = ids >= tag
        else:
            mask = (ids >= tag) & (ids < np.uint32(tags[KINDS[KINDS.index(kind) + 1]]))
        count = len(receipt_draws[kind] or [])
        ordinals[kind] = (ids[mask] - tag).astype(np.int64)
        ok = ordinals[kind] < count
        resolved = np.zeros(pixels, dtype=bool)
        resolved[np.flatnonzero(mask)[ok]] = True
        resolved_masks[kind] = resolved
        unresolved = int((~ok).sum())
        stats[f"unresolved_{kind}"] = unresolved
        if unresolved:
            if kind == "hands" and view == "pip":
                rep.fail("hands_tag_in_pip",
                         f"{unresolved} hands-tagged pixels on a pip view, which "
                         f"carries no hands receipt", target)
            else:
                sample = (ids[mask][~ok][:4] - tag).tolist()
                rep.fail("unresolved_animated_id",
                         f"{unresolved} {kind} id ordinals have no receipt draw, "
                         f"e.g. {sample}", target)
    animated = resolved_masks["rigid"] | resolved_masks["skin"] | \
        resolved_masks["hands"]
    for kind in KINDS:
        stats[f"{kind}_visible"] = int(resolved_masks[kind].sum())
    stats["animated_pixels"] = int(animated.sum())
    stats["albedo_rgb_changed_animated"] = int((rgb_changed & animated).sum())

    # Calibration: every compared plane stays exactly equal outside animated pixels.
    for suffix in ("albedo.raw",) + COMPARED_SUFFIXES:
        bpp = PLANE_BPP[suffix]
        data = np.frombuffer(planes[suffix], dtype=np.uint8).reshape(pixels, bpp)
        control = np.frombuffer(planes[f"control.{suffix}"],
                                dtype=np.uint8).reshape(pixels, bpp)
        changed = (data != control).any(axis=1)
        outside = int((changed & ~animated).sum())
        stats[f"outside_mismatch_{suffix[:-4]}"] = outside
        if outside:
            first = int(np.flatnonzero(changed & ~animated)[0])
            rep.fail(f"outside_mismatch_{suffix[:-4]}",
                     f"{view}.{suffix}: {outside} pixels outside the animated draws "
                     f"changed, first at {first}", target)

    # Material code and gloss bytes over the resolved animated pixels.
    _, _, bits = decode_position_plane(planes["position.raw"], pixels)
    _, mtl = decode_hemi_mtl(bits)
    alpha = alb[:, 3].astype(np.int64)
    material_mismatches = 0
    flat_mismatches = 0
    visible_modes = {}
    nonflat_alpha = []
    for kind in KINDS:
        binding = bindings[kind]
        if not binding["modes"]:
            continue
        mask = resolved_masks[kind]
        selected = np.flatnonzero(mask)
        if not selected.size:
            continue
        pixel_ordinals = _pixel_ordinals(ids, tags[kind], kind, receipt_draws, mask)
        material_mismatches += int((mtl[selected] != binding["codes"][
            pixel_ordinals[selected]]).sum())
        pixel_modes = np.array(binding["modes"],
                               dtype=np.int64)[pixel_ordinals[selected]]
        for mode in np.unique(pixel_modes).tolist():
            name = MODE_NAMES[mode]
            visible_modes[name] = visible_modes.get(name, 0) + \
                int((pixel_modes == mode).sum())
        flat_selected = binding["flat"][pixel_ordinals[selected]]
        flat_mismatches += int((alpha[selected][flat_selected] !=
                                FLAT_GLOSS_BYTE).sum())
        nonflat_alpha.append(alpha[selected][~flat_selected])
    stats["material_code_mismatches"] = material_mismatches
    if material_mismatches:
        rep.fail("material_code_mismatch",
                 f"{material_mismatches} animated pixels carry a position material "
                 f"code that differs from trunc(float32(material) * 23.25) & 31",
                 target)
    stats["flat_gloss_mismatches"] = flat_mismatches
    if flat_mismatches:
        rep.fail("flat_gloss_byte",
                 f"{flat_mismatches} Flat/Aref animated pixels do not carry gloss "
                 f"byte {FLAT_GLOSS_BYTE}", target)
    stats["visible_modes"] = visible_modes

    # Run evidence: changed display over animated pixels.
    color = np.frombuffer(planes["color.raw"], dtype=np.uint8).reshape(pixels, 4)
    color_ctrl = np.frombuffer(planes["control.color.raw"],
                               dtype=np.uint8).reshape(pixels, 4)
    color_changed = (color[:, :3] != color_ctrl[:, :3]).any(axis=1)
    stats["color_changed_animated"] = int((color_changed & animated).sum())
    stats["color_changed_rgb"] = int(color_changed.sum())
    if nonflat_alpha:
        histogram_values = np.concatenate(nonflat_alpha)
    else:
        histogram_values = np.array([], dtype=np.int64)
    stats["nonflat_alpha"] = {
        "pixels": int(histogram_values.size),
        "histogram": {int(value): int(count) for value, count in
                      zip(*np.unique(histogram_values, return_counts=True))}
        if histogram_values.size else {},
    }
    stats["complete"] = True
    return stats


def _pixel_ordinals(ids, tag, kind, receipt_draws, mask):
    """Per-pixel resolved ordinals of one kind (-1 outside the mask), bounded."""
    ordinals = np.full(ids.shape, -1, dtype=np.int64)
    selected = np.flatnonzero(mask)
    if selected.size:
        count = len(receipt_draws[kind] or [])
        values = (ids[selected] - np.uint32(tag)).astype(np.int64)
        ordinals[selected] = np.where(values < count, values, np.int64(-1))
    return ordinals


# --------------------------------------------------------------------------- analysis
def analyze(log_path, dump_dir, control_dir, frames, pip, width, height):
    rep = Report()
    views, geoms, models, brdfs = scan_log(Path(log_path), frames, rep)
    paths, weather = check_roots(Path(dump_dir), Path(control_dir), frames,
                                 set(pip), rep)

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
            if key is None or key not in models or key not in brdfs or \
                    (play, view) not in paths:
                continue
            stats = _analyze_view(play, view, rows_by_key[key], models[key], geoms,
                                  paths[(play, view)], weather, width, height,
                                  width * height, rep)
            view_stats.append(stats)

    totals = {
        "views": len(view_stats),
        "animated_pixels": sum(view.get("animated_pixels", 0) for view in view_stats),
        "albedo_rgb_changed_animated": sum(view.get("albedo_rgb_changed_animated", 0)
                                           for view in view_stats),
        "color_changed_animated": sum(view.get("color_changed_animated", 0)
                                      for view in view_stats),
        "rigid_visible": sum(view.get("rigid_visible", 0) for view in view_stats),
        "skin_visible": sum(view.get("skin_visible", 0) for view in view_stats),
        "hands_visible": sum(view.get("hands_visible", 0) for view in view_stats),
        "material_code_mismatches": sum(view.get("material_code_mismatches", 0)
                                        for view in view_stats),
        "flat_gloss_mismatches": sum(view.get("flat_gloss_mismatches", 0)
                                     for view in view_stats),
        "geometry_declarations": geoms["declarations"],
        "geometry_distinct_hashes": geoms["distinct"],
        "geometry_rows": geoms["total_rows"],
        "geometry_repaired_rows": geoms["repaired"],
        "geometry_nonfinite_rows": geoms["nonfinite"],
    }
    distinct_tex = sorted({value for view in view_stats
                           for per_kind in view.get("models", {}).values()
                           for value in per_kind["distinct_tex"]})
    totals["distinct_texture_hashes"] = len(distinct_tex)
    distinct_geoms = sorted({value for view in view_stats
                             for per_kind in view.get("models", {}).values()
                             for value in per_kind["distinct_geoms"]})
    totals["distinct_geometry_hashes"] = len(distinct_geoms)

    expected_views = len(expected)
    if len(view_stats) == expected_views and \
            all(view.get("complete") for view in view_stats) and not rep.failures:
        if totals["albedo_rgb_changed_animated"] == 0:
            rep.fail("no_animated_change",
                     "no animated pixel changed albedo RGB against the neutral "
                     "control over the run", "run")
        else:
            if totals["color_changed_animated"] == 0:
                rep.fail("no_display_change",
                         "no animated pixel changed display RGB over the run", "run")
        for kind in KINDS:
            if totals[f"{kind}_visible"] == 0:
                rep.fail(f"no_{kind}_witness",
                         f"no visible {kind} pixel in any sampled view", "run")

    distinct_tex_capped = distinct_tex[:HASH_SAMPLE_LIMIT]
    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "ancestor": ANCESTOR,
        "parity_claimed": False,
        "note": PARITY_NOTE,
        "mode": "dump_against_matched_neutral_control",
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"log": str(log_path), "dump": str(dump_dir),
                   "control": str(control_dir), "frames": list(frames),
                   "pip": list(pip), "size": f"{width}x{height}",
                   "sampled_views": expected_views},
        "geoms": {
            "declarations": geoms["declarations"],
            "distinct_hashes": geoms["distinct"],
            "rows": geoms["total_rows"],
            "repaired": geoms["repaired"],
            "nonfinite": geoms["nonfinite"],
            "declared_hashes": geoms["sample"],
        },
        "requirements": {
            "sampled_views": len(view_stats),
            "animated_pixels": totals["animated_pixels"],
            "albedo_rgb_changed_animated": totals["albedo_rgb_changed_animated"],
            "color_changed_animated": totals["color_changed_animated"],
            "rigid_visible": totals["rigid_visible"],
            "skin_visible": totals["skin_visible"],
            "hands_visible": totals["hands_visible"],
        },
        "views": view_stats,
        "totals": totals,
        "limits": {
            "max_frames": MAX_FRAMES,
            "max_pixels": MAX_PIXELS,
            "receipt_max_bytes": RECEIPT_MAX_BYTES,
            "max_geometry_declarations": MAX_GEOM_DECLARATIONS,
            "geometry_max_rows": GEOM_MAX_ROWS,
            "geometry_row_bytes": GEOM_ROW_BYTES,
            "geometry_budget_bytes": GEOM_BUDGET_BYTES,
            "max_vertices": MAX_VERTICES,
            "max_bones": MAX_BONES,
            "hash_sample_limit": HASH_SAMPLE_LIMIT,
        },
        "evidence": {"distinct_texture_hashes": distinct_tex_capped,
                     "distinct_geometry_hashes": distinct_geoms[:HASH_SAMPLE_LIMIT]},
        "failures": rep.failures,
        "warnings": rep.warnings,
    }


# --------------------------------------------------------------------------- CLI
def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Independent CPU validation of the N7 M1 LEVELMODEL animated "
                    "surface stream: one deferred dump and one log against one "
                    "matched deferred neutral control root.")
    ap.add_argument("--log", required=True,
                    help="engine log with LEVELIVE/LEVELBRDF/LEVELMODELGEOM/"
                         "LEVELMODEL rows")
    ap.add_argument("--dump", required=True, help="textured animated live root")
    ap.add_argument("--control", required=True,
                    help="matched deferred neutral live root of the same level")
    ap.add_argument("--frames", required=True,
                    help="comma-separated sampled plays, e.g. 80,250,251,800,1775")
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
