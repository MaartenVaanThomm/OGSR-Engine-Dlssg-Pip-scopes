#!/usr/bin/env python3
"""Strict CPU checker for N7 M3 sun-depth controls at play 250."""

import argparse
import json
import math
import os
import re
import stat
import struct
import sys
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

TOOL = "sun_control"
VIEWS = ("pip", "main")
CASCADES = (0, 1, 2)
EDGES = (2048, 2048, 1024)
LISTS = [(view, cascade) for view in VIEWS for cascade in CASCADES]
CLEAR = 0xFFFFFF
MAX_RECORDS = 65536
MAX_TREE_INSTANCES = 1048576
MAX_MODEL_BONES = 128
MAX_DIR_ENTRIES = 1 << 20
MAX_ISSUED_BYTES = MAX_RECORDS * 16 * 4
MAX_TREES_BYTES = MAX_RECORDS * 18 * 4 + MAX_TREE_INSTANCES * 64
MAX_MODELS_BYTES = MAX_RECORDS * (65 + 12 * MAX_MODEL_BONES) * 4
SUN_NAME = re.compile(r"^(pip|main)\.sun")
EXPECT_NAME = re.compile(
    r"^(static|tree|model|matrix):(pip|main):([0-2]):(0|[1-9][0-9]*)$")


class UsageError(Exception):
    pass


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise UsageError(message)


@dataclass(frozen=True)
class Expect:
    kind: str
    view: str
    cascade: int
    ordinal: int


@dataclass(frozen=True)
class Record:
    kind: str
    ordinal: int
    words: tuple
    raw: bytes


def _failure(code, detail, target=None):
    return {"code": code, "target": target, "detail": detail}


def _reparse(entry):
    return bool(getattr(entry, "st_file_attributes", 0) &
                getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400))


def _real_directory(path, label):
    try:
        entry = os.lstat(path)
    except OSError as error:
        raise UsageError(f"{label} is unreadable: {error}")
    if stat.S_ISLNK(entry.st_mode) or _reparse(entry) or not stat.S_ISDIR(entry.st_mode):
        raise UsageError(f"{label} is not a real directory")
    try:
        resolved = path.resolve(strict=True)
    except OSError as error:
        raise UsageError(f"{label} cannot be resolved: {error}")
    return resolved


def _regular_file(path, maximum):
    try:
        entry = os.lstat(path)
    except OSError as error:
        return None, f"unreadable: {error}"
    if stat.S_ISLNK(entry.st_mode) or _reparse(entry) or not stat.S_ISREG(entry.st_mode):
        return None, "not a regular non-link file"
    if entry.st_size > maximum:
        return None, f"{entry.st_size} bytes exceeds {maximum}"
    return entry, None


def _read_exact(path, maximum):
    entry, problem = _regular_file(path, maximum)
    if problem is not None:
        return None, None, problem
    try:
        data = path.read_bytes()
    except OSError as error:
        return None, None, f"unreadable: {error}"
    if len(data) != entry.st_size:
        return None, None, f"read {len(data)} bytes, stat said {entry.st_size}"
    return data, entry, None


def _parse_expect(raw):
    if raw is None:
        return None
    match = EXPECT_NAME.fullmatch(raw)
    if not match:
        raise UsageError(
            "--expect must be static:pip:0:30, tree:main:1:100, "
            "model:main:0:1000, or matrix:pip:2:0")
    kind, view, cascade, ordinal = match.groups()
    if len(ordinal) > 5:
        raise UsageError("--expect ordinal must be in 0..65535")
    ordinal = int(ordinal)
    if ordinal > 65535:
        raise UsageError("--expect ordinal must be in 0..65535")
    if kind == "matrix" and ordinal != 0:
        raise UsageError("--expect matrix ordinal must be 0")
    return Expect(kind, view, int(cascade), ordinal)


def _parse_issued(path, target, failures):
    data, entry, problem = _read_exact(path, MAX_ISSUED_BYTES)
    if problem:
        failures.append(_failure("issued_unreadable", problem, target))
        return []
    if len(data) % 64:
        failures.append(_failure(
            "issued_truncated", f"{len(data)} bytes is not a multiple of 64", target))
        return []
    records = []
    for words in struct.iter_unpack("<16I", data):
        ordinal = words[0]
        if ordinal > 65535:
            failures.append(_failure("issued_ordinal_range", str(ordinal), target))
        if words[11] not in (0, 1) or words[12] not in (1, 2):
            failures.append(_failure("issued_bad_kind", "invalid alternate or mode", target))
        if words[5] != (12 if words[11] else 32):
            failures.append(_failure("issued_bad_stride", "stride disagrees with alternate", target))
        if not words[7] or not words[9] or words[9] % 3:
            failures.append(_failure(
                "issued_bad_counts", "vertex/index counts are invalid", target))
        raw = struct.pack("<16I", *words)
        records.append(Record("static", ordinal, words, raw))
    return records


def _parse_trees(path, target, failures):
    data, _, problem = _read_exact(path, MAX_TREES_BYTES)
    if problem:
        failures.append(_failure("trees_unreadable", problem, target))
        return []
    records = []
    pos = 0
    instances = 0
    while pos < len(data):
        index = len(records)
        if len(data) - pos < 72:
            failures.append(_failure(
                "trees_truncated", f"batch {index} has a partial header", target))
            return records
        header_raw = data[pos:pos + 72]
        header = struct.unpack("<18I", header_raw)
        pos += 72
        ordinal, num = header[0], header[17]
        if not 1 <= num <= MAX_TREE_INSTANCES - instances:
            failures.append(_failure(
                "trees_count", f"batch {index} has invalid num={num}", target))
            return records
        if header[16] not in (1, 2, 3):
            failures.append(_failure(
                "trees_bad_kind", f"batch {index} has kind={header[16]}", target))
        if not header[7] or not header[9] or header[9] % 3:
            failures.append(_failure(
                "trees_bad_counts", f"batch {index} has invalid vertex/index counts", target))
        if header[5] != 32 or header[11] != 0:
            failures.append(_failure(
                "trees_bad_layout", f"batch {index} has invalid stride/alternate", target))
        payload = num * 64
        if len(data) - pos < payload:
            failures.append(_failure(
                "trees_truncated", f"batch {index} needs {payload} payload bytes", target))
            return records
        rows = data[pos:pos + payload]
        finite = all(
            math.isfinite(value)
            for chunk in struct.iter_unpack("<16f", rows)
            for value in chunk
        )
        if not finite:
            failures.append(_failure(
                "trees_nonfinite", f"batch {index} contains a non-finite float", target))
        pos += payload
        instances += num
        records.append(Record("tree", ordinal, header, header_raw + rows))
        if len(records) > MAX_RECORDS:
            failures.append(_failure(
                "trees_count", f"more than {MAX_RECORDS} batches", target))
            return records
    return records


def _parse_models(path, target, failures):
    data, _, problem = _read_exact(path, MAX_MODELS_BYTES)
    if problem:
        failures.append(_failure("models_unreadable", problem, target))
        return []
    records = []
    pos = 0
    while pos < len(data):
        index = len(records)
        left = len(data) - pos
        if left < 65 * 4:
            failures.append(_failure(
                "models_truncated", f"row {index} has only {left} bytes", target))
            return records
        header = struct.unpack_from("<17I", data, pos)
        ordinal, dtype, bones = header[0], header[1], header[16]
        influences = header[10]
        if dtype not in (4, 5):
            failures.append(_failure(
                "models_bad_type", f"row {index} has type={dtype}", target))
        if not header[8] or header[8] % 3 or not 0 < header[9] <= 65536:
            failures.append(_failure(
                "models_bad_counts", f"row {index} has invalid index/vertex counts",
                target))
        if influences > 4 or bones > MAX_MODEL_BONES:
            failures.append(_failure(
                "models_bad_bones", f"row {index} has influences/bones "
                f"{influences}/{bones}", target))
            return records
        if (influences == 0 and bones != 0) or (influences != 0 and bones == 0):
            failures.append(_failure(
                "models_bad_bones", f"row {index} has inconsistent influences/bones",
                target))
        words = 65 + 12 * bones
        need = words * 4
        if left < need:
            failures.append(_failure(
                "models_truncated", f"row {index} needs {need} bytes, has {left}", target))
            return records
        raw = data[pos:pos + need]
        try:
            floats = struct.unpack(f"<{48 + 12 * bones}f", raw[17 * 4:])
        except struct.error as error:
            failures.append(_failure("models_truncated", str(error), target))
            return records
        if not all(math.isfinite(value) for value in floats):
            failures.append(_failure(
                "models_nonfinite", f"row {index} contains a non-finite float", target))
        full_words = struct.unpack(f"<{words}I", raw)
        records.append(Record("model", ordinal, full_words, raw))
        pos += need
        if len(records) > MAX_RECORDS:
            failures.append(_failure(
                "models_count", f"more than {MAX_RECORDS} rows", target))
            return records
    return records


def _parse_raw(path, edge, target, failures):
    size = edge * edge * 4
    data, _, problem = _read_exact(path, size)
    if problem:
        failures.append(_failure("raw_unreadable", problem, target))
        return None
    if len(data) != size:
        failures.append(_failure(
            "raw_length", f"{len(data)} bytes, want {size}", target))
        return None
    view = memoryview(data).cast("I")
    for word in view:
        if word & 0xFF000000:
            failures.append(_failure("raw_stencil", "nonzero high byte", target))
            return None
    return data, view


def _inventory(base, failures, side):
    frame = base / "f250"
    try:
        _real_directory(frame, f"--{side}/f250")
    except UsageError as error:
        failures.append(_failure("frame_invalid", str(error), side))
        return None
    try:
        names = os.listdir(frame)
    except OSError as error:
        failures.append(_failure("frame_list", str(error), side))
        return None
    if len(names) > MAX_DIR_ENTRIES:
        failures.append(_failure("frame_too_many_entries", str(len(names)), side))
        return None
    sun_names = {name for name in names if SUN_NAME.match(name)}
    want = {
        f"{view}.sun{cascade}.{suffix}"
        for view, cascade in LISTS
        for suffix in ("raw", "issued", "trees", "models")
    }
    if sun_names != want:
        missing = sorted(want - sun_names)
        foreign = sorted(sun_names - want)
        failures.append(_failure(
            "sun_file_set", f"missing={missing}, foreign={foreign}", side))
    result = {}
    identities = {}
    for view, cascade in LISTS:
        target = f"{view}.sun{cascade}"
        entry = {"records": {}, "raw": None}
        for suffix, parser in (
                ("issued", _parse_issued), ("trees", _parse_trees),
                ("models", _parse_models)):
            path = frame / f"{target}.{suffix}"
            records = parser(path, f"{side}/{target}", failures)
            entry["records"][suffix] = records
            stat_identity = None
            try:
                stat_entry = os.lstat(path)
                identity = (stat_entry.st_dev, stat_entry.st_ino)
                stat_identity = identity
                previous = identities.get(identity)
                if previous is not None:
                    failures.append(_failure(
                        "path_alias", f"{path.name} aliases {previous}",
                        f"{side}/{target}"))
                identities[identity] = path.name
            except OSError:
                pass
            if stat_identity is not None:
                entry.setdefault("identities", set()).add(stat_identity)
        raw_path = frame / f"{target}.raw"
        entry["raw"] = _parse_raw(
            raw_path, EDGES[cascade], f"{side}/{target}", failures)
        try:
            stat_entry = os.lstat(raw_path)
            identity = (stat_entry.st_dev, stat_entry.st_ino)
            entry.setdefault("identities", set()).add(identity)
            previous = identities.get(identity)
            if previous is not None:
                failures.append(_failure(
                    "path_alias", f"{raw_path.name} aliases {previous}",
                    f"{side}/{target}"))
            identities[identity] = raw_path.name
        except OSError:
            pass
        _validate_record_order(entry["records"], target, side, failures)
        result[(view, cascade)] = entry
    _validate_all_ordinals(result, side, failures)
    return result


def _validate_record_order(files, target, side, failures):
    merged = []
    for suffix, records in files.items():
        ordinals = [record.ordinal for record in records]
        if any(left >= right for left, right in zip(ordinals, ordinals[1:])):
            failures.append(_failure(
                "receipt_order", f"{suffix} ordinals are duplicate or out of order",
                f"{side}/{target}"))
        for record in records:
            merged.append((record.ordinal, record.kind))
    ordinals = [ordinal for ordinal, _ in sorted(merged)]
    if len(ordinals) > MAX_RECORDS:
        failures.append(_failure(
            "receipt_map_too_many",
            f"{len(ordinals)} combined draws exceed {MAX_RECORDS}",
            f"{side}/{target}"))
    if len(ordinals) != len(set(ordinals)):
        counts = Counter(ordinals)
        failures.append(_failure(
            "receipt_duplicate", f"duplicate merged ordinal(s): "
            f"{sorted(x for x, count in counts.items() if count > 1)}",
            f"{side}/{target}"))


def _validate_all_ordinals(inventory, side, failures):
    for (view, cascade), entry in inventory.items():
        ordinals = sorted(
            record.ordinal
            for records in entry["records"].values()
            for record in records)
        target = f"{side}/{view}.sun{cascade}"
        if side == "baseline" and not ordinals:
            failures.append(_failure(
                "baseline_empty_receipts", "no caster receipt", target))
        if side == "baseline" and ordinals and (
                ordinals[0] != 0 or ordinals[-1] + 1 != len(ordinals)):
            failures.append(_failure(
                "receipt_non_dense", f"ordinals {ordinals[0]}..{ordinals[-1]} "
                f"with {len(ordinals)} records", target))


def _record_map(entry):
    return {
        record.ordinal: record
        for records in entry["records"].values()
        for record in records
    }


def _raw_metrics(base, candidate, edge):
    if base is None or candidate is None:
        return {
            "changed": 0, "nearer": 0, "farther": 0, "shift_interior": 0,
            "changed_clear": 0,
        }
    base_data, base_words = base
    candidate_data, candidate_words = candidate
    del base_data, candidate_data
    changed = nearer = farther = interior_matches = 0
    changed_clear = 0
    for y in range(edge):
        row = y * edge
        for x in range(edge):
            index = row + x
            left = base_words[index]
            right = candidate_words[index]
            if left == right:
                continue
            changed += 1
            if right < left:
                nearer += 1
            elif left < right:
                farther += 1
            if right == CLEAR:
                changed_clear += 1
            if 16 <= x < edge - 1 and 0 < y < edge - 1:
                source = base_words[index - 16]
                if source != CLEAR and right == source:
                    interior_matches += 1
    return {
        "changed": changed, "nearer": nearer, "farther": farther,
        "shift_interior": interior_matches, "changed_clear": changed_clear,
    }


def _compare_receipts(baseline, candidate, expected, failures, map_name):
    baseline_records = _record_map(baseline)
    candidate_records = _record_map(candidate)
    target = None
    if expected and expected.kind != "matrix":
        if (expected.view, expected.cascade) == (
                map_name.split(".")[0], int(map_name.split("sun")[1])):
            target = expected.ordinal
    if target is not None:
        record = baseline_records.get(target)
        if record is None:
            failures.append(_failure(
                "expect_missing_record", f"ordinal {target} is not in baseline", map_name))
        elif record.kind != expected.kind:
            failures.append(_failure(
                "expect_wrong_kind", f"ordinal {target} is {record.kind}, "
                f"expected {expected.kind}", map_name))
        if target not in candidate_records:
            removed = dict(baseline_records)
            removed.pop(target, None)
            if candidate_records.keys() != removed.keys():
                failures.append(_failure(
                    "omission_record_set", "candidate is not the exact one-record omission",
                    map_name))
            for ordinal, source in removed.items():
                observed = candidate_records.get(ordinal)
                if observed is None or observed.raw != source.raw:
                    failures.append(_failure(
                        "omission_survivor_changed", f"ordinal {ordinal} changed", map_name))
        else:
            failures.append(_failure(
                "omission_not_applied", f"ordinal {target} still present", map_name))
        if record is not None and record.kind == expected.kind:
            _validate_expected_record(record, expected, failures, map_name)
        return
    expected_target = (
        expected is not None
        and expected.kind == "matrix"
        and (expected.view, expected.cascade) == (
            map_name.split(".")[0], int(map_name.rsplit("sun", 1)[1]))
    )
    if expected_target:
        if not any(record.kind == "static" for record in baseline_records.values()):
            failures.append(_failure(
                "matrix_static_slice_empty",
                "baseline must contain at least one static receipt", map_name))
    if baseline_records.keys() != candidate_records.keys():
        failures.append(_failure(
            "receipt_membership", f"baseline={sorted(baseline_records)}, "
            f"candidate={sorted(candidate_records)}", map_name))
    for ordinal in sorted(set(baseline_records) & set(candidate_records)):
        if baseline_records[ordinal].raw != candidate_records[ordinal].raw:
            failures.append(_failure(
                "receipt_changed", f"ordinal {ordinal} bytes changed", map_name))


def _validate_expected_record(record, expected, failures, target):
    if expected.kind == "static":
        if not (record.words[11] == 1 and record.words[12] == 1):
            failures.append(_failure(
                "expect_static_not_opaque_alternate",
                "target must be an opaque alternate static", target))
    elif expected.kind == "tree":
        if record.words[16] != 3:
            failures.append(_failure(
                "expect_tree_not_branch", "target must be a Branch tree batch", target))
    elif expected.kind == "model":
        if not (record.words[1] == 5 and record.words[10] > 0
                and record.words[16] > 0):
            failures.append(_failure(
                "expect_model_not_skinned", "target must be a skinned model", target))


def _check_expect_behavior(metrics, expected, map_name, baseline, candidate,
                           failures):
    changed = metrics["changed"]
    is_target = (expected.view, expected.cascade) == (
        map_name.split(".")[0], int(map_name.rsplit("sun", 1)[1]))
    if not is_target:
        if changed:
            failures.append(_failure(
                "unexpected_depth_change", f"{changed} pixels changed", map_name))
        return
    if changed == 0:
        failures.append(_failure(
            "expected_depth_unchanged", "target map has no changed pixels", map_name))
        return
    if expected.kind == "matrix":
        if metrics["nearer"] == 0 or metrics["farther"] == 0:
            failures.append(_failure(
                "matrix_missing_direction",
                "target needs both nearer and farther depth codes", map_name))
        if metrics["shift_interior"] == 0:
            failures.append(_failure(
                "matrix_shift_not_found",
                "no changed interior pixel equals nonclear baseline[x-16]", map_name))
    else:
        if metrics["nearer"]:
            failures.append(_failure(
                "omission_nearer", f"{metrics['nearer']} changed pixels became nearer",
                map_name))
        if metrics["farther"] == 0:
            failures.append(_failure(
                "omission_not_deeper", "target has no strictly deeper code",
                map_name))


def analyze(baseline_dir, candidate_dir, expected=None):
    failures = []
    baseline = _inventory(baseline_dir, failures, "baseline")
    candidate = _inventory(candidate_dir, failures, "candidate")
    maps = []
    if baseline is None or candidate is None:
        return {"tool": TOOL, "status": "failed", "expect": _expect_string(expected),
                "failures": failures, "changed": 0, "maps": maps}
    for view, cascade in LISTS:
        key = (view, cascade)
        target = f"{view}.sun{cascade}"
        base = baseline[key]
        cand = candidate[key]
        if base["raw"] is not None:
            base_nonclear = sum(word != CLEAR for word in base["raw"][1])
            if base_nonclear == 0:
                failures.append(_failure(
                    "baseline_all_clear", "baseline has no nonclear depth pixel", target))
        else:
            base_nonclear = 0
        metrics = _raw_metrics(base["raw"], cand["raw"], EDGES[cascade])
        _compare_receipts(base, cand, expected, failures, target)
        if expected is None:
            if metrics["changed"]:
                failures.append(_failure(
                    "depth_changed", f"{metrics['changed']} pixels changed", target))
        else:
            _check_expect_behavior(
                metrics, expected, target, base["raw"], cand["raw"], failures)
        map_report = {
            "view": view, "cascade": cascade, "changed": metrics["changed"],
            "nearer": metrics["nearer"], "farther": metrics["farther"],
            "shift_interior": metrics["shift_interior"],
            "changed_clear": metrics["changed_clear"],
            "baseline_nonclear": base_nonclear,
            "candidate_nonclear": (
                sum(word != CLEAR for word in cand["raw"][1])
                if cand["raw"] is not None else 0),
        }
        maps.append(map_report)
    baseline_ids = set().union(*(entry.get("identities", set())
                                 for entry in baseline.values()))
    candidate_ids = set().union(*(entry.get("identities", set())
                                  for entry in candidate.values()))
    if baseline_ids & candidate_ids:
        failures.append(_failure(
            "cross_root_path_alias",
            "baseline and candidate share a file identity", "f250"))
    if expected is not None and not any(
            map_entry["view"] == expected.view and
            map_entry["cascade"] == expected.cascade for map_entry in maps):
        failures.append(_failure("expect_unreachable", "target map does not exist",
                                 expected.view))
    changed = sum(item["changed"] for item in maps)
    status = "failed" if failures else ("detected" if expected else "unchanged")
    return {"tool": TOOL, "status": status, "expect": _expect_string(expected),
            "failures": failures, "changed": changed, "maps": maps}


def _expect_string(expected):
    if expected is None:
        return None
    return f"{expected.kind}:{expected.view}:{expected.cascade}:{expected.ordinal}"


def _write_report(path, report):
    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    try:
        Path(path).write_text(text, encoding="utf-8")
    except OSError as error:
        print(f"error: cannot write {path}: {error}", file=sys.stderr)
        return False
    return True


def _check_output_path(output, roots):
    output = Path(output)
    try:
        output_resolved = output.resolve(strict=False)
    except OSError as error:
        raise UsageError(f"--output cannot be resolved: {error}")
    try:
        if output.exists():
            output_entry = os.lstat(output)
            if stat.S_ISLNK(output_entry.st_mode) or _reparse(output_entry):
                raise UsageError("--output must not be a link")
    except OSError as error:
        raise UsageError(f"--output cannot be inspected: {error}")
    for root in roots:
        frame = root / "f250"
        for name in _expected_names():
            source = frame / name
            try:
                if output_resolved == source.resolve(strict=False):
                    raise UsageError("--output overlaps an input file")
                if output.exists() and source.exists() and os.path.samefile(output, source):
                    raise UsageError("--output aliases an input file")
            except OSError as error:
                raise UsageError(f"--output path check failed: {error}")


def _expected_names():
    return (
        f"{view}.sun{cascade}.{suffix}"
        for view, cascade in LISTS
        for suffix in ("raw", "issued", "trees", "models")
    )


def main(argv=None):
    parser = Parser(description="Validate N7 M3 sun omission or matrix controls.")
    parser.add_argument("--baseline", required=True)
    parser.add_argument("--dump", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--expect")
    try:
        args = parser.parse_args(argv)
        expected = _parse_expect(args.expect)
        baseline = _real_directory(Path(args.baseline), "--baseline")
        candidate = _real_directory(Path(args.dump), "--dump")
        if baseline == candidate or os.path.samefile(baseline, candidate):
            raise UsageError("--baseline and --dump must be distinct directories")
        _check_output_path(args.output, (baseline, candidate))
    except (UsageError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    report = analyze(baseline, candidate, expected)
    if not _write_report(args.output, report):
        return 1
    print(f"status: {report['status']} ({len(report['maps'])} maps, "
          f"{report['changed']} changed pixels, "
          f"{len(report['failures'])} failures)", file=sys.stderr)
    return 0 if report["status"] in ("unchanged", "detected") else 1


if __name__ == "__main__":
    sys.exit(main())
