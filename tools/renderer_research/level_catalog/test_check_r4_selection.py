import contextlib
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest


sys.path.insert(0, str(Path(__file__).resolve().parent))

import check_r4_selection as selection
import level_catalog as catalog


DECL_END = struct.pack("<HHBBBB", 0xFF, 0, 17, 0, 0, 0)
LAYOUT = "s0:o0:f3:pos0;s0:o12:c4u8:nrm0"
SHADER = r"def_shaders\def_vertex\mtl\synthetic"
NO_LOD = "0 0 1 n 0 0 0 1 5 - - - - - ok"
LOD_N = "1 2 1 n 0 0 0 3 3 1 2 3 4 1 ok"
LOD_X = "1 2 1 x 0 0 0 3 3 1 2 3 4 1 ok"
UNKNOWN = "- - - - - - 18 0 6 - - - - - unk"


def chunk(chunk_type, payload):
    return struct.pack("<II", chunk_type, len(payload)) + payload


def declaration():
    return (
        struct.pack("<HHBBBB", 0, 0, 2, 0, 0, 0)
        + struct.pack("<HHBBBB", 0, 12, 4, 0, 3, 0)
        + DECL_END
    )


def geometry_bytes():
    vb = (
        struct.pack("<I", 1)
        + declaration()
        + struct.pack("<I", 4)
        + bytes(range(64))
    )
    ib = (
        struct.pack("<I", 1)
        + struct.pack("<I", 6)
        + struct.pack("<6H", 0, 1, 2, 1, 2, 3)
    )
    return chunk(catalog.FS_L_VB, vb) + chunk(catalog.FS_L_IB, ib)


def visual_header(visual_type):
    return (
        bytes((4, visual_type))
        + struct.pack("<H", 1)
        + struct.pack("<10f", -2, -3, -4, 5, 6, 7, 1, 2, 3, 9)
    )


def geometry_ref():
    return chunk(21, struct.pack("<6I", 0, 0, 4, 0, 0, 6))


def slide_data():
    return (
        struct.pack("<5I", 0, 0, 0, 0, 2)
        + struct.pack("<IHH", 0, 1, 4)
        + struct.pack("<IHH", 3, 1, 4)
    )


def visual_bytes():
    fixed = (
        chunk(1, visual_header(0))
        + chunk(21, struct.pack("<6I", 0, 0, 4, 0, 1, 5))
    )
    progressive = (
        chunk(1, visual_header(2))
        + geometry_ref()
        + chunk(6, slide_data())
        + chunk(22, geometry_ref() + chunk(6, slide_data()))
    )
    return chunk(0, fixed) + chunk(1, progressive)


def make_sources(root):
    level_dir = root / "levels" / "synthetic"
    level_dir.mkdir(parents=True)
    level = (
        chunk(1, struct.pack("<HH", 14, 1))
        + chunk(2, struct.pack("<I", 2) + b"\0" + SHADER.encode() + b"\0")
        + chunk(3, visual_bytes())
    )
    (level_dir / "level").write_bytes(level)
    (level_dir / "level.geom").write_bytes(geometry_bytes())
    (level_dir / "level.geomx").write_bytes(geometry_bytes())
    return level_dir


def full_log():
    return f"""R4DRAW begin 7
R4DRAW scope pip static 2
R4DRAW draw 1 9 8 7 6 0
R4DRAW fallback unsupported
R4DRAW scope pip dynamic 1
R4DRAW fallback dynamic
R4DRAW scope main static 1
R4DRAW draw 2 9 8 7 6 0
R4DRAW scope main dynamic 0
R4DRAW end 7 4
LEVELINV begin draw 7 2
LEVELINV draw pip 0 1 ok 0 {NO_LOD}
LEVELINV draw pip 1 0 unsupported 0 {LOD_N}
LEVELINV draw main 0 2 ok 0 {LOD_X}
LEVELINV shader 1 {SHADER}
LEVELINV buffers n 1 1
LEVELINV vb n 0 4 16 {LAYOUT}
LEVELINV ib n 0 6
LEVELINV buffers x 1 1
LEVELINV vb x 0 4 16 {LAYOUT}
LEVELINV ib x 0 6
LEVELINV end draw 7 3
R4CAST begin 7
R4CAST list pip 0 1 3
R4CAST draw 1 2 3 4 5 16 3 0 3 3 0
R4CAST fallback accumulation
R4CAST fallback instanced
R4CAST list pip 1 2 0
R4CAST list pip 2 3 0
R4CAST list main 0 4 0
R4CAST list main 1 5 0
R4CAST list main 2 6 1
R4CAST draw 2 2 3 4 5 16 3 0 1 5 0
R4CAST end 7 4
LEVELINV begin cast 7 2
LEVELINV cast pip 0 1 0 ok 0 {LOD_N}
LEVELINV cast pip 0 1 1 accumulation 0 {UNKNOWN}
LEVELINV cast pip 0 1 2 instanced 0 {UNKNOWN}
LEVELINV cast main 2 6 0 ok 0 {NO_LOD}
LEVELINV shader 1 {SHADER}
LEVELINV end cast 7 4
"""


def main_only_log():
    return f"""R4DRAW begin 7
R4DRAW scope main static 1
R4DRAW draw 2 9 8 7 6 0
R4DRAW scope main dynamic 0
R4DRAW end 7 1
LEVELINV begin draw 7 2
LEVELINV draw main 0 2 ok 0 {LOD_X}
LEVELINV shader 1 {SHADER}
LEVELINV buffers n 1 1
LEVELINV vb n 0 4 16 {LAYOUT}
LEVELINV ib n 0 6
LEVELINV buffers x 1 1
LEVELINV vb x 0 4 16 {LAYOUT}
LEVELINV ib x 0 6
LEVELINV end draw 7 1
R4CAST begin 7
R4CAST list main 0 4 0
R4CAST list main 1 5 0
R4CAST list main 2 6 1
R4CAST draw 2 2 3 4 5 16 3 0 1 5 0
R4CAST end 7 1
LEVELINV begin cast 7 2
LEVELINV cast main 2 6 0 ok 0 {NO_LOD}
LEVELINV shader 1 {SHADER}
LEVELINV end cast 7 1
"""


def run_selection(root, log_text, main_only=False, existing_output=None):
    level_dir = make_sources(root)
    log = root / "xray.log"
    log.write_text(log_text, encoding="utf-8")
    output = root / "selection.json"
    if existing_output is not None:
        output.write_text(existing_output, encoding="utf-8")
    stdout = io.StringIO()
    stderr = io.StringIO()
    args = [
        "--level-dir", str(level_dir), "--log", str(log),
        "--output", str(output),
    ]
    if main_only:
        args.append("--main-only")
    with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
        result = selection.main(args)
    return result, stdout.getvalue(), stderr.getvalue(), output


class CheckR4SelectionTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_full_log_matches_sources_and_reports_aggregates(self):
        result, stdout, stderr, output = run_selection(self.root, full_log())
        self.assertEqual(result, 0, stderr or stdout)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(report["selections"]["draw"]["assigned"], 3)
        self.assertEqual(report["selections"]["cast"]["assigned"], 2)
        self.assertEqual(report["selections"]["cast"]["unassigned"], 2)
        self.assertEqual(report["dynamic_draws"]["unassigned"], 1)
        self.assertEqual(report["dynamic_draws"]["unassigned_by_reason"], {"dynamic": 1})
        self.assertEqual(report["selections"]["draw"]["distinct_level_ids"], 2)
        self.assertEqual(report["selections"]["cast"]["distinct_id_set_lod"], 2)
        serialized = output.read_text(encoding="utf-8")
        self.assertNotIn(SHADER, serialized)
        self.assertNotIn("LOD_N", serialized)

    def test_main_only_log_passes_when_explicit(self):
        result, _, stderr, output = run_selection(
            self.root, main_only_log(), main_only=True
        )
        self.assertEqual(result, 0, stderr)
        self.assertEqual(
            json.loads(output.read_text(encoding="utf-8"))["mode"], "main-only"
        )

    def test_visual_count_must_match_source_catalog(self):
        bad = (
            full_log()
            .replace("LEVELINV begin draw 7 2", "LEVELINV begin draw 7 99")
            .replace("LEVELINV begin cast 7 2", "LEVELINV begin cast 7 99")
        )
        result, _, stderr, output = run_selection(self.root, bad)
        self.assertEqual(result, 1)
        self.assertIn("differs from source visual count 2", stderr)
        self.assertFalse(output.exists())

    def test_known_level_id_cannot_be_unassigned(self):
        bad = full_log().replace(UNKNOWN, "0 0 1 - - - 18 0 6 - - - - - unk", 1)
        result, _, stderr, output = run_selection(self.root, bad)
        self.assertEqual(result, 1)
        self.assertIn("known level id 0 has no selection", stderr)
        self.assertFalse(output.exists())

    def test_same_size_layout_type_or_usage_substitution_fails(self):
        for old, new in (
            ("c4u8:nrm0", "u4:nrm0"),
            ("c4u8:nrm0", "c4u8:pos0"),
        ):
            with self.subTest(new=new):
                with tempfile.TemporaryDirectory() as child:
                    result, _, stderr, output = run_selection(
                        Path(child), full_log().replace(old, new, 1)
                    )
                    self.assertEqual(result, 1)
                    self.assertIn("raw declaration", stderr)
                    self.assertFalse(output.exists())

    def test_buffer_count_stride_and_ids_are_source_bound(self):
        cases = (
            ("LEVELINV buffers n 1 1", "LEVELINV buffers n 2 1"),
            ("LEVELINV vb n 0 4 16", "LEVELINV vb n 0 4 20"),
            ("LEVELINV ib n 0 6", "LEVELINV ib n 0 5"),
        )
        for old, new in cases:
            with self.subTest(new=new):
                with tempfile.TemporaryDirectory() as child:
                    result, _, stderr, _ = run_selection(
                        Path(child), full_log().replace(old, new, 1)
                    )
                    self.assertEqual(result, 1)
                    self.assertTrue(stderr)

    def test_shader_id_name_is_source_bound(self):
        bad = full_log().replace(
            f"LEVELINV shader 1 {SHADER}",
            f"LEVELINV shader 1 wrong\\shader",
        )
        result, _, stderr, _ = run_selection(self.root, bad)
        self.assertEqual(result, 1)
        self.assertIn("shader id/name", stderr)

    def test_window_and_actual_lod_are_source_bound(self):
        cases = (
            (
                f"LEVELINV draw pip 1 0 unsupported 0 {LOD_N}",
                f"LEVELINV draw pip 1 0 unsupported 0 "
                + LOD_N.replace("1 2 3 4 1", "0 2 0 4 1"),
                "source",
            ),
            (
                f"LEVELINV draw pip 1 0 unsupported 0 {LOD_N}",
                f"LEVELINV draw pip 1 0 unsupported 0 "
                + LOD_N.replace("2 3 4 1 ok", "2 3 3 1 ok"),
                "LOD window fields",
            ),
        )
        for old, new, message in cases:
            with self.subTest(message=message):
                with tempfile.TemporaryDirectory() as child:
                    result, _, stderr, _ = run_selection(
                        Path(child), full_log().replace(old, new)
                    )
                    self.assertEqual(result, 1)
                    self.assertIn(message, stderr)

    def test_visual_type_set_and_fixed_range_are_source_bound(self):
        cases = (
            (NO_LOD.replace("0 0 1 n", "0 1 1 n"), "visual type"),
            (NO_LOD.replace("0 0 1 n", "0 0 1 x"), "is not valid"),
            (NO_LOD.replace("1 5 -", "1 4 -"), "vb/ib/baseV"),
        )
        for tail, message in cases:
            with self.subTest(message=message):
                with tempfile.TemporaryDirectory() as child:
                    changed = full_log().replace(NO_LOD, tail, 1)
                    result, _, stderr, _ = run_selection(Path(child), changed)
                    self.assertEqual(result, 1)
                    self.assertIn(message, stderr)

    def test_existing_output_is_never_unlinked(self):
        result, _, stderr, output = run_selection(
            self.root, full_log(), existing_output="keep me\n"
        )
        self.assertEqual(result, 1)
        self.assertIn("File exists", stderr)
        self.assertEqual(output.read_text(encoding="utf-8"), "keep me\n")


if __name__ == "__main__":
    unittest.main()
