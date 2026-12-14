#!/usr/bin/env python3
"""Independent CPU decoder and validator for R4 G-buffer attachment planes.

Author: Qwen 3.8 Flash (OpenAI)

Reads one schema-1 r4_attachment_dump directory (manifest.jsonl + raw planes) and
validates the gbuffer position/color/depth planes of the selected views straight
from the raw bytes, using a CPU re-derivation of the G-buffer packing semantics:

  position (RGBA16F): xy = octahedral-encoded unit normal, z = view-space depth
      (positive for drawn geometry), w = the hemisphere/material bit word stored
      as a float value; decode by widening the half back to float32 and taking
      its IEEE-754 bit pattern.
  color (RGBA8): rgb = encoded material colour bytes, a = gloss.
  depth (D24S8): low 24 bits = UNORM depth, high byte = stencil; stencil bit 0
      marks foreground (non-sky) pixels.

Fail closed: any structural problem (missing / duplicate / out-of-order record,
wrong format, size mismatch, altered file, FNV mismatch, invalid pixel values)
is a failure with exit code 1. The whole-plane FNV-1a64 of every selected plane
is re-computed and must match the manifest before the plane is accepted.

This is diagnostic validation of a single dump. It computes no A/B differences,
no masks, no tolerances and never claims renderer parity. The pure decode
helpers (decode_position_plane, decode_oct_normal, decode_hemi_mtl,
decode_color_plane, decode_depth_plane) are importable for reuse by other
CPU-side analysis.

Python >= 3.10 and NumPy.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import stat
import sys
from pathlib import Path

import numpy as np

SCHEMA = 1
TOOL_NAME = "r4_attachment_dump"
MANIFEST_MAX_BYTES = 16 << 20
NAME_RE = re.compile(r"^[a-z0-9_]+$")
HEX16_RE = re.compile(r"^[0-9a-f]{16}$")
AA_MODES = ("none", "dlss", "fsr3", "taa", "smaa")
VIEWS = ("main", "pip")
GBUFFER_ROLES = ("position", "color", "depth")
REQUIRED_FORMAT = {
    "position": "r16g16b16a16_float",
    "color": "r8g8b8a8_unorm",
    "depth": "d24_unorm_s8_uint",
}
PIP_VELOCITY_ERROR = "velocity_unbound_pip"

# label -> (bytes_per_pixel, components, component_bits, numeric)
FORMATS = {
    "r16g16b16a16_float": (8, 4, "16,16,16,16", "float"),
    "r16g16_float": (4, 2, "16,16", "float"),
    "r8g8b8a8_unorm": (4, 4, "8,8,8,8", "unorm"),
    "r8g8b8a8_unorm_srgb": (4, 4, "8,8,8,8", "unorm_srgb"),
    "r10g10b10a2_unorm": (4, 4, "10,10,10,2", "unorm"),
    "r11g11b10_float": (4, 3, "11,11,10", "float"),
    "r32_float": (4, 1, "32", "float"),
    "r16_float": (2, 1, "16", "float"),
    "r8_unorm": (1, 1, "8", "unorm"),
    "r32g32b32a32_float": (16, 4, "32,32,32,32", "float"),
    "d24_unorm_s8_uint": (4, 2, "24,8", "unorm_uint"),
    "d32_float_s8x24_uint": (8, 2, "32,8", "float_uint"),
}

DUMP_KEYS = {
    "kind", "play_frame", "device_frame", "view", "seq", "stage", "role", "width", "height", "format",
    "bytes_per_pixel", "components", "component_bits", "numeric", "array_slice0", "byte_size", "file",
    "fnv1a64", "taa", "history_reset_pending", "render_size", "display_size",
}
ERROR_KEYS = {"kind", "play_frame", "view", "stage", "role", "reason", "detail"}
TAA_KEYS = {"aa_mode", "jitter_valid", "jitter_px", "jitter_ndc", "jitter_phase"}
RUN_KEYS = {"kind", "schema", "tool", "byte_budget", "frames"}


class InputError(Exception):
    """Bad caller input (CLI arguments). Exit code 2."""


# ----------------------------------------------------------------------------- helpers
def _is_int(x):
    return type(x) is int


def _is_finite_num(x):
    return type(x) in (int, float) and math.isfinite(x)


def _is_link(st):
    return stat.S_ISLNK(st.st_mode) or bool(getattr(st, "st_file_attributes", 0) & 0x400)


def _r(x, nd=6):
    if x is None:
        return None
    v = float(x)
    if not math.isfinite(v):
        return None
    return round(v, nd)


def fnv1a64(data: bytes) -> int:
    h = 0xCBF29CE484222325
    p = 0x100000001B3
    m = (1 << 64) - 1
    for b in data:
        h = ((h ^ b) * p) & m
    return h


def strict_loads(line: str):
    def pairs(items):
        d = {}
        for k, v in items:
            if k in d:
                raise ValueError("duplicate key " + repr(k))
            d[k] = v
        return d

    def const(c):
        raise ValueError("non-finite JSON constant " + c)

    return json.loads(line, object_pairs_hook=pairs, parse_constant=const)


class Report:
    def __init__(self):
        self.failures = []
        self.warnings = []

    def fail(self, code, detail, target=None):
        self.failures.append({"code": code, "target": target, "detail": detail})

    def warn(self, code, detail, target=None):
        self.warnings.append({"code": code, "target": target, "detail": detail})


# ----------------------------------------------------------------------------- decoders
# The position.w float is a bit-packed word, not a magnitude. A half value written
# from the packing below always widens back to the exact original float32 pattern
# (mantissa bits 0..12 are zero by construction and the exponent guard keeps the
# half finite), so widening and reinterpreting recovers the word.

HEMI_SCALE = 1.0 / 254.8
MTL_RANGE = 1.333333333
_MUST_BE_SET = 0x40000000
_MTL4_BIT = 0x02000000
_GUARD_BIT = 0x04000000
_SIGN_BIT = 0x80000000


def decode_position_plane(data: bytes, pixels: int):
    """Raw RGBA16F position plane -> (xy (N,2) f64 oct coords, z (N,) f64 view
    depth, bits (N,) uint32 float32 bit words of the packed w channel)."""
    v = np.frombuffer(data, dtype="<f2").reshape(pixels, 4)
    xy = v[:, :2].astype(np.float64)
    z = v[:, 2].astype(np.float64)
    bits = v[:, 3].astype(np.float32).view(np.uint32)
    return xy, z, bits


def decode_oct_normal(xy):
    """Octahedral [0,1]^2 coords -> (unit normals (N,3) f64, raw pre-normalization
    length (N,) f64)."""
    f = xy * 2.0 - 1.0
    fx, fy = f[:, 0], f[:, 1]
    az = 1.0 - np.abs(fx) - np.abs(fy)
    t = np.clip(-az, 0.0, 1.0)
    nx = fx + np.where(fx >= 0.0, -t, t)
    ny = fy + np.where(fy >= 0.0, -t, t)
    raw = np.stack([nx, ny, az], axis=1)
    ln = np.sqrt(nx * nx + ny * ny + az * az)
    safe = np.where(ln > 0.0, ln, 1.0)
    return raw / safe[:, None], ln


def decode_hemi_mtl(bits):
    """Packed float32 bit words -> (hemi code (N,) int64 0..255, mtl code (N,)
    int64 0..31). Bit 31 of the word is the material sign guard and equals the
    5th material bit."""
    hemi_code = ((bits >> np.uint32(13)) & np.uint32(255)).astype(np.int64)
    mtl_code = (((bits >> np.uint32(21)) & np.uint32(15))
                + ((bits >> np.uint32(27)) & np.uint32(16))).astype(np.int64)
    return hemi_code, mtl_code


def hemi_value(hemi_code):
    """Hemisphere light code (0..255) -> decoded float (slightly above 1 is valid)."""
    return hemi_code.astype(np.float64) * HEMI_SCALE


def mtl_value(mtl_code):
    """Material index code (0..31) -> decoded float in [0, 4/3)."""
    return mtl_code.astype(np.float64) * (1.0 / 31.0) * MTL_RANGE


def decode_color_plane(data: bytes, pixels: int):
    """Raw RGBA8 colour plane -> (N,4) uint8 codes; rgb = encoded colour, a = gloss."""
    return np.frombuffer(data, dtype=np.uint8).reshape(pixels, 4)


def decode_depth_plane(data: bytes, pixels: int):
    """Raw D24S8 plane -> (depth_code (N,) uint32, stencil (N,) uint32,
    foreground (N,) bool from stencil bit 0)."""
    v = np.frombuffer(data, dtype="<u4")
    depth_code = v & np.uint32(0xFFFFFF)
    stencil = (v >> np.uint32(24)) & np.uint32(0xFF)
    foreground = (stencil & np.uint32(1)).astype(bool)
    return depth_code, stencil, foreground


def packed_structure_counts(bits):
    """Violations of the packing invariants over the given bit words."""
    b = bits
    b25 = (b >> np.uint32(25)) & np.uint32(1)
    b26 = (b >> np.uint32(26)) & np.uint32(1)
    b31 = (b >> np.uint32(31)) & np.uint32(1)
    return {
        "low_bits_nonzero": int(((b & np.uint32(0x1FFF)) != 0).sum()),
        "must_be_set_clear": int((((b >> np.uint32(30)) & np.uint32(1)) == 0).sum()),
        "exponent_guard_missing": int(((b25 == 0) & (b26 == 0)).sum()),
        "exponent_all_ones": int((((b >> np.uint32(23)) & np.uint32(0xF)) == 0xF).sum()),
        "sign_guard_mismatch": int((b31 != b25).sum()),
    }


# Reference encoders: they reproduce the packing so CPU consumers (and the tests)
# can synthesize planes without reading a GPU. Not used for validation itself.

def pack_oct_normal(n):
    """Unit-ish normal -> octahedral [0,1]^2 coords."""
    x, y, z = (float(c) for c in n)
    s = abs(x) + abs(y) + abs(z)
    if s <= 0.0:
        raise ValueError("zero normal")
    x, y, z = x / s, y / s, z / s
    if z < 0.0:
        x, y = (1.0 - abs(y)) * (1.0 if x >= 0.0 else -1.0), \
               (1.0 - abs(x)) * (1.0 if y >= 0.0 else -1.0)
    return x * 0.5 + 0.5, y * 0.5 + 0.5


def pack_hemi_mtl_bits(hemi_code, mtl_code):
    """(hemi 0..255, material 0..31) -> the packed float32 bit word."""
    hc = int(hemi_code) & 255
    mc = int(mtl_code) & 31
    packed = _MUST_BE_SET | (hc << 13) | (mc << 21)
    if not (packed & _MTL4_BIT):
        packed |= _GUARD_BIT
    if mc & 16:
        packed |= _SIGN_BIT
    return packed


def f32_bits_to_half_words(bits):
    """Packed float32 bit word -> the half bit pattern an RGBA16F target stores.
    Raises when the conversion would not be bit-exact."""
    value = float(np.array([int(bits) & 0xFFFFFFFF], dtype=np.uint32).view(np.float32)[0])
    h = np.float16(value)
    if not np.isfinite(h) or float(h.astype(np.float32)) != value:
        raise ValueError(f"float32 word 0x{int(bits):08X} does not round-trip through half")
    return int(np.array(h, dtype=np.float16).view(np.uint16))


# ----------------------------------------------------------------------------- manifest
def _validate_dump_record(r, frames):
    p = []
    if set(r) != DUMP_KEYS:
        p.append(f"keys differ from schema 1 (missing {sorted(DUMP_KEYS - set(r))}, extra {sorted(set(r) - DUMP_KEYS)})")
        return p
    if not (_is_int(r["play_frame"]) and r["play_frame"] in frames):
        p.append("play_frame not in the header frame list")
    if not (_is_int(r["device_frame"]) and r["device_frame"] >= 0):
        p.append("bad device_frame")
    if r["view"] not in VIEWS:
        p.append("bad view")
    if not (_is_int(r["seq"]) and r["seq"] >= 0):
        p.append("bad seq")
    for k in ("stage", "role"):
        if not (isinstance(r[k], str) and NAME_RE.match(r[k])):
            p.append(f"bad {k}")
    if not (_is_int(r["width"]) and r["width"] > 0 and _is_int(r["height"]) and r["height"] > 0):
        p.append("bad width/height")
    fmt = FORMATS.get(r["format"]) if isinstance(r["format"], str) else None
    if fmt is None:
        p.append(f"unknown format {r['format']!r}")
    else:
        bpp, comps, bits, numeric = fmt
        if (r["bytes_per_pixel"], r["components"], r["component_bits"], r["numeric"]) != (bpp, comps, bits, numeric):
            p.append("bytes_per_pixel/components/component_bits/numeric inconsistent with format label")
        if _is_int(r["width"]) and _is_int(r["height"]) and r["byte_size"] != r["width"] * r["height"] * bpp:
            p.append("byte_size != width*height*bytes_per_pixel")
    if type(r["array_slice0"]) is not bool:
        p.append("bad array_slice0")
    if not (isinstance(r["fnv1a64"], str) and HEX16_RE.match(r["fnv1a64"])):
        p.append("bad fnv1a64")
    if r["history_reset_pending"] not in (-1, 0, 1) or type(r["history_reset_pending"]) is not int:
        p.append("history_reset_pending not in -1/0/1")
    for k in ("render_size", "display_size"):
        v = r[k]
        if not (isinstance(v, list) and len(v) == 2 and all(_is_int(x) and x >= 0 for x in v)):
            p.append(f"bad {k}")
    t = r["taa"]
    if not isinstance(t, dict) or set(t) != TAA_KEYS:
        p.append("bad taa object")
    else:
        if t["aa_mode"] not in AA_MODES:
            p.append(f"unknown aa_mode {t['aa_mode']!r}")
        if type(t["jitter_valid"]) is not bool:
            p.append("bad jitter_valid")
        for k in ("jitter_px", "jitter_ndc"):
            v = t[k]
            if not (isinstance(v, list) and len(v) == 2 and all(_is_finite_num(x) for x in v)):
                p.append(f"bad or non-finite {k}")
        if not _is_finite_num(t["jitter_phase"]):
            p.append("bad or non-finite jitter_phase")
    if isinstance(r["file"], str):
        want = f"f{r['play_frame']}_{r['view']}_{r['seq']:02d}_{r['stage']}_{r['role']}.raw"
        if r["file"] != want:
            p.append(f"file {r['file']!r} is not the dump-relative name {want!r} (path escape or rename)")
    elif not isinstance(r["file"], str):
        p.append("bad file")
    return p


def _validate_error_record(r, frames):
    if set(r) != ERROR_KEYS:
        return [f"error record keys differ from schema 1 ({sorted(set(r) ^ ERROR_KEYS)})"]
    p = []
    if not (_is_int(r["play_frame"]) and r["play_frame"] in frames):
        p.append("play_frame not in the header frame list")
    if r["view"] not in VIEWS:
        p.append("bad view")
    for k in ("stage", "role", "reason"):
        if not (isinstance(r[k], str) and NAME_RE.match(r[k])):
            p.append(f"bad {k}")
    if not isinstance(r["detail"], str):
        p.append("bad detail")
    return p


def _validate_run(h, frames, rep):
    if set(h) != RUN_KEYS:
        rep.fail("header_invalid", f"run record keys differ from schema 1 ({sorted(set(h) ^ RUN_KEYS)})")
        return
    if h["schema"] != SCHEMA or type(h["schema"]) is not int:
        rep.fail("header_invalid", f"schema {h['schema']!r} != {SCHEMA}")
    if h["tool"] != TOOL_NAME:
        rep.fail("header_invalid", f"tool {h['tool']!r}")
    if not (_is_int(h["byte_budget"]) and h["byte_budget"] > 0):
        rep.fail("header_invalid", "bad byte_budget")
    fr = h.get("frames")
    if not (isinstance(fr, list) and fr and all(_is_int(x) and x >= 0 for x in fr)):
        rep.fail("header_invalid", "bad frames list")
    elif fr != list(frames):
        rep.fail("frame_list_mismatch", f"manifest frames {fr!r} != requested {list(frames)!r}")


def load_manifest(dump_dir: Path, frames, rep):
    """Parse manifest.jsonl. Returns (dumps, errors) in file order, each record
    with an added '_line' index, or None if the manifest is unusable."""
    mpath = dump_dir / "manifest.jsonl"
    try:
        st = os.lstat(mpath)
        if not stat.S_ISREG(st.st_mode) or _is_link(st):
            rep.fail("manifest_not_regular", "manifest.jsonl is not a regular file")
            return None
        raw = mpath.read_bytes()
    except OSError as e:
        rep.fail("manifest_unreadable", str(e))
        return None
    if not raw:
        rep.fail("manifest_empty", "manifest.jsonl is empty")
        return None
    if len(raw) > MANIFEST_MAX_BYTES:
        rep.fail("manifest_oversize", f"manifest.jsonl is {len(raw)} bytes (limit {MANIFEST_MAX_BYTES})")
        return None
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as e:
        rep.fail("manifest_unreadable", f"not valid UTF-8: {e}")
        return None
    if not text.endswith("\n"):
        rep.fail("manifest_truncated", "last manifest line has no newline terminator")
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    header_frames = set(frames)
    dumps, errors = [], []
    seen = {}
    header_ok = False
    for i, line in enumerate(lines, 1):
        where = f"manifest line {i}"
        if not line.strip():
            rep.fail("manifest_blank_line", where)
            continue
        try:
            r = strict_loads(line)
        except ValueError as e:
            rep.fail("manifest_bad_json", f"{where}: {e}")
            continue
        if not isinstance(r, dict) or "kind" not in r:
            rep.fail("manifest_bad_record", f"{where}: not an object with 'kind'")
            continue
        kind = r["kind"]
        if i == 1:
            if kind != "run":
                rep.fail("manifest_no_header", "first record is not kind 'run'")
            else:
                header_ok = True
                _validate_run(r, frames, rep)
            continue
        if kind == "run":
            rep.fail("manifest_extra_header", f"{where}: second run record")
        elif kind == "dump":
            probs = _validate_dump_record(r, header_frames)
            if probs:
                rep.fail("dump_record_invalid", f"{where}: " + "; ".join(probs),
                         f"f{r.get('play_frame')}/{r.get('view')}/{r.get('stage')}/{r.get('role')}")
                continue
            key = (r["play_frame"], r["view"], r["stage"], r["role"])
            if key in seen:
                rep.fail("duplicate_record", f"{where}: {'/'.join(str(x) for x in key)} appears again")
                continue
            seen[key] = i
            dumps.append({**r, "_line": i})
        elif kind == "error":
            probs = _validate_error_record(r, header_frames)
            if probs:
                rep.fail("error_record_invalid", f"{where}: " + "; ".join(probs))
                continue
            key = (r["play_frame"], r["view"], r["stage"], r["role"])
            if key in seen:
                rep.fail("duplicate_record", f"{where}: {'/'.join(str(x) for x in key)} appears again")
                continue
            seen[key] = i
            errors.append({**r, "_line": i})
        else:
            rep.fail("manifest_unknown_kind", f"{where}: kind {kind!r}")
    if lines and not header_ok and not any(f["code"] == "manifest_no_header" for f in rep.failures):
        rep.fail("manifest_no_header", "no run header record")
    return dumps, errors


# ----------------------------------------------------------------------------- selection
def _expected_views(frames, pip_frames):
    out = []
    for f in frames:
        if f in pip_frames:
            out.append((f, "pip"))
        out.append((f, "main"))
    return out


def select_gbuffer(dumps, frames, pip_frames, size, rep):
    """Pick the gbuffer position/color/depth records of every expected view.
    Returns {view_key: {role: rec}}; structural problems go to `rep`."""
    expected = _expected_views(frames, pip_frames)
    sel = {k: {} for k in expected}
    for rec in dumps:
        if rec["stage"] != "gbuffer" or rec["role"] not in GBUFFER_ROLES:
            continue
        key = (rec["play_frame"], rec["view"])
        tid = f"f{rec['play_frame']}/{rec['view']}/{rec['role']}"
        if key not in sel:
            rep.fail("unexpected_gbuffer_record",
                     f"{tid} belongs to a view outside the selection "
                     f"(main follows --frames, pip follows --pip)", tid)
            continue
        if rec["role"] in sel[key]:
            rep.fail("duplicate_record", f"{tid} appears again at manifest line {rec['_line']}", tid)
            continue
        want = REQUIRED_FORMAT[rec["role"]]
        if rec["format"] != want:
            rep.fail("wrong_format", f"{tid}: format {rec['format']!r}, expected {want!r}", tid)
        if (rec["width"], rec["height"]) != tuple(size):
            rep.fail("size_mismatch", f"{tid}: {rec['width']}x{rec['height']} != requested "
                                      f"{size[0]}x{size[1]}", tid)
        if rec["array_slice0"]:
            rep.fail("array_slice0", f"{tid}: array resource dumped as slice 0 only", tid)
        sel[key][rec["role"]] = rec

    for key in expected:
        roles = sel[key]
        vtag = f"f{key[0]}/{key[1]}"
        missing = [r for r in GBUFFER_ROLES if r not in roles]
        if missing:
            rep.fail("missing_record", f"{vtag}: gbuffer {','.join(missing)} absent or invalid", vtag)
        if len(roles) != 3:
            continue
        lines = [roles[r]["_line"] for r in GBUFFER_ROLES]
        seqs = [roles[r]["seq"] for r in GBUFFER_ROLES]
        if lines != sorted(lines) or seqs != sorted(seqs) or len(set(seqs)) != 3:
            rep.fail("order_violation", f"{vtag}: gbuffer records not ordered position->color->depth "
                                        f"(lines {lines}, seq {seqs})", vtag)
        base = roles["position"]
        for role in ("color", "depth"):
            o = roles[role]
            if o["device_frame"] != base["device_frame"]:
                rep.fail("device_frame_mismatch", f"{vtag}/{role}: device_frame {o['device_frame']} != "
                                                  f"position {base['device_frame']}", f"{vtag}/{role}")
            if o["taa"] != base["taa"]:
                rep.fail("jitter_mismatch", f"{vtag}/{role}: taa/jitter block differs from position",
                         f"{vtag}/{role}")
            if o["history_reset_pending"] != base["history_reset_pending"] or o["render_size"] != base["render_size"]:
                rep.warn("plane_metadata_differs",
                         f"{vtag}/{role}: history_reset_pending or render_size differs from position",
                         f"{vtag}/{role}")

    for frame in pip_frames:
        p, m = sel.get((frame, "pip")), sel.get((frame, "main"))
        if not p or not m or len(p) != 3 or len(m) != 3:
            continue
        plines, mlines = [p[r]["_line"] for r in GBUFFER_ROLES], [m[r]["_line"] for r in GBUFFER_ROLES]
        if max(plines) >= min(mlines):
            rep.fail("order_violation", f"f{frame}: pip gbuffer records must precede main gbuffer records "
                                        f"(pip lines {plines}, main lines {mlines})", f"f{frame}")
    return sel


def check_errors(errors, frames, rep):
    """Only the pip gbuffer velocity not-applicable error record is tolerated."""
    for e in errors:
        ok = (e["reason"] == PIP_VELOCITY_ERROR and e["view"] == "pip" and e["stage"] == "gbuffer"
              and e["role"] == "velocity" and e["play_frame"] in frames)
        if not ok:
            tid = f"f{e['play_frame']}/{e['view']}/{e['stage']}/{e['role']}"
            rep.fail("unexpected_error", f"{tid}: error record reason {e['reason']!r} detail {e['detail']!r}", tid)


# ----------------------------------------------------------------------------- plane IO
def read_plane(dump_dir: Path, rec, rep, tid):
    """Safely read one referenced raw file and re-verify its FNV-1a64.
    Returns (data, sha256hex) or None. Nothing is decoded before acceptance."""
    p = dump_dir / rec["file"]
    real_dir = os.path.normcase(os.path.realpath(dump_dir))
    if os.path.normcase(os.path.dirname(os.path.realpath(p))) != real_dir:
        rep.fail("path_outside_dir", f"{rec['file']} resolves outside the dump directory", tid)
        return None
    try:
        st = os.lstat(p)
    except OSError as e:
        rep.fail("file_missing", f"{rec['file']}: {e}", tid)
        return None
    if not stat.S_ISREG(st.st_mode) or _is_link(st):
        rep.fail("file_not_regular", f"{rec['file']} is a link or not a regular file", tid)
        return None
    want = rec["byte_size"]
    if st.st_size != want:
        rep.fail("file_truncated" if st.st_size < want else "file_oversize",
                 f"{rec['file']}: {st.st_size} bytes on disk, manifest says {want}", tid)
        return None
    try:
        data = p.read_bytes()
    except OSError as e:
        rep.fail("file_unreadable", f"{rec['file']}: {e}", tid)
        return None
    if len(data) != want:
        rep.fail("file_truncated", f"{rec['file']}: read {len(data)} bytes, expected {want}", tid)
        return None
    fnv = f"{fnv1a64(data):016x}"
    if fnv != rec["fnv1a64"]:
        rep.fail("fnv_mismatch", f"{rec['file']}: computed {fnv}, manifest {rec['fnv1a64']}", tid)
        return None
    return data, hashlib.sha256(data).hexdigest()


# ----------------------------------------------------------------------------- summaries
def _rng(a):
    if a is None or a.size == 0:
        return None
    return {"min": _r(np.min(a)), "max": _r(np.max(a))}


def _hist(arr, bins):
    cnt = np.bincount(arr, minlength=bins)
    return {str(int(i)): int(c) for i, c in enumerate(cnt) if c}


def _grid(w, h, k=5):
    return [(w * (i + 1) // (k + 1), h * (j + 1) // (k + 1)) for j in range(k) for i in range(k)]


def _plane_meta(rec, sha):
    return {"file": rec["file"], "format": rec["format"], "byte_size": rec["byte_size"],
            "fnv1a64": rec["fnv1a64"], "raw_verified": True, "sha256": sha}


def summarize_position(xy, z, bits, fg, pixels, rep, vtag):
    fin = np.isfinite(xy) & (np.isfinite(z)[:, None])
    bad_xy = int((~fin[:, 0]).sum() + (~fin[:, 1]).sum())
    bad_z = int((~np.isfinite(z)).sum())
    bad_w = int((~np.isfinite(bits.view(np.float32).astype(np.float64))).sum())
    out = {"pixels": int(pixels), "nonfinite": {"xy": bad_xy, "z": bad_z, "w": bad_w}}
    if bad_xy or bad_z or bad_w:
        rep.fail("nonfinite_float", f"{vtag}/position: non-finite half values "
                                    f"(xy {bad_xy}, z {bad_z}, w {bad_w})", f"{vtag}/position")
        return out, None
    in_rng = (xy >= 0.0) & (xy <= 1.0)
    oob = int((~in_rng).sum())
    out["oct_xy"] = {"x": _rng(xy[:, 0]), "y": _rng(xy[:, 1])}
    out["oct_xy_in_range"] = {"pixels": int((in_rng[:, 0] & in_rng[:, 1]).sum()),
                              "component_violations": oob}
    if oob:
        rep.fail("oct_out_of_range", f"{vtag}/position: {oob} oct coordinate components outside [0,1]",
                 f"{vtag}/position")
        return out, None
    normals, raw_len = decode_oct_normal(xy)
    hemi_code, mtl_code = decode_hemi_mtl(bits)
    nonzero = (bits != 0) | (xy != 0.0).any(axis=1) | (z != 0.0)
    if fg is not None:
        bad_zn = int((~(z > 0.0))[fg].sum())
        if bad_zn:
            rep.fail("view_depth_nonpositive", f"{vtag}/position: {bad_zn} foreground pixels with view "
                                               f"depth <= 0", f"{vtag}/position")
        counts = packed_structure_counts(bits[fg]) if fg.any() else {k: 0 for k in packed_structure_counts(bits[:1])}
        viol = sum(counts.values())
        if viol:
            rep.fail("packed_word_structure", f"{vtag}/position: {viol} foreground packed words violate the "
                                              f"encoding invariants {counts}", f"{vtag}/position")
        out["foreground_checks"] = {"view_depth_nonpositive": bad_zn, "packed_structure": counts}
        if fg.any():
            norm_fg, ln_fg = normals[fg], raw_len[fg]
        else:
            norm_fg, ln_fg = normals, raw_len
    else:
        rep.warn("foreground_checks_skipped", f"{vtag}: depth plane unavailable, foreground-conditioned "
                                              f"position checks skipped", vtag)
        counts = {k: 0 for k in packed_structure_counts(bits[:1])}
        out["foreground_checks"] = counts
        norm_fg, ln_fg = normals, raw_len
    if norm_fg.shape[0]:
        unit = np.linalg.norm(norm_fg, axis=1)
        err = float(np.max(np.abs(unit - 1.0)))
        raw_ok = bool(np.isfinite(ln_fg).all() and (ln_fg > 0.0).all())
    else:
        unit = ln_fg = None
        err, raw_ok = None, False
    out["normal_length"] = {"unit_max_abs_error": _r(err, 9) if err is not None else None,
                            "raw_min": _r(np.min(ln_fg)) if ln_fg is not None else None,
                            "raw_max": _r(np.max(ln_fg)) if ln_fg is not None else None}
    if not raw_ok or err is None or not math.isfinite(err) or err > 1e-3:
        rep.fail("normal_not_normalized", f"{vtag}/position: decoded normals are not finite unit vectors "
                                          f"(max abs length error {err})", f"{vtag}/position")
    out["view_depth"] = {"all": _rng(z), "foreground": _rng(z[fg]) if fg is not None and fg.any() else None}
    out["hemi"] = {"min": _r(np.min(hemi_value(hemi_code))), "max": _r(np.max(hemi_value(hemi_code)))}
    out["mtl"] = {"min": _r(np.min(mtl_value(mtl_code))), "max": _r(np.max(mtl_value(mtl_code)))}
    out["hemi_code_histogram"] = _hist(hemi_code, 256)
    out["mtl_code_histogram"] = _hist(mtl_code, 32)
    out["packed_structure_all"] = packed_structure_counts(bits)
    if fg is not None and (~fg).any():
        bg_payload = int((nonzero & ~fg).sum())
        if bg_payload:
            rep.warn("position_payload_on_background", f"{vtag}: {bg_payload} background pixels carry "
                                                       f"non-zero position data", vtag)
        out["hemi_code_histogram_fg"] = _hist(hemi_code[fg], 256)
        out["mtl_code_histogram_fg"] = _hist(mtl_code[fg], 32)
    return out, (xy, z, bits, normals, hemi_code, mtl_code)


def position_samples(decoded, w, h):
    if decoded is None:
        return []
    xy, z, bits, normals, hemi_code, mtl_code = decoded
    hv, mv = hemi_value(hemi_code), mtl_value(mtl_code)
    samples = []
    for x, y in _grid(w, h):
        i = y * w + x
        samples.append({"x": int(x), "y": int(y),
                        "oct_xy": [_r(xy[i, 0]), _r(xy[i, 1])],
                        "view_depth": _r(z[i]),
                        "normal": [_r(normals[i, 0]), _r(normals[i, 1]), _r(normals[i, 2])],
                        "hemi": _r(hv[i]), "mtl": _r(mv[i]),
                        "hemi_code": int(hemi_code[i]), "mtl_code": int(mtl_code[i])})
    return samples


def summarize_color(codes):
    return {"pixels": int(codes.shape[0]),
            "codes": {n: {"min": int(codes[:, i].min()), "max": int(codes[:, i].max())}
                      for i, n in enumerate(("r", "g", "b", "a"))},
            "rgb": {n: _rng(codes[:, i].astype(np.float64) / 255.0) for i, n in enumerate(("r", "g", "b"))},
            "gloss": _rng(codes[:, 3].astype(np.float64) / 255.0)}


def color_samples(codes, w, h):
    out = []
    for x, y in _grid(w, h):
        i = y * w + x
        c = codes[i]
        out.append({"x": int(x), "y": int(y), "codes": [int(v) for v in c],
                    "rgb": [_r(v / 255.0) for v in c[:3]], "gloss": _r(int(c[3]) / 255.0)})
    return out


def summarize_depth(depth_code, stencil, foreground, pixels):
    fg_n = int(foreground.sum())
    return {"pixels": int(pixels),
            "foreground": {"pixels": fg_n, "ratio": _r(fg_n / pixels if pixels else 0.0, 8)},
            "depth_code": {"min": int(depth_code.min()), "max": int(depth_code.max())},
            "depth_unorm": _rng(depth_code.astype(np.float64) / 16777215.0),
            "far_depth_pixels": int((depth_code == np.uint32(0xFFFFFF)).sum()),
            "stencil_histogram": _hist(stencil, 256)}


def depth_samples(depth_code, stencil, foreground, w, h):
    out = []
    for x, y in _grid(w, h):
        i = y * w + x
        out.append({"x": int(x), "y": int(y), "depth_code": int(depth_code[i]),
                    "depth_unorm": _r(int(depth_code[i]) / 16777215.0),
                    "stencil": int(stencil[i]), "foreground": bool(foreground[i])})
    return out


# ----------------------------------------------------------------------------- analysis
def analyze_view(dump_dir, w, h, vkey, roles, rep):
    pixels = w * h
    vtag = f"f{vkey[0]}/{vkey[1]}"
    base = roles.get("position") or next(iter(roles.values()), None)
    view = {"target": vtag, "frame": vkey[0], "view": vkey[1], "pixels": int(pixels),
            "device_frame": base["device_frame"] if base else None,
            "aa": {k: base["taa"][k] for k in TAA_KEYS} if base else None,
            "history_reset_pending": base["history_reset_pending"] if base else None,
            "planes": {}}
    decoded = {}
    for role in GBUFFER_ROLES:
        rec = roles.get(role)
        if rec is None:
            continue
        out = read_plane(dump_dir, rec, rep, f"{vtag}/{role}")
        if out is not None:
            decoded[role] = (rec, out[0], out[1])

    fg = None
    if "depth" in decoded:
        rec, data, sha = decoded["depth"]
        depth_code, stencil, fg = decode_depth_plane(data, pixels)
        fg_n = int(fg.sum())
        if fg_n == 0:
            rep.fail("no_foreground", f"{vtag}/depth: no pixel has stencil bit 0 set (empty foreground)",
                     f"{vtag}/depth")
        dsum = _plane_meta(rec, sha)
        dsum.update(summarize_depth(depth_code, stencil, fg, pixels))
        dsum["samples"] = depth_samples(depth_code, stencil, fg, w, h)
        view["planes"]["depth"] = dsum
        view["foreground_pixels"] = fg_n

    pos_dec = None
    if "position" in decoded:
        rec, data, sha = decoded["position"]
        xy, z, bits = decode_position_plane(data, pixels)
        psum, pos_dec = summarize_position(xy, z, bits, fg, pixels, rep, vtag)
        pfull = _plane_meta(rec, sha)
        pfull.update(psum)
        pfull["samples"] = position_samples(pos_dec, w, h)
        view["planes"]["position"] = pfull

    if "color" in decoded:
        rec, data, sha = decoded["color"]
        codes = decode_color_plane(data, pixels)
        csum = _plane_meta(rec, sha)
        csum.update(summarize_color(codes))
        csum["samples"] = color_samples(codes, w, h)
        view["planes"]["color"] = csum
    return view


def analyze_dump(dump_dir, frames, pip_frames, size):
    """Validate one dump directory. Returns the report dict (also usable as a
    library call; raises InputError only for bad arguments)."""
    dump_dir = Path(dump_dir)
    frames = list(frames)
    pip_frames = list(pip_frames)
    size = list(size)
    if not frames or len(set(frames)) != len(frames) or not all(_is_int(f) and f >= 0 for f in frames):
        raise InputError("--frames must be a unique non-empty list of non-negative integers")
    if not set(pip_frames) <= set(frames) or len(set(pip_frames)) != len(pip_frames):
        raise InputError("--pip frames must be unique and a subset of --frames")
    if not (len(size) == 2 and all(_is_int(v) and v > 0 for v in size)):
        raise InputError("size must be two positive integers")
    rep = Report()
    if not dump_dir.is_dir():
        rep.fail("dir_missing", f"{dump_dir} is not a directory")
        loaded = None
    else:
        loaded = load_manifest(dump_dir, frames, rep)
    w, h = size
    views = []
    if loaded is not None:
        dumps, errors = loaded
        check_errors(errors, frames, rep)
        sel = select_gbuffer(dumps, frames, pip_frames, size, rep)
        for vkey in _expected_views(frames, pip_frames):
            roles = {r: rec for r, rec in sel[vkey].items()
                     if (rec["format"] == REQUIRED_FORMAT[r]
                         and (rec["width"], rec["height"]) == (w, h)
                         and not rec["array_slice0"])}
            views.append(analyze_view(dump_dir, w, h, vkey, roles, rep))
    return {
        "tool": "gbuffer", "author": "Qwen 3.8 Flash (OpenAI)",
        "mode": "single_dump_structural_validation",
        "parity_claimed": False,
        "note": "Single-side structural validation and CPU decode of the selected gbuffer planes. "
                "No tolerances, no A/B or masked comparisons, no claim that two renderers match.",
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"dump": str(dump_dir), "frames": frames, "pip_frames": pip_frames,
                   "size": [w, h],
                   "fnv_checked": True},
        "expected_views": [f"f{f}/{v}" for (f, v) in _expected_views(frames, pip_frames)],
        "failures": rep.failures, "warnings": rep.warnings, "views": views,
    }


# ----------------------------------------------------------------------------- CLI
def _parse_int_list(text, what):
    out = []
    for part in text.split(","):
        part = part.strip()
        if not part.isdigit():
            raise InputError(f"{what} must be a comma-separated list of non-negative integers, got {part!r}")
        out.append(int(part))
    if not out:
        raise InputError(f"{what} must not be empty")
    return out


def _parse_size(text):
    m = re.match(r"^(\d+)x(\d+)$", text.strip())
    if not m or int(m.group(1)) <= 0 or int(m.group(2)) <= 0:
        raise InputError(f"--size must look like WxH with positive integers, got {text!r}")
    return int(m.group(1)), int(m.group(2))


def main(argv=None):
    ap = argparse.ArgumentParser(description="Independent CPU validation and decode of R4 G-buffer "
                                             "attachment planes in one schema-1 dump directory.")
    ap.add_argument("--dump", required=True, help="dump directory (manifest.jsonl + raw planes)")
    ap.add_argument("--frames", required=True, help="comma-separated play frames, e.g. 80,250,251,800,1775")
    ap.add_argument("--pip", default="", help="comma-separated subset of --frames whose pip views are expected")
    ap.add_argument("--size", required=True, help="required attachment size, e.g. 2560x1440")
    ap.add_argument("--output", help="write the JSON report here instead of stdout")
    args = ap.parse_args(argv)
    try:
        frames = _parse_int_list(args.frames, "--frames")
        pip = _parse_int_list(args.pip, "--pip") if args.pip.strip() else []
        size = _parse_size(args.size)
    except InputError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    try:
        report = analyze_dump(args.dump, frames, pip, size)
    except InputError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if args.output:
        Path(args.output).write_text(text, encoding="utf-8")
    else:
        sys.stdout.write(text)
    print(f"status: {report['status']} ({len(report['failures'])} failures, {len(report['warnings'])} warnings, "
          f"{len(report['views'])} views)", file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())
