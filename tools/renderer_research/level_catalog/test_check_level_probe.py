import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import check_level_probe as probe
import level_catalog as catalog


DECL_END = struct.pack("<HHBBBB", 0xFF, 0, 17, 0, 0, 0)


def chunk(chunk_type, payload):
    return struct.pack("<II", chunk_type, len(payload)) + payload


def declaration():
    return (
        struct.pack("<HHBBBB", 0, 0, 2, 0, 0, 0)
        + struct.pack("<HHBBBB", 0, 12, 4, 0, 3, 0)
        + DECL_END
    )


def geometry_bytes(indices=(0, 1, 2, 1, 2, 3)):
    vertices = bytes(range(4 * 16))
    vb = (
        struct.pack("<I", 1)
        + declaration()
        + struct.pack("<I", 4)
        + vertices
    )
    ib = (
        struct.pack("<I", 1)
        + struct.pack("<I", len(indices))
        + struct.pack(f"<{len(indices)}H", *indices)
    )
    return chunk(catalog.FS_L_VB, vb) + chunk(catalog.FS_L_IB, ib)


def visual_header(visual_type, shader_id, version=4, bounds=None):
    if bounds is None:
        bounds = (-2, -3, -4, 5, 6, 7, 1, 2, 3, 9)
    return (
        bytes((version, visual_type))
        + struct.pack("<H", shader_id)
        + struct.pack("<10f", *bounds)
    )


def geometry_ref():
    return chunk(21, struct.pack("<6I", 0, 0, 4, 0, 0, 6))


def slide_data(windows):
    return (
        struct.pack("<5I", 0, 0, 0, 0, len(windows))
        + b"".join(struct.pack("<IHH", *window) for window in windows)
    )


def visual_chunks(children=(1, 2), leaf_type=2, ogf_version=4, bounds=None):
    hierarchy = (
        chunk(1, visual_header(1, 0, ogf_version, bounds))
        + chunk(10, struct.pack("<I", len(children))
                + (struct.pack(f"<{len(children)}I", *children) if children else b""))
    )
    leaf = chunk(1, visual_header(0, 1)) + geometry_ref()
    progressive = (
        chunk(1, visual_header(leaf_type, 1))
        + geometry_ref()
        + chunk(6, slide_data(((0, 0, 0), (0, 2, 4))))
        + chunk(22, geometry_ref() + chunk(6, slide_data(((0, 1, 4),))))
    )
    if leaf_type in probe.HIERARCHY_TYPES:
        progressive += chunk(10, struct.pack("<I", 0))
    return chunk(0, hierarchy) + chunk(1, leaf) + chunk(2, progressive)


def sectors_bytes(extra_portal=False):
    sector_0 = chunk(1, struct.pack("<H", 0)) + chunk(2, struct.pack("<I", 0))
    sector_1_portals = struct.pack("<H", 0)
    sector_1 = chunk(1, sector_1_portals) + chunk(2, struct.pack("<I", 1))
    result = chunk(0, sector_0) + chunk(1, sector_1)
    if extra_portal:
        sector_2 = chunk(1, struct.pack("<H", 0)) + chunk(2, struct.pack("<I", 1))
        result += chunk(2, sector_2)
    return result


def portals_bytes(vertex_count=3, front=0, back=1):
    record = struct.pack("<HH", front, back)
    record += b"".join(
        struct.pack("<3f", index, index + 1, index + 2) for index in range(6)
    )
    record += struct.pack("<I", vertex_count)
    assert len(record) == 80
    return record


def level_bytes(children=(1, 2), leaf_type=2, vertex_count=3, front=0, back=1,
                level_version=14, ogf_version=4, bounds=None, extra_portal=False):
    header = chunk(1, struct.pack("<HH", level_version, 1))
    shaders = chunk(2, struct.pack("<I", 2) + b"reserved\0\0")
    visuals = chunk(3, visual_chunks(children, leaf_type, ogf_version, bounds))
    portals = chunk(4, portals_bytes(vertex_count, front, back))
    sectors = chunk(8, sectors_bytes(extra_portal))
    return header + shaders + visuals + portals + sectors


def catalog_lines(level_dir):
    parsed = catalog.parse_level_sources(level_dir)
    lines = ["LEVELCAT begin native=0"]
    for set_char, kind, buffers, index_buffer in (
        ("n", "v", parsed["n_vbs"], False),
        ("n", "i", parsed["n_ibs"], True),
        ("x", "v", parsed["x_vbs"], False),
        ("x", "i", parsed["x_ibs"], True),
    ):
        for buffer_id, buffer in enumerate(buffers):
            layout = "-" if index_buffer else buffer["layout"]
            stride = 2 if index_buffer else buffer["stride"]
            lines.append(
                f"LEVELCAT buffer {set_char} {kind} {buffer_id} "
                f"{buffer['count']} {stride} {layout} {buffer['src_hash']} -"
            )
    geometry_hash, normal, alternate, windows, _ = catalog.geometry_digest(parsed)
    lines.append(
        f"LEVELCAT ready shaders={parsed['shader_count']} "
        f"visuals={len(parsed['visuals'])} normal={normal} "
        f"alternate={alternate} windows={windows} "
        f"materials={parsed['materials_hash']} geometry={geometry_hash}"
    )
    lines.append("LEVELCAT unload")
    return lines


def graph_line(level_dir):
    graph = probe.parse_level_graph(level_dir / "level")
    return (
        f"VKGRAPH visuals={len(graph['visuals'])} "
        f"children={sum(len(item['children']) for item in graph['visuals'])} "
        f"sectors={len(graph['sectors'])} portals={len(graph['portals'])} "
        f"graph={probe.graph_digest(graph)}"
    )


def make_sources(root, **kwargs):
    level_dir = root / "levels" / "synthetic"
    level_dir.mkdir(parents=True)
    (level_dir / "level").write_bytes(level_bytes(**kwargs))
    (level_dir / "level.geom").write_bytes(geometry_bytes())
    (level_dir / "level.geomx").write_bytes(geometry_bytes())
    (level_dir / "level.cform").write_bytes(b"synthetic-collision")
    return level_dir


def make_log(root, level_dir, mutate_cycle=None, one_cycle=False, timestamped=False):
    lines = catalog_lines(level_dir)
    graph = graph_line(level_dir)
    cycles = [lines + [graph], lines + [graph]]
    if mutate_cycle is not None:
        cycles[mutate_cycle[0]] = mutate_cycle[1](list(cycles[mutate_cycle[0]]))
    if one_cycle:
        cycles = cycles[:1]
    flat = [line for cycle in cycles for line in cycle]
    if timestamped:
        flat = [
            f"[13.12.26 15:27:14.{index:03d}] [41160] {line}"
            for index, line in enumerate(flat)
        ]
    path = root / "engine.log"
    path.write_text("\n".join(flat) + "\n", encoding="utf-8")
    return path


def run_probe(root, log, level_dir):
    output = root / "probe.json"
    stdout = io.StringIO()
    stderr = io.StringIO()
    with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
        result = probe.main([
            "--log", str(log), "--level-dir", str(level_dir),
            "--output", str(output),
        ])
    return result, stdout.getvalue(), stderr.getvalue(), output


class CheckLevelProbeTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_two_raw_cycles_pass_and_report_aggregate_only(self):
        level_dir = make_sources(self.root)
        result, stdout, stderr, output = run_probe(
            self.root, make_log(self.root, level_dir), level_dir
        )
        self.assertEqual(result, 0, stderr or stdout)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(report["cycles"], 2)
        self.assertEqual(report["graph"]["children"], 2)
        self.assertEqual(report["graph"]["active_portal_vertices"], 3)
        self.assertEqual(report["geometry"]["referenced_index_values"]["count"], 18)
        self.assertEqual(len(report["files"]["level.cform"]["sha256"]), 64)
        serialized = output.read_text(encoding="utf-8")
        self.assertNotIn("shader_names", serialized)
        self.assertNotIn("bounds_raw", serialized)
        self.assertNotIn("visuals\", [", serialized)

    def test_timestamped_cycles_pass(self):
        level_dir = make_sources(self.root)
        result, _, stderr, _ = run_probe(
            self.root,
            make_log(self.root, level_dir, timestamped=True),
            level_dir,
        )
        self.assertEqual(result, 0, stderr)

    def test_single_cycle_fails_closed(self):
        level_dir = make_sources(self.root)
        result, _, stderr, output = run_probe(
            self.root, make_log(self.root, level_dir, one_cycle=True), level_dir
        )
        self.assertEqual(result, 1)
        self.assertIn("exactly 2", stderr)
        self.assertFalse(output.exists())

    def test_cycle_catalog_difference_fails(self):
        level_dir = make_sources(self.root)

        def mutate(lines):
            ready = lines.index(next(item for item in lines if "ready " in item))
            lines[ready] = lines[ready].replace("windows=3", "windows=4")
            return lines

        log = make_log(self.root, level_dir, mutate_cycle=(1, mutate))
        result, _, stderr, _ = run_probe(self.root, log, level_dir)
        self.assertEqual(result, 1)
        self.assertIn("ready windows mismatch", stderr)

    def test_graph_digest_mismatch_fails(self):
        level_dir = make_sources(self.root)

        def mutate(lines):
            graph_index = lines.index(next(item for item in lines if item.startswith("VKGRAPH")))
            lines[graph_index] = lines[graph_index][:-16] + ("0" * 16)
            return lines

        result, _, stderr, _ = run_probe(
            self.root,
            make_log(self.root, level_dir, mutate_cycle=(1, mutate)),
            level_dir,
        )
        self.assertEqual(result, 1)
        self.assertIn("VKGRAPH mismatch", stderr)

    def test_duplicate_graph_line_fails(self):
        level_dir = make_sources(self.root)

        def mutate(lines):
            return lines[:-1] + [lines[-1], lines[-1]]

        result, _, stderr, _ = run_probe(
            self.root,
            make_log(self.root, level_dir, mutate_cycle=(0, mutate)),
            level_dir,
        )
        self.assertEqual(result, 1)
        self.assertIn("exactly 1 VKGRAPH", stderr)

    def test_malformed_graph_line_fails(self):
        level_dir = make_sources(self.root)
        log = make_log(self.root, level_dir)
        log.write_text(
            log.read_text(encoding="utf-8").replace(
                "graph=", "digest=", 1
            ),
            encoding="utf-8",
        )
        result, _, stderr, _ = run_probe(self.root, log, level_dir)
        self.assertEqual(result, 1)
        self.assertIn("malformed VKGRAPH", stderr)

    def test_child_reference_out_of_range_fails(self):
        level_dir = make_sources(self.root, children=(1, 3))
        with self.assertRaises(probe.ProbeError):
            probe.parse_level_graph(level_dir / "level")

    def test_hierarchy_cycle_fails(self):
        level_dir = make_sources(self.root, children=(0, 1))
        with self.assertRaisesRegex(probe.ProbeError, "cycle"):
            probe.parse_level_graph(level_dir / "level")

    def test_deep_hierarchy_uses_iterative_dfs(self):
        count = 2000
        visuals = [
            {"children": [index + 1] if index + 1 < count else []}
            for index in range(count)
        ]
        probe.validate_graph_references(visuals, [], [])

    def test_portal_must_not_be_listed_by_non_endpoint_sector(self):
        level_dir = make_sources(self.root, extra_portal=True)
        with self.assertRaisesRegex(probe.ProbeError, "not incident"):
            probe.parse_level_graph(level_dir / "level")

    def test_portal_sector_reference_fails(self):
        level_dir = make_sources(self.root, front=2)
        with self.assertRaisesRegex(probe.ProbeError, "sector reference"):
            probe.parse_level_graph(level_dir / "level")

    def test_portal_vertex_count_fails(self):
        level_dir = make_sources(self.root, vertex_count=2)
        with self.assertRaisesRegex(probe.ProbeError, "active vertex count"):
            probe.parse_level_graph(level_dir / "level")

    def test_invalid_level_version_fails(self):
        level_dir = make_sources(self.root, level_version=13)
        with self.assertRaisesRegex(probe.ProbeError, "invalid XRLC version"):
            probe.parse_level_graph(level_dir / "level")

    def test_missing_level_version_fails(self):
        level_dir = make_sources(self.root)
        raw = (level_dir / "level").read_bytes()
        first_type, first_size = struct.unpack_from("<II", raw, 0)
        self.assertEqual(first_type, probe.FS_L_HEADER)
        (level_dir / "level").write_bytes(raw[8 + first_size:])
        with self.assertRaisesRegex(probe.ProbeError, "missing required graph chunk"):
            probe.parse_level_graph(level_dir / "level")

    def test_invalid_ogf_version_fails(self):
        level_dir = make_sources(self.root, ogf_version=3)
        with self.assertRaisesRegex(probe.ProbeError, "invalid OGF version"):
            probe.parse_level_graph(level_dir / "level")

    def test_invalid_bounds_fail(self):
        cases = (
            ((1, -3, -4, 0, 6, 7, 1, 2, 3, 9), "inverted bounding box"),
            ((-2, -3, -4, 5, 6, 7, 1, 2, 3, -1), "negative bounding radius"),
            ((float("nan"), -3, -4, 5, 6, 7, 1, 2, 3, 9), "non-finite"),
        )
        for bounds, message in cases:
            with self.subTest(message=message):
                with tempfile.TemporaryDirectory() as child:
                    level_dir = make_sources(Path(child), bounds=bounds)
                    with self.assertRaisesRegex(probe.ProbeError, message):
                        probe.parse_level_graph(level_dir / "level")

    def test_referenced_u16_index_out_of_range_fails(self):
        level_dir = make_sources(self.root)
        (level_dir / "level.geom").write_bytes(
            geometry_bytes(indices=(0, 1, 2, 1, 2, 4))
        )
        parsed = catalog.parse_level_sources(level_dir)
        with self.assertRaisesRegex(catalog.CatalogError, "index >= vCount"):
            catalog.check_ranges(parsed)

    def test_empty_windows_are_preserved_in_totals(self):
        level_dir = make_sources(self.root)
        result, _, stderr, output = run_probe(
            self.root, make_log(self.root, level_dir), level_dir
        )
        self.assertEqual(result, 0, stderr)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(report["geometry"]["windows"], 3)
        self.assertEqual(report["geometry"]["zero_tri_windows"], 1)

    def test_existing_output_is_preserved(self):
        level_dir = make_sources(self.root)
        output = self.root / "probe.json"
        output.write_text("keep me\n", encoding="utf-8")
        stdout = io.StringIO()
        stderr = io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            result = probe.main([
                "--log", str(make_log(self.root, level_dir)),
                "--level-dir", str(level_dir),
                "--output", str(output),
            ])
        self.assertEqual(result, 1)
        self.assertIn("File exists", stderr.getvalue())
        self.assertEqual(output.read_text(encoding="utf-8"), "keep me\n")

    def test_unsupported_types_are_reported_not_concealed(self):
        level_dir = make_sources(self.root, leaf_type=12)
        result, _, stderr, output = run_probe(
            self.root, make_log(self.root, level_dir), level_dir
        )
        self.assertEqual(result, 0, stderr)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(
            report["coverage"]["draw_types_unsupported"],
            [
                {"type": 1, "name": "hierarchy", "count": 1},
                {"type": 12, "name": "fluid-volume", "count": 1},
            ],
        )
        self.assertEqual(
            report["coverage"]["material_types_unsupported"],
            [{"type": 12, "name": "fluid-volume", "count": 1}],
        )

    def test_structural_types_are_not_claimed_as_direct_draw_support(self):
        level_dir = make_sources(self.root, leaf_type=6)
        result, _, stderr, output = run_probe(
            self.root, make_log(self.root, level_dir), level_dir
        )
        self.assertEqual(result, 0, stderr)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertIn(
            {"type": 6, "name": "lod", "count": 1},
            report["coverage"]["draw_types_unsupported"],
        )
        self.assertEqual(report["coverage"]["material_types_unsupported"], [])
        self.assertEqual(report["coverage"]["structural_types"], [1, 6])


if __name__ == "__main__":
    unittest.main()
