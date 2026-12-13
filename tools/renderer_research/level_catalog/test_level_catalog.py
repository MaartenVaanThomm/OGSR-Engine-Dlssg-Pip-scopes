import contextlib
import io
import json
import os
import struct
import tempfile
import unittest
from pathlib import Path

import level_catalog as lc

_PRIVATE_ENV = os.environ.get("LEVEL_CATALOG_DIR", "").strip()
PRIVATE_DIR = Path(_PRIVATE_ENV) if _PRIVATE_ENV else None


def chunk(ty, payload):
    return struct.pack("<II", ty, len(payload)) + payload


def decl(elems, sentinel=(0xFF, 0, 17, 0, 0, 0)):
    out = b""
    for stream, offset, typ, method, usage, usage_index in elems:
        out += struct.pack("<HHBBBB", stream, offset, typ, method, usage, usage_index)
    if sentinel is not None:
        out += struct.pack("<HHBBBB", *sentinel)
    return out


VB_ELEMS = [(0, 0, 2, 0, 0, 0), (0, 12, 4, 0, 3, 0)]  # FLOAT3 pos + D3DCOLOR normal, stride 16


def geom_bytes(with_swi, ib_indices=(0, 1, 2, 1, 2, 3), wins=((0, 2, 4),), vb_elems=VB_ELEMS):
    vb = struct.pack("<I", 1) + decl(vb_elems) + struct.pack("<I", 4) + bytes(range(64))
    ib = struct.pack("<I", 1) + struct.pack("<I", len(ib_indices)) + struct.pack(f"<{len(ib_indices)}H", *ib_indices)
    out = chunk(lc.FS_L_VB, vb) + chunk(lc.FS_L_IB, ib)
    if with_swi:
        swi = struct.pack("<5I", 0, 0, 0, 0, len(wins)) + b"".join(struct.pack("<IHH", *w) for w in wins)
        out += chunk(lc.FS_L_SWIS, struct.pack("<I", 1) + swi)
    return out


def visual(index_type_shader, extra):
    typ, shader = index_type_shader
    hdr = bytes([4, typ, shader & 0xFF, shader >> 8, 0, 0, 0, 0])
    return chunk(1, hdr) + extra


def gcontainer(vb, vbase, vcount, ib, ibase, icount):
    return chunk(lc.OGF_GCONTAINER, struct.pack("<6I", vb, vbase, vcount, ib, ibase, icount))


def level_bytes():
    shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 2) + b"shader_a\0\0")
    v0 = visual((0, 1), gcontainer(0, 0, 4, 0, 0, 6)
                + chunk(lc.OGF_FASTPATH, gcontainer(0, 0, 4, 0, 0, 6)))
    v1 = visual((11, 0), gcontainer(0, 0, 4, 0, 0, 6)
                + chunk(lc.OGF_SWICONTAINER, struct.pack("<I", 0)))
    visuals = chunk(lc.FS_L_VISUALS, chunk(0, v0) + chunk(1, v1))
    return shaders + visuals


def make_sources(d):
    (d / "level").write_bytes(level_bytes())
    (d / "level.geom").write_bytes(geom_bytes(True))
    (d / "level.geomx").write_bytes(geom_bytes(False))


def expected_buffers(mode):
    parsed_elems = [(s, t, u, ui, m, o) for s, o, t, m, u, ui in VB_ELEMS]
    nvb_layout = lc.layout_hash(parsed_elems)
    nvb_src = lc.fnv1a64(bytes(range(64)))
    nib_src = lc.fnv1a64(struct.pack("<6H", 0, 1, 2, 1, 2, 3))
    nvb_ver = nvb_src if mode == "native" else "-"
    nib_ver = nib_src if mode == "native" else "-"
    return [
        f"LEVELCAT buffer n v 0 4 16 {nvb_layout} {nvb_src} {nvb_ver}",
        f"LEVELCAT buffer n i 0 6 2 - {nib_src} {nib_ver}",
        f"LEVELCAT buffer x v 0 4 16 {nvb_layout} {nvb_src} {nvb_ver}",
        f"LEVELCAT buffer x i 0 6 2 - {nib_src} {nib_ver}",
    ]


def make_log(d, mode, ready, mutate=None, raw=False):
    lines = [f"LEVELCAT begin native={'1' if mode == 'native' else '0'}"]
    lines += expected_buffers(mode)
    lines.append(ready)
    lines.append("LEVELCAT unload")
    if mutate:
        lines = mutate(lines)
    if raw:
        text = "".join(f"{l}\n" for l in lines)
    else:
        text = "".join(f"[13.12.26 15:27:14.20{i % 10}] [41160] {l}\n" for i, l in enumerate(lines))
    p = d / "engine.log"
    p.write_text(text, encoding="utf-8")
    return p


def ready_line():
    materials = lc.fnv1a64(b"shader_a\x00\x00")
    geometry = lc.geometry_digest(lc.parse_level_sources(SRC))[0]
    return (f"LEVELCAT ready shaders=2 visuals=2 normal=2 alternate=1 windows=1 "
            f"materials={materials} geometry={geometry}")


SRC = None  # filled in setUpModule


def setUpModule():
    global SRC
    tmp = tempfile.TemporaryDirectory()
    SRC = Path(tmp.name)
    make_sources(SRC)
    setUpModule.tmp = tmp


def run_cli(log, mode, level_dir=None, out=None):
    argv = ["--log", str(log), "--level-dir", str(level_dir or SRC), "--mode", mode]
    if out:
        argv += ["--output", str(out)]
    out_buf = io.StringIO()
    err_buf = io.StringIO()
    with contextlib.redirect_stdout(out_buf), contextlib.redirect_stderr(err_buf):
        rc = lc.main(argv)
    return rc, out_buf.getvalue(), err_buf.getvalue()


class SyntheticTests(unittest.TestCase):
    def test_native_pass(self):
        rc, out, err = run_cli(make_log(SRC, "native", ready_line()), "native")
        self.assertEqual(rc, 0, err or out)
        self.assertIn("OK", out)
        self.assertIn("windows=1", out)

    def test_r4_pass(self):
        rc, out, err = run_cli(make_log(SRC, "r4", ready_line()), "r4")
        self.assertEqual(rc, 0, err or out)

    def test_raw_lines_pass(self):
        rc, out, err = run_cli(make_log(SRC, "native", ready_line(), raw=True), "native")
        self.assertEqual(rc, 0, err or out)

    def test_embedded_token_ignored(self):
        def mut(ls):
            return ["note: ignoring LEVELCAT error in path"] + ls + ["info: saw LEVELCAT begin native=0"]
        rc, out, err = run_cli(make_log(SRC, "native", ready_line(), mut), "native")
        self.assertEqual(rc, 0, err or out)

    def test_output_json(self):
        out_path = SRC / "report.json"
        rc, _, err = run_cli(make_log(SRC, "native", ready_line()), "native", out=out_path)
        self.assertEqual(rc, 0, err)
        rep = json.loads(out_path.read_text())
        self.assertEqual(rep["visuals"], 2)

    def expect_fail(self, mode, mutate, expected_err=None):
        log = make_log(SRC, mode, ready_line(), mutate)
        rc, _, err = run_cli(log, mode)
        self.assertEqual(rc, 1)
        if expected_err:
            self.assertIn(expected_err, err)

    def test_duplicate_buffer_fails(self):
        self.expect_fail("native", lambda ls: ls[:1] + [ls[1]] + ls[1:])

    def test_reorder_fails(self):
        self.expect_fail("native", lambda ls: ls[:1] + [ls[2], ls[1]] + ls[3:])

    def test_truncated_fails(self):
        self.expect_fail("native", lambda ls: ls[:-1])

    def test_bad_src_hash_fails(self):
        def mut(ls):
            t = ls[1].split()
            t[8] = "0" * 16
            ls[1] = " ".join(t)
            return ls
        self.expect_fail("native", mut, "srcHash mismatch")

    def test_r4_verified_must_be_dash(self):
        def mut(ls):
            t = ls[1].split()
            t[9] = "0" * 16
            ls[1] = " ".join(t)
            return ls
        self.expect_fail("r4", mut, "verifiedHash must be '-'")

    def test_native_verified_must_be_hex(self):
        def mut(ls):
            t = ls[1].split()
            t[9] = "-"
            ls[1] = " ".join(t)
            return ls
        self.expect_fail("native", mut, "verifiedHash mismatch")

    def test_native_verified_must_equal_src(self):
        def mut(ls):
            t = ls[1].split()
            t[9] = lc.fnv1a64(b"readback")
            ls[1] = " ".join(t)
            return ls
        self.expect_fail("native", mut, "verifiedHash mismatch")

    def test_wrong_mode_flag_fails(self):
        rc, _, _ = run_cli(make_log(SRC, "r4", ready_line()), "native")
        self.assertEqual(rc, 1)

    def test_ready_mismatch_fails(self):
        bad_ready = ready_line().replace("windows=1", "windows=4")
        self.expect_fail("native", lambda ls: [bad_ready if "ready" in l else l for l in ls], "ready windows mismatch")

    def test_duplicate_ready_key_fails(self):
        bad_ready = ready_line().replace("shaders=2 visuals=2", "shaders=2 shaders=2")
        self.expect_fail("native", lambda ls: [bad_ready if "ready" in l else l for l in ls])

    def test_malformed_ready_key_fails(self):
        bad_ready = ready_line().replace("shaders=2", "shaders=+2")
        self.expect_fail("native", lambda ls: [bad_ready if "ready" in l else l for l in ls])

    def test_junk_on_unload_fails(self):
        self.expect_fail("native", lambda ls: ls[:-1] + ["LEVELCAT unload extra"], "malformed unload")

    def test_marker_after_unload_fails(self):
        self.expect_fail("native", lambda ls: ls + ["LEVELCAT begin native=1"])

    def test_nonwindow_index_oob_fails(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 1) + b"sh\0")
            v0 = visual((0, 0), gcontainer(0, 0, 4, 0, 0, 6))
            (d / "level").write_bytes(shaders + chunk(lc.FS_L_VISUALS, chunk(0, v0)))
            (d / "level.geom").write_bytes(geom_bytes(False, ib_indices=(0, 1, 2, 1, 2, 4)))
            (d / "level.geomx").write_bytes(geom_bytes(False))
            cat = lc.parse_level_sources(d)
            with self.assertRaises(lc.CatalogError):
                lc.check_ranges(cat)

    def test_window_exceeds_visual_icount_fails(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 1) + b"sh\0")
            v0 = visual((11, 0), gcontainer(0, 0, 4, 0, 0, 3) + chunk(lc.OGF_SWICONTAINER, struct.pack("<I", 0)))
            (d / "level").write_bytes(shaders + chunk(lc.FS_L_VISUALS, chunk(0, v0)))
            (d / "level.geom").write_bytes(geom_bytes(True, wins=((0, 2, 4),)))
            (d / "level.geomx").write_bytes(geom_bytes(False))
            cat = lc.parse_level_sources(d)
            with self.assertRaises(lc.CatalogError):
                lc.check_ranges(cat)

    def test_window_nvert_exceeds_vcount_fails(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 1) + b"sh\0")
            v0 = visual((11, 0), gcontainer(0, 0, 4, 0, 0, 6) + chunk(lc.OGF_SWICONTAINER, struct.pack("<I", 0)))
            (d / "level").write_bytes(shaders + chunk(lc.FS_L_VISUALS, chunk(0, v0)))
            (d / "level.geom").write_bytes(geom_bytes(True, wins=((0, 2, 5),)))
            (d / "level.geomx").write_bytes(geom_bytes(False))
            cat = lc.parse_level_sources(d)
            with self.assertRaises(lc.CatalogError):
                lc.check_ranges(cat)

    def test_window_index_exceeds_nvert_fails(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 1) + b"sh\0")
            v0 = visual((11, 0), gcontainer(0, 0, 4, 0, 0, 6) + chunk(lc.OGF_SWICONTAINER, struct.pack("<I", 0)))
            (d / "level").write_bytes(shaders + chunk(lc.FS_L_VISUALS, chunk(0, v0)))
            (d / "level.geom").write_bytes(geom_bytes(True, wins=((0, 2, 3),)))
            (d / "level.geomx").write_bytes(geom_bytes(False))
            cat = lc.parse_level_sources(d)
            with self.assertRaises(lc.CatalogError):
                lc.check_ranges(cat)

    def test_zero_tri_window_preserved(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 1) + b"sh\0")
            v0 = visual((11, 0), gcontainer(0, 0, 4, 0, 0, 6) + chunk(lc.OGF_SWICONTAINER, struct.pack("<I", 0)))
            (d / "level").write_bytes(shaders + chunk(lc.FS_L_VISUALS, chunk(0, v0)))
            (d / "level.geom").write_bytes(geom_bytes(True, wins=((0, 0, 0), (0, 2, 4))))
            (d / "level.geomx").write_bytes(geom_bytes(False))
            cat = lc.parse_level_sources(d)
            lc.check_ranges(cat)
            _, _, _, windows, zero_tri = lc.geometry_digest(cat)
            self.assertEqual(windows, 2)
            self.assertEqual(zero_tri, 1)

    def test_shader_count_nul_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 2) + b"shader_a\0")
            v0 = visual((0, 0), gcontainer(0, 0, 4, 0, 0, 6))
            (d / "level").write_bytes(shaders + chunk(lc.FS_L_VISUALS, chunk(0, v0)))
            (d / "level.geom").write_bytes(geom_bytes(False))
            (d / "level.geomx").write_bytes(geom_bytes(False))
            with self.assertRaises(lc.CatalogError):
                lc.parse_level_sources(d)

    def test_visual_shader_id_oob_fails(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            shaders = chunk(lc.FS_L_SHADERS, struct.pack("<I", 1) + b"shader_a\0")
            v0 = visual((0, 1), gcontainer(0, 0, 4, 0, 0, 6))
            (d / "level").write_bytes(shaders + chunk(lc.FS_L_VISUALS, chunk(0, v0)))
            (d / "level.geom").write_bytes(geom_bytes(False))
            (d / "level.geomx").write_bytes(geom_bytes(False))
            cat = lc.parse_level_sources(d)
            with self.assertRaises(lc.CatalogError):
                lc.check_ranges(cat)

    def test_decl_violations_fail(self):
        bad_cases = [
            ([(1, 0, 2, 0, 0, 0)], (0xFF, 0, 17, 0, 0, 0)),      # non-zero stream
            ([(0, 0, 2, 1, 0, 0)], (0xFF, 0, 17, 0, 0, 0)),      # non-zero method
            ([(0, 0, 99, 0, 0, 0)], (0xFF, 0, 17, 0, 0, 0)),     # bad type
            ([(0, 0, 2, 0, 14, 0)], (0xFF, 0, 17, 0, 0, 0)),     # bad usage
            ([(0, 4, 2, 0, 0, 0)], (0xFF, 0, 17, 0, 0, 0)),      # non-contiguous offset
            (VB_ELEMS, (0xFF, 0, 0, 0, 0xFF, 0)),                # malformed sentinel
            ([], (0xFF, 0, 17, 0, 0, 0)),                        # empty decl
        ]
        for elems, sent in bad_cases:
            buf = decl(elems, sentinel=sent)
            with self.assertRaises(lc.CatalogError):
                lc.parse_decl(buf, 0)

    def test_bad_chunks_and_ambiguity_fail(self):
        swi_payload = struct.pack("<5I", 0, 0, 0, 0, 1) + struct.pack("<IHH", 0, 2, 4)
        bad_visuals = [
            visual((0, 0), chunk(lc.OGF_GCONTAINER, b"\x00" * 28)),
            visual((0, 0), gcontainer(0, 0, 4, 0, 0, 6) + chunk(lc.OGF_SWICONTAINER, b"\x00" * 8)),
            visual((0, 0), gcontainer(0, 0, 4, 0, 0, 6) + chunk(lc.OGF_SWIDATA, swi_payload + b"\x00")),
            visual((0, 0), gcontainer(0, 0, 4, 0, 0, 6) + chunk(lc.OGF_SWIDATA, swi_payload)
                   + chunk(lc.OGF_SWICONTAINER, struct.pack("<I", 0))),
            visual((0, 0), chunk(lc.OGF_SWIDATA, swi_payload)),
        ]
        for v in bad_visuals:
            with self.assertRaises(lc.CatalogError):
                lc.parse_visual(v, 0, [[(0, 2, 4)]])
        with self.assertRaises(lc.CatalogError):
            lc.iter_chunks(chunk(lc.COMPRESS_MARK | lc.FS_L_VB, b""), "compressed")


class PrivateSourceTests(unittest.TestCase):
    def test_cordon_parse(self):
        if PRIVATE_DIR is None or not all((PRIVATE_DIR / n).is_file() for n in ("level", "level.geom", "level.geomx")):
            self.skipTest("LEVEL_CATALOG_DIR not set or private level sources not present")
        cat = lc.parse_level_sources(PRIVATE_DIR)
        g, normal, alternate, windows, zero_tri = lc.geometry_digest(cat)
        lc.check_ranges(cat)
        self.assertEqual(cat["shader_count"], 549)
        self.assertEqual(len(cat["visuals"]), 16513)
        print(f"\nCordon: shaders={cat['shader_count']} visuals={len(cat['visuals'])} "
              f"normal={normal} alternate={alternate} windows={windows} "
              f"zero_tri_windows={zero_tri}")
        print(f"Cordon: materials={cat['materials_hash']} geometry={g}")


if __name__ == "__main__":
    unittest.main()
