#!/usr/bin/env python3
"""N7 M2 offline checker for one inventory play of interleaved tree batches.

Compares the exact ordered native <view>.sun<c>.trees batches of a single
play (pip/main x cascades 0/1/2) against the R4 TREEINV tree side records of
the device frame the play maps to, joined to the LEVELINV cast instanced
slots of the same six ordered lists, per the frozen N7 M2 slice.

The R4 block is selected by device frame, not by play number: --route maps
the requested --play through an R4 route CSV (play_frame to dev_frame) and
only that device frame's LEVELINV block and TREEINV records are analysed,
while the native .trees receipts stay under f<play>/. Both numbers are
reported.

Author: Muse Spark 1.3 (Meta, T3 Code)

R4 TREEINV grammar (tree_inventory.h parser contract, name to end of line)::

    TREEINV tree <view> <frame> <ctx> <ord> <kind> <vb> <ib> <vbase> <ibase>
        <shader> <countV> <startI> <pc> <lod> <lodcount> <swoff> <swverts>
        <swtris> <inst> <digest> <name...>

view is main|pip (other views are ignored), frame must equal the routed
device frame, ctx is the backend context id (only 0/1/2 join the six shadow
lists; other contexts are ignored), ord is the per-ctx call order, kind is
st|pm (st iff lod -1), inst is the nonzero batch size, digest is the
FNV-1a32 of the exact ordered 64-byte instance rows (lowercase %08x), and
the trailing name may carry extra non-shadow tail words. ST rows carry zero
window words with startI == ibase; PM rows carry the selected window with
swverts == countV, swtris == pc and startI == ibase + swoff.

Per (view, cascade) the TREEINV (vbase, startI, pc*3) triples must contain
the LEVELINV instanced-slot (baseV, startI, count) triples as their unique
matching window starting at index 0; trailing extra TREEINV records past
the window are allowed. A list with no instanced slots and no TREEINV
records is a legitimate zero-tree group.

Native .trees files: <dump>/f<play>/<view>.sun<c>.trees (or directly under
<dump>), one 18-word little-endian header per batch (ordinal, visual,
shader, vb, ib, stride, baseVertex, vertexCount, firstIndex, indexCount,
lod signed, alternate, mode, image, alphaRef, uvOffset, kind, num) followed
by num exact 64-byte (16-float, all finite) instance rows. stride is 32,
alternate 0, kind Trunk/Still/Branch (1/2/3); Branch carries cutout words
(mode 2, image < 1035, alphaRef 0x3f48c88a, uvOffset 24) while Trunk/Still
carry the opaque sentinel (mode 1, image UINT32_MAX, alphaRef 0, uvOffset
0). The batch count and every batch's ordinal (the real interleaved
LEVELINV ordinal), fields and digest must match the windowed reference
exactly and in order. Caps: 65536 batches and 1048576 instances per file;
bounds are checked before allocating.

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
from pathlib import Path

import static_cast as sc

TOOL = "tree_cast"
TREES_HEADER_WORDS = 18
TREES_HEADER_BYTES = 72
TREES_ROW_BYTES = 64
TREES_ROW_FLOATS = 16
MAX_TREE_INSTANCES = 1048576
TREES_MAX_BYTES = sc.MAX_DRAWS_PER_CASCADE * TREES_HEADER_BYTES + \
    MAX_TREE_INSTANCES * TREES_ROW_BYTES
TREE_MIN_TOKENS = 21
TREE_CTX_MAX = 32
TREE_DIGEST_RE = re.compile(r"[0-9a-f]{8}")
TREE_S32_RE = re.compile(r"-?\d{1,11}")
TREE_MARK_RE = re.compile(r"TREEINV\s+tree\b")
TREE_KIND_SEL = ("st", "pm")
INT32_MIN = -0x80000000
INT32_MAX = 0x7FFFFFFF
KIND_TRUNK = 1
KIND_STILL = 2
KIND_BRANCH = 3


def _s32(token, what):
    if not TREE_S32_RE.fullmatch(token):
        raise ValueError(f"{what} is not an int32: {token!r}")
    value = int(token)
    if not INT32_MIN <= value <= INT32_MAX:
        raise ValueError(f"{what} outside int32: {token!r}")
    return value


def _fnv1a32(data):
    """FNV-1a 32-bit over bytes; lowercase %08x like the R4 emitter."""
    digest = 2166136261
    for byte in data:
        digest = ((digest ^ byte) * 16777619) & 0xFFFFFFFF
    return "%08x" % digest


def _parse_tree_row(tokens):
    """Validate one TREEINV tree payload; return a dict or raise."""
    if len(tokens) < TREE_MIN_TOKENS:
        raise ValueError(f"tree row needs at least {TREE_MIN_TOKENS} fields, "
                         f"got {len(tokens)}")
    view = tokens[0]
    ctx = sc._u32(tokens[2], "ctx")
    if ctx >= TREE_CTX_MAX:
        raise ValueError(f"ctx {ctx} exceeds backend limit {TREE_CTX_MAX}")
    ordinal = sc._u32(tokens[3], "ordinal")
    kind = tokens[4]
    if kind not in TREE_KIND_SEL:
        raise ValueError(f"invalid selection {kind!r}")
    row = {"view": view, "ctx": ctx, "ordinal": ordinal, "kind": kind,
           "vb": sc._u32(tokens[5], "vb"), "ib": sc._u32(tokens[6], "ib"),
           "vbase": sc._u32(tokens[7], "vbase"),
           "ibase": sc._u32(tokens[8], "ibase"),
           "shader": sc._u32(tokens[9], "shader"),
           "countV": sc._u32(tokens[10], "countV"),
           "startI": sc._u32(tokens[11], "startI"),
           "pc": sc._u32(tokens[12], "pc"), "lod": _s32(tokens[13], "lod"),
           "lodCount": sc._u32(tokens[14], "lodCount"),
           "swoff": sc._u32(tokens[15], "swoff"),
           "swverts": sc._u32(tokens[16], "swverts"),
           "swtris": sc._u32(tokens[17], "swtris"),
           "instances": sc._u32(tokens[18], "instances")}
    digest = tokens[19]
    if not TREE_DIGEST_RE.fullmatch(digest):
        raise ValueError(f"digest {digest!r} is not 8 lowercase hex digits")
    row["digest"] = digest
    if not tokens[20:]:
        raise ValueError("tree row has no name tail")
    if not row["countV"] or not row["pc"]:
        raise ValueError("countV and pc must be nonzero")
    if not row["instances"]:
        raise ValueError("instances must be nonzero")
    if (kind == "st") != (row["lod"] == -1):
        raise ValueError(f"selection {kind} disagrees with lod {row['lod']}")
    if kind == "st":
        if row["lodCount"] or row["swoff"] or row["swverts"] or row["swtris"]:
            raise ValueError("ST row carries PM window words")
        if row["startI"] != row["ibase"]:
            raise ValueError("ST startI != ibase")
    else:
        if not row["lodCount"]:
            raise ValueError("PM row has no lodCount")
        if not 0 <= row["lod"] < row["lodCount"]:
            raise ValueError(f"PM lod {row['lod']} outside lodCount "
                             f"{row['lodCount']}")
        if row["swverts"] != row["countV"] or row["swtris"] != row["pc"]:
            raise ValueError("PM window size disagrees with countV/pc")
        if row["startI"] != row["ibase"] + row["swoff"]:
            raise ValueError("PM startI != ibase + swoff")
    return row


def _collect_trees(rep, text, device_frame):
    """Collect shadow TREEINV rows for one device frame; None on failure."""
    per_list = {}
    per_ctx = {}
    for lineno, line in enumerate(text.splitlines(), start=1):
        match = TREE_MARK_RE.search(line)
        if match is None:
            continue
        tokens = line[match.end():].split()
        if len(tokens) < 2 or tokens[0] not in sc.VIEWS:
            continue
        try:
            frame = sc._u32(tokens[1], "frame")
        except ValueError:
            continue
        if frame != device_frame:
            continue
        try:
            row = _parse_tree_row(tokens)
        except ValueError as error:
            rep.fail("malformed_tree_row", f"line {lineno}: {error}",
                     target="trees")
            return None
        key = (row["view"], row["ctx"])
        prior = per_list.get(key)
        if prior is not None and row["ordinal"] <= prior[-1]["ordinal"]:
            rep.fail("tree_reordered",
                     f"line {lineno}: {key[0]} ctx {key[1]} ordinal "
                     f"{row['ordinal']} does not increase", target="trees")
            return None
        per_list.setdefault(key, []).append(row)
        per_ctx.setdefault(row["ctx"], []).append(row["ordinal"])
    for ctx, ordinals in per_ctx.items():
        if sorted(ordinals) != list(range(len(ordinals))):
            rep.fail("tree_ordinal_gap",
                     f"ctx {ctx}: {len(ordinals)} records are not contiguous "
                     f"from 0", target="trees")
            return None
    return {key: rows for key, rows in per_list.items() if key[1] in sc.CASCADES}


def _instanced_slots(rep, entry):
    """Extract (ordinal, baseV, startI, count) of instanced rows; None on error."""
    target = f"{entry['key'][0]}.sun{entry['key'][1]}"
    slots = []
    for index, tokens in enumerate(entry["rows"]):
        if tokens[4] != "instanced":
            continue
        try:
            tail = sc._parse_tail(tokens[6:])
            ordinal = sc._u32(tokens[3], "ordinal")
        except ValueError as error:
            rep.fail("malformed_cast_row",
                     f"{target} ordinal {index}: {error}", target=target)
            return None
        slots.append((ordinal, tail["baseV"], tail["startI"], tail["count"]))
    return slots


def _check_window(rep, group, slots, records):
    """Require the slot triples as the unique window at index 0; bool."""
    target = f"{group['view']}.sun{group['cascade']}"
    poses = [(row["vbase"], row["startI"], row["pc"] * 3) for row in records]
    want = [slot[1:] for slot in slots]
    if not want:
        if poses:
            rep.fail("tree_window_mismatch",
                     f"{len(poses)} tree records but no instanced slots",
                     target=target)
            return False
        return True
    if len(poses) < len(want):
        rep.fail("tree_window_mismatch",
                 f"{len(poses)} tree records hold only {len(want)} slots",
                 target=target)
        return False
    hits = [at for at in range(len(poses) - len(want) + 1)
            if poses[at:at + len(want)] == want]
    if hits != [0]:
        rep.fail("tree_window_mismatch",
                 f"slot window matches at {hits[:sc.DIAG_CAP]}, want exactly [0]",
                 target=target)
        return False
    return True


def _find_trees(rep, dump_dir, play, view, casc, expect_batches):
    """Locate the single .trees receipt; None is a valid zero-tree group."""
    target = f"{view}.sun{casc}"
    name = f"{view}.sun{casc}.trees"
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
            return False, None
        if len(names) > sc.DIR_ENTRY_CAP:
            rep.fail("dump_too_many_entries", f"{base} holds {len(names)} entries",
                     target=target)
            return False, None
        if name in names:
            candidates.append(base / name)
    if not candidates:
        if expect_batches:
            rep.fail("trees_missing",
                     f"no {name} under f{play}/ or the live root", target=target)
            return False, None
        return True, None
    if len(candidates) > 1:
        rep.fail("trees_duplicate", f"{name} in both f{play}/ and the live root",
                 target=target)
        return False, None
    return True, candidates[0]


def _check_header(rep, target, index, header):
    """Structural checks on one batch header; problems list (empty is clean)."""
    stride, alt = header[5], header[11]
    mode, image, alpharef, uv, kind, num = header[12:18]
    nv, ni = header[7], header[9]
    problems = []
    if not nv or not ni or ni % 3:
        problems.append(("counts", (nv, ni), "nonzero, index%3==0"))
    if stride != sc.NORMAL_STRIDE:
        problems.append(("stride", stride, sc.NORMAL_STRIDE))
    if alt != 0:
        problems.append(("alternate", alt, 0))
    if kind not in (KIND_TRUNK, KIND_STILL, KIND_BRANCH):
        problems.append(("kind", kind, "1|2|3"))
    if num < 1:
        problems.append(("num", num, ">=1"))
    if kind == KIND_BRANCH:
        if mode != sc.MODE_CUTOUT:
            problems.append(("mode", mode, sc.MODE_CUTOUT))
        if image >= sc.IMAGE_LIMIT:
            problems.append(("image", image, f"<{sc.IMAGE_LIMIT}"))
        if alpharef != sc.ALPHAREF_CUTOUT_BITS:
            problems.append(("alphaRef", hex(alpharef),
                              hex(sc.ALPHAREF_CUTOUT_BITS)))
        if uv != sc.UV_OFFSETS[0]:
            problems.append(("uvOffset", uv, sc.UV_OFFSETS[0]))
    elif kind in (KIND_TRUNK, KIND_STILL):
        if mode != sc.MODE_OPAQUE:
            problems.append(("mode", mode, sc.MODE_OPAQUE))
        if image != sc.UINT32_MAX or alpharef != 0 or uv != 0:
            problems.append(("opaque_words", (image, alpharef, uv),
                             (sc.UINT32_MAX, 0, 0)))
    return problems


def _read_trees(rep, path, target, expect_batches):
    """Stat-cap then parse one .trees file; None on failure."""
    entry, problem = sc._lstat_regular(path)
    if problem is not None:
        rep.fail("trees_unreadable", f"{path.name}: {problem}", target=target)
        return None
    if entry.st_size > TREES_MAX_BYTES:
        rep.fail("trees_oversize",
                 f"{path.name}: {entry.st_size} bytes exceed {TREES_MAX_BYTES}",
                 target=target)
        return None
    if entry.st_size % 4:
        rep.fail("trees_truncated",
                 f"{path.name}: {entry.st_size} bytes is not a whole word count",
                 target=target)
        return None
    try:
        data = path.read_bytes()
    except OSError as error:
        rep.fail("trees_unreadable", f"{path.name}: {error}", target=target)
        return None
    if len(data) != entry.st_size:
        rep.fail("trees_unreadable",
                 f"{path.name}: read {len(data)} bytes, stat said {entry.st_size}",
                 target=target)
        return None
    batches = []
    pos = 0
    size = len(data)
    total_instances = 0
    while pos < size:
        if size - pos < TREES_HEADER_BYTES:
            rep.fail("trees_truncated",
                     f"{path.name}: batch {len(batches)} has only "
                     f"{size - pos} header bytes", target=target)
            return None
        header = struct.unpack_from("<10Ii7I", data, pos)
        pos += TREES_HEADER_BYTES
        num = header[17]
        problems = _check_header(rep, target, len(batches), header)
        if problems:
            rep.fail("trees_bad_header",
                     f"batch {len(batches)}: {problems[:sc.DIAG_CAP]}",
                     target=target)
            return None
        if len(batches) + 1 > sc.MAX_DRAWS_PER_CASCADE:
            rep.fail("trees_over_cap",
                     f"more than {sc.MAX_DRAWS_PER_CASCADE} batches",
                     target=target)
            return None
        if num < 1 or total_instances + num > MAX_TREE_INSTANCES:
            rep.fail("trees_over_cap",
                     f"batch {len(batches)} takes instances past "
                     f"{MAX_TREE_INSTANCES}", target=target)
            return None
        need = num * TREES_ROW_BYTES
        if size - pos < need:
            rep.fail("trees_truncated",
                     f"{path.name}: batch {len(batches)} needs {need} row bytes, "
                     f"holds {size - pos}", target=target)
            return None
        rows = data[pos:pos + need]
        pos += need
        try:
            finite = all(math.isfinite(word) for chunk in
                         struct.iter_unpack("<16f", rows) for word in chunk)
        except struct.error as error:
            rep.fail("trees_truncated", f"{path.name}: {error}", target=target)
            return None
        if not finite:
            rep.fail("trees_nonfinite", f"batch {len(batches)} has rows",
                     target=target)
            return None
        batches.append((header, rows))
        total_instances += num
    if len(batches) != expect_batches:
        rep.fail("trees_count_mismatch",
                 f"{path.name}: {len(batches)} batches, R4 lists "
                 f"{expect_batches} tree slots", target=target)
        return None
    return batches


def _compare(rep, group, slots, records, batches, filename):
    """Exact ordered comparison of batches against the windowed reference."""
    target = f"{group['view']}.sun{group['cascade']}"
    mismatches = []
    instances = 0
    for index, ((header, rows), slot, row) in enumerate(zip(batches, slots,
                                                            records)):
        ordinal, _visual, shader, vb, ib, _stride, bv, nv, bi, ni, lod, _alt, \
            _mode, _image, _alpharef, _uv, _kind, num = header
        want = {"ordinal": slot[0], "shader": row["shader"], "vb": row["vb"],
                "ib": row["ib"], "baseVertex": row["vbase"],
                "vertexCount": row["countV"], "firstIndex": row["startI"],
                "indexCount": row["pc"] * 3, "lod": row["lod"],
                "instances": row["instances"]}
        got = {"ordinal": ordinal, "shader": shader, "vb": vb, "ib": ib,
               "baseVertex": bv, "vertexCount": nv, "firstIndex": bi,
               "indexCount": ni, "lod": lod, "instances": num}
        problems = [(field, got[field], want[field]) for field in want
                    if got[field] != want[field]]
        digest = _fnv1a32(rows)
        if digest != row["digest"]:
            problems.append(("digest", digest, row["digest"]))
        instances += num
        if problems and len(mismatches) < sc.DIAG_CAP:
            mismatches.append({"index": index,
                               "fields": [{"field": field, "observed": observed,
                                           "expected": expected}
                                          for field, observed, expected
                                          in problems[:sc.DIAG_CAP]]})
    group.update({"trees_file": filename, "tree_batches": len(batches),
                  "tree_instances": instances, "match": not mismatches,
                  "mismatches": mismatches})
    if mismatches:
        rep.fail("tree_batch_mismatch",
                 f"at least {len(mismatches)} batches differ (capped); "
                 f"first: {mismatches[0]}", target=target)
    return group["match"]


def analyze(dump_dir, reference_text, play, device_frame):
    """Validate one play: device-frame R4 block/TREEINV plus six .trees files."""
    rep = sc.Report()
    try:
        _frame, rows, _visuals, total = sc._collect_block(reference_text,
                                                         device_frame)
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
    lists = sc._split_lists(rep, rows)
    if lists is None:
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures, "groups": []}
    if total != sum(len(entry["rows"]) for entry in lists):
        rep.fail("cast_end_total_mismatch",
                 f"end line says {total}, lists hold "
                 f"{sum(len(entry['rows']) for entry in lists)}", target="cast")
    trees = _collect_trees(rep, reference_text, device_frame)
    if trees is None:
        return {"tool": TOOL, "play": play, "device_frame": device_frame,
                "status": "invalid", "failures": rep.failures, "groups": []}
    groups = []
    for entry in lists:
        validated = sc._validate_list(rep, entry)
        if validated is None:
            continue
        group, _statics = validated
        target = f"{group['view']}.sun{group['cascade']}"
        slots = _instanced_slots(rep, entry)
        if slots is None:
            continue
        records = trees.get((group["view"], group["cascade"]), [])
        window_ok = _check_window(rep, group, slots, records)
        group.update({"tree_records": len(records), "trees_file": None,
                      "tree_batches": 0, "tree_instances": 0, "match": False,
                      "mismatches": []})
        if not window_ok:
            groups.append(group)
            continue
        found, path = _find_trees(rep, dump_dir, play, group["view"],
                                  group["cascade"], len(slots))
        if not found:
            groups.append(group)
            continue
        if path is None:
            group["match"] = True
            groups.append(group)
            continue
        batches = _read_trees(rep, path, target, len(slots))
        if batches is None:
            groups.append(group)
            continue
        _compare(rep, group, slots, records, batches, path.name)
        groups.append(group)
    totals = {key: sum(group.get(key, 0) for group in groups)
              for key in ("submitted", "static", "instanced", "missing",
                          "accumulation", "tree_records", "tree_batches",
                          "tree_instances")}
    return {"tool": TOOL, "play": play, "device_frame": device_frame,
            "status": "valid" if rep.ok else "invalid",
            "failures": rep.failures, "groups": groups, "totals": totals}


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Offline checker for one play of N7 M2 interleaved tree "
                    "sun batches: six R4 TREEINV/LEVELINV lists against six "
                    "native .trees receipts.")
    parser.add_argument("--dump", required=True, help="native live directory (f<play>/ child)")
    parser.add_argument("--reference", required=True, help="R4 engine log with LEVELINV/TREEINV")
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
        reference = Path(args.reference)
        ref_entry, problem = sc._lstat_regular(reference)
        if problem is not None:
            raise sc.InputError(f"--reference {problem}")
        if ref_entry.st_size > sc.LOG_MAX_BYTES:
            raise sc.InputError(f"--reference {ref_entry.st_size} bytes exceed "
                                f"{sc.LOG_MAX_BYTES}")
    except sc.InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    try:
        text = sc.ANSI_RE.sub("", reference.read_text(encoding="utf-8"))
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
