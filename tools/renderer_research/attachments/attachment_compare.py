#!/usr/bin/env python3
"""Offline A/B comparison of raw attachment dumps (r4_attachment_dump.h, schema 1).

Authors: Claude Sonnet 5.5; profile constraints by mai-code-2.

Diagnostic measurement only. The tool reports error statistics between two dump
directories; it never decides that two renderers "match" and has no built-in
tolerances. Optional caller-supplied bounds (--tolerances) only add a gate that
reflects those bounds. Imports no graphics API; needs Python >= 3.10 and NumPy.

Fail closed: any structural problem (missing / extra / duplicate record, wrong
format, unexpected error record, truncated or altered file, non-finite float,
path outside the dump dir, incompatible AA or reset state) is a failure and the
exit code is 1. See README.md for the expectation file and report layout.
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
NAME_RE = re.compile(r"^[a-z0-9_]+$")
HEX16_RE = re.compile(r"^[0-9a-f]{16}$")
AA_MODES = ("none", "dlss", "fsr3", "taa", "smaa")
VIEWS = ("main", "pip")
# Error-record reasons the caller may declare as explicit "not applicable" targets.
ALLOWED_NOT_APPLICABLE = {"velocity_unbound_pip": ("pip", "gbuffer", "velocity")}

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


class ExpectError(Exception):
    """Bad caller input (expectation / tolerance file). Exit code 2."""


# ----------------------------------------------------------------------------- helpers
def _is_int(x):
    return type(x) is int


def _is_finite_num(x):
    return type(x) in (int, float) and math.isfinite(x)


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


def target_id(frame, view, stage, role):
    return f"f{frame}/{view}/{stage}/{role}"


class Report:
    def __init__(self):
        self.failures = []
        self.warnings = []

    def fail(self, code, detail, side=None, target=None):
        self.failures.append({"code": code, "side": side, "target": target, "detail": detail})

    def warn(self, code, detail, target=None):
        self.warnings.append({"code": code, "target": target, "detail": detail})


# ----------------------------------------------------------------------------- expectation
def load_expectation(path):
    try:
        with open(path, "r", encoding="utf-8") as f:
            ex = strict_loads(f.read())
    except (OSError, ValueError) as e:
        raise ExpectError(f"cannot read expectation file: {e}")
    if not isinstance(ex, dict) or not set(ex) <= {"frames", "targets"} or set(ex) != {"frames", "targets"}:
        raise ExpectError("expectation must be an object with exactly 'frames' and 'targets'")
    frames = ex["frames"]
    if not isinstance(frames, list) or not frames or not all(_is_int(x) and x >= 0 for x in frames):
        raise ExpectError("'frames' must be a non-empty list of non-negative integers")
    if len(set(frames)) != len(frames) or len(frames) > 16:
        raise ExpectError("'frames' must be unique and at most 16 entries (engine limit)")
    targets = ex["targets"]
    if not isinstance(targets, list) or not targets:
        raise ExpectError("'targets' must be a non-empty list")
    allowed = {
        "view", "stage", "role", "frames", "format", "allow_array_slice0",
        "not_applicable", "aa_mode", "native_resolution", "resolution",
    }
    seen = set()
    out = []
    for t in targets:
        if not isinstance(t, dict) or not {"view", "stage", "role"} <= set(t) or not set(t) <= allowed:
            raise ExpectError(f"bad target entry (keys view, stage, role required; allowed {sorted(allowed)}): {t!r}")
        if t["view"] not in VIEWS or not isinstance(t["stage"], str) or not NAME_RE.match(t["stage"]) \
                or not isinstance(t["role"], str) or not NAME_RE.match(t["role"]):
            raise ExpectError(f"bad view/stage/role in target {t!r}")
        tf = t.get("frames", frames)
        if not isinstance(tf, list) or not tf or not all(_is_int(x) for x in tf) or not set(tf) <= set(frames) \
                or len(set(tf)) != len(tf):
            raise ExpectError(f"target 'frames' must be a unique non-empty subset of the global frame list: {t!r}")
        if "format" in t and t["format"] not in FORMATS:
            raise ExpectError(f"unknown format in target {t!r}")
        if "allow_array_slice0" in t and type(t["allow_array_slice0"]) is not bool:
            raise ExpectError("allow_array_slice0 must be boolean")
        if "aa_mode" in t and t["aa_mode"] not in AA_MODES:
            raise ExpectError(f"unknown expected aa_mode in target {t!r}")
        if "native_resolution" in t and type(t["native_resolution"]) is not bool:
            raise ExpectError("native_resolution must be boolean")
        resolution = t.get("resolution")
        if resolution is not None and not (
                isinstance(resolution, list) and len(resolution) == 2
                and all(_is_int(x) and x > 0 for x in resolution)):
            raise ExpectError("resolution must be [width, height] with positive integers")
        na = t.get("not_applicable")
        if na is not None:
            if na not in ALLOWED_NOT_APPLICABLE:
                raise ExpectError(f"not_applicable reason {na!r} is not one of {sorted(ALLOWED_NOT_APPLICABLE)}")
            if (t["view"], t["stage"], t["role"]) != ALLOWED_NOT_APPLICABLE[na]:
                raise ExpectError(f"not_applicable {na!r} is only valid for {ALLOWED_NOT_APPLICABLE[na]}")
            if "format" in t:
                raise ExpectError("a not_applicable target cannot carry a format")
        key = (t["view"], t["stage"], t["role"])
        if key in seen:
            raise ExpectError(f"duplicate target {key}")
        seen.add(key)
        out.append({**t, "frames": list(tf)})
    return {"frames": list(frames), "targets": out}


def load_tolerances(path):
    try:
        with open(path, "r", encoding="utf-8") as f:
            tol = strict_loads(f.read())
    except (OSError, ValueError) as e:
        raise ExpectError(f"cannot read tolerance file: {e}")
    if not isinstance(tol, dict) or not tol:
        raise ExpectError("tolerances must be a non-empty object keyed by 'view/stage/role'")
    metrics = {"max_abs", "mae", "p99", "changed_pixel_ratio"}
    for k, v in tol.items():
        if not isinstance(v, dict) or not set(v) <= {"require_raw_identical", "groups"}:
            raise ExpectError(f"tolerance {k!r}: allowed keys require_raw_identical, groups")
        if "require_raw_identical" in v and type(v["require_raw_identical"]) is not bool:
            raise ExpectError(f"tolerance {k!r}: require_raw_identical must be boolean")
        groups = v.get("groups", {})
        if not isinstance(groups, dict):
            raise ExpectError(f"tolerance {k!r}: 'groups' must be an object keyed by group name")
        for g, bounds in groups.items():
            if not isinstance(bounds, dict) or not bounds or not set(bounds) <= metrics \
                    or not all(_is_finite_num(x) and x >= 0 for x in bounds.values()):
                raise ExpectError(f"tolerance {k!r}/{g!r}: bounds must be non-negative numbers for {sorted(metrics)}")
    return tol


FULL_GATE_METRICS = ("max_abs", "mae", "p99", "changed_pixel_ratio")
GATE_FAILURE_CODES = {"tolerance_exceeded", "full_gate_invalid", "full_gate_incomplete"}


def _validate_full_gate(tolerances, expect, thr, rep):
    """Strict full-gate shape/coverage validation. Adds failures to `rep`; returns True if shape is usable."""
    before = len(rep.failures)
    if not _is_finite_num(thr) or thr != 0:
        rep.fail("full_gate_invalid", "--require-full-gate requires change_threshold == 0 (exact changed-pixel counting)")
    if tolerances is None:
        rep.fail("full_gate_invalid", "--require-full-gate requires caller tolerances (--tolerances)")
        return False
    if not isinstance(tolerances, dict) or not tolerances:
        rep.fail("full_gate_invalid", "--require-full-gate requires a non-empty tolerances object")
        return False
    applicable = {f"{t['view']}/{t['stage']}/{t['role']}" for t in expect["targets"] if not t.get("not_applicable")}
    keys = set(tolerances)
    for k in sorted(applicable - keys, key=repr):
        rep.fail("full_gate_incomplete", f"full gate: no tolerance entry for applicable target {k!r}", None, k)
    for k in sorted(keys - applicable, key=repr):
        rep.fail("full_gate_incomplete", f"full gate: tolerance entry {k!r} is not an applicable measured target "
                                          "(extra key, malformed key, or a not-applicable target)", None, str(k))
    metrics = set(FULL_GATE_METRICS)
    for k, v in tolerances.items():
        if not isinstance(v, dict) or not set(v) <= {"require_raw_identical", "groups"}:
            rep.fail("full_gate_invalid", f"full gate: tolerance {k!r} has extra or bad keys "
                                          f"(allowed require_raw_identical, groups)")
            continue
        if "require_raw_identical" in v and type(v["require_raw_identical"]) is not bool:
            rep.fail("full_gate_invalid", f"full gate: tolerance {k!r}: require_raw_identical must be boolean")
        groups = v.get("groups")
        if not isinstance(groups, dict) or not groups:
            rep.fail("full_gate_invalid", f"full gate: tolerance {k!r} must carry a non-empty 'groups' object "
                                          "(all four metrics are required per group, even for exact targets)")
            continue
        for g, bounds in groups.items():
            if not isinstance(g, str) or not g:
                rep.fail("full_gate_invalid", f"full gate: tolerance {k!r} has a bad group name {g!r}")
                continue
            if not isinstance(bounds, dict) or not bounds or set(bounds) != metrics:
                rep.fail("full_gate_invalid", f"full gate: tolerance {k!r}/{g!r} bounds must be exactly "
                                              f"{sorted(metrics)} (no missing, extra, or empty bounds)")
                continue
            for m, bound in bounds.items():
                if not _is_finite_num(bound) or bound < 0:
                    rep.fail("full_gate_invalid", f"full gate: tolerance {k!r}/{g!r}.{m} must be a finite "
                                                  f"non-negative number, got {bound!r}")
    return len(rep.failures) == before


# ----------------------------------------------------------------------------- manifest side
def _validate_dump(r, frames):
    p = []
    if set(r) - {"view_projection"} != DUMP_KEYS:  # optional: newer dumps record the matrix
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
    if isinstance(r["file"], str) and not p:
        want = f"f{r['play_frame']}_{r['view']}_{r['seq']:02d}_{r['stage']}_{r['role']}.raw"
        if r["file"] != want:
            p.append(f"file {r['file']!r} is not the dump-relative name {want!r} (path escape or rename)")
    elif not isinstance(r["file"], str):
        p.append("bad file")
    return p


def _validate_error(r, frames):
    p = []
    if set(r) != ERROR_KEYS:
        return [f"error record keys differ from schema 1 ({sorted(set(r) ^ ERROR_KEYS)})"]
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


def load_side(label, d, expect, rep):
    """Parse and validate one manifest. Returns (dumps, errors) keyed by (frame, view, stage, role)."""
    d = Path(d)
    dumps, errors = {}, {}
    if not d.is_dir():
        rep.fail("dir_missing", f"{d} is not a directory", label)
        return dumps, errors
    mpath = d / "manifest.jsonl"
    try:
        st = os.lstat(mpath)
        if not stat.S_ISREG(st.st_mode) or _is_link(st):
            rep.fail("manifest_not_regular", "manifest.jsonl is not a regular file", label)
            return dumps, errors
        raw = mpath.read_bytes()
        text = raw.decode("utf-8")
    except (OSError, UnicodeDecodeError) as e:
        rep.fail("manifest_unreadable", str(e), label)
        return dumps, errors
    if not raw:
        rep.fail("manifest_empty", "manifest.jsonl is empty", label)
        return dumps, errors
    if not text.endswith("\n"):
        rep.fail("manifest_truncated", "last manifest line has no newline terminator", label)
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    frames = set(expect["frames"])
    header = None
    for i, line in enumerate(lines, 1):
        where = f"manifest line {i}"
        if not line.strip():
            rep.fail("manifest_blank_line", where, label)
            continue
        try:
            r = strict_loads(line)
        except ValueError as e:
            rep.fail("manifest_bad_json", f"{where}: {e}", label)
            continue
        if not isinstance(r, dict) or "kind" not in r:
            rep.fail("manifest_bad_record", f"{where}: not an object with 'kind'", label)
            continue
        kind = r["kind"]
        if i == 1:
            if kind != "run":
                rep.fail("manifest_no_header", "first record is not kind 'run'", label)
            else:
                header = r
                _check_header(label, r, expect, rep)
            continue
        if kind == "run":
            rep.fail("manifest_extra_header", f"{where}: second run record", label)
        elif kind == "dump":
            probs = _validate_dump(r, frames)
            if probs:
                rep.fail("dump_record_invalid", f"{where}: " + "; ".join(probs), label)
                continue
            key = (r["play_frame"], r["view"], r["stage"], r["role"])
            if key in dumps or key in errors:
                rep.fail("duplicate_record", f"{where}: {target_id(*key)}", label, target_id(*key))
                continue
            dumps[key] = {**r, "_line": i}
        elif kind == "error":
            probs = _validate_error(r, frames)
            if probs:
                rep.fail("error_record_invalid", f"{where}: " + "; ".join(probs), label)
                continue
            key = (r["play_frame"], r["view"], r["stage"], r["role"])
            if key in dumps or key in errors:
                rep.fail("duplicate_record", f"{where}: {target_id(*key)}", label, target_id(*key))
                continue
            errors[key] = {**r, "_line": i}
        else:
            rep.fail("manifest_unknown_kind", f"{where}: kind {kind!r}", label)
    if header is None and not any(f["code"] == "manifest_no_header" and f["side"] == label for f in rep.failures):
        rep.fail("manifest_no_header", "no run header record", label)
    _match_expected(label, dumps, errors, expect, rep)
    _check_orphans(label, d, dumps, rep)
    return dumps, errors


def _check_header(label, h, expect, rep):
    if set(h) != RUN_KEYS:
        rep.fail("header_invalid", f"run record keys differ from schema 1 ({sorted(set(h) ^ RUN_KEYS)})", label)
        return
    if h["schema"] != SCHEMA or type(h["schema"]) is not int:
        rep.fail("header_invalid", f"schema {h['schema']!r} != {SCHEMA}", label)
    if h["tool"] != TOOL_NAME:
        rep.fail("header_invalid", f"tool {h['tool']!r}", label)
    if not (_is_int(h["byte_budget"]) and h["byte_budget"] > 0):
        rep.fail("header_invalid", "bad byte_budget", label)
    if h["frames"] != expect["frames"]:
        rep.fail("frame_list_mismatch", f"manifest frames {h['frames']!r} != expected {expect['frames']!r}", label)


def _match_expected(label, dumps, errors, expect, rep):
    wanted = {}
    for t in expect["targets"]:
        for f in t["frames"]:
            wanted[(f, t["view"], t["stage"], t["role"])] = t
    for key, t in wanted.items():
        tid = target_id(*key)
        na = t.get("not_applicable")
        if na:
            if key in dumps:
                rep.fail("not_applicable_has_dump", f"{tid} is declared not applicable ({na}) but a dump exists", label, tid)
            e = errors.get(key)
            if e is None:
                rep.fail("missing_record", f"{tid}: expected the explicit {na} error record", label, tid)
            elif e["reason"] != na:
                rep.fail("unexpected_error", f"{tid}: error reason {e['reason']!r}, expected {na!r}", label, tid)
        else:
            if key in errors:
                e = errors[key]
                rep.fail("unexpected_error", f"{tid}: error record reason {e['reason']!r} detail {e['detail']!r}", label, tid)
            if key not in dumps and key not in errors:
                rep.fail("missing_record", tid, label, tid)
            d = dumps.get(key)
            if d is not None:
                if "format" in t and d["format"] != t["format"]:
                    rep.fail("wrong_format", f"{tid}: format {d['format']!r}, expected {t['format']!r}", label, tid)
                if "aa_mode" in t and d["taa"]["aa_mode"] != t["aa_mode"]:
                    rep.fail("wrong_aa_mode",
                             f"{tid}: aa_mode {d['taa']['aa_mode']!r}, expected {t['aa_mode']!r}",
                             label, tid)
                if "native_resolution" in t:
                    native = d["render_size"] == d["display_size"]
                    if native != t["native_resolution"]:
                        rep.fail("wrong_resolution",
                                 f"{tid}: render/display {'are' if native else 'are not'} equal; "
                                 f"native_resolution expected {t['native_resolution']}",
                                 label, tid)
                if "resolution" in t and (
                        d["render_size"] != t["resolution"]
                        or d["display_size"] != t["resolution"]):
                    rep.fail("wrong_resolution",
                             f"{tid}: render/display {d['render_size']}/{d['display_size']}, "
                             f"expected {t['resolution']}/{t['resolution']}",
                             label, tid)
                if d["array_slice0"] and not t.get("allow_array_slice0", False):
                    rep.fail("array_slice0", f"{tid}: array resource dumped as slice 0 only", label, tid)
    for key in list(dumps) + list(errors):
        if key not in wanted:
            kind = "dump" if key in dumps else "error"
            rep.fail("extra_record", f"{target_id(*key)} ({kind}) not in the expectation", label, target_id(*key))


def _is_link(st):
    return stat.S_ISLNK(st.st_mode) or bool(getattr(st, "st_file_attributes", 0) & 0x400)


def _check_orphans(label, d, dumps, rep):
    named = {r["file"] for r in dumps.values()}
    try:
        for e in os.scandir(d):
            if e.name == "manifest.jsonl":
                continue
            if e.name not in named:
                rep.fail("extra_file", f"{e.name} is in the dump directory but not referenced by the manifest", label)
    except OSError as e:
        rep.fail("dir_unreadable", str(e), label)


def read_raw(label, d, rec, rep, check_fnv):
    """Open one referenced raw file safely; verify size, FNV. Returns (bytes, sha256hex, fnv_hex) or None."""
    tid = target_id(rec["play_frame"], rec["view"], rec["stage"], rec["role"])
    d = Path(d)
    p = d / rec["file"]
    real_dir = os.path.normcase(os.path.realpath(d))
    if os.path.normcase(os.path.dirname(os.path.realpath(p))) != real_dir:
        rep.fail("path_outside_dir", f"{rec['file']} resolves outside the dump directory", label, tid)
        return None
    try:
        st = os.lstat(p)
    except OSError as e:
        rep.fail("file_missing", f"{rec['file']}: {e}", label, tid)
        return None
    if not stat.S_ISREG(st.st_mode) or _is_link(st):
        rep.fail("path_outside_dir", f"{rec['file']} is a link or not a regular file", label, tid)
        return None
    if st.st_size != rec["byte_size"]:
        rep.fail("file_truncated" if st.st_size < rec["byte_size"] else "file_oversize",
                 f"{rec['file']}: {st.st_size} bytes on disk, manifest says {rec['byte_size']}", label, tid)
        return None
    try:
        data = p.read_bytes()
    except OSError as e:
        rep.fail("file_unreadable", f"{rec['file']}: {e}", label, tid)
        return None
    if len(data) != rec["byte_size"]:
        rep.fail("file_truncated", f"{rec['file']}: read {len(data)} bytes, expected {rec['byte_size']}", label, tid)
        return None
    fnv = f"{fnv1a64(data):016x}" if check_fnv else None
    if check_fnv and fnv != rec["fnv1a64"]:
        rep.fail("fnv_mismatch", f"{rec['file']}: computed {fnv}, manifest {rec['fnv1a64']}", label, tid)
        return None
    return data, hashlib.sha256(data).hexdigest(), fnv


# ----------------------------------------------------------------------------- decoding
RGBA = ["r", "g", "b", "a"]


def _group(name, comps, data, kind, step=None, domain=None):
    return {"name": name, "components": comps, "data": data, "kind": kind, "step": step, "domain": domain}


def _small_float(v, mant_bits):
    """Decode unsigned 5-bit-exponent small float (R11G11B10). Returns float64 array, inf/nan for exp==31."""
    exp = (v >> mant_bits) & 31
    man = (v & ((1 << mant_bits) - 1)).astype(np.float64) / float(1 << mant_bits)
    out = np.where(exp == 0, man * 2.0 ** -14, (1.0 + man) * np.ldexp(1.0, exp.astype(np.int32) - 15))
    out = np.where(exp == 31, np.where((v & ((1 << mant_bits) - 1)) == 0, np.inf, np.nan), out)
    return out


def decode(fmt, raw, w, h):
    """Return (groups, non_numeric). groups: list of dicts with float64 data (N, C). non_numeric: list of
    (name, rationale, uint array (N,))."""
    n = w * h
    nn = []
    if fmt in ("r16g16b16a16_float", "r16g16_float", "r16_float"):
        c = {"r16g16b16a16_float": 4, "r16g16_float": 2, "r16_float": 1}[fmt]
        a = np.frombuffer(raw, dtype="<f2").reshape(n, c).astype(np.float64)
        return [_group("color", RGBA[:c], a, "float")], nn
    if fmt in ("r32_float", "r32g32b32a32_float"):
        c = 1 if fmt == "r32_float" else 4
        a = np.frombuffer(raw, dtype="<f4").reshape(n, c).astype(np.float64)
        return [_group("color", RGBA[:c], a, "float")], nn
    if fmt in ("r8g8b8a8_unorm", "r8g8b8a8_unorm_srgb"):
        a = np.frombuffer(raw, dtype=np.uint8).reshape(n, 4).astype(np.float64) / 255.0
        dom = "encoded_srgb_not_linearized" if fmt.endswith("srgb") else None
        return [_group("color", RGBA, a, "unorm", 1 / 255.0, dom)], nn
    if fmt == "r8_unorm":
        a = np.frombuffer(raw, dtype=np.uint8).reshape(n, 1).astype(np.float64) / 255.0
        return [_group("color", ["r"], a, "unorm", 1 / 255.0)], nn
    if fmt == "r10g10b10a2_unorm":
        v = np.frombuffer(raw, dtype="<u4")
        a = np.stack([(v & 1023) / 1023.0, ((v >> 10) & 1023) / 1023.0, ((v >> 20) & 1023) / 1023.0,
                      ((v >> 30) & 3) / 3.0], axis=1)
        return [_group("color", RGBA, a, "unorm", 1 / 1023.0)], nn
    if fmt == "r11g11b10_float":
        v = np.frombuffer(raw, dtype="<u4").astype(np.int64)
        a = np.stack([_small_float(v & 0x7FF, 6), _small_float((v >> 11) & 0x7FF, 6),
                      _small_float((v >> 22) & 0x3FF, 5)], axis=1)
        return [_group("color", ["r", "g", "b"], a, "float")], nn
    if fmt == "d24_unorm_s8_uint":
        v = np.frombuffer(raw, dtype="<u4")
        depth = (v & 0xFFFFFF).astype(np.float64).reshape(n, 1) / 16777215.0
        sten = (v >> 24).astype(np.float64).reshape(n, 1)
        return [_group("depth", ["depth"], depth, "unorm", 1 / 16777215.0),
                _group("stencil", ["stencil"], sten, "uint", 1.0)], nn
    if fmt == "d32_float_s8x24_uint":
        v = np.frombuffer(raw, dtype="<u4").reshape(n, 2)
        depth = v[:, 0].view("<f4").astype(np.float64).reshape(n, 1)
        sten = (v[:, 1] & 0xFF).astype(np.float64).reshape(n, 1)
        nn.append(("padding_bits_8_31", "bits 8..31 of the second dword are the unused X24 padding of "
                   "D32_FLOAT_S8X24_UINT: not numeric channel data and unspecified by the API; excluded from "
                   "error metrics, only counted. The raw SHA256 still covers them.", (v[:, 1] >> 8)))
        return [_group("depth", ["depth"], depth, "float"),
                _group("stencil", ["stencil"], sten, "uint", 1.0)], nn
    raise AssertionError(fmt)


def _metrics(a, b, thr, step):
    d = np.abs(a - b)
    n_pix = d.shape[0]
    flat = int(np.argmax(d))
    iy, ic = divmod(flat, d.shape[1])
    m = {
        "max_abs": float(d.max()),
        "max_abs_at": {"pixel_index": iy, "component_index": ic},
        "mae": float(d.mean()),
        "p99": float(np.percentile(d, 99)),
        "changed_pixels": int((d > thr).any(axis=1).sum()),
    }
    m["changed_pixel_ratio"] = m["changed_pixels"] / n_pix
    if step:
        m["max_abs_lsb"] = m["max_abs"] / step
    return m


def measure_group(ga, gb, thr, width):
    a, b = ga["data"], gb["data"]
    allm = _metrics(a, b, thr, ga["step"])
    iy = allm["max_abs_at"]["pixel_index"]
    allm["max_abs_at"] = {"x": iy % width, "y": iy // width, "component": ga["components"][allm["max_abs_at"]["component_index"]]}
    per = {}
    for ci, cn in enumerate(ga["components"]):
        cm = _metrics(a[:, ci:ci + 1], b[:, ci:ci + 1], thr, ga["step"])
        cm.pop("max_abs_at")
        per[cn] = cm
    out = {"components": ga["components"], "kind": ga["kind"], "lsb": ga["step"], "all": allm, "per_component": per}
    if ga["domain"]:
        out["domain"] = ga["domain"]
    return out


# ----------------------------------------------------------------------------- pair comparison
def _nonfinite(label, tid, groups, rep):
    bad = False
    for g in groups:
        if g["kind"] in ("float",):
            fin = np.isfinite(g["data"])
            if not fin.all():
                for ci, cn in enumerate(g["components"]):
                    cnt = int((~fin[:, ci]).sum())
                    if cnt:
                        rep.fail("nonfinite_float", f"{g['name']}.{cn}: {cnt} non-finite values", label, tid)
                bad = True
    return bad


def _temporal(ra, rb, tid, rep, require_same_phase):
    ta, tb = ra["taa"], rb["taa"]
    out = {"aa_mode": {"a": ta["aa_mode"], "b": tb["aa_mode"]},
           "history_reset_pending": {"a": ra["history_reset_pending"], "b": rb["history_reset_pending"]},
           "jitter_valid": {"a": ta["jitter_valid"], "b": tb["jitter_valid"]}}
    if ta["aa_mode"] != tb["aa_mode"]:
        rep.fail("incompatible_aa", f"aa_mode {ta['aa_mode']} vs {tb['aa_mode']}", None, tid)
    if ra["history_reset_pending"] != rb["history_reset_pending"]:
        rep.fail("incompatible_reset_state", f"history_reset_pending {ra['history_reset_pending']} vs "
                 f"{rb['history_reset_pending']}", None, tid)
    if ra["render_size"] != rb["render_size"] or ra["display_size"] != rb["display_size"]:
        rep.fail("incompatible_size", f"render {ra['render_size']} vs {rb['render_size']}, display "
                 f"{ra['display_size']} vs {rb['display_size']}", None, tid)
    for k in ("jitter_px", "jitter_ndc"):
        out[k] = {"a": ta[k], "b": tb[k], "delta_b_minus_a": [tb[k][i] - ta[k][i] for i in range(2)]}
    out["jitter_phase"] = {"a": ta["jitter_phase"], "b": tb["jitter_phase"],
                           "delta_b_minus_a": tb["jitter_phase"] - ta["jitter_phase"]}
    differs = (ta["jitter_valid"] != tb["jitter_valid"] or ta["jitter_px"] != tb["jitter_px"]
               or ta["jitter_ndc"] != tb["jitter_ndc"] or ta["jitter_phase"] != tb["jitter_phase"])
    out["jitter_differs"] = bool(differs)
    if differs:
        rep.warn("jitter_phase_differs", "temporal jitter differs between A and B; pixel metrics for this target "
                 "include a sub-pixel sampling offset", tid)
        if require_same_phase:
            rep.fail("jitter_phase_differs", "temporal jitter differs and --require-same-phase was given", None, tid)
    return out


def compare(dir_a, dir_b, expect, thr=0.0, tolerances=None, check_fnv=True, require_same_phase=False,
            require_full_gate=False):
    rep = Report()
    # A full gate always forces the same-phase check. Partial (default) behaviour is unchanged.
    effective_same_phase = bool(require_same_phase or require_full_gate)
    full_gate_shape_ok = True
    if require_full_gate:
        full_gate_shape_ok = _validate_full_gate(tolerances, expect, thr, rep)
    da, ea = load_side("A", dir_a, expect, rep)
    db, eb = load_side("B", dir_b, expect, rep)
    targets = []
    na_targets = []
    for t in expect["targets"]:
        for f in t["frames"]:
            key = (f, t["view"], t["stage"], t["role"])
            tid = target_id(*key)
            if t.get("not_applicable"):
                ok = key in ea and key in eb and not key in da and not key in db
                na_targets.append({"target": tid, "status": "not_applicable", "reason": t["not_applicable"],
                                   "confirmed_in_both": bool(ok)})
                continue
            ra, rb = da.get(key), db.get(key)
            if ra is None or rb is None:
                if require_full_gate:
                    rep.fail("full_gate_incomplete", f"{tid}: applicable target was not measured", None, tid)
                continue
            ent = _compare_one(dir_a, dir_b, key, tid, ra, rb, t, thr, tolerances, check_fnv,
                               effective_same_phase, rep, require_full_gate=require_full_gate)
            if ent is not None:
                targets.append(ent)
            elif require_full_gate:
                rep.fail("full_gate_incomplete", f"{tid}: applicable target was not measured", None, tid)
    gated = tolerances is not None
    gate_failed = any(f["code"] in GATE_FAILURE_CODES for f in rep.failures)
    structural = [f for f in rep.failures if f["code"] not in GATE_FAILURE_CODES]
    if structural:
        status = "invalid"
    elif gated or require_full_gate:
        # No partial success: a full gate passes only when its shape/coverage validation
        # was clean and no gate check failed.
        status = "gate_failed" if (gate_failed or (require_full_gate and not full_gate_shape_ok)) else "gate_passed"
    else:
        status = "measured"
    return {
        "tool": "attachment_compare", "author": "Claude Sonnet 5.5; profile constraints by mai-code-2",
        "mode": "full_gate_by_caller_tolerances" if require_full_gate else
                ("gated_by_caller_tolerances" if gated else "diagnostic_measurement"),
        "parity_claimed": False,
        "note": "Measurements only. No tolerance is built in; a status of 'measured' or 'gate_passed' does not state "
                "that the two renderers are equivalent.",
        "status": status,
        "inputs": {"a": str(dir_a), "b": str(dir_b), "frames": expect["frames"], "change_threshold": thr,
                   "fnv_checked": bool(check_fnv), "require_same_phase": bool(effective_same_phase),
                   "require_full_gate": bool(require_full_gate)},
        "failures": rep.failures, "warnings": rep.warnings,
        "not_applicable": na_targets, "targets": targets,
        "jitter_phase_differs": [t["target"] for t in targets if t["temporal"]["jitter_differs"]],
    }


def _compare_one(dir_a, dir_b, key, tid, ra, rb, t, thr, tolerances, check_fnv, require_same_phase, rep,
                 require_full_gate=False):
    ok = True
    if ra["format"] != rb["format"]:
        rep.fail("wrong_format", f"A {ra['format']} vs B {rb['format']}", None, tid)
        ok = False
    if (ra["width"], ra["height"]) != (rb["width"], rb["height"]):
        rep.fail("size_mismatch", f"A {ra['width']}x{ra['height']} vs B {rb['width']}x{rb['height']}", None, tid)
        ok = False
    if ra["seq"] != rb["seq"]:
        rep.fail("seq_mismatch", f"dump order differs: seq A {ra['seq']} vs B {rb['seq']}", None, tid)
        ok = False
    if ra["array_slice0"] != rb["array_slice0"]:
        rep.fail("array_slice0_mismatch", "one side is an array resource", None, tid)
        ok = False
    temporal = _temporal(ra, rb, tid, rep, require_same_phase)
    xa = read_raw("A", dir_a, ra, rep, check_fnv)
    xb = read_raw("B", dir_b, rb, rep, check_fnv)
    if not ok or xa is None or xb is None:
        return None
    (rawa, sha_a, fnv_a), (rawb, sha_b, fnv_b) = xa, xb
    w, h, fmt = ra["width"], ra["height"], ra["format"]
    ga, na_ = decode(fmt, rawa, w, h)
    gb, nb_ = decode(fmt, rawb, w, h)
    bad = _nonfinite("A", tid, ga, rep)
    bad = _nonfinite("B", tid, gb, rep) or bad
    ent = {"target": tid, "format": fmt, "width": w, "height": h,
           "raw_identical": sha_a == sha_b,
           "sha256": {"a": sha_a, "b": sha_b},
           "fnv1a64": {"a": ra["fnv1a64"], "b": rb["fnv1a64"]},
           "temporal": temporal}
    if bad:
        ent["groups"] = None
        ent["note"] = "non-finite floats; no metrics computed"
        return ent
    ent["groups"] = {g1["name"]: measure_group(g1, g2, thr, w) for g1, g2 in zip(ga, gb)}
    ent["non_numeric_channels"] = [
        {"name": n1, "rationale": why, "pixels_differing": int((va != vb).sum()), "excluded_from_metrics": True}
        for (n1, why, va), (_, _, vb) in zip(na_, nb_)]
    if tolerances is not None:
        _gate(ent, tid, "/".join(tid.split("/")[1:]), tolerances, rep, require_full_gate=require_full_gate)
    elif require_full_gate:
        rep.fail("full_gate_incomplete", f"{tid}: no tolerances to gate this applicable target", None, tid)
        ent["gate"] = {"status": "failed", "reason": "no caller tolerances for full gate"}
    return ent


def _gate(ent, tid, tkey, tolerances, rep, require_full_gate=False):
    tol = tolerances.get(tkey) if isinstance(tolerances, dict) else None
    if tol is None:
        if require_full_gate:
            rep.fail("full_gate_incomplete", f"no tolerance entry for applicable target {tkey!r}", None, tid)
            ent["gate"] = {"status": "failed", "reason": "no caller bound for this applicable target"}
        else:
            ent["gate"] = {"status": "not_gated", "reason": "no caller bound for this target"}
        return
    if not isinstance(tol, dict):
        # Shape errors under a full gate are already reported as full_gate_invalid.
        ent["gate"] = {"status": "failed" if require_full_gate else "not_gated",
                       "reason": "malformed tolerance entry"}
        if not require_full_gate:
            rep.fail("tolerance_group_unknown", f"tolerance entry for {tkey!r} is not an object", None, tid)
        return
    res = []
    if tol.get("require_raw_identical"):
        okr = ent["raw_identical"]
        res.append({"check": "raw_identical", "pass": okr})
        if not okr:
            rep.fail("tolerance_exceeded", "raw bytes differ but require_raw_identical was set", None, tid)
    groups = tol.get("groups", {})
    if not isinstance(groups, dict):
        groups = {}
    if require_full_gate:
        measured = ent["groups"] or {}
        missing_groups = sorted(set(measured) - set(groups))
        extra_groups = sorted(set(groups) - set(measured))
        if missing_groups or extra_groups or not measured:
            rep.fail("full_gate_incomplete",
                     f"full gate: measured groups {sorted(measured)} != tolerance groups {sorted(groups)} "
                     f"(missing {missing_groups}, extra {extra_groups})", None, tid)
    for gname, bounds in groups.items():
        if not isinstance(bounds, dict):
            continue  # reported by full-gate validation in full mode; partial mode stays lenient
        g = (ent["groups"] or {}).get(gname)
        if g is None:
            if not require_full_gate:
                rep.fail("tolerance_group_unknown", f"group {gname!r} does not exist in this target", None, tid)
            continue
        if require_full_gate and set(bounds) != set(FULL_GATE_METRICS):
            rep.fail("full_gate_incomplete",
                     f"full gate: {gname!r} bounds must be exactly {sorted(FULL_GATE_METRICS)}", None, tid)
            continue
        for metric, bound in bounds.items():
            if metric not in g["all"]:
                rep.fail("tolerance_group_unknown", f"metric {metric!r} does not exist for group {gname!r}", None, tid)
                continue
            val = g["all"][metric]
            okm = val <= bound
            res.append({"group": gname, "metric": metric, "value": val, "bound": bound, "pass": okm})
            if not okm:
                rep.fail("tolerance_exceeded", f"{gname}.{metric} {val} > caller bound {bound}", None, tid)
    ent["gate"] = {"status": "evaluated", "results": res}


# ----------------------------------------------------------------------------- CLI
def main(argv=None):
    ap = argparse.ArgumentParser(description="Offline A/B comparison of r4_attachment_dump directories "
                                             "(diagnostic measurement; no built-in tolerances).")
    ap.add_argument("--a", required=True, help="dump directory A (reference side)")
    ap.add_argument("--b", required=True, help="dump directory B (candidate side)")
    ap.add_argument("--expect", required=True, help="expectation JSON: frames + targets")
    ap.add_argument("--tolerances", help="optional caller-supplied bounds JSON; enables a gate")
    ap.add_argument("--change-threshold", type=float, default=0.0,
                    help="a pixel counts as changed when any channel differs by more than this (default 0 = exact)")
    ap.add_argument("--skip-fnv-check", action="store_true", help="do not recompute the manifest FNV-1a64 (slow in "
                    "pure Python); recorded in the report as fnv_checked=false")
    ap.add_argument("--require-same-phase", action="store_true", help="treat differing jitter as a failure")
    ap.add_argument("--require-full-gate", action="store_true",
                    help="full gate: tolerances must cover every and only applicable target and every measured group, "
                         "with all four metrics per group; requires --change-threshold 0 and forces same phase")
    ap.add_argument("--out", help="write the JSON report here instead of stdout")
    args = ap.parse_args(argv)
    if not (math.isfinite(args.change_threshold) and args.change_threshold >= 0):
        print("--change-threshold must be a finite non-negative number", file=sys.stderr)
        return 2
    try:
        expect = load_expectation(args.expect)
        tol = load_tolerances(args.tolerances) if args.tolerances else None
    except ExpectError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    rep = compare(args.a, args.b, expect, args.change_threshold, tol, not args.skip_fnv_check,
                  args.require_same_phase, require_full_gate=args.require_full_gate)
    text = json.dumps(rep, indent=2, allow_nan=False)
    if args.out:
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    else:
        print(text)
    print(f"status: {rep['status']} ({len(rep['failures'])} failures, {len(rep['warnings'])} warnings, "
          f"{len(rep['targets'])} targets measured)", file=sys.stderr)
    return 0 if rep["status"] in ("measured", "gate_passed") else 1


if __name__ == "__main__":
    sys.exit(main())
