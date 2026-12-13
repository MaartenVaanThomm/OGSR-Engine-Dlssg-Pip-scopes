#!/usr/bin/env python3
"""Bind R4 LEVELINV selections to independently parsed private level sources.

Python 3.11 standard library only. CPU only. No D3D/DXGI/Vulkan dependency.
Implementation: mai-code-2 (model ID: mai-code-2).
"""

import argparse
import hashlib
import json
from pathlib import Path
import sys

import level_catalog

_RESEARCH_TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(_RESEARCH_TOOLS / "level_inventory"))
import level_inventory


PORTABLE_TYPES = (
    "unk", "f1", "f2", "f3", "f4", "c4u8", "u4", "s2", "s4",
    "u4n", "s2n", "s4n", "us2n", "us4n", "udec3", "dec3n", "h2", "h4",
)
PORTABLE_USAGES = (
    "unk", "pos", "bw", "bi", "nrm", "psz", "tex", "tan", "bin",
    "tess", "post", "col", "fog", "dep", "smp",
)
TYPE_SIZES = (
    4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8,
)


class SelectionError(Exception):
    pass


def sha256_file(path: Path):
    digest = hashlib.sha256()
    size = 0
    with path.open("rb") as stream:
        while True:
            block = stream.read(1024 * 1024)
            if not block:
                break
            size += len(block)
            digest.update(block)
    return {"bytes": size, "sha256": digest.hexdigest()}


def stable_hash(values):
    return hashlib.sha256(
        json.dumps(values, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    ).hexdigest()


def source_shaders(level_dir: Path):
    level = level_catalog.chunk_map(
        (level_dir / "level").read_bytes(), "level"
    )
    payload = level[level_catalog.FS_L_SHADERS]
    count = int.from_bytes(payload[:4], "little")
    raw = payload[4:]
    names = raw.split(b"\0")
    if count == 0:
        if raw:
            raise SelectionError("level empty shader table has trailing data")
        return []
    if not raw.endswith(b"\0") or len(names) != count + 1:
        raise SelectionError("level shader table cannot be decoded")
    try:
        return [name.decode("utf-8") for name in names[:-1]]
    except UnicodeDecodeError as exc:
        raise SelectionError("level shader table is not UTF-8") from exc


def source_layout(buffer):
    result = []
    for stream, raw_type, raw_usage, usage_index, _method, offset in buffer["elems"]:
        portable_type = raw_type + 1
        portable_usage = raw_usage + 1
        result.append((
            stream,
            offset,
            PORTABLE_TYPES[portable_type],
            PORTABLE_USAGES[portable_usage],
            usage_index,
            TYPE_SIZES[raw_type],
        ))
    return result


def validate_buffer_records(rows, catalog):
    expected = {
        "n": (catalog["n_vbs"], catalog["n_ibs"]),
        "x": (catalog["x_vbs"], catalog["x_ibs"]),
    }
    counts = {}
    vbs = {"n": {}, "x": {}}
    ibs = {"n": {}, "x": {}}
    for line_no, tokens in rows:
        if tokens[:2] == ["LEVELINV", "buffers"]:
            gset = tokens[2]
            if gset not in expected or len(tokens) != 5:
                raise SelectionError(f"line {line_no}: malformed source buffer counts")
            counts[gset] = (
                level_inventory.num(tokens[3], line_no),
                level_inventory.num(tokens[4], line_no),
            )
        elif tokens[:2] == ["LEVELINV", "vb"]:
            if len(tokens) != 7 or tokens[2] not in expected:
                raise SelectionError(f"line {line_no}: malformed vertex buffer record")
            gset = tokens[2]
            buffer_id = level_inventory.num(tokens[3], line_no)
            actual_count = level_inventory.num(tokens[4], line_no)
            actual_stride = level_inventory.num(tokens[5], line_no)
            vbs[gset][buffer_id] = (
                actual_count, actual_stride,
                level_inventory.parse_layout(tokens[6], line_no),
            )
        elif tokens[:2] == ["LEVELINV", "ib"]:
            if len(tokens) != 5 or tokens[2] not in expected:
                raise SelectionError(f"line {line_no}: malformed index buffer record")
            gset = tokens[2]
            ibs[gset][level_inventory.num(tokens[3], line_no)] = (
                level_inventory.num(tokens[4], line_no)
            )

    for gset, (expected_vbs, expected_ibs) in expected.items():
        expected_counts = (len(expected_vbs), len(expected_ibs))
        if counts.get(gset) != expected_counts:
            raise SelectionError(
                f"LEVELINV buffers {gset} counts {counts.get(gset)} "
                f"differ from source {expected_counts}"
            )
        if sorted(vbs[gset]) != list(range(len(expected_vbs))):
            raise SelectionError(f"LEVELINV vb ids for set {gset} differ from source")
        if sorted(ibs[gset]) != list(range(len(expected_ibs))):
            raise SelectionError(f"LEVELINV ib ids for set {gset} differ from source")
        for buffer_id, source in enumerate(expected_vbs):
            expected_desc = (
                source["count"], source["stride"], source_layout(source)
            )
            if vbs[gset][buffer_id] != expected_desc:
                raise SelectionError(
                    f"LEVELINV vb {gset} {buffer_id} differs from raw declaration "
                    "(count, stride, type or usage)"
                )
        for buffer_id, source in enumerate(expected_ibs):
            if ibs[gset][buffer_id] != source["count"]:
                raise SelectionError(
                    f"LEVELINV ib {gset} {buffer_id} count differs from source"
                )

    return {
        "normal_vb": len(expected["n"][0]),
        "normal_ib": len(expected["n"][1]),
        "alternate_vb": len(expected["x"][0]),
        "alternate_ib": len(expected["x"][1]),
        "buffer_sha256": stable_hash([
            ["n", [
                [source["count"], source["stride"], source_layout(source)]
                for source in expected["n"][0]
            ], [source["count"] for source in expected["n"][1]]],
            ["x", [
                [source["count"], source["stride"], source_layout(source)]
                for source in expected["x"][0]
            ], [source["count"] for source in expected["x"][1]]],
        ]),
    }


def validate_shader_records(rows, shaders):
    used = {}
    for line_no, tokens in rows:
        if tokens[:2] != ["LEVELINV", "shader"]:
            continue
        if len(tokens) != 4:
            raise SelectionError(f"line {line_no}: malformed shader record")
        shader_id = level_inventory.num(tokens[2], line_no)
        if shader_id >= len(shaders) or tokens[3] != shaders[shader_id]:
            raise SelectionError(
                f"line {line_no}: LEVELINV shader id/name differs from level table"
            )
        if shader_id in used and used[shader_id] != tokens[3]:
            raise SelectionError(f"line {line_no}: duplicate shader id with new name")
        used[shader_id] = tokens[3]
    return {
        "used_count": len(used),
        "sha256": stable_hash([[shader_id, used[shader_id]]
                               for shader_id in sorted(used)]),
    }


def expected_selection(visual, tail):
    if tail["set"] == "n":
        ref = visual["normal"]
        windows = visual["normal_wins"]
    elif tail["set"] == "x":
        ref = visual["alternate"]
        windows = visual["alt_wins"]
    else:
        raise SelectionError("assigned selection has no geometry set")
    if not ref["valid"]:
        raise SelectionError(
            f"visual {visual['index']}: assigned set {tail['set']} is not valid"
        )
    if tail["lod"] is None:
        if windows:
            raise SelectionError(
                f"visual {visual['index']}: progressive source lacks LOD selection"
            )
        return (
            ref["vbId"], ref["ibId"], ref["vBase"], ref["iBase"],
            ref["iCount"], None, None,
        )
    if not windows or tail["lod"] >= len(windows):
        raise SelectionError(
            f"visual {visual['index']}: LOD {tail['lod']} outside source windows"
        )
    window = windows[tail["lod"]]
    return (
        ref["vbId"], ref["ibId"], ref["vBase"], ref["iBase"] + window[0],
        window[1] * 3, tail["lod"], window,
    )


def validate_selection_rows(rows, catalog):
    visuals = catalog["visuals"]
    assigned = {"draw": [], "cast": []}
    unassigned = {"draw": [], "cast": []}
    for line_no, tokens in rows:
        if tokens[:2] not in (["LEVELINV", "draw"], ["LEVELINV", "cast"]):
            continue
        if tokens[1] == "draw":
            kind, tail_offset = "draw", 7
        else:
            kind, tail_offset = "cast", 8
        tail = level_inventory.parse_tail(tokens[tail_offset:], line_no)
        if tail["range"] == "unk":
            if tail["level"] is not None:
                raise SelectionError(
                    f"line {line_no}: known level id {tail['level']} "
                    f"has no selection for this {kind} control"
                )
            unassigned[kind].append((tokens[5] if kind == "draw" else tokens[6], tail))
            continue
        if tail["range"] != "ok":
            raise SelectionError(f"line {line_no}: assigned selection range is not ok")
        if tail["level"] is None or tail["type"] is None:
            raise SelectionError(f"line {line_no}: assigned selection lacks visual identity")
        if tail["level"] >= len(visuals):
            raise SelectionError(f"line {line_no}: level id outside source visuals")
        visual = visuals[tail["level"]]
        if tail["type"] != visual["type"]:
            raise SelectionError(f"line {line_no}: visual type differs from source")
        expected_shader = visual["shaderId"] or None
        if tail["shader"] != expected_shader:
            raise SelectionError(f"line {line_no}: shader id differs from source visual")
        try:
            (
                vb_id, ib_id, base_v, start_i, count, lod, window
            ) = expected_selection(visual, tail)
        except SelectionError as exc:
            raise SelectionError(f"line {line_no}: {exc}") from exc
        observed = (
            tail["vb"], tail["ib"], tail["baseV"], tail["startI"],
            tail["count"],
        )
        expected = (vb_id, ib_id, base_v, start_i, count)
        if observed != expected:
            raise SelectionError(
                f"line {line_no}: vb/ib/baseV/startI/count differs from source"
            )
        if tail["lod"] != lod:
            raise SelectionError(f"line {line_no}: actual LOD ordinal differs")
        if window is None:
            if any(tail[key] is not None for key in
                   ("lodCount", "winOff", "winVerts", "winTris")):
                raise SelectionError(f"line {line_no}: fixed draw claims window fields")
        elif (
            tail["lodCount"] != len(
                visual["normal_wins"] if tail["set"] == "n" else visual["alt_wins"]
            )
            or (tail["winOff"], tail["winTris"], tail["winVerts"]) != window
        ):
            raise SelectionError(f"line {line_no}: LOD window fields differ from source")
        assigned[kind].append([
            tail["level"], visual["type"], visual["shaderId"], tail["set"],
            vb_id, ib_id, base_v, start_i, count, lod,
            tail["lodCount"], tail["winOff"], tail["winVerts"], tail["winTris"],
        ])

    summary = {}
    for kind in ("draw", "cast"):
        distinct_ids = {entry[0] for entry in assigned[kind]}
        distinct_windows = {
            (entry[0], entry[3], entry[9]) for entry in assigned[kind]
        }
        by_reason = {}
        for reason, _tail in unassigned[kind]:
            by_reason[reason] = by_reason.get(reason, 0) + 1
        summary[kind] = {
            "assigned": len(assigned[kind]),
            "unassigned": len(unassigned[kind]),
            "unassigned_by_reason": dict(sorted(by_reason.items())),
            "distinct_level_ids": len(distinct_ids),
            "distinct_id_set_lod": len(distinct_windows),
            "selection_sha256": stable_hash(assigned[kind]),
        }
    return summary


def dynamic_summary(inventory_report):
    by_reason = dict(sorted(inventory_report["dynamic_fallbacks"].items()))
    return {
        "unassigned": sum(by_reason.values()),
        "unassigned_by_reason": by_reason,
        "per_view": {
            view: len(reasons)
            for view, reasons in sorted(inventory_report["dynamic_views"].items())
        },
        "distinct_level_ids": 0,
        "distinct_id_set_lod": 0,
    }


def build_report(log_path: Path, level_dir: Path, main_only: bool):
    source_paths = {
        "level": level_dir / "level",
        "level.geom": level_dir / "level.geom",
        "level.geomx": level_dir / "level.geomx",
    }
    for path in (log_path, *source_paths.values()):
        if not path.is_file():
            raise SelectionError(f"missing input file {path}")

    catalog = level_catalog.parse_level_sources(level_dir)
    level_catalog.check_ranges(catalog)
    shaders = source_shaders(level_dir)
    if len(shaders) != catalog["shader_count"]:
        raise SelectionError("decoded shader table count differs from catalog")

    lines = log_path.read_text(encoding="utf-8", errors="replace").splitlines()
    inventory_report = level_inventory.analyze(lines, main_only=main_only)
    if inventory_report["visual_count"] != len(catalog["visuals"]):
        raise SelectionError(
            f"LEVELINV visual count {inventory_report['visual_count']} "
            f"differs from source visual count {len(catalog['visuals'])}"
        )
    rows = list(level_inventory.records(lines))
    buffers = validate_buffer_records(rows, catalog)
    shader_summary = validate_shader_records(rows, shaders)
    selections = validate_selection_rows(rows, catalog)

    return {
        "contract": "OGSR-VULKAN-R4-SELECTION-1",
        "mode": "main-only" if main_only else "full",
        "frame": inventory_report["frame"],
        "visual_count": inventory_report["visual_count"],
        "files": {
            "log": sha256_file(log_path),
            **{name: sha256_file(path) for name, path in source_paths.items()},
        },
        "buffers": buffers,
        "shaders": shader_summary,
        "selections": selections,
        "dynamic_draws": dynamic_summary(inventory_report),
        "all_buffers_match_source": True,
        "all_used_shaders_match_source": True,
        "all_assigned_selections_match_source": True,
        "provenance": {
            "level_catalog_source": (
                "ad9dcf4b038e603f5112138c4f887e5117cf928e"
            ),
            "implementation": "mai-code-2 (model ID: mai-code-2)",
        },
    }


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Validate R4 selections and LEVELINV metadata against level files."
    )
    parser.add_argument("--level-dir", required=True, type=Path)
    parser.add_argument("--log", required=True, type=Path)
    parser.add_argument(
        "--main-only", action="store_true",
        help="accept only main view and its three shadow cascades",
    )
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args(argv)
    try:
        inputs = [
            args.log.resolve(),
            (args.level_dir / "level").resolve(),
            (args.level_dir / "level.geom").resolve(),
            (args.level_dir / "level.geomx").resolve(),
        ]
        if args.output.resolve() in inputs:
            raise SelectionError("--output must not overwrite an input file")
        report = build_report(args.log, args.level_dir, args.main_only)
        with args.output.open("x", encoding="utf-8") as output:
            output.write(json.dumps(report, indent=2, sort_keys=True) + "\n")
    except (
        SelectionError, level_catalog.CatalogError, ValueError, OSError
    ) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    unassigned = (
        report["selections"]["draw"]["unassigned"]
        + report["selections"]["cast"]["unassigned"]
        + report["dynamic_draws"]["unassigned"]
    )
    print(
        f"frame={report['frame']} visuals={report['visual_count']} "
        f"draws={report['selections']['draw']['assigned']} "
        f"casts={report['selections']['cast']['assigned']} "
        f"unassigned={unassigned}"
    )
    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
