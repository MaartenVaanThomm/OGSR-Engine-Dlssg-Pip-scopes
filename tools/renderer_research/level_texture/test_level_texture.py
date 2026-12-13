#!/usr/bin/env python3
"""Synthetic CPU tests for level_texture.py. No private data is copied or named here."""

import json
import struct
import tempfile
import unittest
from pathlib import Path

import level_texture as lt


def chunk(ty, payload):
    return struct.pack("<II", ty, len(payload)) + payload


def make_level(dir_path, shader_entries):
    """shader_entries: list of bytes, entry 0 included (usually b'')."""
    payload = struct.pack("<I", len(shader_entries)) + b"\x00".join(shader_entries) + b"\x00"
    (dir_path / "level").write_bytes(chunk(1, b"hdr") + chunk(2, payload) + chunk(3, b"vis"))


SHADERS = [
    b"",
    b"def_shaders\\def_vertex/mtl\\mtl_fence5",
    b"default/mtl\\mtl_fence5,lmap#8_1",       # duplicate reuses id 0
    b"effects\\glow/GLOW\\GLOW_04.DDS",          # case-fold + .dds strip -> glow\\glow_04
    b"default/mtl\\mtl_bok,LMAP#8_2",            # -> mtl\\mtl_bok, lmap#8_2
]
NAMES = ["mtl\\mtl_fence5", "lmap#8_1", "glow\\glow_04", "mtl\\mtl_bok", "lmap#8_2"]

IMAGES = [
    ("mtl\\mtl_fence5", "BC1", 64, 64, 7),
    ("lmap#8_1", "BC7", 32, 16, 6),
    ("glow\\glow_04", "RGBA8", 8, 8, 4),
    ("mtl\\mtl_bok", "BC3_SRGB", 100, 37, 1),
    ("lmap#8_2", "R8", 16384, 2, 2),
]


def image_line(idx, name, fmt, w, h, mips, src, verified, nbytes=None):
    if nbytes is None:
        nbytes = lt.active_bytes(fmt, w, h, mips)
    return (f"LEVELTEX image {idx} {name} {fmt} {w} {h} {mips} {nbytes} {src} {verified}")


def make_log_text(mode, mutate=None):
    native = "1" if mode == "native" else "0"
    lines = [f"LEVELTEX begin native={native} shaders=5 textures=5 aniso=16 bias=-0.5"]
    srcs = [f"{i:016x}" for i in range(1, 6)]
    for i, (name, fmt, w, h, mips) in enumerate(IMAGES):
        verified = srcs[i] if mode == "native" else "-"
        lines.append(image_line(i, name, fmt, w, h, mips, srcs[i], verified))
    lines.append("LEVELTEX ready 5 %d %d" % (
        sum(m[4] for m in IMAGES),
        sum(lt.active_bytes(m[1], m[2], m[3], m[4]) for m in IMAGES)))
    lines.append("LEVELTEX unload 5")
    text = "\n".join(lines) + "\n"
    if mutate:
        text = mutate(text)
    return text


class LevelTextureTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        make_level(self.dir, SHADERS)
        self.shader_count, self.names = lt.parse_shader_table(self.dir)

    def tearDown(self):
        self.tmp.cleanup()

    def write_log(self, text, name="native.log"):
        p = self.dir / name
        p.write_text(text, encoding="utf-8")
        return p

    def test_shader_table_parse(self):
        self.assertEqual(self.shader_count, 5)
        self.assertEqual(self.names, NAMES)

    def test_single_native_ok(self):
        rep = lt.validate_log(self.write_log(make_log_text("native")), self.shader_count, self.names)
        self.assertEqual(rep["mode"], "native")
        self.assertEqual(rep["textures"], 5)
        self.assertEqual(rep["images"][0]["verifiedHash"], rep["images"][0]["sourceHash"])

    def test_single_r4_ok(self):
        rep = lt.validate_log(self.write_log(make_log_text("r4"), "r4.log"), self.shader_count, self.names)
        self.assertEqual(rep["mode"], "r4")
        self.assertTrue(all(i["verifiedHash"] == "-" for i in rep["images"]))

    def test_logger_prefix_tolerated(self):
        text = make_log_text("native").replace(
            "LEVELTEX begin", "[13.12.26 18:00:00.000] [MainThread] LEVELTEX begin")
        text = "some other log line\n" + text
        rep = lt.validate_log(self.write_log(text), self.shader_count, self.names)
        self.assertEqual(rep["mode"], "native")

    def test_pair_ok(self):
        n = lt.validate_log(self.write_log(make_log_text("native")), self.shader_count, self.names, "native")
        r = lt.validate_log(self.write_log(make_log_text("r4"), "r4.log"), self.shader_count, self.names, "r4")
        lt.compare_pair(n, r)

    def test_reordered_image_ids_fail(self):
        def swap(t):
            a, b = t.splitlines()[1], t.splitlines()[2]
            return t.replace(a + "\n" + b, b + "\n" + a)
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(make_log_text("native", swap)), self.shader_count, self.names)

    def test_missing_ready_fails(self):
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(make_log_text("native").replace("LEVELTEX ready 5", "LEVELTEX readyx 5")), self.shader_count, self.names)

    def test_error_marker_fails(self):
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(make_log_text("native") + "LEVELTEX error missing file\n"), self.shader_count, self.names)

    def test_unknown_format_fails(self):
        text = make_log_text("native").replace(" BC1 ", " BC9 ")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_name_mismatch_fails(self):
        text = make_log_text("native").replace("mtl\\mtl_fence5", "mtl\\mtl_other")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_active_bytes_mismatch_fails(self):
        name, fmt, w, h, mips = IMAGES[0]
        good = image_line(0, name, fmt, w, h, mips, "0000000000000001", "0000000000000001")
        bad = image_line(0, name, fmt, w, h, mips, "0000000000000001", "0000000000000001",
                         nbytes=lt.active_bytes(fmt, w, h, mips) + 1)
        text = make_log_text("native").replace(good, bad)
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_native_hash_equality_fails(self):
        text = make_log_text("native").replace(
            "0000000000000001 0000000000000001", "0000000000000001 0000000000000002")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_r4_verified_must_be_dash(self):
        text = make_log_text("r4").replace(" 0000000000000001 -", " 0000000000000001 0000000000000001", 1)
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text, "r4.log"), self.shader_count, self.names)

    def test_malformed_chunk_fails(self):
        (self.dir / "level").write_bytes(chunk(2, struct.pack("<I", 5) + b"broken"))
        with self.assertRaises(lt.TextureError):
            lt.parse_shader_table(self.dir)

    def test_truncated_chunk_fails(self):
        (self.dir / "level").write_bytes(struct.pack("<II", 2, 100) + b"short")
        with self.assertRaises(lt.TextureError):
            lt.parse_shader_table(self.dir)

    def test_shader_count_mismatch_fails(self):
        text = make_log_text("native").replace("shaders=5", "shaders=6")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_impossible_shape_fails(self):
        text = make_log_text("native").replace("LEVELTEX image 2 glow\\glow_04 RGBA8 8 8 4",
                                              "LEVELTEX image 2 glow\\glow_04 RGBA8 0 8 4")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)
        text = make_log_text("native").replace(" 16384 2 2 ", " 16385 2 2 ")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_bad_mip_chain_fails(self):
        text = make_log_text("native").replace("RGBA8 8 8 4", "RGBA8 8 8 5")  # full chain for 8x8 is 4
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)
        text = make_log_text("native").replace("RGBA8 8 8 4", "RGBA8 8 8 0")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_overflow_guard(self):
        with self.assertRaises(lt.TextureError):
            lt.mip_bytes("RGBA16F", 1 << 40, 1 << 40)

    def test_no_markers_fails(self):
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log("nothing here\n"), self.shader_count, self.names)

    def test_pair_mode_order_enforced(self):
        r4log = self.write_log(make_log_text("r4"), "r4.log")
        nlog = self.write_log(make_log_text("native"), "native.log")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(r4log, self.shader_count, self.names, "native")
        lt.validate_log(nlog, self.shader_count, self.names, "native")

    def test_pair_mismatch_fails(self):
        n = lt.validate_log(self.write_log(make_log_text("native")), self.shader_count, self.names, "native")
        r_text = make_log_text("r4").replace(" 0000000000000002 -", " 0000000000000003 -")
        r = lt.validate_log(self.write_log(r_text, "r4.log"), self.shader_count, self.names, "r4")
        with self.assertRaises(lt.TextureError):
            lt.compare_pair(n, r)

    def test_cli_exit_codes_and_report(self):
        out = self.dir / "report.json"
        nlog = self.write_log(make_log_text("native"))
        rlog = self.write_log(make_log_text("r4"), "r4.log")
        rc = lt.main(["--level-dir", str(self.dir), "--log", str(nlog),
                      "--other-log", str(rlog), "--output", str(out)])
        self.assertEqual(rc, 0)
        rep = json.loads(out.read_text(encoding="utf-8"))
        self.assertEqual(rep["logs"][0]["mode"], "native")
        self.assertEqual(rep["logs"][1]["mode"], "r4")
        self.assertEqual(rep["pair"]["match"], True)
        bad = self.write_log(make_log_text("native") + "LEVELTEX error boom\n", "bad.log")
        rc = lt.main(["--level-dir", str(self.dir), "--log", str(bad)])
        self.assertEqual(rc, 1)
        rc = lt.main(["--level-dir", str(self.dir), "--log", str(nlog)])
        self.assertEqual(rc, 0)

    def test_zero_shaders_fail(self):
        make_level(self.dir, [])
        with self.assertRaises(lt.TextureError):
            lt.parse_shader_table(self.dir)

    def test_nonempty_shader0_fails(self):
        make_level(self.dir, [b"default/x"] + SHADERS[1:])
        with self.assertRaises(lt.TextureError):
            lt.parse_shader_table(self.dir)

    def test_no_textures_fails(self):
        make_level(self.dir, [b""])
        with self.assertRaises(lt.TextureError):
            lt.parse_shader_table(self.dir)

    def test_empty_family_fails(self):
        make_level(self.dir, [b"", b"/mtl\\mtl_fence5"])
        with self.assertRaises(lt.TextureError):
            lt.parse_shader_table(self.dir)

    def test_parse_uint_rejects_leading_zeros(self):
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("05", "test")
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("00", "test")
        self.assertEqual(lt.parse_uint("0", "test"), 0)
        self.assertEqual(lt.parse_uint("4294967295", "test"), 4294967295)

    def test_parse_uint_rejects_unicode_digits(self):
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("٥", "test")  # Arabic-Indic digit five
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("12٣", "test")

    def test_parse_uint_bounds_and_excessive_digits(self):
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("4294967296", "test")  # uint32 + 1
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("9" * 11, "test")      # more digits than uint32 can hold
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("9" * 5000, "test")  # fails cleanly, no int() blowup
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("-1", "test")
        with self.assertRaises(lt.TextureError):
            lt.parse_uint("1.0", "test")

    def test_byte_count_kept_64bit_below_2pow63(self):
        self.assertEqual(lt.parse_byte_count(str((1 << 62) + 12345), "bytes"), (1 << 62) + 12345)
        with self.assertRaises(lt.TextureError):
            lt.parse_byte_count(str(1 << 63), "bytes")
        with self.assertRaises(lt.TextureError):
            lt.parse_byte_count("9" * 20, "bytes")
        with self.assertRaises(lt.TextureError):
            lt.parse_byte_count("0" + "1", "bytes")

    def test_bias_exact_decimal(self):
        self.assertEqual(lt.parse_bias("-0.5"), -0.5)
        self.assertEqual(lt.parse_bias("-0.50"), -0.5)          # same decimal value, ok
        self.assertEqual(lt.parse_bias("-5e-1"), -0.5)          # same decimal value, ok
        # float("-0.5000000000000001") == -0.5, but decimal value differs: must fail
        with self.assertRaises(lt.TextureError):
            lt.parse_bias("-0.5000000000000001")
        with self.assertRaises(lt.TextureError):
            lt.parse_bias("-0.4999999999999999")
        with self.assertRaises(lt.TextureError):
            lt.parse_bias("−0.5")                                # Unicode minus
        with self.assertRaises(lt.TextureError):
            lt.parse_bias("-0,5")

    def test_bias_subtle_text_fails_in_log(self):
        text = make_log_text("native").replace("bias=-0.5", "bias=-0.5000000000000001")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_leading_zero_in_log_fails(self):
        text = make_log_text("native").replace("shaders=5", "shaders=05")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(self.write_log(text), self.shader_count, self.names)

    def test_pair_same_size_format_swap_fails(self):
        # BC1 and BC1_SRGB are both 8 bytes per 4x4 block: activeBytes identical,
        # so only the explicit format comparison in the pair check can catch the swap.
        n = lt.validate_log(self.write_log(make_log_text("native")), self.shader_count, self.names, "native")
        r_text = make_log_text("r4").replace(" BC1 ", " BC1_SRGB ")
        r = lt.validate_log(self.write_log(r_text, "r4.log"), self.shader_count, self.names, "r4")
        with self.assertRaises(lt.TextureError):
            lt.compare_pair(n, r)


if __name__ == "__main__":
    unittest.main()
