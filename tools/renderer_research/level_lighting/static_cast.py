#!/usr/bin/env python3
"""N7 M2 offline checker for one inventory play of static sun-caster lists.

Compares the six ordered LEVELINV cast lists of a single R4 play (pip/main x
cascades 0/1/2) against the six native <view>.sun<c>.issued receipts beside
them, per the frozen N7 M2 slice (n7-int72.txt sections 3, 4 and 8).

The R4 block is selected by device frame, not by play number: --route maps
the requested --play through an R4 route CSV (play_frame to dev_frame) and
only that device frame's LEVELINV block is analysed, while the native
receipts stay under f<play>/. Both numbers are reported.

Author: Muse Spark 1.3 (Meta, T3 Code)

R4 grammar (frozen describe() tail, 15 fields after the caller prefix)::

    LEVELINV begin cast <play> <visuals>
    LEVELINV cast <view> <casc> <generation> <ordinal> <reason> <invPass> \\
        <level> <type> <shader> <set> <vb> <ib> <baseV> <startI> <count> \\
        <lod> <lodCount> <winOff> <winVerts> <winTris> <range>
    LEVELINV shader <id> <name>          (optional, shape-checked, unnamed)
    LEVELINV end cast <play> <total>

Rules: per list the ordinal is contiguous from 0, the length is capped, the
trailing accumulation suffix (2 records on cascade 0, 1 on cascades 1/2) is
excluded from the static range, 'missing' counts as dynamic only, 'instanced'
explains ordinal gaps only, 'ok' (type 0) and 'unsupported' (type 2) are real
static; anything malformed or unknown fails. No parity or depth claim: this is
diagnostic validation of ordered ranges only.

Native receipts: <dump>/f<play>/<view>.sun<c>.issued (or directly under <dump>),
no header, exactly 16 little-endian u32 per static in order::

    ordinal visual material vb ib stride baseVertex vertexCount firstIndex
    indexCount lod(signed) alternate mode image alphaRef uvOffset

Python 3.11 standard library only.
"""

from __future__ import annotations

import argparse
import csv
import json
import os
import re
import stat
import struct
import sys
from pathlib import Path

TOOL = "static_cast"
VIEWS = ("pip", "main")
CASCADES = (0, 1, 2)
LISTS = [(v, c) for v in VIEWS for c in CASCADES]
ACCUM_SUFFIX = {0: 2, 1: 1, 2: 1}
KNOWN_REASONS = ("ok", "unsupported", "instanced", "missing", "accumulation")
STATIC_REASONS = ("ok", "unsupported")
MAX_DRAWS_PER_CASCADE = 65536
MAX_ISSUED_BYTES = MAX_DRAWS_PER_CASCADE * 16 * 4
LOG_MAX_BYTES = 64 << 20
ROUTE_MAX_BYTES = 1 << 20
DIR_ENTRY_CAP = 1 << 20
DIAG_CAP = 8

ALPHAREF_CUTOUT_BITS = 0x3F48C88A
IMAGE_LIMIT = 1035
UV_OFFSETS = (24, 28)
ALTERNATE_STRIDE = 12
NORMAL_STRIDE = 32
MODE_OPAQUE = 1
MODE_CUTOUT = 2
UINT32_MAX = 0xFFFFFFFF

ANSI_RE = re.compile(r"\x1b\[[0-9;]*m")
MARK_RE = re.compile(r"LEVELINV\s+(cast|begin|end|shader|draw|vb|ib|buffers)\b")


class InputError(Exception):
    """Bad caller input (CLI arguments, missing files). Exit code 2."""


class Report:
    def __init__(self):
        self.failures = []

    def fail(self, code, detail, target=None):
        self.failures.append({"code": code, "target": target, "detail": detail})

    @property
    def ok(self):
        return not self.failures


def _u32(token, what):
    if not token.isdigit():
        raise ValueError(f"{what} is not a uint32: {token!r}")
    value = int(token)
    if value > UINT32_MAX:
        raise ValueError(f"{what} exceeds uint32: {token!r}")
    return value


def _num_or_dash(token, what):
    if token == "-":
        return None
    return _u32(token, what)


FRAME_RE = re.compile(r"-?\d{1,10}")


def _parse_route_frame(raw, column, lineno):
    """Parse one required route frame value; None marks a warmup sentinel row."""
    if not isinstance(raw, str):
        raise InputError(f"--route line {lineno}: {column} is malformed: {raw!r}")
    text = raw.strip()
    if not FRAME_RE.fullmatch(text):
        raise InputError(f"--route line {lineno}: {column} is not a frame integer: {raw!r}")
    value = int(text)
    if value < 0:
        if value == -1 and column == "play_frame":
            return None  # warmup sentinel row outside every play's range
        raise InputError(f"--route line {lineno}: {column} is negative: {raw!r}")
    if value > UINT32_MAX:
        raise InputError(f"--route line {lineno}: {column} exceeds uint32: {raw!r}")
    return value


def _load_route_mapping(route_path, play):
    """Load the unique play_frame->dev_frame mapping; return the dev frame."""
    entry, problem = _lstat_regular(route_path)
    if problem is not None:
        raise InputError(f"--route {problem}")
    if entry.st_size > ROUTE_MAX_BYTES:
        raise InputError(f"--route {entry.st_size} bytes exceed {ROUTE_MAX_BYTES}")
    try:
        text = route_path.read_text(encoding="utf-8")
    except (OSError, UnicodeError) as error:
        raise InputError(f"cannot read --route: {error}")
    try:
        reader = csv.DictReader(text.splitlines())
        fieldnames = reader.fieldnames
        rows = list(reader)
    except csv.Error as error:
        raise InputError(f"--route is not valid CSV: {error}")
    if not fieldnames:
        raise InputError("--route header is missing required columns "
                         "play_frame, dev_frame")
    for column in ("play_frame", "dev_frame"):
        count = sum(1 for name in fieldnames if name == column)
        if not count:
            raise InputError(f"--route header is missing required column {column!r}")
        if count > 1:
            raise InputError(f"--route header duplicates required column {column!r}")
    forward, reverse = {}, {}
    for lineno, row in enumerate(rows, start=2):
        if None in row:
            raise InputError(f"--route line {lineno}: row has more fields than the header")
        play_value = _parse_route_frame(row.get("play_frame"), "play_frame", lineno)
        dev_value = _parse_route_frame(row.get("dev_frame"), "dev_frame", lineno)
        if play_value is None:
            continue  # validated warmup sentinel, kept out of both maps
        if play_value in forward:
            raise InputError(f"--route line {lineno}: duplicate play_frame {play_value}")
        if dev_value in reverse and reverse[dev_value] != play_value:
            raise InputError(f"--route line {lineno}: dev_frame {dev_value} already maps "
                             f"play_frame {reverse[dev_value]}")
        forward[play_value] = dev_value
        reverse[dev_value] = play_value
    if play not in forward:
        raise InputError(f"--route has no play_frame {play}")
    return forward[play]


def _lstat_regular(path):
    try:
        entry = os.lstat(path)
    except OSError as error:
        return None, f"unreadable: {error}"
    if stat.S_ISLNK(entry.st_mode):
        return None, "symlink"
    if not stat.S_ISREG(entry.st_mode):
        return None, "not a regular file"
    return entry, None


def _scan_marks(text):
    """Yield (kind, payload_tokens) for every LEVELINV marker in file order."""
    for match in MARK_RE.finditer(text):
        kind = match.group(1)
        line_end = text.find("\n", match.end())
        payload = text[match.end():line_end if line_end >= 0 else len(text)]
        yield kind, payload.split()


def _parse_tail(tokens):
    """Validate the frozen 15-field describe() tail; return a dict or raise."""
    if len(tokens) != 15:
        raise ValueError(f"tail needs 15 fields, got {len(tokens)}")
    (level, typ, shader, gset, vb, ib, base_v, start_i, count,
     lod, lod_count, win_off, win_verts, win_tris, rng) = tokens
    if rng not in ("ok", "bad", "unk"):
        raise ValueError(f"invalid range token {rng!r}")
    if rng == "bad":
        raise ValueError("range reported bad")
    if gset not in ("n", "x", "-"):
        raise ValueError(f"invalid buffer set {gset!r}")
    tail = {"level": _num_or_dash(level, "level"), "type": _num_or_dash(typ, "type"),
            "shader": _num_or_dash(shader, "shader"), "set": gset,
            "vb": _num_or_dash(vb, "vb"), "ib": _num_or_dash(ib, "ib"),
            "baseV": _u32(base_v, "baseV"), "startI": _u32(start_i, "startI"),
            "count": _u32(count, "count"),
            "lod": _num_or_dash(lod, "lod"), "lodCount": _num_or_dash(lod_count, "lodCount"),
            "winOff": _num_or_dash(win_off, "winOff"),
            "winVerts": _num_or_dash(win_verts, "winVerts"),
            "winTris": _num_or_dash(win_tris, "winTris"), "range": rng}
    lod_pair = (tail["lod"] is not None, tail["lodCount"] is not None)
    win_trip = (tail["winOff"] is not None, tail["winVerts"] is not None,
                tail["winTris"] is not None)
    if any(lod_pair) != all(lod_pair):
        raise ValueError("partial LOD fields")
    if any(win_trip) != all(win_trip):
        raise ValueError("partial window fields")
    if any(lod_pair) != any(win_trip):
        raise ValueError("LOD fields without window fields (or vice versa)")
    if rng == "unk":
        if gset != "-" or tail["vb"] is not None or tail["ib"] is not None:
            raise ValueError("unknown range claims a buffer identity")
        if tail["lod"] is not None:
            raise ValueError("unknown range claims LOD/window identity")
        return tail
    if gset == "-" or None in (tail["level"], tail["type"], tail["shader"],
                               tail["vb"], tail["ib"]):
        raise ValueError("ok range with unknown identity fields")
    if tail["lod"] is not None:
        if not 0 <= tail["lod"] < tail["lodCount"]:
            raise ValueError("lodId outside lodCount")
        if tail["count"] != tail["winTris"] * 3:
            raise ValueError("count != windowTris*3")
        if not tail["winTris"] or not tail["winVerts"]:
            raise ValueError("empty LOD window")
    return tail


def _collect_block(text, play):
    """Collect the single cast block for play; fail closed on ambiguity."""
    found = []
    current = None  # [frame, rows, shaders, begun]
    frames_seen = []
    stray = 0
    for kind, tokens in _scan_marks(text):
        if kind == "begin":
            if len(tokens) >= 2 and tokens[0] == "cast":
                frame = _u32(tokens[1], "begin frame") if tokens[1].isdigit() else None
                if frame is None:
                    raise ValueError(f"malformed LEVELINV begin cast: {' '.join(tokens)}")
                visuals = _u32(tokens[2], "begin visuals") if len(tokens) > 2 else 0
                if current is not None:
                    raise ValueError("nested LEVELINV begin inside an open cast block")
                current = [frame, [], {}, visuals]
                frames_seen.append(frame)
            continue
        if kind == "end":
            if tokens[:1] == ["cast"]:
                if current is None:
                    raise ValueError("LEVELINV end cast without an open cast block")
                if len(tokens) != 3:
                    raise ValueError(f"malformed LEVELINV end cast: {' '.join(tokens)}")
                end_frame, total = _u32(tokens[1], "end frame"), _u32(tokens[2], "end total")
                if end_frame != current[0]:
                    raise ValueError("LEVELINV cast begin/end frame mismatch")
                current.append(total)
                if end_frame == play:
                    found.append(current)
                current = None
            continue
        if current is None:
            if kind == "cast":
                stray += 1
            continue
        if kind == "cast":
            current[1].append(tokens)
        elif kind == "shader" and current[0] == play:
            if len(tokens) != 2:
                raise ValueError(f"malformed LEVELINV shader: {' '.join(tokens)}")
            shader_id = _u32(tokens[0], "shader id")
            if not shader_id or not tokens[1] or shader_id in current[2]:
                raise ValueError(f"duplicate/invalid shader id {tokens[0]!r}")
            current[2][shader_id] = True
    if current is not None:
        raise ValueError("truncated LEVELINV cast block (no end line)")
    if stray:
        raise ValueError(f"{stray} LEVELINV cast rows outside any cast block")
    if not found:
        avail = sorted(set(frames_seen))
        detail = f"play {play} has no LEVELINV cast block"
        if avail:
            detail += f"; reference holds {avail}"
        raise LookupError(detail)
    if len(found) > 1:
        raise ValueError(f"duplicate LEVELINV cast blocks for play {play}")
    frame, rows, _shaders, visuals, total = found[0]
    if not visuals:
        raise ValueError("LEVELINV begin cast visual count must be nonzero")
    return frame, rows, visuals, total


def _split_lists(rep, rows):
    """Split block rows into the six canonical lists; validate ordinals."""
    lists = []
    for tokens in rows:
        if len(tokens) != 21:
            rep.fail("malformed_cast_row",
                     f"cast row needs 21 fields, got {len(tokens)}", target="cast")
            return None
        view, casc_s, gen_s, ord_s, reason = tokens[0], tokens[1], tokens[2], tokens[3], tokens[4]
        if view not in VIEWS or not casc_s.isdigit() or int(casc_s) not in CASCADES:
            rep.fail("malformed_cast_row", f"bad view/cascade: {' '.join(tokens[:4])}",
                     target="cast")
            return None
        casc = int(casc_s)
        if not lists or lists[-1]["key"] != (view, casc):
            if any(entry["key"] == (view, casc) for entry in lists):
                rep.fail("cast_list_repeated", f"noncontiguous list {view} {casc}",
                         target=f"{view}.sun{casc}")
                return None
            lists.append({"key": (view, casc), "rows": []})
        lists[-1]["rows"].append(tokens)
    if [entry["key"] for entry in lists] != LISTS:
        rep.fail("cast_lists_missing",
                 f"expected ordered lists {[f'{v}{c}' for v, c in LISTS]}, "
                 f"got {[f'{v}{c}' for v, c in [e['key'] for e in lists]]}",
                 target="cast")
        return None
    return lists


def _validate_list(rep, entry):
    """Validate one cast list; return (group, statics) or None."""
    view, casc = entry["key"]
    target = f"{view}.sun{casc}"
    rows = entry["rows"]
    if len(rows) > MAX_DRAWS_PER_CASCADE:
        rep.fail("cast_list_over_cap", f"{len(rows)} rows exceed {MAX_DRAWS_PER_CASCADE}",
                 target=target)
        return None
    generations = set()
    parsed = []
    for index, tokens in enumerate(rows):
        where = f"{target} ordinal {index}"
        try:
            ordinal = _u32(tokens[3], "ordinal")
            generation = _u32(tokens[2], "generation")
            reason = tokens[4]
            _u32(tokens[5], "invPass")
            tail = _parse_tail(tokens[6:])
        except ValueError as error:
            rep.fail("malformed_cast_row", f"{where}: {error}", target=target)
            return None
        if ordinal != index:
            rep.fail("cast_ordinal_gap", f"{where}: row carries ordinal {ordinal}",
                     target=target)
            return None
        if reason not in KNOWN_REASONS:
            rep.fail("unknown_cast_reason", f"{where}: reason {reason!r}", target=target)
            return None
        if not generation:
            rep.fail("zero_generation", f"{where}: generation must be nonzero", target=target)
            return None
        generations.add(generation)
        if reason in STATIC_REASONS and tail["range"] != "ok":
            rep.fail("static_without_range",
                     f"{where}: reason {reason} without ok range", target=target)
            return None
        if reason not in STATIC_REASONS and tail["range"] != "unk":
            rep.fail("fallback_with_range",
                     f"{where}: reason {reason} claims ok range", target=target)
            return None
        if reason == "ok" and tail["type"] != 0:
            rep.fail("static_type_mismatch", f"{where}: ok record with type {tail['type']}",
                     target=target)
            return None
        if reason == "unsupported" and tail["type"] != 2:
            rep.fail("static_type_mismatch",
                     f"{where}: unsupported record with type {tail['type']}", target=target)
            return None
        parsed.append({"ordinal": ordinal, "reason": reason, "tail": tail})
    if len(generations) != 1:
        rep.fail("generation_split", f"list spans generations {sorted(generations)}",
                 target=target)
        return None
    want_accum = ACCUM_SUFFIX[casc]
    tail_reasons = [entry_["reason"] for entry_ in parsed[-want_accum:]] if parsed else []
    if any(reason != "accumulation" for reason in tail_reasons) or \
            any(entry_["reason"] == "accumulation" for entry_ in parsed[:-want_accum] or []):
        rep.fail("accumulation_suffix",
                 f"cascade {casc} needs exactly {want_accum} trailing accumulation rows",
                 target=target)
        return None
    body = parsed[:-want_accum] if want_accum else parsed
    statics = [entry_ for entry_ in body if entry_["reason"] in STATIC_REASONS]
    if not statics:
        rep.fail("empty_static_range", "no ok/unsupported static in list", target=target)
        return None
    counts = {reason: sum(1 for entry_ in parsed if entry_["reason"] == reason)
              for reason in KNOWN_REASONS}
    return ({"view": view, "cascade": casc, "generation": generations.pop(),
             "submitted": len(rows), "static": len(statics),
             "instanced": counts["instanced"], "missing": counts["missing"],
             "accumulation": counts["accumulation"]}, statics)


def _find_issued(rep, dump_dir, play, view, casc):
    """Locate the single issued receipt for one list; None on failure."""
    target = f"{view}.sun{casc}"
    name = f"{view}.sun{casc}.issued"
    candidates = []
    for base in (dump_dir / f"f{play}", dump_dir):
        try:
            entry = os.lstat(base)
        except OSError:
            continue
        if stat.S_ISLNK(entry.st_mode) or not stat.S_ISDIR(entry.st_mode):
            continue
        try:
            names = sorted(os.listdir(base))
        except OSError as error:
            rep.fail("dump_list_error", f"{base}: {error}", target=target)
            return None
        if len(names) > DIR_ENTRY_CAP:
            rep.fail("dump_too_many_entries", f"{base} holds {len(names)} entries",
                     target=target)
            return None
        if name in names:
            candidates.append(base / name)
    if not candidates:
        rep.fail("issued_missing", f"no {name} under f{play}/ or the live root",
                 target=target)
        return None
    if len(candidates) > 1:
        rep.fail("issued_duplicate", f"{name} in both f{play}/ and the live root",
                 target=target)
        return None
    return candidates[0]


def _read_issued(rep, path, target, expect_records):
    """Stat-cap then read one tight issued file; return word list or None."""
    entry, problem = _lstat_regular(path)
    if problem is not None:
        rep.fail("issued_unreadable", f"{path.name}: {problem}", target=target)
        return None
    if entry.st_size > MAX_ISSUED_BYTES:
        rep.fail("issued_oversize",
                 f"{path.name}: {entry.st_size} bytes exceed {MAX_ISSUED_BYTES}",
                 target=target)
        return None
    if entry.st_size % 64:
        rep.fail("issued_truncated",
                 f"{path.name}: {entry.st_size} bytes is not a multiple of 64",
                 target=target)
        return None
    try:
        data = path.read_bytes()
    except OSError as error:
        rep.fail("issued_unreadable", f"{path.name}: {error}", target=target)
        return None
    if len(data) != entry.st_size:
        rep.fail("issued_unreadable",
                 f"{path.name}: read {len(data)} bytes, stat said {entry.st_size}",
                 target=target)
        return None
    records = len(data) // 64
    if records != expect_records:
        rep.fail("issued_count_mismatch",
                 f"{path.name}: {records} receipts, R4 lists {expect_records} statics",
                 target=target)
        return None
    return list(struct.iter_unpack("<16I", data))


def _signed(word):
    return word - 0x100000000 if word > 0x7FFFFFFF else word


def _check_native(rep, group, statics, words, filename):
    """Structural checks plus exact ordered comparison; update group."""
    target = f"{group['view']}.sun{group['cascade']}"
    mismatches = []
    for index, (words16, static) in enumerate(zip(words, statics)):
        (ordinal, visual, material, vb, ib, stride, base_v, vert_n, first_i,
         index_n, lod_bits, alternate, mode, image, alpharef, uv_off) = words16
        tail = static["tail"]
        problems = []
        if mode not in (MODE_OPAQUE, MODE_CUTOUT):
            problems.append(("mode", mode, "1|2"))
        if alternate not in (0, 1):
            problems.append(("alternate", alternate, "0|1"))
        want_stride = ALTERNATE_STRIDE if alternate else NORMAL_STRIDE
        if stride != want_stride:
            problems.append(("stride", stride, want_stride))
        if ordinal > 0xFFFF:
            problems.append(("ordinal", ordinal, "<=65535"))
        if not vert_n or not index_n or index_n % 3:
            problems.append(("counts", (vert_n, index_n), "nonzero, index%3==0"))
        if mode == MODE_OPAQUE:
            if image != UINT32_MAX or alpharef != 0 or uv_off != 0:
                problems.append(("opaque_words", (image, alpharef, uv_off),
                                 (UINT32_MAX, 0, 0)))
        elif mode == MODE_CUTOUT:
            if alternate != 0:
                problems.append(("cutout_alternate", alternate, 0))
            if image >= IMAGE_LIMIT:
                problems.append(("image", image, f"<{IMAGE_LIMIT}"))
            if alpharef != ALPHAREF_CUTOUT_BITS:
                problems.append(("alphaRef", hex(alpharef), hex(ALPHAREF_CUTOUT_BITS)))
            if uv_off not in UV_OFFSETS:
                problems.append(("uvOffset", uv_off, "24|28"))
        want = {"ordinal": static["ordinal"], "visual": tail["level"],
                "material": tail["shader"], "alternate": 1 if tail["set"] == "x" else 0,
                "vb": tail["vb"], "ib": tail["ib"], "baseVertex": tail["baseV"],
                "firstIndex": tail["startI"], "indexCount": tail["count"],
                "lod": -1 if tail["lod"] is None else tail["lod"]}
        got = {"ordinal": ordinal, "visual": visual, "material": material,
               "alternate": alternate, "vb": vb, "ib": ib, "baseVertex": base_v,
               "firstIndex": first_i, "indexCount": index_n, "lod": _signed(lod_bits)}
        if tail["winVerts"] is not None:
            want["vertexCount"] = tail["winVerts"]
            got["vertexCount"] = vert_n
        for field in want:
            if got[field] != want[field]:
                problems.append((field, got[field], want[field]))
        if problems and len(mismatches) < DIAG_CAP:
            mismatches.append({"index": index,
                               "fields": [{"field": f, "observed": o, "expected": e}
                                          for f, o, e in problems[:DIAG_CAP]]})
    group["issued_file"] = filename
    group["issued_records"] = len(words)
    group["mismatches"] = mismatches
    exp_ordinals = [entry["ordinal"] for entry in statics]
    got_ordinals = [words16[0] for words16 in words]
    group["reorder"] = (sorted(got_ordinals) == sorted(exp_ordinals)
                        and got_ordinals != exp_ordinals)
    group["extra_ordinals"] = sorted(set(got_ordinals) - set(exp_ordinals))[:DIAG_CAP]
    group["missing_ordinals"] = sorted(set(exp_ordinals) - set(got_ordinals))[:DIAG_CAP]
    group["match"] = not mismatches
    if mismatches:
        rep.fail("static_range_mismatch",
                 f"at least {len(mismatches)} receipts differ (capped); "
                 f"first: {mismatches[0]}", target=target)
    if group["reorder"]:
        rep.fail("static_reordered", "same ordinal set in a different order", target=target)
    if group["extra_ordinals"]:
        rep.fail("static_membership_extra",
                 f"issued ordinals outside the R4 static range: {group['extra_ordinals']}",
                 target=target)
    if group["missing_ordinals"]:
        rep.fail("static_membership_missing",
                 f"R4 static ordinals absent from receipts: {group['missing_ordinals']}",
                 target=target)
    return group["match"]


def analyze(dump_dir, reference_text, play, device_frame):
    """Validate one play: device-frame R4 block plus six native issued receipts."""
    rep = Report()
    try:
        _frame, rows, _visuals, total = _collect_block(reference_text, device_frame)
    except LookupError as error:
        rep.fail("play_not_found",
                 f"play {play} maps to device frame {device_frame}: {error}",
                 target="cast")
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures, "groups": []}
    except ValueError as error:
        rep.fail("reference_malformed", str(error), target="cast")
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures, "groups": []}
    lists = _split_lists(rep, rows)
    if lists is None:
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures, "groups": []}
    if total != sum(len(entry["rows"]) for entry in lists):
        rep.fail("cast_end_total_mismatch",
                 f"end line says {total}, lists hold "
                 f"{sum(len(entry['rows']) for entry in lists)}", target="cast")
    groups = []
    for entry in lists:
        validated = _validate_list(rep, entry)
        if validated is None:
            continue
        group, statics = validated
        path = _find_issued(rep, dump_dir, play, group["view"], group["cascade"])
        if path is None:
            group.update({"issued_file": None, "issued_records": 0, "match": False,
                          "mismatches": [], "reorder": False,
                          "extra_ordinals": [], "missing_ordinals": []})
            groups.append(group)
            continue
        words = _read_issued(rep, path, f"{group['view']}.sun{group['cascade']}",
                             len(statics))
        if words is None:
            group.update({"issued_file": path.name, "issued_records": 0, "match": False,
                          "mismatches": [], "reorder": False,
                          "extra_ordinals": [], "missing_ordinals": []})
            groups.append(group)
            continue
        _check_native(rep, group, statics, words, path.name)
        groups.append(group)
    totals = {key: sum(group.get(key, 0) for group in groups)
              for key in ("submitted", "static", "instanced", "missing", "accumulation",
                          "issued_records")}
    return {"tool": TOOL, "play": play, "device_frame": device_frame,
            "status": "valid" if rep.ok else "invalid",
            "failures": rep.failures, "groups": groups, "totals": totals}


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Offline checker for one play of N7 M2 static sun-caster "
                    "lists: six R4 LEVELINV cast lists against six native issued receipts.")
    parser.add_argument("--dump", required=True, help="native live directory (f<play>/ child)")
    parser.add_argument("--reference", required=True, help="R4 engine log with LEVELINV cast")
    parser.add_argument("--play", required=True, help="play number, e.g. 250")
    parser.add_argument("--route", required=True,
                        help="R4 route CSV mapping play_frame to dev_frame")
    parser.add_argument("--output", help="write the JSON report here instead of stdout")
    args = parser.parse_args(argv)
    try:
        if not args.play.isdigit():
            raise InputError(f"--play must be a non-negative integer, got {args.play!r}")
        play = int(args.play)
        device_frame = _load_route_mapping(Path(args.route), play)
        dump_dir = Path(args.dump)
        try:
            entry = os.lstat(dump_dir)
        except OSError as error:
            raise InputError(f"--dump unreadable: {error}")
        if stat.S_ISLNK(entry.st_mode) or not stat.S_ISDIR(entry.st_mode):
            raise InputError("--dump is not a directory")
        reference = Path(args.reference)
        ref_entry, problem = _lstat_regular(reference)
        if problem is not None:
            raise InputError(f"--reference {problem}")
        if ref_entry.st_size > LOG_MAX_BYTES:
            raise InputError(f"--reference {ref_entry.st_size} bytes exceed {LOG_MAX_BYTES}")
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    try:
        text = ANSI_RE.sub("", reference.read_text(encoding="utf-8"))
    except (OSError, UnicodeError) as error:
        print(f"error: cannot read --reference: {error}", file=sys.stderr)
        return 1
    report = analyze(dump_dir, text, play, device_frame)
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
          f"{len(report['groups'])} groups)", file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())
