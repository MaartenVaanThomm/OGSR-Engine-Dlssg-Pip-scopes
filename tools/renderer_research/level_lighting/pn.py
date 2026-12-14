#!/usr/bin/env python3
"""Independent CPU verifier for the N7 M1 deferred PN tessellation gate (LEVELMODELPN).

Author: GLM 5.3 Flash (Z.ai, T3 Code)

Compares one post-PN deferred cutout live dump (--dump) and its decorated
engine log (--log) against the matched pre-PN textured cutout run of the same
frames (--control with --control-log) and validates the PN tessellation rows:

  LEVELIVE view       the frozen sampled view grammar (see materials.py);
                      sampled views appear as the ordered --frames list with
                      pip before main
  LEVELBRDF           exactly one per sampled view, before that view's model
                      rows (word semantics stay direct.py property)
  LEVELMODELGEOM      accepted but not accounted here; declaration caps and
                      use-before-declaration rules stay with models.py
  LEVELMODEL          after the view's LEVELBRDF, grouped rigid, skin, hands
                      in that order, dense ordinals within each kind (row
                      semantics stay models.py property)
  LEVELMODELCUT       after the view's LEVELMODEL rows (see models.py)
  LEVELHANDS          one row per sampled main view: dev, selected, history,
                      two digests and the 16 float32 VP words
  LEVELLIGHTDATA      ordered dense 1..16-word chunks of the sampled lighting
                      receipt (58 + 16 * count words), offsets 0, 16, 32, ...
  LEVELMODELPN        after the view's LEVELMODELCUT rows in rigid, skin,
                      hands order with increasing ordinals, one row per Mode
                      6/7/9 draw: dev view kind ordinal lod8 factor8 and the
                      16 float32 projection words

The sampled view headers, LEVELBRDF, LEVELMODEL, LEVELMODELCUT, LEVELHANDS
rows and LEVELLIGHTDATA word streams must be identical across the two logs;
the control log carries no LEVELMODELPN rows. Every LEVELMODELPN row must
correspond 1:1 and in order to a Mode::BumpPN / DetailPN / HudPN (6/7/9)
LEVELMODEL row, carry finite float32 words, a lod within [0.09, 1], the
float32 factor equation clamp(ceil(lod^5 * 8), 1, 7) and a perspective
projection (positive [0] and [5], [11] exactly 1, [14] < 0, [15] exactly 0).
A non-hands row's projection words must equal the view's lighting receipt
words 18:34 exactly; a hands row's projection, applied to the
zero-translation lighting view, must agree with the LEVELHANDS VP within
1e-5 relative and 2e-6 absolute.

Byte-identical across the pair: issued, trees, rigid, skin, main.hands and,
when present, sky.raw/weather.raw. Every compared plane (id, depth, albedo,
position, accum, scene, color) may change only where the prior or the post
id resolves to an actual PN draw of that view (tag 0x80000000 / 0xc0000000 /
0xe0000000 plus a Mode 6/7/9 ordinal); tagged ordinals without a receipt
draw are rejected in both planes. The post depth stays finite within [0, 1],
exactly 1.0 where the post id is background, at most 0.02 under a hands tag
on main, a newly uncovered non-PN pixel can not become nearer and a newly
winning PN pixel can not become farther. The run needs PN pixels visible in
both the prior and the post plane plus an actual depth and scene change.

Receipt grammar, threshold pinning, geometry accounting, material codes and
gloss bytes stay with the upstream gates (models.py for the animated and
cutout contracts, inputs.py for the lighting input stream, direct.py for the
BRDF words): this tool proves none of them, decodes no textures, and claims
no tessellation shader or raster parity -- the PN HLSL itself is validated
by the engine-side compile tests, not here.

Python 3.11 standard library + NumPy. No D3D/DXGI/Vulkan or engine APIs.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import numpy as np

import direct
import inputs
import models
from deferred import HANDS_DEPTH_MAX, RECEIPT_MAX_BYTES, WEATHER_SUFFIXES, _read_exact
from materials import (
    InputError,
    MAX_FRAMES,
    MAX_LINE,
    MAX_PIXELS,
    ParseError,
    Report,
    _hex16,
    _hex8,
    _parse_frames,
    _parse_size,
    _u32,
    _view_token,
    parse_view_row,
    PREFIX_RE,
)

TOOL = "level_lighting_pn"
AUTHOR = "GLM 5.3 Flash (Z.ai, T3 Code)"
CONTRACT = "N7 M1 deferred PN tessellation gate (LEVELMODELPN)"
ANCESTOR = "702083117"
PARITY_NOTE = ("Validates the LEVELMODELPN rows, the cross-log identity of the "
               "sampled stream, the pair calibration and the depth rules; it "
               "proves no tessellation shader parity, no GPU raster "
               "reproduction and no image decoding.")

ERROR_MARKERS = tuple(models.ERROR_MARKERS) + ("LEVELMODELPN",)
PN_MODES = (6, 7, 9)
PN_WORDS = 18  # lod, factor, 16 projection words, all float32 bit patterns
MAX_LIGHT_WORDS = inputs.MAX_WORDS
COMPARED_PLANES = ("id.raw", "depth.raw", "albedo.raw", "position.raw",
                   "accum.raw", "scene.raw", "color.raw")
VP_RTOL = 1e-5
VP_ATOL = 2e-6
LOD_MIN = 0.09


# --------------------------------------------------------------------------- rows
def parse_pn_row(tokens):
    """LEVELMODELPN dev view kind ordinal lod8 factor8 16 hex8 words."""
    if len(tokens) != 5 + PN_WORDS:
        raise ParseError(f"PN row has {len(tokens)} tokens, expected {5 + PN_WORDS}")
    kind = tokens[3]
    if kind not in models.KINDS:
        raise ParseError(f"PN kind {kind!r} is not rigid|skin|hands")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": _view_token(tokens[2], "view"),
        "kind": kind,
        "ordinal": _u32(tokens[4], "ordinal"),
        "lod_bits": int(_hex8(tokens[5], "lod"), 16),
        "factor_bits": int(_hex8(tokens[6], "factor"), 16),
        "proj": [int(_hex8(tokens[7 + i], f"projection word {i}"), 16)
                 for i in range(16)],
    }


def parse_hands_row(tokens):
    """LEVELHANDS dev main selected history digest16 keyDigest16 16 hex8 words."""
    if len(tokens) != 23:
        raise ParseError(f"hands row has {len(tokens)} tokens, expected 23")
    if tokens[2] != "main":
        raise ParseError(f"hands row view {tokens[2]!r} is not main")
    return {
        "dev": _u32(tokens[1], "dev"),
        "view": "main",
        "selected": _u32(tokens[3], "hands selected count"),
        "history": _u32(tokens[4], "hands history"),
        "digest": _hex16(tokens[5], "hands digest"),
        "key_digest": _hex16(tokens[6], "hands key digest"),
        "words": [int(_hex8(tokens[7 + i], f"hands VP word {i}"), 16)
                  for i in range(16)],
    }


def parse_data_chunk(tokens):
    """LEVELLIGHTDATA dev view wordOffset 1..16 lowercase hex8 words."""
    try:
        row = inputs.parse_data_row(tokens)
    except inputs.ParseError as error:
        raise ParseError(str(error)) from error
    if not row["words"]:
        raise ParseError("light data chunk carries no words")
    return row


def _f32_words(words):
    return np.array(words, dtype="<u4").view("<f4")


def _pn_factor(lod):
    """clamp(ceil(lod^5 * 8), 1, 7) in binary32, as level_model_surface does."""
    product = lod * lod * lod * lod * lod * np.float32(8)
    return np.clip(np.ceil(product), np.float32(1), np.float32(7))


# --------------------------------------------------------------------------- log scan
class Block:
    """One accepted LEVELIVE view row and the rows that follow it."""

    def __init__(self, row, index):
        self.row = row
        self.index = index
        self.key = (row["dev"], row["view"])
        self.brdf = None
        self.models = {kind: [] for kind in models.KINDS}
        self.cuts = []
        self.pn = []
        self.hands = None
        self.light = []
        self.kind_phase = 0
        self.pn_phase = -1
        self.pn_ordinal = -1
        self.model_seen = False
        self.pn_seen = False
        self.broken = False

    def target(self):
        row = self.row
        return f"dev {row['dev']} {row['view']} (play {row['play']})"


def scan_log(path, frames, rep, allow_pn):
    """Parse one log. Returns (views, models, brdfs, cuts, pn, hands, light).

    views: LEVELIVE rows in log order. models: {(dev, view): {kind: [rows]}},
    brdfs: {(dev, view): row}, cuts: {(dev, view): [rows]}, pn:
    {(dev, view): [LEVELMODELPN rows]}, hands: {(dev, view): row} and light:
    {(dev, view): [receipt words]} for complete sampled view blocks. With
    allow_pn=False a LEVELMODELPN row fails (the pre-PN control log).
    """
    views = []
    models_out = {}
    brdfs = {}
    cuts = {}
    pn = {}
    hands = {}
    light = {}
    try:
        handle = open(path, "r", encoding="utf-8-sig", errors="replace", newline="")
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
        return views, models_out, brdfs, cuts, pn, hands, light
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
                    continue  # declaration accounting stays with models.py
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
                        _finalize_block(block, frameset, models_out, brdfs, cuts,
                                        pn, hands, light, rep)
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
                elif marker == "LEVELMODEL":
                    _accept_model(tokens, where, block, frameset, rep)
                elif marker == "LEVELMODELCUT":
                    _accept_cut(tokens, where, block, frameset, rep)
                elif marker == "LEVELMODELPN":
                    _accept_pn(tokens, where, block, frameset, allow_pn, rep)
                elif marker == "LEVELHANDS":
                    _accept_hands(tokens, where, block, rep)
                elif marker == "LEVELLIGHTDATA":
                    _accept_data(tokens, where, block, frameset, rep)
            if block is not None:
                _finalize_block(block, frameset, models_out, brdfs, cuts,
                                pn, hands, light, rep)
    except OSError as error:
        rep.fail("log_unreadable", f"{path}: {error}", "log")
    return views, models_out, brdfs, cuts, pn, hands, light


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


def _accept_model(tokens, where, block, frameset, rep):
    try:
        row = models.parse_model_row(tokens)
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
    if block.pn_seen:
        rep.fail("row_out_of_order",
                 f"{where}: LEVELMODEL after the view's LEVELMODELPN rows",
                 block.target())
        block.broken = True
        return
    if row["kind"] == "hands" and block.row["view"] == "pip":
        rep.fail("model_hands_in_pip",
                 f"{where}: hands model row on a pip view", block.target())
        block.broken = True
        return
    kind = row["kind"]
    phase = models.KINDS.index(kind)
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
    if sum(len(rows) for rows in block.models.values()) >= models.GATHER_MAX:
        rep.fail("model_oversize",
                 f"{where}: model rows exceed {models.GATHER_MAX}", block.target())
        block.broken = True
        return
    block.model_seen = True
    block.models[kind].append(row)


def _accept_cut(tokens, where, block, frameset, rep):
    try:
        row = models.parse_cut_row(tokens)
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", block.target())
        block.broken = True
        return
    if (row["dev"], row["view"]) != block.key:
        rep.fail("cut_key_mismatch",
                 f"{where}: cut key {(row['dev'], row['view'])} != current "
                 f"{block.key}", block.target())
        block.broken = True
        return
    if block.row["play"] not in frameset:
        rep.fail("cut_unsampled",
                 f"{where}: LEVELMODELCUT on unsampled play {block.row['play']}",
                 block.target())
        block.broken = True
        return
    if not block.model_seen:
        rep.fail("cut_before_model",
                 f"{where}: LEVELMODELCUT before any LEVELMODEL row of the view",
                 block.target())
        block.broken = True
        return
    if block.pn_seen:
        rep.fail("row_out_of_order",
                 f"{where}: LEVELMODELCUT after the view's LEVELMODELPN rows",
                 block.target())
        block.broken = True
        return
    if len(block.cuts) >= models.GATHER_MAX:
        rep.fail("cut_oversize",
                 f"{where}: cut rows exceed {models.GATHER_MAX}", block.target())
        block.broken = True
        return
    block.cuts.append(row)


def _accept_pn(tokens, where, block, frameset, allow_pn, rep):
    if not allow_pn:
        rep.fail("pn_in_control",
                 f"{where}: LEVELMODELPN row in the pre-PN control log",
                 block.target())
        block.broken = True
        return
    try:
        row = parse_pn_row(tokens)
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", block.target())
        block.broken = True
        return
    if (row["dev"], row["view"]) != block.key:
        rep.fail("pn_key_mismatch",
                 f"{where}: PN key {(row['dev'], row['view'])} != current "
                 f"{block.key}", block.target())
        block.broken = True
        return
    if block.row["play"] not in frameset:
        rep.fail("pn_unsampled",
                 f"{where}: LEVELMODELPN on unsampled play {block.row['play']}",
                 block.target())
        block.broken = True
        return
    if not block.model_seen:
        rep.fail("pn_before_model",
                 f"{where}: LEVELMODELPN before any LEVELMODEL row of the view",
                 block.target())
        block.broken = True
        return
    if row["kind"] == "hands" and block.row["view"] == "pip":
        rep.fail("pn_hands_in_pip",
                 f"{where}: hands PN row on a pip view", block.target())
        block.broken = True
        return
    phase = models.KINDS.index(row["kind"])
    if phase < block.pn_phase:
        rep.fail("pn_kind_order",
                 f"{where}: {row['kind']} PN row after a later kind group",
                 block.target())
        block.broken = True
        return
    if phase > block.pn_phase:
        block.pn_phase = phase
        block.pn_ordinal = -1
    if row["ordinal"] <= block.pn_ordinal:
        rep.fail("pn_ordinal",
                 f"{where}: {row['kind']} PN ordinal {row['ordinal']} does not "
                 f"increase past {block.pn_ordinal}", block.target())
        block.broken = True
        return
    block.pn_ordinal = row["ordinal"]
    if len(block.pn) >= models.GATHER_MAX:
        rep.fail("pn_oversize",
                 f"{where}: PN rows exceed {models.GATHER_MAX}", block.target())
        block.broken = True
        return
    block.pn.append(row)


def _accept_hands(tokens, where, block, rep):
    try:
        row = parse_hands_row(tokens)
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", block.target())
        block.broken = True
        return
    if row["dev"] != block.key[0] or block.key[1] != "main":
        rep.fail("row_out_of_order",
                 f"{where}: LEVELHANDS does not belong to the current main view",
                 block.target())
        block.broken = True
        return
    if block.hands is not None:
        rep.fail("row_duplicate",
                 f"{where}: second LEVELHANDS for this view", block.target())
        block.broken = True
        return
    block.hands = row


def _accept_data(tokens, where, block, frameset, rep):
    try:
        row = parse_data_chunk(tokens)
    except ParseError as error:
        rep.fail("line_malformed", f"{where}: {error}", block.target())
        block.broken = True
        return
    if (row["dev"], row["view"]) != block.key:
        rep.fail("row_out_of_order",
                 f"{where}: LEVELLIGHTDATA does not belong to the current view",
                 block.target())
        block.broken = True
        return
    if block.row["play"] not in frameset:
        rep.fail("data_unsampled",
                 f"{where}: LEVELLIGHTDATA on unsampled play {block.row['play']}",
                 block.target())
        block.broken = True
        return
    if row["offset"] != len(block.light):
        rep.fail("light_order",
                 f"{where}: chunk offset {row['offset']} != expected "
                 f"{len(block.light)}", block.target())
        block.broken = True
        return
    if len(block.light) + len(row["words"]) > MAX_LIGHT_WORDS:
        rep.fail("light_oversize",
                 f"{where}: receipt grows past {MAX_LIGHT_WORDS} words",
                 block.target())
        block.broken = True
        return
    block.light.extend(row["words"])


def _finalize_block(block, frameset, models_out, brdfs, cuts, pn, hands, light, rep):
    if block.row["play"] not in frameset or block.broken:
        return
    if block.brdf is None:
        rep.fail("brdf_missing", "sampled view has no LEVELBRDF row", block.target())
        return
    models_out[block.key] = block.models
    brdfs[block.key] = block.brdf
    cuts[block.key] = block.cuts
    pn[block.key] = block.pn
    if block.hands is not None:
        hands[block.key] = block.hands
    light[block.key] = block.light


# --------------------------------------------------------------------------- PN rows
def _check_pn_row(row, light_words, hands_words, rep, target):
    """One LEVELMODELPN row: float32 words, lod/factor equation, projection."""
    raw = np.array([row["lod_bits"], row["factor_bits"]] + row["proj"],
                   dtype="<u4")
    values = raw.view("<f4")
    if not bool(np.isfinite(values).all()):
        rep.fail("pn_nonfinite",
                 f"{row['kind']} PN row {row['ordinal']}: lod, factor or "
                 f"projection words are not finite float32", target)
        return
    lod = values[0]
    factor = values[1]
    if not LOD_MIN <= float(lod) <= 1.0:
        rep.fail("pn_lod_range",
                 f"{row['kind']} PN row {row['ordinal']}: lod {float(lod)!r} is "
                 f"not within [{LOD_MIN}, 1]", target)
        return
    if not float(factor) == float(_pn_factor(lod)):
        rep.fail("pn_factor",
                 f"{row['kind']} PN row {row['ordinal']}: factor "
                 f"{float(factor)!r} != clamp(ceil(lod^5 * 8), 1, 7) "
                 f"{float(_pn_factor(lod))!r} for lod {float(lod)!r}", target)
        return
    projection = values[2:].reshape(4, 4)
    if not projection[0, 0] > 0.0 or not projection[1, 1] > 0.0 or \
            not projection[2, 3] == 1.0 or not projection[3, 2] < 0.0 or \
            not projection[3, 3] == 0.0:
        rep.fail("pn_projection",
                 f"{row['kind']} PN row {row['ordinal']}: projection is not a "
                 f"finite perspective matrix ([0]>0, [5]>0, [11]==1, [14]<0, "
                 f"[15]==0)", target)
        return
    if row["kind"] == "hands":
        if len(light_words) < 18:
            rep.fail("pn_light_missing",
                     f"{row['kind']} PN row {row['ordinal']}: the view's "
                     f"lighting receipt carries {len(light_words)} words, needs "
                     f"the 16 view words", target)
            return
        if hands_words is None:
            rep.fail("pn_hands_missing",
                     f"{row['kind']} PN row {row['ordinal']}: the sampled main "
                     f"view has no LEVELHANDS row", target)
            return
        view = _f32_words(light_words[2:18]).reshape(4, 4).copy()
        view[3, :3] = 0.0
        vp = _f32_words(hands_words).reshape(4, 4)
        product = view @ projection
        if not bool(np.allclose(product, vp, rtol=VP_RTOL, atol=VP_ATOL)):
            error = float(np.max(np.abs(product - vp)))
            rep.fail("pn_hands_vp_mismatch",
                     f"{row['kind']} PN row {row['ordinal']}: zero-translation "
                     f"lighting view times PN projection disagrees with the "
                     f"LEVELHANDS VP by {error:.3g} (rtol {VP_RTOL}, atol "
                     f"{VP_ATOL})", target)
            return
    else:
        if len(light_words) < 34:
            rep.fail("pn_light_missing",
                     f"{row['kind']} PN row {row['ordinal']}: the view's "
                     f"lighting receipt carries {len(light_words)} words, needs "
                     f"words 18:34", target)
            return
        if row["proj"] != list(light_words[18:34]):
            rep.fail("pn_projection_mismatch",
                     f"{row['kind']} PN row {row['ordinal']}: projection words "
                     f"differ from the sampled LEVELLIGHTDATA words 18:34",
                     target)
            return


# --------------------------------------------------------------------------- per-view
def _pn_masks(pre_ids, post_ids, pn_rows):
    """Union of pixels whose prior or post id resolves to a PN draw."""
    allowed = {kind: sorted({row["ordinal"] for row in pn_rows
                             if row["kind"] == kind})
               for kind in models.KINDS}

    def mask_for(ids):
        mask = np.zeros(ids.shape, dtype=bool)
        for index, kind in enumerate(models.KINDS):
            tag = models.TAGS[kind]
            if kind == "hands":
                sel = ids >= np.uint32(tag)
            else:
                sel = (ids >= np.uint32(tag)) & \
                    (ids < np.uint32(models.TAGS[models.KINDS[index + 1]]))
            if not allowed[kind] or not sel.any():
                continue
            values = ids[sel].astype(np.int64) - tag
            hit = np.isin(values, np.array(allowed[kind], dtype=np.int64))
            mask[np.flatnonzero(sel)[hit]] = True
        return mask

    return mask_for(pre_ids), mask_for(post_ids)


def _analyze_view(play, view, view_row, model_rows, pn_rows, light_words,
                  hands_row, paths, weather, width, height, pixels, rep):
    """Full pair check of one sampled view; returns its stats dict."""
    target = f"f{play}/{view}"
    dump_paths = paths["dump"]
    control_paths = paths["control"]
    stats = {"play": play, "view": view, "device_frame": view_row["dev"],
             "draws": view_row["draws"],
             "pn_rows": {kind: sum(1 for row in pn_rows if row["kind"] == kind)
                         for kind in models.KINDS}}
    if view_row["width"] != width or view_row["height"] != height:
        rep.fail("size_mismatch",
                 f"view {view_row['width']}x{view_row['height']} != --size "
                 f"{width}x{height}", target)
        return stats

    # Receipts: byte-identical across the pair, then parsed for draw counts.
    evidence = {}
    for suffix in models.IDENTICAL_SUFFIXES:
        receipt = models._receipt_pair(dump_paths, control_paths,
                                       f"{view}.{suffix}", RECEIPT_MAX_BYTES,
                                       rep, target)
        if receipt is None:
            return stats
        evidence[f"{view}.{suffix}"] = receipt
    if view == "main":
        receipt = models._receipt_pair(dump_paths, control_paths, "main.hands",
                                       RECEIPT_MAX_BYTES, rep, target)
        if receipt is None:
            return stats
        evidence["main.hands"] = receipt
    stats["receipt_files"] = evidence
    rigid_draws = models._parse_rigid_receipt(
        _read_exact(dump_paths[f"{view}.rigid"], f"{view}.rigid",
                    RECEIPT_MAX_BYTES, rep, target, cap=RECEIPT_MAX_BYTES),
        target, rep)
    skin_draws = models._parse_skin_receipt(
        _read_exact(dump_paths[f"{view}.skin"], f"{view}.skin",
                    RECEIPT_MAX_BYTES, rep, target, cap=RECEIPT_MAX_BYTES),
        "skin", target, rep)
    hands_draws = None
    if view == "main":
        hands_draws = models._parse_skin_receipt(
            _read_exact(dump_paths["main.hands"], "main.hands", RECEIPT_MAX_BYTES,
                        rep, target, cap=RECEIPT_MAX_BYTES), "hands", target, rep)
    if rigid_draws is None or skin_draws is None or \
            (view == "main" and hands_draws is None):
        return stats
    receipt_draws = {"rigid": rigid_draws, "skin": skin_draws,
                     "hands": hands_draws}
    stats["receipt_draws"] = {kind: len(rows or []) for kind, rows
                              in receipt_draws.items()}
    for kind in models.KINDS:
        rows = model_rows[kind]
        if kind == "hands" and view == "pip":
            rows = []
        if len(rows) != stats["receipt_draws"][kind]:
            rep.fail("model_count_mismatch",
                     f"{len(rows)} {kind} model rows != "
                     f"{stats['receipt_draws'][kind]} receipt draws", target)
            return stats

    # PN row physics against the sampled lighting words and hands VP.
    for row in pn_rows:
        _check_pn_row(row, light_words, hands_row["words"] if hands_row else None,
                      rep, target)

    # Planes: read both sides, resolve the animated ids of both planes.
    planes = {}
    for suffix in COMPARED_PLANES:
        data, control = models._plane_pair(dump_paths, control_paths, view,
                                           suffix, pixels, rep, target)
        if data is None:
            return stats
        planes[suffix] = data
        planes[f"control.{suffix}"] = control
    if weather:
        for suffix in WEATHER_SUFFIXES:
            data, control = models._plane_pair(dump_paths, control_paths, view,
                                               suffix, pixels, rep, target)
            if data is None:
                return stats
            if data != control:
                rep.fail("pair_byte_mismatch",
                         f"{view}.{suffix}: first byte difference at offset "
                         f"{models._common_prefix(data, control)}", target)
                return stats
    post_ids = np.frombuffer(planes["id.raw"], dtype="<u4")
    pre_ids = np.frombuffer(planes["control.id.raw"], dtype="<u4")
    models._resolve_ids(post_ids, receipt_draws, view, pixels, rep, target, stats)
    models._resolve_ids(pre_ids, receipt_draws, view, pixels, rep, target, stats,
                        "control_")
    prior_mask, post_mask = _pn_masks(pre_ids, post_ids, pn_rows)
    union = prior_mask | post_mask
    stats["pn_prior_pixels"] = int(prior_mask.sum())
    stats["pn_new_pixels"] = int(post_mask.sum())
    stats["pn_union_pixels"] = int(union.sum())

    # Tight planes: every compared plane changes only at the PN union.
    for suffix in COMPARED_PLANES:
        bpp = models.PLANE_BPP[suffix]
        data = np.frombuffer(planes[suffix], dtype=np.uint8).reshape(pixels, bpp)
        control = np.frombuffer(planes[f"control.{suffix}"],
                                dtype=np.uint8).reshape(pixels, bpp)
        changed = (data != control).any(axis=1)
        outside = int((changed & ~union).sum())
        stats[f"changed_{suffix[:-4]}"] = int(changed.sum())
        stats[f"outside_mismatch_{suffix[:-4]}"] = outside
        if outside:
            first = int(np.flatnonzero(changed & ~union)[0])
            rep.fail(f"outside_mismatch_{suffix[:-4]}",
                     f"{view}.{suffix}: {outside} pixels outside the PN draws "
                     f"changed, first at {first}", target)

    # Hardware depth rules over the post plane.
    depth_new = np.frombuffer(planes["depth.raw"], dtype="<u4")
    depth_old = np.frombuffer(planes["control.depth.raw"], dtype="<u4")
    depth_values = depth_new.view("<f4")
    depth_numbers = depth_values.astype(np.float64)
    depth_prior = depth_old.view("<f4").astype(np.float64)
    invalid = ~np.isfinite(depth_values) | (depth_numbers < 0.0) | \
        (depth_numbers > 1.0)
    stats["depth_invalid"] = int(invalid.sum())
    if invalid.any():
        rep.fail("depth_invalid",
                 f"{int(invalid.sum())} post depth words are not finite within "
                 f"[0, 1], first at {int(np.flatnonzero(invalid)[0])}", target)
    background = post_ids == np.uint32(0)
    bad_background = background & (depth_new != np.uint32(
        models.CUTOUT_BACKGROUND_BITS))
    stats["depth_background_mismatches"] = int(bad_background.sum())
    if bad_background.any():
        rep.fail("depth_background",
                 f"{int(bad_background.sum())} background pixels do not carry "
                 f"the exact depth 1.0, first at "
                 f"{int(np.flatnonzero(bad_background)[0])}", target)
    hands = post_ids >= np.uint32(models.HANDS_TAG)
    over_hands = hands & (depth_numbers > float(HANDS_DEPTH_MAX))
    stats["depth_hands_over"] = int(over_hands.sum())
    if over_hands.any():
        rep.fail("depth_hands",
                 f"{int(over_hands.sum())} hands pixels carry hardware depth "
                 f"over {HANDS_DEPTH_MAX}, first at "
                 f"{int(np.flatnonzero(over_hands)[0])}", target)
    uncovered = prior_mask & ~post_mask
    nearer = uncovered & ~(depth_numbers >= depth_prior)
    stats["depth_uncovered_nearer"] = int(nearer.sum())
    if nearer.any():
        rep.fail("depth_nearer",
                 f"{int(nearer.sum())} newly uncovered non-PN pixels became "
                 f"nearer than the pre-PN run, first at "
                 f"{int(np.flatnonzero(nearer)[0])}", target)
    winning = post_mask & ~prior_mask
    farther = winning & ~(depth_numbers <= depth_prior)
    stats["depth_new_farther"] = int(farther.sum())
    if farther.any():
        rep.fail("depth_farther",
                 f"{int(farther.sum())} newly winning PN pixels became farther "
                 f"than the pre-PN run, first at "
                 f"{int(np.flatnonzero(farther)[0])}", target)
    stats["complete"] = True
    return stats


# --------------------------------------------------------------------------- pairing
def _pair_logs(expected, views, control_views, models_out, brdfs, cuts, pn,
               hands, light, control_models, control_brdfs, control_cuts,
               control_hands, control_light, frameset, rep):
    """Cross-log identity of every sampled stream row and the 1:1 PN
    correspondence against the Mode 6/7/9 LEVELMODEL rows."""
    control_by_pv = {}
    for row in control_views or []:
        if row["play"] in frameset:
            control_by_pv[(row["play"], row["view"])] = row
    expected_pn = []
    got_pn = []
    for play, view in expected:
        target = f"f{play}/{view}"
        row = next((item for item in views
                    if item["play"] == play and item["view"] == view), None)
        control_row = control_by_pv.get((play, view))
        if row is None or control_row is None:
            continue  # pair_view_sequence already reported the missing side
        header = {key: value for key, value in row.items() if key != "line"}
        control_header = {key: value for key, value in control_row.items()
                          if key != "line"}
        if header != control_header:
            rep.fail("control_view_header",
                     f"control log view header differs from the post-PN log "
                     f"(dev {control_row['dev']} vs {row['dev']}, draws "
                     f"{control_row['draws']} vs {row['draws']})", "control log")
        key = (row["dev"], view)
        control_key = (control_row["dev"], view)
        if key not in models_out or control_key not in control_models:
            continue  # incomplete blocks were already reported in scan
        if brdfs.get(key) != control_brdfs.get(control_key):
            rep.fail("control_brdf",
                     "LEVELBRDF row missing or different in the control log",
                     target)
        for kind in models.KINDS:
            if models_out[key][kind] != control_models[control_key][kind]:
                rep.fail("control_model_rows",
                         f"{kind} LEVELMODEL rows differ from the pre-PN "
                         f"control log", target)
        if cuts.get(key) != control_cuts.get(control_key):
            rep.fail("control_cut_rows",
                     f"LEVELMODELCUT rows differ from the pre-PN control log",
                     target)
        if light.get(key) != control_light.get(control_key):
            rep.fail("control_light_words",
                     f"LEVELLIGHTDATA word stream differs from the pre-PN "
                     f"control log", target)
        if hands.get(key) != control_hands.get(control_key):
            rep.fail("control_hands_row",
                     f"LEVELHANDS row missing or different in the control log",
                     target)
        expected_pn.extend((key[0], view, kind, model_row["ordinal"])
                           for kind in models.KINDS
                           for model_row in models_out[key][kind]
                           if model_row["mode"] in PN_MODES)
        got_pn.extend((pn_row["dev"], view, pn_row["kind"], pn_row["ordinal"])
                      for pn_row in pn.get(key, []))
    if not expected_pn:
        rep.fail("pn_none",
                 "no LEVELMODELPN rows and no Mode 6/7/9 draws over the run",
                 "run")
    elif expected_pn != got_pn:
        first = min(len(expected_pn), len(got_pn))
        for index, (want, got) in enumerate(zip(expected_pn, got_pn)):
            if want != got:
                first = index
                break
        rep.fail("pn_correspondence",
                 f"LEVELMODELPN rows {len(got_pn)} do not match the ordered "
                 f"Mode 6/7/9 LEVELMODEL rows {len(expected_pn)}; first "
                 f"difference at index {first}", "log")
    for key, rows in pn.items():
        light_words = light.get(key, [])
        hands_words = hands.get(key, {}).get("words")
        for pn_row in rows:
            _check_pn_row(pn_row, light_words, hands_words, rep,
                          f"dev {key[0]} {key[1]}")
    return expected_pn, got_pn


# --------------------------------------------------------------------------- analysis
def analyze(log_path, control_log_path, dump_dir, control_dir, frames, pip,
            width, height):
    rep = Report()
    views, models_out, brdfs, cuts, pn, hands, light = scan_log(
        Path(log_path), frames, rep, allow_pn=True)
    control_views, control_models, control_brdfs, control_cuts, control_pn, \
        control_hands, control_light = scan_log(
            Path(control_log_path), frames, rep, allow_pn=False)
    paths, weather = models.check_roots(Path(dump_dir), Path(control_dir),
                                        frames, set(pip), rep)

    pipset = set(pip)
    frameset = set(frames)
    expected = []
    for play in frames:
        if play in pipset:
            expected.append((play, "pip"))
        expected.append((play, "main"))
    for what, rows in (("log", views), ("control log", control_views)):
        sampled = [(row["play"], row["view"]) for row in rows
                   if row["play"] in frameset]
        if sampled != expected:
            rep.fail("pair_view_sequence",
                     f"{what}: sampled LEVELIVE views {sampled} != expected "
                     f"{expected}", "pair")

    expected_pn, got_pn = _pair_logs(expected, views, control_views, models_out,
                                     brdfs, cuts, pn, hands, light,
                                     control_models, control_brdfs, control_cuts,
                                     control_hands, control_light, frameset, rep)

    view_stats = []
    if paths is not None:
        for play, view in expected:
            row = next((item for item in views
                        if item["play"] == play and item["view"] == view), None)
            if row is None:
                continue
            key = (row["dev"], view)
            if key not in models_out or (play, view) not in paths:
                continue
            stats = _analyze_view(play, view, row, models_out[key],
                                  pn.get(key, []), light.get(key, []),
                                  hands.get(key), paths[(play, view)], weather,
                                  width, height, width * height, rep)
            view_stats.append(stats)

    changed_planes = {suffix: sum(view.get(f"changed_{suffix[:-4]}", 0)
                                  for view in view_stats)
                      for suffix in COMPARED_PLANES}
    totals = {
        "views": len(view_stats),
        "pn_rows": len(got_pn),
        "pn_rows_expected": len(expected_pn),
        "pn_prior_pixels": sum(view.get("pn_prior_pixels", 0)
                               for view in view_stats),
        "pn_new_pixels": sum(view.get("pn_new_pixels", 0) for view in view_stats),
        "pn_union_pixels": sum(view.get("pn_union_pixels", 0)
                               for view in view_stats),
        **{f"changed_{suffix}": changed_planes[suffix] for suffix in COMPARED_PLANES},
        "depth_invalid": sum(view.get("depth_invalid", 0) for view in view_stats),
        "depth_background_mismatches": sum(view.get("depth_background_mismatches", 0)
                                           for view in view_stats),
        "depth_hands_over": sum(view.get("depth_hands_over", 0)
                                for view in view_stats),
        "depth_uncovered_nearer": sum(view.get("depth_uncovered_nearer", 0)
                                      for view in view_stats),
        "depth_new_farther": sum(view.get("depth_new_farther", 0)
                                 for view in view_stats),
    }

    if len(view_stats) == len(expected) and \
            all(view.get("complete") for view in view_stats) and not rep.failures:
        if totals["pn_prior_pixels"] == 0:
            rep.fail("no_pn_prior_pixels",
                     "no pixel carries a Mode 6/7/9 draw id in the pre-PN run "
                     "over the run", "run")
        elif totals["pn_new_pixels"] == 0:
            rep.fail("no_pn_new_pixels",
                     "no pixel carries a Mode 6/7/9 draw id in the post-PN run "
                     "over the run", "run")
        elif totals["changed_depth.raw"] == 0:
            rep.fail("no_depth_change",
                     "no pixel changed hardware depth against the pre-PN "
                     "control over the run", "run")
        elif totals["changed_scene.raw"] == 0:
            rep.fail("no_scene_change",
                     "no pixel changed the scene plane against the pre-PN "
                     "control over the run", "run")

    return {
        "tool": TOOL,
        "author": AUTHOR,
        "contract": CONTRACT,
        "ancestor": ANCESTOR,
        "parity_claimed": False,
        "note": PARITY_NOTE,
        "mode": "pn_against_prior_cutout_control",
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"log": str(log_path), "control_log": str(control_log_path),
                   "dump": str(dump_dir), "control": str(control_dir),
                   "frames": list(frames), "pip": list(pip),
                   "size": f"{width}x{height}", "sampled_views": len(expected)},
        "requirements": {
            "sampled_views": len(view_stats),
            "pn_rows": totals["pn_rows"],
            "pn_prior_pixels": totals["pn_prior_pixels"],
            "pn_new_pixels": totals["pn_new_pixels"],
            "changed_depth.raw": totals["changed_depth.raw"],
            "changed_scene.raw": totals["changed_scene.raw"],
        },
        "views": view_stats,
        "totals": totals,
        "limits": {
            "max_frames": MAX_FRAMES,
            "max_pixels": MAX_PIXELS,
            "receipt_max_bytes": RECEIPT_MAX_BYTES,
            "max_light_words": MAX_LIGHT_WORDS,
            "max_gathered_rows": models.GATHER_MAX,
            "lod_range": [LOD_MIN, 1.0],
            "hands_depth_max": float(HANDS_DEPTH_MAX),
            "hands_vp_rtol": VP_RTOL,
            "hands_vp_atol": VP_ATOL,
        },
        "failures": rep.failures,
        "warnings": rep.warnings,
    }


# --------------------------------------------------------------------------- CLI
def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Independent CPU validation of the N7 M1 LEVELMODELPN "
                    "deferred PN tessellation stream: one post-PN deferred "
                    "cutout dump and log against the matched pre-PN textured "
                    "cutout run of the same frames.")
    ap.add_argument("--log", required=True,
                    help="post-PN engine log with LEVELIVE/LEVELBRDF/"
                         "LEVELMODELGEOM/LEVELMODEL/LEVELMODELCUT/LEVELHANDS/"
                         "LEVELLIGHTDATA/LEVELMODELPN rows")
    ap.add_argument("--control-log", dest="control_log", required=True,
                    help="the pre-PN cutout run's log; it carries no "
                         "LEVELMODELPN rows")
    ap.add_argument("--dump", required=True, help="post-PN deferred cutout live root")
    ap.add_argument("--control", required=True,
                    help="matched pre-PN deferred cutout live root of the same "
                         "frames")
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
    report = analyze(args.log, args.control_log, args.dump, args.control,
                     frames, pip, width, height)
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
          f"{len(report['warnings'])} warnings, {len(report['views'])} sampled "
          f"views)", file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())
