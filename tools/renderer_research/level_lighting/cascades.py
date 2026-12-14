#!/usr/bin/env python3
"""Independent CPU checker for R4 sun72 shadow-cascade planes in one schema-1
r4_attachment_dump directory, with an optional strict A/B comparison.

Author: GLM 5.3 Flash (Z.AI)

Bounded offline pilot: reads only the stage "sun72" planes (roles sun0, sun1,
sun2) of the requested play frames/views straight from the raw D24S8 bytes and
validates the manifest grammar of every row. Structural rules, verified against
the pinned R4 baseline dump (manifest only; see CASCADES.md):

  - manifest.jsonl is a header run record plus dump/error rows, no footer.
  - seq is per play per view across all stages: all dump rows of one view in
    file order must have strictly increasing seq. Rows do not disappear between
    stages; the tolerated pip velocity error row carries no seq and consumes none.
  - each requested play lists its pip view rows (iff requested) before its main
    view rows.
  - each requested view carries exactly the sun72 roles sun0, sun1, sun2, in
    that file order, all d24_unorm_s8_uint, at the pinned square edges
    2048/2048/1024, array_slice0 false, render_size and display_size equal to
    the CLI size, device_frame and the taa/jitter block identical within the
    view's sun72 group (jitter is compared inside shadow stages only, never
    against other stages; history_reset_pending is never compared because other
    stages may refresh it).
  - exactly one diagnostic error row per requested pip frame is tolerated and
    only if it equals, field for field,
    {"kind":"error","play_frame":<frame>,"view":"pip","stage":"gbuffer",
     "role":"velocity","reason":"velocity_unbound_pip","detail":""}.
    Any other error row, a duplicate, or one on a non-requested frame is a
    failure. The tolerated count is reported.

Plane handling: files must be regular, non-link, inside the dump directory,
exact byte_size; the complete FNV-1a64 of every selected plane is re-computed
and must match the manifest. The report carries the raw sha256 plus an
FNV-1a64 over the little-endian uint32 stream of the masked low-24 depth codes.
Depth compares use the low 24 bits only; stencil-only changes are reported
separately and are not failures.

--other compares two dumps: equal selected keys and equal camera jitter per
view are required; per map it reports coverage XOR, intersection, differing raw
depth count and max absolute depth-code delta with no tolerances. ANY depth or
coverage difference fails (exit 1). Stencil-only differences do not fail.

Diagnostic validation only. No tolerances, no masks, no native parity claim.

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

from gbuffer import fnv1a64, strict_loads

SCHEMA = 1
TOOL_NAME = "r4_attachment_dump"
STAGE = "sun72"
ROLES = ("sun0", "sun1", "sun2")
SHADOW_EDGES = {"sun0": 2048, "sun1": 2048, "sun2": 1024}
REQUIRED_FORMAT = "d24_unorm_s8_uint"
CLEAR_CODE = 0xFFFFFF
MANIFEST_MAX_BYTES = 16 << 20
NAME_RE = re.compile(r"^[a-z0-9_]+$")
HEX16_RE = re.compile(r"^[0-9a-f]{16}$")
AA_MODES = ("none", "dlss", "fsr3", "taa", "smaa")
VIEWS = ("main", "pip")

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

AUTHOR = "GLM 5.3 Flash (Z.AI)"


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


class Report:
    def __init__(self):
        self.failures = []
        self.warnings = []
        self.tolerated_errors = []

    def fail(self, code, detail, target=None):
        self.failures.append({"code": code, "target": target, "detail": detail})

    def warn(self, code, detail, target=None):
        self.warnings.append({"code": code, "target": target, "detail": detail})


def _expected_views(frames, pip_frames):
    """Requested views in required order: pip (iff requested) then main per play."""
    out = []
    for f in frames:
        if f in pip_frames:
            out.append((f, "pip"))
        out.append((f, "main"))
    return out


# ----------------------------------------------------------------------------- grammar
def _validate_dump_record(r, frames):
    p = []
    if set(r) != DUMP_KEYS:
        p.append(f"keys differ from schema 1 (missing {sorted(DUMP_KEYS - set(r))}, extra {sorted(set(r) - DUMP_KEYS)})")
        return p
    if not (isinstance(r["play_frame"], int) and not isinstance(r["play_frame"], bool)
            and r["play_frame"] in frames):
        p.append("play_frame not in the header frame list")
    if not (_is_int(r["device_frame"]) and r["device_frame"] >= 0):
        p.append("bad device_frame")
    if not (isinstance(r["view"], str) and r["view"] in VIEWS):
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
        if not (isinstance(t["aa_mode"], str) and t["aa_mode"] in AA_MODES):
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
    else:
        p.append("bad file")
    return p


def _tolerated_error(r, frames, pip_frames):
    """True iff r is exactly the one permitted pip velocity error row."""
    return (r["play_frame"] in frames and r["play_frame"] in pip_frames
            and r["view"] == "pip" and r["stage"] == "gbuffer" and r["role"] == "velocity"
            and r["reason"] == "velocity_unbound_pip" and r["detail"] == "")


def _validate_error_record(r, frames, pip_frames, rep, where, err_seen):
    if set(r) != ERROR_KEYS:
        rep.fail("error_record_invalid", f"{where}: error record keys differ from schema 1 "
                                         f"({sorted(set(r) ^ ERROR_KEYS)})")
        return
    bad = []
    if not (_is_int(r["play_frame"]) and r["play_frame"] in frames):
        bad.append("play_frame not in the header frame list")
    if not (isinstance(r["view"], str) and r["view"] in VIEWS):
        bad.append("bad view")
    for k in ("stage", "role", "reason"):
        if not (isinstance(r[k], str) and NAME_RE.match(r[k])):
            bad.append(f"bad {k}")
    if not isinstance(r["detail"], str):
        bad.append("bad detail")
    if bad:
        rep.fail("error_record_invalid", f"{where}: " + "; ".join(bad))
        return
    if not _tolerated_error(r, frames, pip_frames):
        rep.fail("unexpected_error",
                 f"{where}: error row f{r['play_frame']}/{r['view']}/{r['stage']}/{r['role']} "
                 f"reason {r['reason']!r} detail {r['detail']!r} is not the one permitted "
                 f"pip velocity_unbound_pip row")
    elif r["play_frame"] in err_seen:
        rep.fail("duplicate_error_row",
                 f"{where}: second tolerated pip error row for play f{r['play_frame']}")
    else:
        err_seen.add(r["play_frame"])
        rep.tolerated_errors.append(r["play_frame"])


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


def load_manifest(dump_dir: Path, frames, pip_frames, rep):
    """Parse manifest.jsonl (header + dump/error rows, no footer). Returns
    (dumps, errors) in file order with added '_line', or None if unusable."""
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
    seq_last = {}
    main_seen = set()
    err_seen = set()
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
            rep.fail("manifest_extra_header", f"{where}: second run record (no footer rows)")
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
            vkey = (r["play_frame"], r["view"])
            last = seq_last.get(vkey)
            if last is not None and r["seq"] <= last:
                rep.fail("seq_regression",
                         f"{where}: seq {r['seq']} does not increase within view "
                         f"f{vkey[0]}/{vkey[1]} (previous {last}; seq is per play per view "
                         f"across all stages)", f"f{vkey[0]}/{vkey[1]}")
            seq_last[vkey] = r["seq"]
            if vkey[1] == "main":
                main_seen.add(vkey[0])
            elif vkey[0] in main_seen:
                rep.fail("view_order_violation",
                         f"{where}: pip rows of play f{vkey[0]} must precede its main rows",
                         f"f{vkey[0]}")
            seen[key] = i
            dumps.append({**r, "_line": i})
        elif kind == "error":
            _validate_error_record(r, header_frames, set(pip_frames), rep, where, err_seen)
            errors.append({**r, "_line": i})
        else:
            rep.fail("manifest_unknown_kind", f"{where}: kind {kind!r}")
    if lines and not header_ok and not any(f["code"] == "manifest_no_header" for f in rep.failures):
        rep.fail("manifest_no_header", "no run header record")
    return dumps, errors


# ----------------------------------------------------------------------------- selection
def select_sun72(dumps, frames, pip_frames, size, edges, rep):
    """Pick the sun72 sun0/sun1/sun2 records of every requested view and check
    the in-view invariants. Returns {(play, view): {role: rec}}."""
    expected = _expected_views(frames, pip_frames)
    sel = {k: {} for k in expected}
    for rec in dumps:
        if rec["stage"] != STAGE:
            continue
        key = (rec["play_frame"], rec["view"])
        tid = f"f{rec['play_frame']}/{rec['view']}/{rec['role']}"
        if key not in sel:
            rep.fail("unexpected_sun72_record",
                     f"{tid} belongs to a view outside the selection "
                     f"(main follows --frames, pip follows --pip)", tid)
            continue
        if rec["role"] not in ROLES:
            rep.fail("unexpected_sun72_role", f"{tid}: role {rec['role']!r} outside {','.join(ROLES)}", tid)
            continue
        if rec["role"] in sel[key]:
            rep.fail("duplicate_record", f"{tid} appears again at manifest line {rec['_line']}", tid)
            continue
        sel[key][rec["role"]] = rec

    for key in expected:
        roles = sel[key]
        vtag = f"f{key[0]}/{key[1]}"
        missing = [r for r in ROLES if r not in roles]
        if missing:
            rep.fail("missing_sun72_record", f"{vtag}: sun72 {','.join(missing)} absent or invalid", vtag)
        if len(roles) != len(ROLES):
            continue
        lines = [roles[r]["_line"] for r in ROLES]
        if lines != sorted(lines):
            rep.fail("role_order_violation",
                     f"{vtag}: sun72 records not ordered sun0->sun1->sun2 (lines {lines})", vtag)
        base = roles["sun0"]
        for role in ROLES:
            o = roles[role]
            tid = f"{vtag}/{role}"
            edge = edges[role]
            if o["format"] != REQUIRED_FORMAT:
                rep.fail("wrong_format", f"{tid}: format {o['format']!r}, expected {REQUIRED_FORMAT!r}",
                         tid)
            if (o["width"], o["height"]) != (edge, edge):
                rep.fail("extent_mismatch", f"{tid}: {o['width']}x{o['height']} != pinned {edge}x{edge}", tid)
            if o["array_slice0"]:
                rep.fail("array_slice0", f"{tid}: cascade dumped as slice 0 only", tid)
            if o["render_size"] != list(size) or o["display_size"] != list(size):
                rep.fail("size_mismatch", f"{tid}: render/display {o['render_size']}/{o['display_size']} "
                                          f"!= requested {list(size)}", tid)
            if o["device_frame"] != base["device_frame"]:
                rep.fail("device_frame_mismatch", f"{tid}: device_frame {o['device_frame']} != "
                                                  f"sun0 {base['device_frame']}", tid)
            if o["taa"] != base["taa"]:
                rep.fail("jitter_mismatch", f"{tid}: taa/jitter block differs from sun0 within the "
                                            f"shadow stage", tid)
    return sel


def _pinned_ok(rec, edges):
    """True iff the record matches the pinned role extent and D24S8 format.
    Callers must not read or decode a plane when this is False (a wrong-format
    row at the same bytes-per-pixel would otherwise reshape or misread)."""
    edge = edges.get(rec["role"])
    return (rec["format"] == REQUIRED_FORMAT and rec["array_slice0"] is False
            and edge is not None and (rec["width"], rec["height"]) == (edge, edge))


# ----------------------------------------------------------------------------- plane IO
def read_plane(dump_dir: Path, rec, rep, tid):
    """Safely read one referenced raw file and re-verify its complete FNV-1a64.
    Returns (data, sha256hex) or None."""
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


# ----------------------------------------------------------------------------- decoding
def decode_depth24(data: bytes):
    """Raw D24S8 little-endian uint32 plane -> (depth_code (N,) low-24 uint32,
    stencil (N,) uint8). Depth compares use depth_code only."""
    v = np.frombuffer(data, dtype="<u4")
    return v & np.uint32(CLEAR_CODE), ((v >> np.uint32(24)) & np.uint32(0xFF)).astype(np.uint8)


def depth24_hash(depth_code) -> str:
    """FNV-1a64 over the packed little-endian uint32 stream of the masked codes."""
    return f"{fnv1a64(depth_code.astype('<u4', copy=False).tobytes()):016x}"


def summarize_plane(rec, sha, depth_code, stencil, pixels):
    nonclear = depth_code != np.uint32(CLEAR_CODE)
    nc = int(nonclear.sum())
    nz = stencil != 0
    out = {
        "file": rec["file"], "format": rec["format"], "byte_size": rec["byte_size"],
        "fnv1a64": rec["fnv1a64"], "raw_verified": True, "sha256": sha,
        "pixels": int(pixels),
        "coverage": {"nonclear_pixels": nc, "clear_pixels": int(pixels) - nc,
                     "nonclear_ratio": _r(nc / pixels if pixels else 0.0, 8)},
        "depth_code_nonclear": ({"min": int(depth_code[nonclear].min()), "max": int(depth_code[nonclear].max())}
                                if nc else None),
        "depth_unorm_nonclear": ({"min": _r(int(depth_code[nonclear].min()) / 16777215.0),
                                  "max": _r(int(depth_code[nonclear].max()) / 16777215.0)} if nc else None),
        "stencil": {"nonzero_pixels": int(nz.sum()), "bit0_pixels": int((stencil & 1).sum()),
                    "max": int(stencil.max())},
        "hash": {"fnv1a64_raw": rec["fnv1a64"], "sha256_raw": sha, "fnv1a64_depth24": depth24_hash(depth_code)},
    }
    return out, nonclear


# ----------------------------------------------------------------------------- analysis
def analyze_view(dump_dir, size, vkey, roles, rep, edges):
    pixels = roles["sun0"]["width"] * roles["sun0"]["height"]
    vtag = f"f{vkey[0]}/{vkey[1]}"
    view = {"target": vtag, "frame": vkey[0], "view": vkey[1], "cascade_pixels": int(pixels),
            "device_frame": roles["sun0"]["device_frame"],
            "jitter": {k: roles["sun0"]["taa"][k] for k in TAA_KEYS},
            "history_reset_pending": roles["sun0"]["history_reset_pending"],
            "planes": {}}
    for role in ROLES:
        rec = roles[role]
        if not _pinned_ok(rec, edges):
            continue  # selection already failed the pinned extent/format check; never read
        pixels = rec["width"] * rec["height"]
        out = read_plane(dump_dir, rec, rep, f"{vtag}/{role}")
        if out is None:
            continue
        data, sha = out
        if rec["byte_size"] != pixels * 4:
            rep.fail("byte_size_mismatch", f"{vtag}/{role}: byte_size {rec['byte_size']} != "
                                           f"{pixels}*4", f"{vtag}/{role}")
            continue
        depth_code, stencil = decode_depth24(data)
        psum, _ = summarize_plane(rec, sha, depth_code, stencil, pixels)
        view["planes"][role] = psum
    return view


def analyze_dump(dump_dir, frames, pip_frames, size, edges=None):
    """Validate one dump directory's sun72 planes. Returns the report dict
    (library entry point; raises InputError only for bad arguments)."""
    edges = dict(SHADOW_EDGES if edges is None else edges)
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
    if set(edges) != set(ROLES) or not all(_is_int(v) and v > 0 for v in edges.values()):
        raise InputError("edges must map every sun0/sun1/sun2 role to a positive square edge")
    rep = Report()
    if not dump_dir.is_dir():
        rep.fail("dir_missing", f"{dump_dir} is not a directory")
        loaded = None
    else:
        loaded = load_manifest(dump_dir, frames, pip_frames, rep)
    views = []
    if loaded is not None:
        dumps, _errors = loaded
        sel = select_sun72(dumps, frames, pip_frames, size, edges, rep)
        for vkey in _expected_views(frames, pip_frames):
            if len(sel[vkey]) == len(ROLES):
                views.append(analyze_view(dump_dir, size, vkey, sel[vkey], rep, edges))
    return {
        "tool": "cascades", "author": AUTHOR,
        "mode": "single_dump_structural_validation",
        "parity_claimed": False,
        "note": "Offline structural validation of the selected sun72 cascade planes. "
                "No tolerances, no A/B masked comparison here, no claim that two renderers match.",
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"dump": str(dump_dir), "frames": frames, "pip_frames": pip_frames, "size": size,
                   "shadow_edges": {r: edges[r] for r in ROLES}, "fnv_checked": True},
        "expected_views": [f"f{f}/{v}" for (f, v) in _expected_views(frames, pip_frames)],
        "tolerated_error_rows": {"count": len(rep.tolerated_errors),
                                 "frames": sorted(set(rep.tolerated_errors))},
        "failures": rep.failures, "warnings": rep.warnings, "views": views,
    }


# ----------------------------------------------------------------------------- A/B compare
def _compare_view(dump_a, dump_b, roles_a, roles_b, size, rep, vkey, edges):
    vtag = f"f{vkey[0]}/{vkey[1]}"
    out = {"target": vtag, "maps": {}}
    if roles_a["sun0"]["taa"] != roles_b["sun0"]["taa"]:
        rep.fail("compare_jitter_mismatch", f"{vtag}: camera jitter (taa block) differs between dumps", vtag)
    if roles_a["sun0"]["device_frame"] != roles_b["sun0"]["device_frame"]:
        rep.fail("compare_device_frame_mismatch",
                 f"{vtag}: device_frame {roles_a['sun0']['device_frame']} (dump) != "
                 f"{roles_b['sun0']['device_frame']} (other)", vtag)
    totals = {"coverage_xor_pixels": 0, "intersection_pixels": 0, "differing_raw_depth": 0,
              "stencil_only_changes": 0, "max_abs_delta": None}
    for role in ROLES:
        ra, rb = roles_a[role], roles_b[role]
        tid = f"{vtag}/{role}"
        if not (_pinned_ok(ra, edges) and _pinned_ok(rb, edges)):
            continue  # selection already failed the pinned extent/format check; never read
        pa = read_plane(dump_a, ra, rep, tid)
        pb = read_plane(dump_b, rb, rep, tid)
        if pa is None or pb is None:
            continue
        da, sa = decode_depth24(pa[0])
        db, sb = decode_depth24(pb[0])
        nca = da != np.uint32(CLEAR_CODE)
        ncb = db != np.uint32(CLEAR_CODE)
        xor = int((nca ^ ncb).sum())
        inter = int((nca & ncb).sum())
        diff = da != db
        ndiff = int(diff.sum())
        delta = int(np.max(np.abs(da[diff].astype(np.int64) - db[diff].astype(np.int64)))) if ndiff else 0
        stencil_only = int(((~diff) & (sa != sb)).sum())
        m = {
            "coverage_xor_pixels": xor, "intersection_pixels": inter,
            "differing_raw_depth": ndiff, "max_abs_depth_code_delta": delta if ndiff else None,
            "stencil_only_changes": stencil_only,
            "coverage_a": {"nonclear_pixels": int(nca.sum())}, "coverage_b": {"nonclear_pixels": int(ncb.sum())},
        }
        out["maps"][role] = m
        totals["coverage_xor_pixels"] += xor
        totals["intersection_pixels"] += inter
        totals["differing_raw_depth"] += ndiff
        totals["stencil_only_changes"] += stencil_only
        if ndiff and (totals["max_abs_delta"] is None or delta > totals["max_abs_delta"]):
            totals["max_abs_delta"] = delta
        if xor or ndiff:
            rep.fail("compare_difference",
                     f"{tid}: depth/coverage differ (differing_raw_depth {ndiff}, max abs delta "
                     f"{delta if ndiff else 0}, coverage XOR {xor}); stencil-only changes "
                     f"{stencil_only} are reported but not failures", tid)
        elif stencil_only:
            rep.warn("stencil_only_changes", f"{tid}: {stencil_only} pixels changed stencil only "
                                             f"(depth low-24 equal)", tid)
    out["totals"] = totals
    return out


def analyze_pair(dump_dir, other_dir, frames, pip_frames, size, edges=None):
    """Strict A/B comparison of two dumps' sun72 planes."""
    edges = dict(SHADOW_EDGES if edges is None else edges)
    rep = Report()
    dump_dir, other_dir = Path(dump_dir), Path(other_dir)
    loaded = []
    for d in (dump_dir, other_dir):
        if not d.is_dir():
            rep.fail("dir_missing", f"{d} is not a directory")
            loaded.append(None)
        else:
            loaded.append(load_manifest(d, frames, pip_frames, rep))
    if any(l is None for l in loaded):
        return {
            "tool": "cascades", "author": AUTHOR, "mode": "ab_compare", "parity_claimed": False,
            "status": "invalid", "inputs": {"dump": str(dump_dir), "other": str(other_dir),
                                            "frames": list(frames), "pip_frames": list(pip_frames),
                                            "size": list(size), "shadow_edges": {r: edges[r] for r in ROLES}},
            "tolerated_error_rows": {"count": len(rep.tolerated_errors),
                                     "frames": sorted(set(rep.tolerated_errors))},
            "failures": rep.failures, "warnings": rep.warnings, "views": [], "compare": None,
        }
    (da, _ea), (db, _eb) = loaded
    sel_a = select_sun72(da, frames, pip_frames, size, edges, rep)
    sel_b = select_sun72(db, frames, pip_frames, size, edges, rep)
    expected = _expected_views(frames, pip_frames)
    views, compare = [], {"other": str(other_dir), "views": {}}
    for vkey in expected:
        ra, rb = sel_a[vkey], sel_b[vkey]
        complete_a = all(r in ra for r in ROLES)
        complete_b = all(r in rb for r in ROLES)
        if complete_a:
            views.append(analyze_view(dump_dir, size, vkey, ra, rep, edges))
        if not complete_a or not complete_b:
            rep.fail("compare_missing_key",
                     f"f{vkey[0]}/{vkey[1]}: sun72 selection incomplete "
                     f"(dump {','.join(r for r in ROLES if r not in ra) or 'complete'}, "
                     f"other {','.join(r for r in ROLES if r not in rb) or 'complete'})",
                     f"f{vkey[0]}/{vkey[1]}")
            continue
        compare["views"][f"f{vkey[0]}/{vkey[1]}"] = _compare_view(dump_dir, other_dir, ra, rb, size,
                                                                  rep, vkey, edges)
    totals = {"coverage_xor_pixels": 0, "intersection_pixels": 0, "differing_raw_depth": 0,
              "stencil_only_changes": 0, "max_abs_delta": None}
    for v in compare["views"].values():
        for k in ("coverage_xor_pixels", "intersection_pixels", "differing_raw_depth", "stencil_only_changes"):
            totals[k] += v["totals"][k]
        if v["totals"]["max_abs_delta"] is not None and (totals["max_abs_delta"] is None
                                                        or v["totals"]["max_abs_delta"] > totals["max_abs_delta"]):
            totals["max_abs_delta"] = v["totals"]["max_abs_delta"]
    compare["totals"] = totals
    return {
        "tool": "cascades", "author": AUTHOR, "mode": "ab_compare", "parity_claimed": False,
        "note": "Strict A/B comparison of raw low-24 depth codes and coverage. No tolerances; "
                "any depth or coverage difference fails. Stencil-only changes are reported, not failed. "
                "No claim that two renderers match.",
        "status": "invalid" if rep.failures else "valid",
        "inputs": {"dump": str(dump_dir), "other": str(other_dir), "frames": list(frames),
                   "pip_frames": list(pip_frames), "size": list(size),
                   "shadow_edges": {r: edges[r] for r in ROLES}, "fnv_checked": True},
        "expected_views": [f"f{f}/{v}" for (f, v) in expected],
        "tolerated_error_rows": {"count": len(rep.tolerated_errors),
                                 "frames": sorted(set(rep.tolerated_errors))},
        "failures": rep.failures, "warnings": rep.warnings, "views": views, "compare": compare,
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
    ap = argparse.ArgumentParser(description="Offline CPU checker for R4 sun72 shadow-cascade planes "
                                             "(stage sun72, roles sun0/sun1/sun2) in one schema-1 "
                                             "r4_attachment_dump directory, with optional strict A/B "
                                             "comparison. Shadow edges are pinned 2048/2048/1024.")
    ap.add_argument("--dump", required=True, help="dump directory (manifest.jsonl + raw planes)")
    ap.add_argument("--other", default="", help="second dump directory for strict A/B comparison")
    ap.add_argument("--frames", default="80,250,251,800,1775",
                    help="comma-separated play frames (default 80,250,251,800,1775)")
    ap.add_argument("--pip", default="250,251",
                    help="comma-separated subset of --frames whose pip views are expected (default 250,251)")
    ap.add_argument("--size", default="2560x1440", help="required render/display size (default 2560x1440)")
    ap.add_argument("--output", help="write the JSON report here instead of stdout")
    args = ap.parse_args(argv)
    try:
        frames = _parse_int_list(args.frames, "--frames")
        pip = _parse_int_list(args.pip, "--pip") if args.pip.strip() else []
        size = _parse_size(args.size)
        if not set(pip) <= set(frames):
            raise InputError("--pip frames must be a subset of --frames")
    except InputError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    try:
        report = (analyze_pair(args.dump, args.other, frames, pip, size) if args.other.strip()
                  else analyze_dump(args.dump, frames, pip, size))
    except InputError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if args.output:
        Path(args.output).write_text(text, encoding="utf-8")
    else:
        sys.stdout.write(text)
    print(f"status: {report['status']} ({len(report['failures'])} failures, "
          f"{len(report['warnings'])} warnings, tolerated pip error rows "
          f"{report['tolerated_error_rows']['count']})", file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())
