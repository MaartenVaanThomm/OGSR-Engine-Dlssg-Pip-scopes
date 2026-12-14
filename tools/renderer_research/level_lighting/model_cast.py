#!/usr/bin/env python3
"""N7 M2 offline checker for one inventory play of dynamic model sun casters.

Compares the ordered R4 ``DYNINV cast``/``DYNMAT cast`` pairs of a single
device frame (one pair per ``LEVELINV cast`` missing slot of the six ordered
lists pip/main x cascades 0/1/2) against the six native
``<view>.sun<c>.models`` receipts of the play that routes to that frame, per
the frozen N7 M2 slice.

The R4 block is selected by device frame, not by play number: --route maps
the requested --play through an R4 route CSV (play_frame to dev_frame) and
only that device frame's ``DYNINV``/``LEVELINV`` blocks are analysed, while
the native receipts stay under f<play>/. Both numbers are reported.

Author: Muse Spark 1.3 (Meta, T3 Code)

R4 DYNINV grammar (r4_casters.cpp, r4_dynamic_inventory.h)::

    DYNINV begin cast <frame> <total>
    DYNINV cast <view> <casc> <ordinal> <type> <pass> <count> <base> <start>
        <lodBits> <xfp> <digest> <material> <object> <model...> <tx> <ty> <tz>
    DYNMAT cast <view> <casc> <ordinal> <16 hex words, or the single token
        ``unknown``>
    DYNINV end cast <frame> <total>

<view> is pip|main, <type> is 4|5, <pass> is 0, <count>/<base>/<start> are
exact uint32 (count a positive multiple of 3), <lodBits> is 8 lowercase hex
decoding to a finite float, <xfp>/<digest> are 8 hex or ``unknown``,
<material> is uint or ``unknown``, <object> is a real uint32 below 65535,
<model> is one or more tokens (spaces preserved) whose whole-byte FNV-1a64
is the native draw model id, and the trailing triple parses as finite
floats. Every DYNINV row is immediately followed by its DYNMAT row for the
same (view, cascade, ordinal); ``unknown`` matrices fail closed here. Rows
arrive grouped in canonical list order with strictly increasing ordinals,
and their per-list ordinal sets must equal the LEVELINV missing sets.

Native LEVELSUN grammar (level_live_bridge.h)::

    LEVELSUN <dev> <play> <view> <casc> <statics> <treeBatches>
        <treeInstances> <dynamic> <pending> <16 hex cull words>

Exactly six rows for the requested play in canonical order, every row's dev
equal to the routed device frame, the cull transform finite and affine.
<statics>/<treeBatches> must equal the R4 static/instanced counts and
<dynamic> must equal the rows actually stored in the receipt file.

Native receipts: <dump>/f<play>/<view>.sun<c>.models, one row per dynamic
draw, each row exactly 65+12*bones little-endian u32 words in frozen order:
ordinal, type, object, child, model lo/hi, lod, first, count, vertices,
influences, meshHash lo/hi, alphaHash lo/hi, alphaRef, bones, 16 objectWorld,
16 world, 16 wvp, then 12 words per palette bone row. Ordinals are dense
from statics+treeBatches. Rules mirror level_shadow_model.h validateDraw:
type 4/5, object < 65535, nonzero model and meshHash, lod in [0.09,1],
first+count inside the 3145728 index cap, count a positive multiple of 3,
1..65536 vertices, influences 0..4, alphaHash nonzero implies alphaRef bits
0x3f48c88a (else both zero), finite affine objectWorld/world with bitwise
skin equality when skinned, 1..128 finite palette rows (rigid draws carry
none), and world*cascade matching wvp in double precision within
1e-5*(sum of abs terms + abs reference) per element.

Comparison is staged per (view, cascade) and overall as multiset overlaps
of (view,cascade,type,object,model), then +range (first,count), then +lod
bits, then +objectWorld bits, then +ordinal, so one list can never borrow
another's rows. A reference/native length mismatch fails outright, including
an empty side. Independent ordered identity/range counts (position-wise over
canonical order) are reported as metrics. Any shortfall fails with no
exemptions; the order diagnostic carries the cumulative staged counts, and
counts are always reported even when they differ. No parity or depth claim:
this is diagnostic validation of submitted dynamic draws only.

Python 3.11 standard library only.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import re
import stat
import struct
import sys
from collections import Counter
from pathlib import Path

import static_cast as sc

TOOL = "model_cast"
VIEWS = ("pip", "main")
CASCADES = (0, 1, 2)
LISTS = [(v, c) for v in VIEWS for c in CASCADES]
LOG_MAX_BYTES = 64 << 20
DIR_ENTRY_CAP = 1 << 20
DIAG_CAP = 8
HEX8_RE = re.compile(r"[0-9a-f]{8}")
DYN_MARK_RE = re.compile(r"DYNINV\s+(begin|cast|end)\b|DYNMAT\s+cast\b")
SUN_MARK_RE = re.compile(r"LEVELSUN\s")
MAX_DYN_PAIRS = 6 * 2048
MODELS_MAX_DRAWS = 65536
MODELS_MAX_BONES = 128
MODELS_MAX_BYTES = MODELS_MAX_DRAWS * (65 + 12 * MODELS_MAX_BONES) * 4
IB_MAX = 3145728
VB_MAX = 65536
OBJECT_MAX = 65535
ALPHAREF_CUTOUT_BITS = 0x3F48C88A
MIN_LOD = 0.09
MAX_LOD = 1.0
WVP_TOLERANCE = 1e-5
STAGES = ("identity", "range", "lod", "matrix", "ordinal")
STAGE_CODES = {
    "identity": "roster_mismatch",
    "range": "geometry_mismatch",
    "lod": "lod_mismatch",
    "matrix": "transform_mismatch",
    "ordinal": "order_mismatch",
}


def _fnv1a64(data):
    """FNV-1a 64 over bytes; matches level_rigid.h modelHash on ASCII names."""
    digest = 14695981039346656037
    for byte in data:
        digest = ((digest ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return digest


def _hex8(token, what):
    if not HEX8_RE.fullmatch(token or ""):
        raise ValueError(f"{what} is not 8 lowercase hex digits: {token!r}")
    return int(token, 16)


def _f32(word):
    return struct.unpack("<f", struct.pack("<I", word))[0]


def _scan_dyn_marks(text):
    """Yield (kind, payload_tokens) for every DYNINV/DYNMAT marker in order."""
    for match in DYN_MARK_RE.finditer(text):
        raw = match.group(0)
        kind = "mat" if raw.startswith("DYNMAT") else match.group(1)
        line_end = text.find("\n", match.end())
        payload = text[match.end():line_end if line_end >= 0 else len(text)]
        yield kind, payload.split()


def _collect_dyn_block(text, frame):
    """Collect the single DYNINV block for frame; fail closed on ambiguity."""
    found = []
    current = None  # [frame, pairs, pending_inv, begun_total]
    frames_seen = []
    stray = 0
    for kind, tokens in _scan_dyn_marks(text):
        if kind == "begin":
            if len(tokens) >= 2 and tokens[0] == "cast":
                number = sc._u32(tokens[1], "begin frame") if tokens[1].isdigit() else None
                if number is None:
                    raise ValueError(f"malformed DYNINV begin cast: {' '.join(tokens)}")
                total = sc._u32(tokens[2], "begin total") if len(tokens) > 2 else None
                if total is None:
                    raise ValueError(f"malformed DYNINV begin cast: {' '.join(tokens)}")
                if current is not None:
                    raise ValueError("nested DYNINV begin inside a dynamic block")
                current = [number, [], None]
                frames_seen.append(number)
            continue
        if kind == "end":
            if tokens[:1] == ["cast"]:
                if current is None:
                    raise ValueError("DYNINV end cast without an open dynamic block")
                if len(tokens) != 3:
                    raise ValueError(f"malformed DYNINV end cast: {' '.join(tokens)}")
                end_frame = sc._u32(tokens[1], "end frame")
                end_total = sc._u32(tokens[2], "end total")
                if end_frame != current[0]:
                    raise ValueError("DYNINV cast begin/end frame mismatch")
                if current[2] is not None:
                    raise ValueError("truncated DYNINV pair (DYNINV cast without DYNMAT cast)")
                if end_frame == frame:
                    found.append((current[0], current[1], end_total))
                current = None
            continue
        if current is None:
            stray += 1
            continue
        if kind == "cast":
            if current[2] is not None:
                raise ValueError("consecutive DYNINV cast rows without an interleaved DYNMAT cast")
            current[2] = tokens
        elif kind == "mat":
            if current[2] is None:
                raise ValueError("DYNMAT cast without a preceding DYNINV cast")
            current[1].append((current[2], tokens))
            current[2] = None
    if current is not None:
        raise ValueError("truncated DYNINV block (no end line)")
    if stray:
        raise ValueError(f"{stray} dynamic rows outside any DYNINV block")
    if not found:
        detail = f"frame {frame} has no DYNINV block"
        if frames_seen:
            detail += f"; reference holds {sorted(set(frames_seen))}"
        raise LookupError(detail)
    if len(found) > 1:
        raise ValueError(f"duplicate DYNINV blocks for frame {frame}")
    return found[0]


def _parse_dyninv(rep, tokens, target):
    """Validate one DYNINV cast payload; return a dict or None."""
    if len(tokens) < 17:
        rep.fail("malformed_dyn_row",
                 f"DYNINV row needs at least 17 fields, got {len(tokens)}", target=target)
        return None
    try:
        view = tokens[0]
        casc = sc._u32(tokens[1], "cascade")
        ordinal = sc._u32(tokens[2], "ordinal")
        dtype = sc._u32(tokens[3], "type")
        passed = sc._u32(tokens[4], "pass")
        count = sc._u32(tokens[5], "count")
        base = sc._u32(tokens[6], "base")
        start = sc._u32(tokens[7], "start")
        lod_bits = _hex8(tokens[8], "lodBits")
        lod = _f32(lod_bits)
        xfp = tokens[9]
        digest = tokens[10]
        material = tokens[11]
        obj = tokens[12]
        name = " ".join(tokens[13:-3])
        tail = [float(tokens[-3]), float(tokens[-2]), float(tokens[-1])]
    except (ValueError, IndexError) as error:
        rep.fail("malformed_dyn_row", f"DYNINV row malformed: {error}", target=target)
        return None
    if view not in VIEWS or casc not in CASCADES:
        rep.fail("malformed_dyn_row", f"bad view/cascade: {view} {tokens[1]}", target=target)
        return None
    if dtype not in (4, 5):
        rep.fail("dyn_bad_type", f"ordinal {ordinal}: type {dtype} is not 4/5", target=target)
        return None
    if passed != 0:
        rep.fail("dyn_bad_pass", f"ordinal {ordinal}: pass {passed} is not 0", target=target)
        return None
    if not count or count % 3:
        rep.fail("dyn_bad_range", f"ordinal {ordinal}: count {count} not a positive "
                 "multiple of 3", target=target)
        return None
    if not math.isfinite(lod):
        rep.fail("dyn_bad_lod", f"ordinal {ordinal}: lod bits {tokens[8]} not finite",
                 target=target)
        return None
    for label, token in (("xfp", xfp), ("digest", digest)):
        if token != "unknown":
            try:
                _hex8(token, label)
            except ValueError as error:
                rep.fail("malformed_dyn_row", f"ordinal {ordinal}: {error}", target=target)
                return None
    if material != "unknown":
        try:
            sc._u32(material, "material")
        except ValueError as error:
            rep.fail("malformed_dyn_row", f"ordinal {ordinal}: {error}", target=target)
            return None
    try:
        obj_id = sc._u32(obj, "object")
    except ValueError as error:
        rep.fail("dyn_bad_object", f"ordinal {ordinal}: {error}", target=target)
        return None
    if obj_id >= OBJECT_MAX:
        rep.fail("dyn_bad_object", f"ordinal {ordinal}: object {obj_id} outside "
                 f"[0,{OBJECT_MAX})", target=target)
        return None
    if not name:
        rep.fail("malformed_dyn_row", f"ordinal {ordinal}: empty model name", target=target)
        return None
    try:
        model = _fnv1a64(name.encode("ascii"))
    except UnicodeEncodeError:
        rep.fail("malformed_dyn_row", f"ordinal {ordinal}: model name not ASCII",
                 target=target)
        return None
    if not model:
        rep.fail("malformed_dyn_row", f"ordinal {ordinal}: model hash is zero",
                 target=target)
        return None
    if not all(math.isfinite(v) for v in tail):
        rep.fail("malformed_dyn_row", f"ordinal {ordinal}: translation not finite",
                 target=target)
        return None
    return {"view": view, "cascade": casc, "ordinal": ordinal, "type": dtype,
            "count": count, "base": base, "start": start, "lod_bits": lod_bits,
            "model": model, "object": obj_id,
            "matrix_words": None}


def _parse_dynmat(rep, inv, tokens, target):
    """Validate the DYNMAT payload paired with one DYNINV row; words or None."""
    if len(tokens) < 3:
        rep.fail("malformed_dyn_row", f"DYNMAT row needs at least 3 fields, got {len(tokens)}",
                 target=target)
        return None
    if tokens[0] != inv["view"] or tokens[1] != str(inv["cascade"]) or \
            tokens[2] != str(inv["ordinal"]):
        rep.fail("dyn_pair_mismatch",
                 f"DYNMAT {' '.join(tokens[:3])} does not follow its DYNINV "
                 f"{inv['view']} {inv['cascade']} {inv['ordinal']}", target=target)
        return None
    tail = tokens[3:]
    if tail == ["unknown"]:
        rep.fail("dynmat_incomplete",
                 f"{inv['view']} {inv['cascade']} ordinal {inv['ordinal']}: DYNMAT "
                 "carries no matrix", target=target)
        return None
    if len(tail) != 16:
        rep.fail("malformed_dyn_row",
                 f"DYNMAT row needs 16 words, got {len(tail)}", target=target)
        return None
    try:
        words = [_hex8(token, f"word{i}") for i, token in enumerate(tail)]
    except ValueError as error:
        rep.fail("malformed_dyn_row", f"DYNMAT ordinal {inv['ordinal']}: {error}",
                 target=target)
        return None
    floats = [_f32(word) for word in words]
    if not all(math.isfinite(v) for v in floats):
        rep.fail("dynmat_not_finite",
                 f"DYNMAT ordinal {inv['ordinal']}: matrix not finite", target=target)
        return None
    if not (floats[3] == 0.0 and floats[7] == 0.0 and floats[11] == 0.0
            and floats[15] == 1.0):
        rep.fail("dynmat_not_affine",
                 f"DYNMAT ordinal {inv['ordinal']}: matrix not affine", target=target)
        return None
    return words


def _collect_sun(native_text, play, device_frame):
    """Collect the six LEVELSUN rows for play; fail closed.

    Returns (rows, error) where rows is a list of dicts in canonical order
    or None when error is set.
    """
    rows = []
    for match in SUN_MARK_RE.finditer(native_text):
        # Tokens after the marker: dev play view casc statics batches instances
        # dynamic pending + 16 cull words (25 fields; the marker is not included).
        tokens = ["LEVELSUN"] + native_text[match.end():].split("\n", 1)[0].split()
        if len(tokens) == 26 and tokens[2] == str(play):
            rows.append(tokens)
    if not rows:
        return None, f"play {play} has no LEVELSUN rows in the native log"
    parsed = []
    for tokens in rows:
        if len(tokens) != 26:
            return None, (f"LEVELSUN row needs 26 fields, got {len(tokens)}: "
                           f"{' '.join(tokens[:10])}")
        try:
            dev = sc._u32(tokens[1], "dev")
            view = tokens[3]
            casc = sc._u32(tokens[4], "cascade")
            counters = [sc._u32(tokens[i], name)
                        for i, name in enumerate(
                            ("statics", "treeBatches", "treeInstances", "dynamic",
                             "pending"), start=5)]
            words = [_hex8(token, f"cull{i}") for i, token in enumerate(tokens[10:])]
        except ValueError as error:
            return None, f"malformed LEVELSUN row: {error}"
        if dev != device_frame:
            return None, (f"LEVELSUN {view} {casc} device {dev} does not match "
                           f"routed device frame {device_frame}")
        if view not in VIEWS or casc not in CASCADES:
            return None, f"LEVELSUN row has bad view/cascade: {view} {tokens[4]}"
        floats = [_f32(word) for word in words]
        if not all(math.isfinite(v) for v in floats):
            return None, f"LEVELSUN {view} {casc} cull transform not finite"
        if not (floats[3] == 0.0 and floats[7] == 0.0 and floats[11] == 0.0
                and floats[15] == 1.0):
            return None, f"LEVELSUN {view} {casc} cull transform not affine"
        parsed.append({"view": view, "cascade": casc, "statics": counters[0],
                       "tree_batches": counters[1], "tree_instances": counters[2],
                       "dynamic": counters[3], "pending": counters[4],
                       "cull": words})
    keys = [(entry["view"], entry["cascade"]) for entry in parsed]
    if sorted(keys, key=LISTS.index) != LISTS or len(set(keys)) != len(keys):
        return None, (f"play {play} needs exactly the six ordered lists "
                       f"{['%s%d' % kv for kv in LISTS]}, got "
                       f"{['%s%d' % kv for kv in keys]}")
    if keys != LISTS:
        return None, (f"play {play} LEVELSUN rows out of canonical order: "
                       f"{['%s%d' % kv for kv in keys]}")
    return parsed, None


def _read_models(rep, dump_dir, play, view, casc):
    """Stat-cap then read one .models receipt; return word list or None."""
    target = f"{view}.sun{casc}"
    name = f"{view}.sun{casc}.models"
    base = dump_dir / f"f{play}"
    try:
        entry = os.lstat(base)
    except OSError as error:
        rep.fail("models_dir_unreadable", f"{base}: {error}", target=target)
        return None
    if stat.S_ISLNK(entry.st_mode) or not stat.S_ISDIR(entry.st_mode):
        rep.fail("models_dir_unreadable", f"{base} is not a real directory", target=target)
        return None
    try:
        names = sorted(os.listdir(base))
    except OSError as error:
        rep.fail("models_dir_unreadable", f"{base}: {error}", target=target)
        return None
    if len(names) > DIR_ENTRY_CAP:
        rep.fail("dump_too_many_entries", f"{base} holds {len(names)} entries", target=target)
        return None
    if name not in names:
        rep.fail("models_missing", f"mandatory {name} absent under f{play}/", target=target)
        return None
    path = base / name
    fentry, problem = sc._lstat_regular(path)
    if problem is not None:
        rep.fail("models_unreadable", f"{name}: {problem}", target=target)
        return None
    if fentry.st_size > MODELS_MAX_BYTES:
        rep.fail("models_oversize",
                 f"{name}: {fentry.st_size} bytes exceed {MODELS_MAX_BYTES}", target=target)
        return None
    if fentry.st_size % 4:
        rep.fail("models_truncated", f"{name}: size not a multiple of 4", target=target)
        return None
    try:
        data = path.read_bytes()
    except OSError as error:
        rep.fail("models_unreadable", f"{name}: {error}", target=target)
        return None
    if len(data) != fentry.st_size:
        rep.fail("models_unreadable",
                 f"{name}: read {len(data)} bytes, stat said {fentry.st_size}",
                 target=target)
        return None
    return list(struct.iter_unpack("<I", data))


def _check_models_row(rep, sun, words, offset, index, total):
    """Validate one 65+12*bones row at offset; return (key, next) or None."""
    target = f"{sun['view']}.sun{sun['cascade']}"
    if offset + 65 > total:
        rep.fail("models_truncated",
                 f"{target} row {index}: {total - offset} words left, need 65",
                 target=target)
        return None
    head = [w[0] for w in words[offset:offset + 65]]
    (ordinal, dtype, obj, child, mlo, mhi, lod_bits, first, count, vertices,
     influences, hhash_lo, hhash_hi, ahash_lo, ahash_hi, alpha_bits, bones) = head[:17]
    problems = []
    if dtype not in (4, 5):
        problems.append(("type", dtype, "4|5"))
    if obj >= OBJECT_MAX:
        problems.append(("object", obj, f"<{OBJECT_MAX}"))
    model = mlo | (mhi << 32)
    if not model:
        problems.append(("model", 0, "nonzero"))
    mesh_hash = hhash_lo | (hhash_hi << 32)
    if not mesh_hash:
        problems.append(("meshHash", 0, "nonzero"))
    lod = _f32(lod_bits)
    if not math.isfinite(lod) or not MIN_LOD <= lod <= MAX_LOD:
        problems.append(("lod", lod, f"[{MIN_LOD},{MAX_LOD}]"))
    if not count or count % 3:
        problems.append(("count", count, "positive multiple of 3"))
    if first + count > IB_MAX:
        problems.append(("window", (first, count), f"first+count<={IB_MAX}"))
    if not 0 < vertices <= VB_MAX:
        problems.append(("vertices", vertices, f"1..{VB_MAX}"))
    if influences > 4:
        problems.append(("influences", influences, "0..4"))
    alpha_hash = ahash_lo | (ahash_hi << 32)
    if alpha_hash:
        if alpha_bits != ALPHAREF_CUTOUT_BITS:
            problems.append(("alphaRef", hex(alpha_bits), hex(ALPHAREF_CUTOUT_BITS)))
    elif alpha_bits != 0:
        problems.append(("alphaRef", hex(alpha_bits), "0x0 without an alpha image"))
    if influences == 0:
        if bones != 0:
            problems.append(("bones", bones, "0 when rigid"))
    elif not 0 < bones <= MODELS_MAX_BONES:
        problems.append(("bones", bones, f"1..{MODELS_MAX_BONES}"))
    want = 65 + bones * 12
    if offset + want > total:
        rep.fail("models_truncated",
                 f"{target} row {index}: needs {want} words, {total - offset} left",
                 target=target)
        return None
    floats = struct.unpack("<%df" % (48 + bones * 12),
                           struct.pack("<%dI" % (48 + bones * 12),
                                       *(w[0] for w in words[offset + 17:offset + want])))
    if not all(math.isfinite(v) for v in floats):
        problems.append(("finite", "non-finite payload word", "all finite"))
    obj_world = floats[0:16]
    world = floats[16:32]
    wvp = floats[32:48]
    for label, mat in (("objectWorld", obj_world), ("world", world)):
        if not (mat[3] == 0.0 and mat[7] == 0.0 and mat[11] == 0.0 and mat[15] == 1.0):
            problems.append((label, "not affine", "[3,7,11,15]=0,0,0,1"))
    if influences and [w[0] for w in words[offset + 17:offset + 33]] != \
            [w[0] for w in words[offset + 33:offset + 49]]:
        problems.append(("skin", "world != objectWorld", "bitwise equality"))
    if not problems:
        cascade = [_f32(w) for w in sun["cull"]]
        for e in range(16):
            row, col = divmod(e, 4)
            reference = 0.0
            abs_sum = 0.0
            for k in range(4):
                term = world[row * 4 + k] * cascade[k * 4 + col]
                reference += term
                abs_sum += abs(term)
            stored = wvp[e]
            if abs(stored - reference) > WVP_TOLERANCE * (abs_sum + abs(reference)):
                problems.append(("wvp", f"element {e}", "world*cascade within 1e-5 bound"))
                break
    if problems:
        rep.fail("models_row_invalid",
                 f"{target} row {index}: " +
                 "; ".join(f"{f}={o} (want {x})" for f, o, x in problems[:DIAG_CAP]),
                 target=target)
        return None
    key = (dtype, obj, model, first, count, lod_bits,
           tuple(w[0] for w in words[offset + 17:offset + 33]), ordinal)
    if ordinal != sun["statics"] + sun["tree_batches"] + index:
        rep.fail("models_ordinal_gap",
                 f"{target} row {index}: ordinal {ordinal} breaks dense order from "
                 f"{sun['statics'] + sun['tree_batches']}", target=target)
        return None
    return key, offset + want


def _stage_key(row, stage):
    """Staged key; view and cascade lead so lists never cross-match."""
    if stage == "identity":
        return row[0:5]
    if stage == "range":
        return row[0:7]
    if stage == "lod":
        return row[0:8]
    if stage == "matrix":
        return row[0:9]
    return row[0:10]


def _sample_key(key):
    """Render a staged comparison key without gameplay names."""
    names = ("view", "cascade", "type", "object", "model", "first", "count",
             "lod", "objectWorld", "ordinal")
    out = {}
    for name, value in zip(names, key):
        if name == "model":
            out[name] = "%016x" % value
        elif name == "lod":
            out[name] = "%08x" % value
        elif name == "objectWorld":
            out[name] = f"{len(value)} words"
        else:
            out[name] = value
    return out


def _ordered_counts(ref_rows, nat_rows):
    """Position-wise identity/range matches over canonical order.

    Independent metric only: both sides are validated into canonical list
    order with dense ordinals, so a disorder here always surfaces in the
    staged multisets as well.
    """
    order = lambda row: (LISTS.index((row[0], row[1])), row[9])
    ref_sorted = sorted(ref_rows, key=order)
    nat_sorted = sorted(nat_rows, key=order)
    identity = sum(1 for a, b in zip(ref_sorted, nat_sorted) if a[0:5] == b[0:5])
    rng = sum(1 for a, b in zip(ref_sorted, nat_sorted) if a[0:7] == b[0:7])
    return identity, rng


def _compare_sets(rep, ref_rows, nat_rows, target):
    """Staged multiset overlap; fail per shortfall stage; return counts.

    A length mismatch fails outright, including an empty side: a silent
    subset would otherwise clear every stage. The order diagnostic carries
    the cumulative staged counts, not only the order overlap.
    """
    counts = {}
    if len(ref_rows) != len(nat_rows):
        rep.fail("count_mismatch",
                 f"{target}: reference {len(ref_rows)} rows vs native "
                 f"{len(nat_rows)} rows",
                 target=target)
    tallies = {}
    for stage in STAGES:
        left = Counter(_stage_key(row, stage) for row in ref_rows)
        right = Counter(_stage_key(row, stage) for row in nat_rows)
        hit = sum((left & right).values())
        tallies[stage] = (left, right, hit)
        counts[stage] = hit
    ordered_identity, ordered_range = _ordered_counts(ref_rows, nat_rows)
    counts["ordered_identity"] = ordered_identity
    counts["ordered_range"] = ordered_range
    for stage in STAGES:
        left, right, hit = tallies[stage]
        if hit < min(len(ref_rows), len(nat_rows)):
            missing = list((left - right).elements())[:DIAG_CAP]
            extra = list((right - left).elements())[:DIAG_CAP]
            detail = (f"{target}: {stage} overlap {hit} of "
                      f"{len(ref_rows)} reference x {len(nat_rows)} native; ")
            if stage == "ordinal":
                detail += ("cumulative identity %(identity)d range %(range)d "
                           "lod %(lod)d matrix %(matrix)d ordinal %(ordinal)d; "
                           % counts)
            detail += (f"reference-only {[_sample_key(r) for r in missing]}; "
                       f"native-only {[_sample_key(r) for r in extra]}")
            rep.fail(STAGE_CODES[stage], detail, target=target)
    return counts


def analyze(dump_dir, native_text, reference_text, play, device_frame):
    """Validate one play: device-frame R4 pairs plus six native receipts."""
    rep = sc.Report()
    try:
        _frame, rows, _visuals, total = sc._collect_block(reference_text, device_frame)
    except LookupError as error:
        rep.fail("play_not_found",
                 f"play {play} maps to device frame {device_frame}: {error}",
                 target="cast")
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures,
                "reference": {"pairs": 0, "lists": []},
                "native": {"groups": [], "total_draws": 0},
                "overlap": {"overall": {}, "groups": {}}}
    except ValueError as error:
        rep.fail("reference_malformed", str(error), target="cast")
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures,
                "reference": {"pairs": 0, "lists": []},
                "native": {"groups": [], "total_draws": 0},
                "overlap": {"overall": {}, "groups": {}}}
    lists = sc._split_lists(rep, rows)
    if lists is None:
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures,
                "reference": {"pairs": 0, "lists": []},
                "native": {"groups": [], "total_draws": 0},
                "overlap": {"overall": {}, "groups": {}}}
    if total != sum(len(entry["rows"]) for entry in lists):
        rep.fail("cast_end_total_mismatch",
                 f"end line says {total}, lists hold "
                 f"{sum(len(entry['rows']) for entry in lists)}", target="cast")
    statics = {}
    for entry in lists:
        validated = sc._validate_list(rep, entry)
        if validated is None:
            continue
        group, solid = validated
        key = (group["view"], group["cascade"])
        slots = {}
        for tokens in entry["rows"]:
            if tokens[4] == "missing":
                tail = sc._parse_tail(tokens[6:])
                slots[int(tokens[3])] = (tail["baseV"], tail["startI"], tail["count"])
        statics[key] = {"static": len(solid),
                        "instanced": group["instanced"],
                        "missing": sorted(slots),
                        "slots": slots}
    try:
        _frame, pairs, dyn_total = _collect_dyn_block(reference_text, device_frame)
    except LookupError as error:
        rep.fail("dyn_not_found", str(error), target="dyn")
        pairs, dyn_total = [], 0
    except ValueError as error:
        rep.fail("reference_malformed", str(error), target="dyn")
        pairs, dyn_total = [], 0
    if dyn_total != len(pairs):
        rep.fail("dyn_end_total_mismatch",
                 f"end line says {dyn_total}, block holds {len(pairs)} pairs",
                 target="dyn")
    if len(pairs) > MAX_DYN_PAIRS:
        rep.fail("dyn_over_cap", f"{len(pairs)} pairs exceed {MAX_DYN_PAIRS}", target="dyn")
        pairs = []
    dyn_rows = []
    dyn_meta = {}
    seen = set()
    last_list = -1
    last_ord = -1
    dyn_ok = len(statics) == len(LISTS) and not rep.failures
    for inv_tokens, mat_tokens in pairs:
        inv = _parse_dyninv(rep, inv_tokens, target="dyn")
        if inv is None:
            dyn_ok = False
            continue
        mat = _parse_dynmat(rep, inv, mat_tokens, target="dyn")
        if mat is None:
            dyn_ok = False
            continue
        inv["matrix_words"] = mat
        key = (inv["view"], inv["cascade"], inv["ordinal"])
        if key in seen:
            rep.fail("dyn_duplicate",
                     f"duplicate dynamic pair {' '.join(str(k) for k in key)}", target="dyn")
            dyn_ok = False
            continue
        seen.add(key)
        order = LISTS.index((inv["view"], inv["cascade"]))
        if order < last_list or (order == last_list and inv["ordinal"] <= last_ord):
            rep.fail("dyn_out_of_order",
                     f"pair {inv['view']} {inv['cascade']} ordinal {inv['ordinal']} "
                     "outside canonical list order", target="dyn")
            dyn_ok = False
            continue
        last_list, last_ord = order, inv["ordinal"]
        dyn_meta[(inv["view"], inv["cascade"], inv["ordinal"])] = (
            inv["base"], inv["start"], inv["count"])
        dyn_rows.append((inv["view"], inv["cascade"], inv["type"], inv["object"],
                         inv["model"], inv["start"], inv["count"], inv["lod_bits"],
                         tuple(mat), inv["ordinal"]))
    if dyn_ok:
        by_list = {}
        for row in dyn_rows:
            by_list.setdefault((row[0], row[1]), []).append(row)
        for key in LISTS:
            want = statics.get(key, {}).get("slots", {})
            got = sorted(row[9] for row in by_list.get(key, []))
            if got != sorted(want):
                rep.fail("dyn_roster_gap",
                         f"{key[0]}.sun{key[1]}: dynamic ordinals {got} do not "
                         f"cover the LEVELINV missing set {sorted(want)}",
                         target=f"{key[0]}.sun{key[1]}")
                continue
            for row in by_list.get(key, []):
                triple = dyn_meta[(row[0], row[1], row[9])]
                if triple != want[row[9]]:
                    rep.fail("dyn_slot_mismatch",
                             f"{key[0]}.sun{key[1]} ordinal {row[9]}: "
                             f"(base,start,count) {triple} != LEVELINV slot "
                             f"{want[row[9]]}",
                             target=f"{key[0]}.sun{key[1]}")
    suns, sun_error = _collect_sun(native_text, play, device_frame)
    if sun_error is not None:
        rep.fail("sun_malformed", sun_error, target="sun")
        suns = []
    ref_info = [{"view": v, "cascade": c,
                 "static": statics.get((v, c), {}).get("static", 0),
                 "instanced": statics.get((v, c), {}).get("instanced", 0),
                 "missing": len(statics.get((v, c), {}).get("missing", [])),
                 "dynamic": sum(1 for row in dyn_rows if (row[0], row[1]) == (v, c))}
                for v, c in LISTS]
    groups = []
    nat_rows_all = []
    for sun in suns:
        key = (sun["view"], sun["cascade"])
        target = f"{sun['view']}.sun{sun['cascade']}"
        group = {"view": sun["view"], "cascade": sun["cascade"],
                 "statics": sun["statics"], "tree_batches": sun["tree_batches"],
                 "tree_instances": sun["tree_instances"], "dynamic": sun["dynamic"],
                 "pending": sun["pending"], "models_file": None, "rows": 0,
                 "match": False}
        info = statics.get(key)
        if info is not None:
            if sun["statics"] != info["static"]:
                rep.fail("sun_count_mismatch",
                         f"{target}: native statics {sun['statics']} != R4 {info['static']}",
                         target=target)
            if sun["tree_batches"] != info["instanced"]:
                rep.fail("sun_count_mismatch",
                         f"{target}: native tree batches {sun['tree_batches']} != R4 "
                         f"{info['instanced']}", target=target)
        words = _read_models(rep, dump_dir, play, sun["view"], sun["cascade"])
        if words is None:
            groups.append(group)
            continue
        group["models_file"] = f"{sun['view']}.sun{sun['cascade']}.models"
        total = len(words)
        offset = 0
        keys = []
        valid = True
        for index in range(sun["dynamic"]):
            result = _check_models_row(rep, sun, words, offset, index, total)
            if result is None:
                valid = False
                break
            row_key, offset = result
            keys.append((sun["view"], sun["cascade"]) + row_key)
        if valid:
            if offset != total:
                rep.fail("models_trailing",
                         f"{target}: {total - offset} trailing words after "
                         f"{sun['dynamic']} rows", target=target)
                valid = False
        group["rows"] = len(keys)
        group["match"] = valid and offset == total
        if valid and offset == total:
            nat_rows_all.extend(keys)
        groups.append(group)
    total_draws = sum(group["rows"] for group in groups)
    if total_draws > MODELS_MAX_DRAWS:
        rep.fail("models_over_cap",
                 f"{total_draws} native draws exceed {MODELS_MAX_DRAWS}", target="models")
    overlap_groups = {}
    for sun in suns:
        key = (sun["view"], sun["cascade"])
        target = f"{sun['view']}.sun{sun['cascade']}"
        ref_part = [row for row in dyn_rows if (row[0], row[1]) == key]
        nat_part = [row for row in nat_rows_all if (row[0], row[1]) == key]
        if ref_part or nat_part:
            overlap_groups[target] = {"reference": len(ref_part), "native": len(nat_part),
                                      **_compare_sets(rep, ref_part, nat_part, target)}
    overall = {"reference": len(dyn_rows), "native": len(nat_rows_all)}
    if dyn_rows or nat_rows_all:
        overall.update(_compare_sets(rep, dyn_rows, nat_rows_all, target="overall"))
    return {"tool": TOOL, "play": play, "device_frame": device_frame,
            "status": "valid" if rep.ok else "invalid",
            "failures": rep.failures,
            "reference": {"pairs": len(dyn_rows), "lists": ref_info},
            "native": {"groups": groups, "total_draws": total_draws},
            "overlap": {"overall": overall, "groups": overlap_groups}}


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Offline checker for one play of N7 M2 dynamic model sun "
                    "casters: R4 DYNINV/DYNMAT pairs against native .models receipts.")
    parser.add_argument("--dump", required=True, help="native live directory (f<play>/ child)")
    parser.add_argument("--log", required=True, help="native engine log with LEVELSUN rows")
    parser.add_argument("--reference", required=True, help="R4 engine log with DYNINV cast")
    parser.add_argument("--play", required=True, help="play number, e.g. 250")
    parser.add_argument("--route", required=True,
                        help="R4 route CSV mapping play_frame to dev_frame")
    parser.add_argument("--output", help="write the JSON report here instead of stdout")
    args = parser.parse_args(argv)
    try:
        if not args.play.isdigit():
            raise sc.InputError(f"--play must be a non-negative integer, got {args.play!r}")
        play = int(args.play)
        device_frame = sc._load_route_mapping(Path(args.route), play)
        dump_dir = Path(args.dump)
        try:
            entry = os.lstat(dump_dir)
        except OSError as error:
            raise sc.InputError(f"--dump unreadable: {error}")
        if stat.S_ISLNK(entry.st_mode) or not stat.S_ISDIR(entry.st_mode):
            raise sc.InputError("--dump is not a directory")
        native_log = Path(args.log)
        native_entry, problem = sc._lstat_regular(native_log)
        if problem is not None:
            raise sc.InputError(f"--log {problem}")
        if native_entry.st_size > LOG_MAX_BYTES:
            raise sc.InputError(f"--log {native_entry.st_size} bytes exceed {LOG_MAX_BYTES}")
        reference = Path(args.reference)
        ref_entry, problem = sc._lstat_regular(reference)
        if problem is not None:
            raise sc.InputError(f"--reference {problem}")
        if ref_entry.st_size > LOG_MAX_BYTES:
            raise sc.InputError(f"--reference {ref_entry.st_size} bytes exceed {LOG_MAX_BYTES}")
    except sc.InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    try:
        native_text = sc.ANSI_RE.sub("", native_log.read_text(encoding="utf-8"))
        reference_text = sc.ANSI_RE.sub("", reference.read_text(encoding="utf-8"))
    except (OSError, UnicodeError) as error:
        print(f"error: cannot read logs: {error}", file=sys.stderr)
        return 1
    report = analyze(dump_dir, native_text, reference_text, play, device_frame)
    text_out = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if args.output:
        try:
            Path(args.output).write_text(text_out, encoding="utf-8")
        except OSError as error:
            print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
            return 1
    else:
        sys.stdout.write(text_out)
    print(f"status: {report['status']} (play {play}, device frame {device_frame}, "
          f"{len(report['failures'])} failures, "
          f"{report['reference']['pairs']} reference pairs, "
          f"{report['native']['total_draws']} native draws)", file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())
