#!/usr/bin/env python3
"""N7 M2 offline checker for native sun depth maps against pinned R4 references.

Compares the 21 ordered native LEVELSUN shadow planes (frozen full stock
plays 80/250/251/800/1775, pip before main on 250/251, cascades 0/1/2)
against the pinned R4 reference raws in
docs/renderer/evidence/2026-12-14-n7-sun-reference.json.

Native inputs: one xray log carrying LEVELSUN lines plus the native live
directory holding f<play>/<view>.sun<c>.raw depth maps. Reference inputs:
the pins file plus an R4 dump directory holding
f<play>_<view>_<seq02>_sun72_sun<c>.raw files. No inference from live
input: every matrix is checked against the pins, every depth byte against
its pinned SHA.

Author: Muse Spark 1.3 (Meta, T3 Code)

Native grammar (one line per map, brackets are the log prefix)::

    [...] LEVELSUN <dev> <play> <main|pip> <c> <5 uint counts> <16 hex words>

The log may carry other plays; only the 21 frozen maps are selected, and
they must appear exactly once each, in frozen order. Each <dev> is
validated through the static_cast.py route helper (play_frame->dev_frame).

Depth format is D24_UNORM_S8_UINT stored as little-endian u32: the upper
byte must be zero and at least one pixel must differ from clear (0xFFFFFF).

Python 3.11 with NumPy, standard library otherwise.
"""

from __future__ import annotations

import argparse
import fnmatch
import hashlib
import json
import math
import os
import re
import stat
import struct
import sys
from pathlib import Path

import static_cast

TOOL = "sun_depth"
VIEWS = ("pip", "main")
CASCADES = (0, 1, 2)
# Frozen order: 80/main, 250/pip then main, 251/pip then main, 800, 1775.
EXPECTED = (
    [(80, "main", c) for c in CASCADES]
    + [(250, v, c) for v in ("pip", "main") for c in CASCADES]
    + [(251, v, c) for v in ("pip", "main") for c in CASCADES]
    + [(800, "main", c) for c in CASCADES]
    + [(1775, "main", c) for c in CASCADES]
)
CLEAR = 0xFFFFFF
DIMS = {0: 2048, 1: 2048, 2: 1024}
LOG_MAX_BYTES = 64 << 20
ROUTE_MAX_BYTES = 1 << 20
RAW_MAX_BYTES = 1 << 24  # 2048x2048 u32, the largest legal map
DIR_ENTRY_CAP = 1 << 20
SEQ_RE = re.compile(r"^[0-9a-f]{8}$")
SHA_RE = re.compile(r"^[0-9a-f]{64}$")
HEX_RE = re.compile(r"^[0-9A-Fa-f]{8}$")
UINT32_MAX = 0xFFFFFFFF
SUN_MARK_RE = re.compile(r"LEVELSUN\b")
ANSI_RE = re.compile(r"\x1b\[[0-9;]*m")


class InputError(Exception):
    """Bad caller input (CLI arguments, unreadable input files). Exit code 2."""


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


def _load_pins(rep, path):
    """Validate the pins file; return the 21 ordered entries or None."""
    entry, problem = _lstat_regular(path)
    if problem is not None:
        raise InputError(f"--pins {problem}")
    if entry.st_size > ROUTE_MAX_BYTES:
        raise InputError(f"--pins {entry.st_size} bytes exceed {ROUTE_MAX_BYTES}")
    try:
        pins = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, ValueError) as error:
        raise InputError(f"--pins is not valid JSON: {error}")
    if not isinstance(pins, dict) or not isinstance(pins.get("shadowPlanes"), list):
        rep.fail("pins_malformed", "pins file needs a shadowPlanes list",
                 target="pins")
        return None
    planes = pins["shadowPlanes"]
    if len(planes) != len(EXPECTED):
        rep.fail("pins_count",
                 f"shadowPlanes holds {len(planes)} entries, want {len(EXPECTED)}",
                 target="pins")
        return None
    valid = []
    seen = set()
    for index, item in enumerate(planes):
        where = f"pins.shadowPlanes[{index}]"
        if not isinstance(item, dict):
            rep.fail("pins_malformed", f"{where} is not an object", target="pins")
            return None
        play, view, casc = item.get("play"), item.get("view"), item.get("cascade")
        if play not in (80, 250, 251, 800, 1775) or view not in VIEWS \
                or casc not in CASCADES:
            rep.fail("pins_malformed", f"{where} has bad play/view/cascade key",
                     target="pins")
            return None
        key = (play, view, casc)
        if key in seen:
            rep.fail("pins_duplicate", f"{where} repeats map {key}", target="pins")
            return None
        seen.add(key)
        info = item.get("info")
        if not isinstance(info, dict) or not isinstance(info.get("map"), str) \
                or not info["map"].isdigit() \
                or int(info["map"]) != DIMS[casc]:
            rep.fail("pins_malformed",
                     f"{where} info.map must be the numeric string "
                     f"{DIMS[casc]} for cascade {casc}", target="pins")
            return None
        raw_sha = item.get("rawSHA")
        if not isinstance(raw_sha, str) or not SHA_RE.fullmatch(raw_sha):
            rep.fail("pins_malformed", f"{where} rawSHA must be 64 lowercase hex",
                     target="pins")
            return None
        words = item.get("words")
        if not isinstance(words, str):
            rep.fail("pins_malformed", f"{where} words must be a string",
                     target="pins")
            return None
        tokens = words.split()
        if len(tokens) != 16 or any(not SEQ_RE.fullmatch(t) for t in tokens):
            rep.fail("pins_malformed",
                     f"{where} words must be exactly 16 lowercase hex words",
                     target="pins")
            return None
        valid.append({"play": play, "view": view, "cascade": casc,
                      "words": tokens, "rawSHA": raw_sha})
    if [(e["play"], e["view"], e["cascade"]) for e in valid] != list(EXPECTED):
        rep.fail("pins_order",
                 "shadowPlanes are not in frozen order "
                 "(80/main, 250/pip, 250/main, 251/pip, 251/main, 800, 1775)",
                 target="pins")
        return None
    return valid


def _parse_sun_line(tokens):
    """Validate one LEVELSUN payload; return a dict or raise ValueError."""
    if len(tokens) != 25:
        raise ValueError(f"LEVELSUN needs 25 fields, got {len(tokens)}")
    dev = _u32(tokens[0], "dev")
    play = _u32(tokens[1], "play")
    view = tokens[2]
    if view not in VIEWS:
        raise ValueError(f"bad view {view!r}")
    if not tokens[3].isdigit() or int(tokens[3]) not in CASCADES:
        raise ValueError(f"bad cascade {tokens[3]!r}")
    casc = int(tokens[3])
    counts = [_u32(t, "count") for t in tokens[4:9]]
    words = tokens[9:]
    if any(not HEX_RE.fullmatch(t) for t in words):
        raise ValueError("words must be 16 hex words")
    for token in words:
        (value,) = struct.unpack(">f", bytes.fromhex(token))
        if not math.isfinite(value):
            raise ValueError(f"non-finite matrix word {token}")
    return {"dev": dev, "play": play, "view": view, "cascade": casc,
            "counts": counts, "words": [t.lower() for t in words]}


def _collect_sun(rep, text, route_path):
    """Select the 21 frozen maps from the log in order; None on failure."""
    rows = []
    for match in SUN_MARK_RE.finditer(text):
        line_end = text.find("\n", match.end())
        payload = text[match.end():line_end if line_end >= 0 else len(text)]
        tokens = payload.split()
        try:
            rows.append(_parse_sun_line(tokens))
        except ValueError as error:
            rep.fail("sun_malformed", str(error), target="sun")
            return None
    wanted = {80, 250, 251, 800, 1775}
    selected = [row for row in rows if row["play"] in wanted]
    keys = [(r["play"], r["view"], r["cascade"]) for r in selected]
    if keys != list(EXPECTED):
        rep.fail("sun_sequence",
                 f"selected plays hold {len(keys)} maps in order {keys}, "
                 f"want the frozen {len(EXPECTED)}",
                 target="sun")
        return None
    try:
        dev_frames = {p: static_cast._load_route_mapping(route_path, p)
                      for p in wanted}
    except static_cast.InputError as error:
        raise InputError(f"--route {error}")
    for row in selected:
        want = dev_frames[row["play"]]
        if row["dev"] != want:
            rep.fail("sun_dev_mismatch",
                     f"play {row['play']} dev {row['dev']} != route dev {want}",
                     target=f"f{row['play']}/{row['view']}.sun{row['cascade']}")
            return None
    return selected


def _safe_child(base, name):
    """Join one caller-controlled name; fail closed on traversal."""
    if not name or name != Path(name).name or ".." in name:
        return None
    try:
        resolved = (base / name).resolve()
    except OSError:
        return None
    try:
        resolved.relative_to(base.resolve())
    except (OSError, ValueError):
        return None
    return resolved


def _read_depth(rep, path, target, casc):
    """Stat-cap, length-check and read one raw depth map; None on failure."""
    edge = DIMS[casc]
    want = edge * edge * 4
    entry, problem = _lstat_regular(path)
    if problem is not None:
        rep.fail("raw_unreadable", f"{path.name}: {problem}", target=target)
        return None
    if entry.st_size > RAW_MAX_BYTES:
        rep.fail("raw_oversize",
                 f"{path.name}: {entry.st_size} bytes exceed {RAW_MAX_BYTES}",
                 target=target)
        return None
    if entry.st_size != want:
        rep.fail("raw_length",
                 f"{path.name}: {entry.st_size} bytes, want {want} "
                 f"({edge}x{edge} u32)", target=target)
        return None
    try:
        data = path.read_bytes()
    except OSError as error:
        rep.fail("raw_unreadable", f"{path.name}: {error}", target=target)
        return None
    if len(data) != want:
        rep.fail("raw_unreadable",
                 f"{path.name}: read {len(data)} bytes, stat said {entry.st_size}",
                 target=target)
        return None
    import numpy as np
    pixels = np.frombuffer(data, dtype="<u4").copy()
    if pixels.shape != (edge * edge,):
        rep.fail("raw_length", f"{path.name}: decoded shape {pixels.shape}",
                 target=target)
        return None
    if ((pixels >> 24) != 0).any():
        rep.fail("stencil_nonzero", f"{path.name}: upper byte is not all zero",
                 target=target)
        return None
    return pixels


def _find_reference(rep, ref_dir, pins_entry):
    """Locate the single pinned R4 raw for one map; None on failure."""
    play, view, casc = (pins_entry["play"], pins_entry["view"],
                        pins_entry["cascade"])
    target = f"f{play}_{view}_sun{casc}"
    wanted = re.compile(rf"^f{play}_{view}_(\d{{2}})_sun72_sun{casc}\.raw$")
    try:
        names = sorted(os.listdir(ref_dir))
    except OSError as error:
        rep.fail("reference_list_error", f"{ref_dir}: {error}", target=target)
        return None
    if len(names) > DIR_ENTRY_CAP:
        rep.fail("reference_too_many_entries",
                 f"{ref_dir} holds {len(names)} entries", target=target)
        return None
    hits = [n for n in names
            if fnmatch.fnmatchcase(n, f"f{play}_{view}_*_sun72_sun{casc}.raw")
            and wanted.fullmatch(n)]
    if not hits:
        rep.fail("reference_missing",
                 f"no f{play}_{view}_<seq02>_sun72_sun{casc}.raw under {ref_dir}",
                 target=target)
        return None
    if len(hits) > 1:
        rep.fail("reference_duplicate",
                 f"{len(hits)} candidate raws for {target}", target=target)
        return None
    path = _safe_child(ref_dir, hits[0])
    if path is None:
        rep.fail("reference_unsafe_path", f"unsafe name {hits[0]!r}",
                 target=target)
        return None
    return path


def _list_native_set(rep, dump_dir, play, views):
    """Require exactly the expected .sun*.raw set under f<play>/; None on fail."""
    fdir = dump_dir / f"f{play}"
    target = f"f{play}"
    try:
        fentry = os.lstat(fdir)
    except OSError as error:
        rep.fail("native_dir_missing", f"{fdir}: {error}", target=target)
        return None
    if stat.S_ISLNK(fentry.st_mode) or not stat.S_ISDIR(fentry.st_mode):
        rep.fail("native_dir_missing", f"{fdir} is not a directory",
                 target=target)
        return None
    try:
        names = sorted(os.listdir(fdir))
    except OSError as error:
        rep.fail("native_list_error", f"{fdir}: {error}", target=target)
        return None
    if len(names) > DIR_ENTRY_CAP:
        rep.fail("native_too_many_entries",
                 f"{fdir} holds {len(names)} entries", target=target)
        return None
    actual = {n for n in names if fnmatch.fnmatchcase(n, "*.sun*.raw")}
    want = {f"{v}.sun{c}.raw" for v in views for c in CASCADES}
    if actual != want:
        rep.fail("native_set_mismatch",
                 f"f{play}/ holds sun raws {sorted(actual)}, want {sorted(want)}",
                 target=target)
        return None
    return fdir


def analyze(dump_dir, log_text, route_path, ref_dir, pins_path):
    """Compare the 21 frozen maps; structurally valid work reports compared."""
    import numpy as np
    rep = Report()
    pins = _load_pins(rep, pins_path)
    if pins is None:
        return {"tool": TOOL, "status": "invalid", "failures": rep.failures,
                "maps": [], "sums": {}, "depth_equal": False}
    try:
        selected = _collect_sun(rep, log_text, route_path)
    except InputError as error:
        raise error
    if selected is None:
        return {"tool": TOOL, "status": "invalid", "failures": rep.failures,
                "maps": [], "sums": {}, "depth_equal": False}
    by_key = {(e["play"], e["view"], e["cascade"]): e for e in pins}
    views_by_play = {80: ("main",), 250: ("pip", "main"), 251: ("pip", "main"),
                     800: ("main",), 1775: ("main",)}
    fdirs = {}
    for play, views in views_by_play.items():
        fdir = _list_native_set(rep, dump_dir, play, views)
        if fdir is None:
            continue
        fdirs[play] = fdir
    maps = []
    for row in selected:
        key = (row["play"], row["view"], row["cascade"])
        target = f"f{row['play']}/{row['view']}.sun{row['cascade']}"
        pinned = by_key[key]
        if row["words"] != pinned["words"]:
            first = next(i for i, (a, b) in
                         enumerate(zip(row["words"], pinned["words"])) if a != b)
            rep.fail("matrix_mismatch",
                     f"{target}: word {first} native {row['words'][first]} != "
                     f"pins {pinned['words'][first]}", target=target)
            continue
        ref_path = _find_reference(rep, ref_dir, pinned)
        ref_pixels = _read_depth(rep, ref_path, target, row["cascade"]) \
            if ref_path is not None else None
        if ref_pixels is not None:
            observed = hashlib.sha256(ref_pixels.tobytes()).hexdigest()
            if observed != pinned["rawSHA"]:
                rep.fail("reference_sha",
                         f"{ref_path.name}: SHA {observed} != pins "
                         f"{pinned['rawSHA']}", target=target)
                ref_pixels = None
        nat_pixels = None
        if row["play"] in fdirs:
            native_path = _safe_child(
                fdirs[row["play"]], f"{row['view']}.sun{row['cascade']}.raw")
            if native_path is None:  # cannot happen after the set check
                rep.fail("native_unsafe_path", f"unsafe name for {target}",
                         target=target)
            else:
                nat_pixels = _read_depth(rep, native_path, target,
                                         row["cascade"])
        if ref_pixels is None or nat_pixels is None:
            continue
        if not (nat_pixels != CLEAR).any():
            rep.fail("native_all_clear", f"{target}: no depth pixel set",
                     target=target)
            continue
        native = nat_pixels.astype(np.int64)
        ref = ref_pixels.astype(np.int64)
        native_set = native != CLEAR
        ref_set = ref != CLEAR
        shared = native_set & ref_set
        diff = np.zeros_like(native)
        diff[shared] = native[shared] - ref[shared]
        entry_map = {
            "play": row["play"], "view": row["view"], "cascade": row["cascade"],
            "dev": row["dev"], "counts": row["counts"],
            "nativeSHA": hashlib.sha256(nat_pixels.tobytes()).hexdigest(),
            "referenceFile": ref_path.name,
            "nativeOnly": int((native_set & ~ref_set).sum()),
            "refOnly": int((ref_set & ~native_set).sum()),
            "both": int(shared.sum()),
            "exactDepth": int((diff[shared] == 0).sum()),
            "within4": int((np.abs(diff[shared]) <= 4).sum()),
            "nearer": int((diff[shared] < 0).sum()),
            "farther": int((diff[shared] > 0).sum()),
            "maxSharedDelta": int(np.abs(diff[shared]).max())
            if shared.any() else 0,
        }
        maps.append(entry_map)
    if rep.failures:
        return {"tool": TOOL, "status": "invalid", "failures": rep.failures,
                "maps": maps, "sums": {}, "depth_equal": False}
    if len(maps) != len(EXPECTED):
        rep.fail("maps_incomplete",
                 f"compared {len(maps)} maps, want {len(EXPECTED)}",
                 target="sun")
        return {"tool": TOOL, "status": "invalid", "failures": rep.failures,
                "maps": maps, "sums": {}, "depth_equal": False}
    sums = {k: sum(m[k] for m in maps)
            for k in ("nativeOnly", "refOnly", "both", "exactDepth", "within4",
                      "nearer", "farther")}
    sums["maxSharedDelta"] = max(m["maxSharedDelta"] for m in maps)
    depth_equal = (sums["nativeOnly"] == 0 and sums["refOnly"] == 0
                   and sums["exactDepth"] == sums["both"])
    return {"tool": TOOL, "status": "compared", "failures": [],
            "maps": maps, "sums": sums, "depth_equal": depth_equal}


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Offline N7 M2 sun-depth checker: 21 native LEVELSUN maps "
                    "against pinned R4 reference raws.")
    parser.add_argument("--dump", required=True,
                        help="native live directory (f<play>/ children)")
    parser.add_argument("--log", required=True, help="native xray log")
    parser.add_argument("--route", required=True,
                        help="R4 route CSV mapping play_frame to dev_frame")
    parser.add_argument("--reference", required=True,
                        help="R4 dump directory with sun72 raws")
    parser.add_argument("--pins", required=True, help="pinned reference JSON")
    parser.add_argument("--output", help="write the JSON report here")
    args = parser.parse_args(argv)
    try:
        dump_dir = Path(args.dump)
        try:
            dentry = os.lstat(dump_dir)
        except OSError as error:
            raise InputError(f"--dump unreadable: {error}")
        if stat.S_ISLNK(dentry.st_mode) or not stat.S_ISDIR(dentry.st_mode):
            raise InputError("--dump is not a directory")
        ref_dir = Path(args.reference)
        try:
            rentry = os.lstat(ref_dir)
        except OSError as error:
            raise InputError(f"--reference unreadable: {error}")
        if stat.S_ISLNK(rentry.st_mode) or not stat.S_ISDIR(rentry.st_mode):
            raise InputError("--reference is not a directory")
        route_path = Path(args.route)
        rentry2, problem = _lstat_regular(route_path)
        if problem is not None:
            raise InputError(f"--route {problem}")
        if rentry2.st_size > ROUTE_MAX_BYTES:
            raise InputError(f"--route {rentry2.st_size} bytes exceed "
                             f"{ROUTE_MAX_BYTES}")
        log_path = Path(args.log)
        lentry, problem = _lstat_regular(log_path)
        if problem is not None:
            raise InputError(f"--log {problem}")
        if lentry.st_size > LOG_MAX_BYTES:
            raise InputError(f"--log {lentry.st_size} bytes exceed {LOG_MAX_BYTES}")
        pins_path = Path(args.pins)
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    try:
        log_text = ANSI_RE.sub("", log_path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError) as error:
        print(f"error: cannot read --log: {error}", file=sys.stderr)
        return 1
    try:
        report = analyze(dump_dir, log_text, route_path, ref_dir, pins_path)
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    text_out = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if args.output:
        try:
            Path(args.output).write_text(text_out, encoding="utf-8")
        except OSError as error:
            print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
            return 1
    else:
        sys.stdout.write(text_out)
    print(f"status: {report['status']} ({len(report['maps'])} maps, "
          f"{len(report['failures'])} failures)", file=sys.stderr)
    return 0 if report["status"] == "compared" else 1


if __name__ == "__main__":
    sys.exit(main())
