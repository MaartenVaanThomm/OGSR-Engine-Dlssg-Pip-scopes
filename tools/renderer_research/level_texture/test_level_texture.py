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


SURF_SHADERS = [
    b"",
    b"def_shaders\\def_vertex/mtl\\mtl_a",
    b"def_shaders\\def_aref_noblend/mtl\\mtl_cut",
    b"flora\\leaf_wave/trees\\trees_x",
    b"levels\\l01_escape_test/terrain\\terr,terrain\\terr_lm",
    b"levels\\l01_escape_test2/terrain\\terr2,terrain\\terr2_lm",
    b"levels\\l01_escape_test3/terrain\\terr,terrain\\terr_lm2",
    b"effects\\glow/GLOW\\GLOW_04.DDS",
]

SURF_LTX = (
    "[def_shaders\\def_aref_noblend]\r\n"
    "computer = DESCRUO\r\n"  # cp1251 non-ASCII exercises the decoder
    "alpha_ref = 33, 0, 255\r\n"
    "\r\n"
    "[flora\\leaf_wave]\r\n"
    "base_name = $base0\r\n"
    "\r\n"
    "[levels\\l01_escape_test]\r\n"
    "class = BmmDold\r\n"
    "r2_r = detail\\det_r\r\n"
    "r2_g = detail\\det_g.dds\r\n"
    "r2_b = detail\\det_b\r\n"
    "r2_a = detail\\det_a\r\n"
    "\r\n"
    "[levels\\l01_escape_test2]\r\n"
    "class = BmmDold\r\n"
    "r2_r = detail\\det_r\r\n"
    "r2_g = detail\\det_g\r\n"
    "r2_b = detail\\det_b\r\n"
    "r2_a = detail\\det_a\r\n"
    "\r\n"
    "[levels\\l01_escape_test3]\r\n"
    "class = BmmDold\r\n"
    "r2_r = detail\\det_r\r\n"
    "r2_g = detail\\det_g\r\n"
    "r2_b = detail\\det_b\r\n"
    "r2_a = detail\\det_a\r\n"
)


class SurfaceModeTests(unittest.TestCase):
    """Synthetic CPU tests for --surface/--shaders-ltx. No private data copied or named."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        make_level(self.dir, SURF_SHADERS)
        self.ltx = self.dir / "shaders.ltx"
        self.ltx.write_bytes(SURF_LTX.encode("cp1251"))
        self.shader_count, self.entries = lt.parse_shader_entries(self.dir)
        self.sections = lt.parse_shaders_ltx(self.ltx)
        self.model = lt.build_surface_model(self.shader_count, self.entries, self.sections)
        self.names = self.model["names"]

    def tearDown(self):
        self.tmp.cleanup()

    def write_log(self, text, name="native.log"):
        p = self.dir / name
        p.write_text(text, encoding="utf-8")
        return p

    def make_surface_log(self, mode, mutate=None, terrain_scale="2.5"):
        native = "1" if mode == "native" else "0"
        total = len(self.names)
        lines = [f"LEVELTEX begin native={native} shaders={self.shader_count} "
                 f"textures={total} aniso=16 bias=-0.5"]
        srcs = [f"{i + 1:016x}" for i in range(total)]
        for i, name in enumerate(self.names):
            verified = srcs[i] if mode == "native" else "-"
            nbytes = lt.active_bytes("BC1", 4, 4, 1)
            lines.append(f"LEVELTEX image {i} {name} BC1 4 4 1 {nbytes} {srcs[i]} {verified}")
        sum_mips = total * 1
        sum_bytes = total * lt.active_bytes("BC1", 4, 4, 1)
        lines.append(f"LEVELTEX ready {total} {sum_mips} {sum_bytes}")
        for b in self.model["binds"]:
            scale = terrain_scale if b["scale"] is None else lt.format_g9(b["scale"])
            lines.append(f"LEVELMAT bind {b['shader']} {b['kind']} {b['base']} {b['mask']} "
                         f"{b['r']} {b['g']} {b['b']} {b['a']} {scale} {lt.format_g9(b['alphaRef'])}")
        lines.append(f"LEVELTEX unload {total}")
        text = "\n".join(lines) + "\n"
        if mutate:
            text = mutate(text)
        return text

    def validate_surface(self, text, mode=None, name="native.log"):
        return lt.validate_log(self.write_log(text, name), self.shader_count, self.names,
                               mode, self.model)

    def test_model_names_and_extras_order(self):
        originals = lt.unique_names_from_entries(self.shader_count, self.entries)
        self.assertEqual(self.names[:len(originals)], originals)
        extras = self.names[len(originals):]
        self.assertEqual(extras, ["terrain\\terr_mask", "detail\\det_r", "detail\\det_g",
                                  "detail\\det_b", "detail\\det_a", "terrain\\terr2_mask"])

    def test_model_kinds_and_slots(self):
        kinds = [b["kind"] for b in self.model["binds"]]
        self.assertEqual(kinds, [lt.KIND_BASE, lt.KIND_CUTOUT, lt.KIND_CUTOUT,
                                 lt.KIND_TERRAIN, lt.KIND_TERRAIN, lt.KIND_TERRAIN,
                                 lt.KIND_DIAGNOSTIC])
        t = self.model["binds"][3]
        # Slots are dense image ids into the extended name list, not names.
        self.assertEqual((t["base"], t["mask"], t["r"], t["g"], t["b"], t["a"]),
                         (self.names.index("terrain\\terr"),
                          self.names.index("terrain\\terr_mask"),
                          self.names.index("detail\\det_r"),
                          self.names.index("detail\\det_g"),
                          self.names.index("detail\\det_b"),
                          self.names.index("detail\\det_a")))
        b = self.model["binds"][0]
        base0 = self.names.index("mtl\\mtl_a")
        self.assertEqual([b["base"], b["mask"], b["r"], b["g"], b["b"], b["a"]],
                         [base0] * 6)

    def test_alpha_ref_float32_and_defaults(self):
        cut33, cut_default = self.model["binds"][1], self.model["binds"][2]
        self.assertEqual(cut33["alphaRef"], lt.float32(33 / 255))
        self.assertEqual(lt.format_g9(cut33["alphaRef"]), "%.9g" % lt.float32(33 / 255))
        self.assertNotEqual(lt.format_g9(cut33["alphaRef"]), "%.9g" % (33 / 255))
        self.assertEqual(cut_default["alphaRef"], 0.5)
        self.assertEqual(self.model["binds"][0]["alphaRef"], 0.0)

    def test_surface_single_ok(self):
        rep = self.validate_surface(self.make_surface_log("native"))
        self.assertEqual(len(rep["binds"]), self.shader_count - 1)

    def test_surface_pair_ok(self):
        n = self.validate_surface(self.make_surface_log("native"), "native")
        r = self.validate_surface(self.make_surface_log("r4"), "r4", "r4.log")
        lt.compare_pair(n, r)

    def test_surface_ignored_without_flag(self):
        # M1 defaults preserved: without surface_model the LEVELMAT rows are ignored
        # and LEVELTEX is checked against the original names only.
        text = self.make_surface_log("native")
        plain = [l for l in text.splitlines() if not l.startswith("LEVELMAT")]
        originals = lt.unique_names_from_entries(self.shader_count, self.entries)
        m1 = "\n".join(plain).replace(
            f"textures={len(self.names)}", f"textures={len(originals)}")
        # drop the extra image rows so the M1 log covers originals only
        keep = [l for l in m1.splitlines()
                if not l.startswith("LEVELTEX image") or int(l.split()[2]) < len(originals)]
        first_ready = next(l for l in keep if l.startswith("LEVELTEX ready"))
        keep = [l.replace(first_ready, f"LEVELTEX ready {len(originals)} "
                   f"{len(originals)} {len(originals) * lt.active_bytes('BC1', 4, 4, 1)}")
                if l == first_ready else l for l in keep]
        keep = [l.replace(f"LEVELTEX unload {len(self.names)}", f"LEVELTEX unload {len(originals)}")
                if l.startswith("LEVELTEX unload") else l for l in keep]
        rep = lt.validate_log(self.write_log("\n".join(keep) + "\n"), self.shader_count, originals)
        self.assertNotIn("binds", rep)

    def test_surface_missing_bind_fails(self):
        text = self.make_surface_log("native")
        victim = next(l for l in text.splitlines() if l.startswith("LEVELMAT bind 3 "))
        with self.assertRaises(lt.TextureError):
            self.validate_surface(text.replace(victim + "\n", ""))

    def test_surface_bind_out_of_order_fails(self):
        lines = self.make_surface_log("native").splitlines()
        i4 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 4 "))
        i5 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 5 "))
        lines[i4], lines[i5] = lines[i5], lines[i4]
        with self.assertRaises(lt.TextureError):
            self.validate_surface("\n".join(lines) + "\n")

    def test_surface_kind_mismatch_fails(self):
        text = self.make_surface_log("native").replace("LEVELMAT bind 1 1 ", "LEVELMAT bind 1 0 ")
        with self.assertRaises(lt.TextureError):
            self.validate_surface(text)

    def test_surface_slot_mismatch_fails(self):
        lines = self.make_surface_log("native").splitlines()
        i4 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 4 "))
        parts = lines[i4].split()
        parts[6] = str(int(parts[6]) + 1)  # r slot: wrong image id
        lines[i4] = " ".join(parts)
        with self.assertRaises(lt.TextureError):
            self.validate_surface("\n".join(lines) + "\n")

    def test_surface_bind_name_token_fails(self):
        # Bind slots are image ids; a texture name must be rejected.
        lines = self.make_surface_log("native").splitlines()
        i1 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 1 "))
        parts = lines[i1].split()
        parts[4] = self.names[0]
        lines[i1] = " ".join(parts)
        with self.assertRaises(lt.TextureError):
            self.validate_surface("\n".join(lines) + "\n")

    def test_surface_bind_out_of_range_id_fails(self):
        lines = self.make_surface_log("native").splitlines()
        i1 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 1 "))
        parts = lines[i1].split()
        parts[4] = str(len(self.names))  # one past the dense list
        lines[i1] = " ".join(parts)
        with self.assertRaises(lt.TextureError):
            self.validate_surface("\n".join(lines) + "\n")

    def test_surface_bind_leading_zero_id_fails(self):
        lines = self.make_surface_log("native").splitlines()
        i1 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 1 "))
        parts = lines[i1].split()
        parts[4] = "00"  # noncanonical even though the value is 0
        lines[i1] = " ".join(parts)
        with self.assertRaises(lt.TextureError):
            self.validate_surface("\n".join(lines) + "\n")

    def test_surface_alpha_mismatch_fails(self):
        good = "%.9g" % lt.float32(33 / 255)
        text = self.make_surface_log("native")
        text = text.replace(f"{good}", "%.9g" % (33 / 255), 1)  # not float32-rounded
        with self.assertRaises(lt.TextureError):
            self.validate_surface(text)

    def test_class_selects_terrain_independently_of_family_name(self):
        for family in (r"levels\escape_grass", r"levels\l01_escape_grass", r"other\ground"):
            self.assertEqual(lt.classify_family(family, blender="BmmDold "), lt.KIND_TERRAIN)
            self.assertEqual(lt.classify_family(family, blender="other"), lt.KIND_DIAGNOSTIC)

    def test_missing_terrain_metadata_cannot_pass_as_diagnostic(self):
        del self.sections[r"levels\l01_escape_test"]["class"]
        with self.assertRaises(lt.TextureError):
            lt.build_surface_model(self.shader_count, self.entries, self.sections)

    def test_surface_nonterrain_scale_not_one_fails(self):
        lines = self.make_surface_log("native").splitlines()
        i1 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 1 "))
        parts = lines[i1].split()
        parts[10] = "1.5"
        lines[i1] = " ".join(parts)
        with self.assertRaises(lt.TextureError):
            self.validate_surface("\n".join(lines) + "\n")

    def test_surface_terrain_scale_disagree_same_base_fails(self):
        # shaders 4 and 6 share base terrain\\terr: scales must agree
        def bump6(t):
            lines = t.splitlines()
            i6 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 6 "))
            lines[i6] = lines[i6].replace(" 2.5 0", " 3 0")
            return "\n".join(lines) + "\n"
        with self.assertRaises(lt.TextureError):
            self.validate_surface(self.make_surface_log("native", bump6))

    def test_surface_terrain_scale_must_be_positive_finite(self):
        for bad in ("0", "-2.5", "1e40"):
            def mut(t, bad=bad):
                lines = t.splitlines()
                i4 = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 4 "))
                lines[i4] = lines[i4].replace(" 2.5 0", f" {bad} 0")
                return "\n".join(lines) + "\n"
            with self.assertRaises(lt.TextureError):
                self.validate_surface(self.make_surface_log("native", mut))

    def test_surface_leveltex_must_cover_extras(self):
        originals = len(lt.unique_names_from_entries(self.shader_count, self.entries))
        text = self.make_surface_log("native").replace(f"textures={len(self.names)}",
                                                       f"textures={originals}")
        with self.assertRaises(lt.TextureError):
            self.validate_surface(text)

    def test_surface_pair_bind_mismatch_fails(self):
        n = self.validate_surface(self.make_surface_log("native"), "native")
        r = self.validate_surface(self.make_surface_log("r4"), "r4", "r4.log")
        r["binds"] = [dict(b) for b in r["binds"]]
        r["binds"][1]["alphaRef"] = "0"
        with self.assertRaises(lt.TextureError):
            lt.compare_pair(n, r)

    def test_surface_mat_error_marker_fails(self):
        text = self.make_surface_log("native") + "LEVELMAT error boom\n"
        with self.assertRaises(lt.TextureError):
            self.validate_surface(text)

    def test_ltx_duplicate_section_fails(self):
        bad = self.dir / "bad.ltx"
        bad.write_bytes((SURF_LTX + "[flora\\leaf_wave]\r\nbase_name = $base0\r\n").encode("cp1251"))
        with self.assertRaises(lt.TextureError):
            lt.parse_shaders_ltx(bad)

    def test_ltx_content_before_section_fails(self):
        bad = self.dir / "bad2.ltx"
        bad.write_bytes(("stray = 1\r\n" + SURF_LTX).encode("cp1251"))
        with self.assertRaises(lt.TextureError):
            lt.parse_shaders_ltx(bad)

    def test_ltx_missing_terrain_channel_fails(self):
        bad = self.dir / "bad3.ltx"
        text = SURF_LTX.replace("r2_a = detail\\det_a\r\n", "", 1)
        bad.write_bytes(text.encode("cp1251"))
        sections = lt.parse_shaders_ltx(bad)
        with self.assertRaises(lt.TextureError):
            lt.build_surface_model(self.shader_count, self.entries, sections)

    def test_cli_surface_requires_ltx(self):
        log = self.write_log(self.make_surface_log("native"))
        with self.assertRaises(SystemExit):
            lt.main(["--level-dir", str(self.dir), "--log", str(log), "--surface"])
        with self.assertRaises(SystemExit):
            lt.main(["--level-dir", str(self.dir), "--log", str(log),
                     "--shaders-ltx", str(self.ltx)])
        # --foliage implies --surface, so it still requires --shaders-ltx.
        with self.assertRaises(SystemExit):
            lt.main(["--level-dir", str(self.dir), "--log", str(log), "--foliage"])

    def test_cli_surface_ok_and_report(self):
        out = self.dir / "report.json"
        nlog = self.write_log(self.make_surface_log("native"))
        rlog = self.write_log(self.make_surface_log("r4"), "r4.log")
        rc = lt.main(["--level-dir", str(self.dir), "--log", str(nlog),
                      "--other-log", str(rlog), "--shaders-ltx", str(self.ltx),
                      "--surface", "--output", str(out)])
        self.assertEqual(rc, 0)
        rep = json.loads(out.read_text(encoding="utf-8"))
        self.assertEqual(rep["surface"]["binds"], self.shader_count - 1)
        self.assertEqual(len(rep["surface"]["extras"]), 6)
        self.assertEqual(rep["level"]["uniqueTextures"], len(self.names))


FOLIAGE_SHADERS = [
    b"",
    b"flora\\trunk_wave/trees\\trunk_a",
    b"def_shaders\\def_objects_lod/mtl\\lod_a",
    b"flora\\leaf_wave/trees\\trees_x",
    b"def_shaders\\def_vertex/mtl\\mtl_a",
]

FOLIAGE_LTX = "[flora\\leaf_wave]\r\nalpha_ref = 128, 0, 255\r\n"


class FoliageModeTests(unittest.TestCase):
    """Synthetic CPU tests for --foliage (N4 M3): implies --surface, still requires
--shaders-ltx, and maps flora\\trunk_wave / def_shaders\\def_objects_lod as Base."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        make_level(self.dir, FOLIAGE_SHADERS)
        self.ltx = self.dir / "shaders.ltx"
        self.ltx.write_bytes(FOLIAGE_LTX.encode("cp1251"))
        self.shader_count, self.entries = lt.parse_shader_entries(self.dir)
        self.sections = lt.parse_shaders_ltx(self.ltx)

    def tearDown(self):
        self.tmp.cleanup()

    def make_foliage_log(self, mode, model):
        native = "1" if mode == "native" else "0"
        names = model["names"]
        total = len(names)
        lines = [f"LEVELTEX begin native={native} shaders={self.shader_count} "
                 f"textures={total} aniso=16 bias=-0.5"]
        srcs = [f"{i + 1:016x}" for i in range(total)]
        for i, name in enumerate(names):
            verified = srcs[i] if mode == "native" else "-"
            nbytes = lt.active_bytes("BC1", 4, 4, 1)
            lines.append(f"LEVELTEX image {i} {name} BC1 4 4 1 {nbytes} {srcs[i]} {verified}")
        sum_bytes = total * lt.active_bytes("BC1", 4, 4, 1)
        lines.append(f"LEVELTEX ready {total} {total} {sum_bytes}")
        for b in model["binds"]:
            scale = "1" if b["scale"] is not None else "2.5"
            lines.append(f"LEVELMAT bind {b['shader']} {b['kind']} {b['base']} {b['mask']} "
                         f"{b['r']} {b['g']} {b['b']} {b['a']} {scale} {lt.format_g9(b['alphaRef'])}")
        lines.append(f"LEVELTEX unload {total}")
        return "\n".join(lines) + "\n"

    def test_foliage_base_mappings_only_in_foliage(self):
        fol = lt.build_surface_model(self.shader_count, self.entries, self.sections, foliage=True)
        plain = lt.build_surface_model(self.shader_count, self.entries, self.sections, foliage=False)
        self.assertEqual([b["kind"] for b in fol["binds"]],
                         [lt.KIND_BASE, lt.KIND_BASE, lt.KIND_CUTOUT, lt.KIND_BASE])
        # Without --foliage the two foliage families stay Diagnostic; leaf_wave Cutout.
        self.assertEqual([b["kind"] for b in plain["binds"]],
                         [lt.KIND_DIAGNOSTIC, lt.KIND_DIAGNOSTIC, lt.KIND_CUTOUT, lt.KIND_BASE])
        # Base (alpha_blend=false): alphaRef 0, scale exactly 1; leaf_wave keeps 0.5-ish.
        self.assertEqual(fol["binds"][0]["alphaRef"], 0.0)
        self.assertEqual(fol["binds"][0]["scale"], 1.0)
        self.assertEqual(fol["binds"][2]["alphaRef"], lt.float32(128 / 255))

    def test_foliage_kind_mismatch_fails(self):
        model = lt.build_surface_model(self.shader_count, self.entries, self.sections, foliage=True)
        text = self.make_foliage_log("native", model)
        # trunk_wave logged as Diagnostic would only pass without --foliage.
        bad = text.replace("LEVELMAT bind 1 1 ", "LEVELMAT bind 1 0 ", 1)
        p = self.dir / "native.log"
        p.write_text(bad, encoding="utf-8")
        with self.assertRaises(lt.TextureError):
            lt.validate_log(p, self.shader_count, model["names"], "native", model)

    def test_cli_foliage_ok_and_report(self):
        model = lt.build_surface_model(self.shader_count, self.entries, self.sections, foliage=True)
        nlog = self.dir / "native.log"
        nlog.write_text(self.make_foliage_log("native", model), encoding="utf-8")
        rlog = self.dir / "r4.log"
        rlog.write_text(self.make_foliage_log("r4", model), encoding="utf-8")
        out = self.dir / "report.json"
        rc = lt.main(["--level-dir", str(self.dir), "--log", str(nlog),
                      "--other-log", str(rlog), "--foliage",
                      "--shaders-ltx", str(self.ltx), "--output", str(out)])
        self.assertEqual(rc, 0)
        rep = json.loads(out.read_text(encoding="utf-8"))
        self.assertTrue(rep["foliage"])
        self.assertEqual(rep["surface"]["binds"], self.shader_count - 1)


if __name__ == "__main__":
    unittest.main()
