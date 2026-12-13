#!/usr/bin/env python3
"""Validate two R4 LEVELCAT/VKGRAPH load cycles against private level files.

Python 3.11 standard library only. CPU only. No D3D/DXGI/Vulkan dependency.
Implementation: mai-code-2 (model ID: mai-code-2).
"""

import argparse
import hashlib
import json
import math
import re
import struct
import sys
from collections import Counter
from pathlib import Path

import level_catalog as level_catalog


FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1
HEX16 = re.compile(r"^[0-9a-f]{16}$")
LOG_PREFIX = (
    r"^(?:\[\d{2}\.\d{2}\.\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3}\]\s+"
    r"\[[^\]]+\]\s+)?"
)
GRAPH_LINE_RE = re.compile(
    LOG_PREFIX
    + r"VKGRAPH visuals=(\d+) children=(\d+) sectors=(\d+) portals=(\d+) "
      r"graph=([0-9a-f]{16})$"
)
GRAPH_START_RE = re.compile(LOG_PREFIX + r"VKGRAPH(?:\s|$)")

FS_L_PORTALS = 4
FS_L_SECTORS = 8
FS_L_HEADER = 1
FS_P_PORTALS = 1
FS_P_ROOT = 2
OGF_HEADER = 1
OGF_CHILDREN = 9
OGF_CHILDREN_L = 10
COMPRESS_MARK = 0x80000000
XRCL_PRODUCTION_VERSION = 14
XROGF_FORMAT_VERSION = 4

PORTAL_RECORD_SIZE = 80
PORTAL_VERTEX_WORDS = 6
PORTAL_VERTICES_OFFSET = 4
PORTAL_COUNT_OFFSET = 76

TYPE_NAMES = {
    0: "normal",
    1: "hierarchy",
    2: "progressive",
    3: "skeleton-anim",
    4: "skeleton-geomdef-pm",
    5: "skeleton-geomdef-st",
    6: "lod",
    7: "tree-st",
    8: "particle-effect",
    9: "particle-group",
    10: "skeleton-rigid",
    11: "tree-pm",
    12: "fluid-volume",
}
MATERIAL_SUPPORTED_TYPES = frozenset((0, 1, 2, 6, 7, 11))
DRAW_SUPPORTED_TYPES = frozenset((0, 2, 7, 11))
HIERARCHY_TYPES = frozenset((1, 6))


class ProbeError(Exception):
    pass


class MemoryLog:
    def __init__(self, text: str):
        self.text = text

    def read_text(self, encoding="utf-8", errors="replace"):
        return self.text


def sha256_file(path: Path) -> dict:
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


def iter_chunks(buf: bytes, where: str):
    offset = 0
    result = []
    while offset < len(buf):
        if offset + 8 > len(buf):
            raise ProbeError(f"{where}: truncated chunk header at {offset}")
        chunk_type, size = struct.unpack_from("<II", buf, offset)
        if chunk_type & COMPRESS_MARK:
            raise ProbeError(f"{where}: compressed chunk {chunk_type:#x} is unsupported")
        end = offset + 8 + size
        if end > len(buf):
            raise ProbeError(
                f"{where}: truncated chunk {chunk_type} at {offset} (size {size})"
            )
        result.append((chunk_type, buf[offset + 8:end]))
        offset = end
    return result


def chunk_map(buf: bytes, where: str, contiguous=False):
    result = {}
    ordered = []
    for chunk_type, payload in iter_chunks(buf, where):
        if chunk_type in result:
            raise ProbeError(f"{where}: duplicate chunk {chunk_type}")
        result[chunk_type] = payload
        ordered.append(chunk_type)
    if contiguous and ordered != list(range(len(ordered))):
        raise ProbeError(f"{where}: chunk IDs are not contiguous from 0")
    return result


def ensure_finite(words, where: str):
    if any(not math.isfinite(value) for value in words):
        raise ProbeError(f"{where}: non-finite float")


def parse_visual_graph(raw: bytes, visual_id: int, visual_count: int):
    chunks = chunk_map(raw, f"visual {visual_id}")
    header = chunks.get(OGF_HEADER)
    if header is None or len(header) != 44:
        size = 0 if header is None else len(header)
        raise ProbeError(f"visual {visual_id}: OGF_HEADER must be 44 bytes, got {size}")
    format_version = header[0]
    if format_version != XROGF_FORMAT_VERSION:
        raise ProbeError(
            f"visual {visual_id}: invalid OGF version {format_version}, "
            f"expected {XROGF_FORMAT_VERSION}"
        )
    visual_type = header[1]
    if visual_type not in TYPE_NAMES:
        raise ProbeError(f"visual {visual_id}: unsupported OGF type {visual_type}")
    shader_id = struct.unpack_from("<H", header, 2)[0]
    bounds_bytes = header[4:44]
    bounds_words = struct.unpack("<10f", bounds_bytes)
    ensure_finite(bounds_words, f"visual {visual_id} bounds")
    box_min, box_max = bounds_words[:3], bounds_words[3:6]
    if any(low > high for low, high in zip(box_min, box_max)):
        raise ProbeError(f"visual {visual_id}: inverted bounding box")
    radius = bounds_words[9]
    if radius < 0:
        raise ProbeError(f"visual {visual_id}: negative bounding radius {radius}")

    if OGF_CHILDREN in chunks:
        raise ProbeError(
            f"visual {visual_id}: embedded OGF_CHILDREN cannot provide stable level IDs"
        )
    children = []
    child_payload = chunks.get(OGF_CHILDREN_L)
    if child_payload is not None:
        if len(child_payload) < 4:
            raise ProbeError(f"visual {visual_id}: short OGF_CHILDREN_L")
        child_count = struct.unpack_from("<I", child_payload, 0)[0]
        if len(child_payload) != 4 + child_count * 4:
            raise ProbeError(f"visual {visual_id}: bad OGF_CHILDREN_L length")
        children = list(struct.unpack_from(f"<{child_count}I", child_payload, 4)) \
            if child_count else []
        if len(set(children)) != len(children):
            raise ProbeError(f"visual {visual_id}: duplicate child reference")
        for child in children:
            if child >= visual_count:
                raise ProbeError(
                    f"visual {visual_id}: child reference {child} >= visuals {visual_count}"
                )
    if visual_type in HIERARCHY_TYPES and OGF_CHILDREN_L not in chunks:
        raise ProbeError(f"visual {visual_id}: hierarchy type has no linked children")

    return {
        "id": visual_id,
        "type": visual_type,
        "shader_id": shader_id,
        "bounds_raw": bounds_bytes,
        "children": children,
    }


def parse_portals(payload: bytes, sector_count: int):
    if len(payload) % PORTAL_RECORD_SIZE:
        raise ProbeError(
            f"portals chunk size {len(payload)} is not divisible by "
            f"{PORTAL_RECORD_SIZE}"
        )
    portals = []
    count = len(payload) // PORTAL_RECORD_SIZE
    for portal_id in range(count):
        record = payload[portal_id * PORTAL_RECORD_SIZE:
                         (portal_id + 1) * PORTAL_RECORD_SIZE]
        front, back = struct.unpack_from("<HH", record, 0)
        vertex_count = struct.unpack_from("<I", record, PORTAL_COUNT_OFFSET)[0]
        if front >= sector_count or back >= sector_count:
            raise ProbeError(
                f"portal {portal_id}: sector reference ({front}, {back}) out of range"
            )
        if front == back:
            raise ProbeError(f"portal {portal_id}: front and back sectors are identical")
        if vertex_count < 3 or vertex_count > PORTAL_VERTEX_WORDS:
            raise ProbeError(
                f"portal {portal_id}: active vertex count {vertex_count} is outside 3..6"
            )
        vertices = []
        for vertex_index in range(vertex_count):
            offset = PORTAL_VERTICES_OFFSET + vertex_index * 12
            words = struct.unpack_from("<3f", record, offset)
            ensure_finite(words, f"portal {portal_id} vertex {vertex_index}")
            vertices.append(record[offset:offset + 12])
        portals.append({
            "id": portal_id,
            "front": front,
            "back": back,
            "vertices": vertices,
        })
    return portals


def parse_sectors(payload: bytes, visual_count: int, portal_count: int):
    chunks = chunk_map(payload, "level sectors", contiguous=True)
    sectors = []
    for sector_id in range(len(chunks)):
        sector_chunks = chunk_map(chunks[sector_id], f"sector {sector_id}")
        portal_payload = sector_chunks.get(FS_P_PORTALS)
        root_payload = sector_chunks.get(FS_P_ROOT)
        if portal_payload is None or len(portal_payload) % 2:
            raise ProbeError(f"sector {sector_id}: missing or odd portal list")
        if root_payload is None or len(root_payload) != 4:
            raise ProbeError(f"sector {sector_id}: missing or malformed root")
        portal_ids = list(
            struct.unpack_from(f"<{len(portal_payload) // 2}H", portal_payload, 0)
        ) if portal_payload else []
        root = struct.unpack_from("<I", root_payload, 0)[0]
        if root >= visual_count:
            raise ProbeError(
                f"sector {sector_id}: root {root} >= visuals {visual_count}"
            )
        if len(set(portal_ids)) != len(portal_ids):
            raise ProbeError(f"sector {sector_id}: duplicate portal reference")
        for portal_id in portal_ids:
            if portal_id >= portal_count:
                raise ProbeError(
                    f"sector {sector_id}: portal {portal_id} >= portals {portal_count}"
                )
        sectors.append({"id": sector_id, "root": root, "portal_ids": portal_ids})
    return sectors


def validate_graph_references(visuals, sectors, portals):
    states = [0] * len(visuals)

    for visual_id in range(len(visuals)):
        if states[visual_id] == 2:
            continue
        states[visual_id] = 1
        stack = [(visual_id, iter(visuals[visual_id]["children"]))]
        while stack:
            parent, children = stack[-1]
            try:
                child = next(children)
            except StopIteration:
                states[parent] = 2
                stack.pop()
                continue
            if states[child] == 1:
                raise ProbeError(f"visual hierarchy cycle at visual {child}")
            if states[child] == 0:
                states[child] = 1
                stack.append((child, iter(visuals[child]["children"])))

    reciprocal = [set() for _ in sectors]
    for sector in sectors:
        for portal_id in sector["portal_ids"]:
            reciprocal[sector["id"]].add(portal_id)
    for portal in portals:
        if portal["id"] not in reciprocal[portal["front"]]:
            raise ProbeError(
                f"portal {portal['id']}: missing from front sector "
                f"{portal['front']} portal list"
            )
        if portal["id"] not in reciprocal[portal["back"]]:
            raise ProbeError(
                f"portal {portal['id']}: missing from back sector "
                f"{portal['back']} portal list"
            )
    for sector in sectors:
        for portal_id in sector["portal_ids"]:
            portal = portals[portal_id]
            if sector["id"] not in (portal["front"], portal["back"]):
                raise ProbeError(
                    f"sector {sector['id']}: portal {portal_id} is not incident "
                    f"(endpoints {portal['front']}, {portal['back']})"
                )


def fnv1a64_words(values):
    value = FNV_OFFSET
    for item in values:
        if isinstance(item, bytes):
            raw = item
        else:
            raw = struct.pack("<I", item & 0xFFFFFFFF)
        for byte in raw:
            value = ((value ^ byte) * FNV_PRIME) & MASK64
    return f"{value:016x}"


def graph_digest(graph):
    feed = [len(graph["visuals"])]
    for visual in graph["visuals"]:
        feed.extend((visual["id"], visual["type"], visual["shader_id"]))
        feed.append(visual["bounds_raw"])
        feed.append(len(visual["children"]))
        feed.extend(visual["children"])
    feed.append(len(graph["sectors"]))
    for sector in graph["sectors"]:
        feed.extend((sector["id"], sector["root"], len(sector["portal_ids"])))
        feed.extend(sector["portal_ids"])
    feed.append(len(graph["portals"]))
    for portal in graph["portals"]:
        feed.extend((portal["id"], portal["front"], portal["back"], len(portal["vertices"])))
        feed.extend(portal["vertices"])
    return fnv1a64_words(feed)


def parse_level_graph(level_path: Path):
    level = chunk_map(level_path.read_bytes(), "level")
    required = (FS_L_HEADER, level_catalog.FS_L_SHADERS, level_catalog.FS_L_VISUALS,
                FS_L_PORTALS, FS_L_SECTORS)
    for chunk_type in required:
        if chunk_type not in level:
            raise ProbeError(f"level: missing required graph chunk {chunk_type}")
    header = level[FS_L_HEADER]
    if len(header) != 4:
        raise ProbeError(f"level: hdrLEVEL must be 4 bytes, got {len(header)}")
    version = struct.unpack_from("<H", header, 0)[0]
    if version != XRCL_PRODUCTION_VERSION:
        raise ProbeError(
            f"level: invalid XRLC version {version}, "
            f"expected {XRCL_PRODUCTION_VERSION}"
        )
    visual_chunks = chunk_map(level[level_catalog.FS_L_VISUALS], "level visuals",
                              contiguous=True)
    visuals = [
        parse_visual_graph(visual_chunks[index], index, len(visual_chunks))
        for index in range(len(visual_chunks))
    ]
    portals = parse_portals(level[FS_L_PORTALS], len(
        chunk_map(level[FS_L_SECTORS], "level sectors", contiguous=True)
    ))
    sectors = parse_sectors(level[FS_L_SECTORS], len(visuals), len(portals))
    validate_graph_references(visuals, sectors, portals)
    return {"visuals": visuals, "sectors": sectors, "portals": portals}


def classify_types(visuals, supported_types):
    counts = Counter(
        visual["type"] for visual in visuals if visual["type"] not in supported_types
    )
    return [
        {"type": visual_type, "name": TYPE_NAMES[visual_type], "count": count}
        for visual_type, count in sorted(counts.items())
    ]


def parse_log(log_path: Path):
    recognized = []
    for line_number, line in enumerate(
        log_path.read_text(encoding="utf-8", errors="replace").splitlines(), 1
    ):
        marker = level_catalog.MARKER_LINE_RE.match(line)
        if marker:
            recognized.append((line_number, "marker", (marker.group(1) or "").strip()))
            continue
        graph = GRAPH_LINE_RE.match(line)
        if graph:
            recognized.append((line_number, "graph", (
                int(graph.group(1)), int(graph.group(2)),
                int(graph.group(3)), int(graph.group(4)), graph.group(5)
            )))
        elif GRAPH_START_RE.match(line):
            raise ProbeError(f"malformed VKGRAPH line at line {line_number}")
    if not recognized:
        raise ProbeError("no LEVELCAT or VKGRAPH markers in log")

    cycles = []
    current = None
    for line_number, kind, value in recognized:
        if kind == "marker" and value.split()[:1] == ["begin"]:
            if current is not None:
                cycles.append(current)
            current = {"markers": [], "graphs": [], "line": line_number}
        if current is None:
            raise ProbeError(f"marker before LEVELCAT begin at line {line_number}")
        if kind == "marker":
            current["markers"].append(value)
        else:
            current["graphs"].append(value)
    if current is not None:
        cycles.append(current)
    return cycles


def validate_cycles(log_path: Path, level_dir: Path):
    cycles = parse_log(log_path)
    if len(cycles) != 2:
        raise ProbeError(f"expected exactly 2 LEVELCAT cycles, found {len(cycles)}")
    reports = []
    logged_graphs = []
    for index, cycle in enumerate(cycles):
        marker_text = "".join(f"LEVELCAT {item}\n" for item in cycle["markers"])
        try:
            reports.append(level_catalog.validate(
                MemoryLog(marker_text), level_dir, "r4"
            ))
        except (level_catalog.CatalogError, OSError, ValueError, struct.error) as exc:
            raise ProbeError(f"cycle {index + 1}: {exc}") from exc
        if len(cycle["graphs"]) != 1:
            raise ProbeError(
                f"cycle {index + 1}: expected exactly 1 VKGRAPH line, "
                f"found {len(cycle['graphs'])}"
            )
        logged_graphs.append(cycle["graphs"][0])
    return reports, logged_graphs


def compare_cycle_reports(first, second):
    stable_keys = (
        "mode", "shaders", "visuals", "normal", "alternate", "windows",
        "zero_tri_windows", "materials", "geometry", "buffers"
    )
    for key in stable_keys:
        if first[key] != second[key]:
            raise ProbeError(f"LEVELCAT cycles differ in {key}")


def referenced_index_summary(catalog):
    count = 0
    digest = hashlib.sha256()
    for visual in catalog["visuals"]:
        for set_name, ref, index_buffers in (
            ("normal", visual["normal"], catalog["n_ibs"]),
            ("alternate", visual["alternate"], catalog["x_ibs"]),
        ):
            if not ref["valid"]:
                continue
            start = ref["iBase"]
            end = start + ref["iCount"]
            raw = index_buffers[ref["ibId"]]["raw"][start:end]
            raw_bytes = struct.pack(f"<{len(raw)}H", *raw)
            digest.update(struct.pack("<IIIII", visual["index"],
                                      0 if set_name == "normal" else 1,
                                      ref["ibId"], start, end - start))
            digest.update(raw_bytes)
            count += len(raw)
    return {"count": count, "sha256": digest.hexdigest()}


def build_report(log_path: Path, level_dir: Path):
    paths = {
        "level": level_dir / "level",
        "level.geom": level_dir / "level.geom",
        "level.geomx": level_dir / "level.geomx",
        "level.cform": level_dir / "level.cform",
    }
    for name, path in paths.items():
        if not path.is_file():
            raise ProbeError(f"missing source file {path}")

    cycle_reports, logged_graphs = validate_cycles(log_path, level_dir)
    compare_cycle_reports(*cycle_reports)
    catalog = level_catalog.parse_level_sources(level_dir)
    level_catalog.check_ranges(catalog)
    graph = parse_level_graph(paths["level"])
    digest = graph_digest(graph)
    expected_graph = (
        len(graph["visuals"]),
        sum(len(visual["children"]) for visual in graph["visuals"]),
        len(graph["sectors"]),
        len(graph["portals"]),
        digest,
    )
    for index, logged in enumerate(logged_graphs, 1):
        if logged != expected_graph:
            raise ProbeError(
                f"cycle {index}: VKGRAPH mismatch "
                f"log={logged} parsed={expected_graph}"
            )
    if logged_graphs[0] != logged_graphs[1]:
        raise ProbeError("VKGRAPH cycles differ")

    child_count = sum(len(visual["children"]) for visual in graph["visuals"])
    portal_vertex_count = sum(len(portal["vertices"]) for portal in graph["portals"])
    index_summary = referenced_index_summary(catalog)
    geometry_hash = cycle_reports[0]["geometry"]
    return {
        "contract": "OGSR-VULKAN-LEVEL-PROBE-1",
        "mode": "r4",
        "cycles": 2,
        "files": {name: sha256_file(path) for name, path in paths.items()},
        "cycles_match": True,
        "materials": {
            "shader_count": catalog["shader_count"],
            "fnv1a64": catalog["materials_hash"],
        },
        "geometry": {
            "fnv1a64": geometry_hash,
            "visuals": len(catalog["visuals"]),
            "normal": cycle_reports[0]["normal"],
            "alternate": cycle_reports[0]["alternate"],
            "windows": cycle_reports[0]["windows"],
            "zero_tri_windows": cycle_reports[0]["zero_tri_windows"],
            "buffers": cycle_reports[0]["buffers"],
            "referenced_index_values": index_summary,
        },
        "graph": {
            "fnv1a64": digest,
            "visuals": len(graph["visuals"]),
            "children": child_count,
            "sectors": len(graph["sectors"]),
            "portals": len(graph["portals"]),
            "active_portal_vertices": portal_vertex_count,
            "cycle_digests": [item[4] for item in logged_graphs],
        },
        "coverage": {
            "material_types_unsupported": classify_types(
                graph["visuals"], MATERIAL_SUPPORTED_TYPES
            ),
            "draw_types_unsupported": classify_types(
                graph["visuals"], DRAW_SUPPORTED_TYPES
            ),
            "structural_types": sorted({
                visual["type"] for visual in graph["visuals"]
                if visual["type"] in HIERARCHY_TYPES
            }),
            "all_visual_refs_valid": True,
            "all_index_refs_valid": True,
            "all_sector_portal_refs_valid": True,
            "hierarchy_acyclic": True,
        },
        "provenance": {
            "level_catalog_source": "ad9dcf4b038e603f5112138c4f887e5117cf928e",
            "implementation": "mai-code-2 (model ID: mai-code-2)",
        },
    }


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Validate two sequential R4 LEVELCAT/VKGRAPH load cycles (CPU only)."
    )
    parser.add_argument("--log", required=True, type=Path)
    parser.add_argument("--level-dir", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args(argv)
    try:
        input_paths = (
            args.log.resolve(),
            (args.level_dir / "level").resolve(),
            (args.level_dir / "level.geom").resolve(),
            (args.level_dir / "level.geomx").resolve(),
            (args.level_dir / "level.cform").resolve(),
        )
        if args.output.resolve() in input_paths:
            raise ProbeError("--output must not overwrite an input file")
        report = build_report(args.log, args.level_dir)
        with args.output.open("x", encoding="utf-8") as output:
            output.write(json.dumps(report, indent=2, sort_keys=True) + "\n")
    except (ProbeError, level_catalog.CatalogError, OSError, ValueError, struct.error) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    print(
        f"cycles={report['cycles']} visuals={report['graph']['visuals']} "
        f"children={report['graph']['children']} sectors={report['graph']['sectors']} "
        f"portals={report['graph']['portals']} "
        f"indices={report['geometry']['referenced_index_values']['count']}"
    )
    print(f"graph={report['graph']['fnv1a64']}")
    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
