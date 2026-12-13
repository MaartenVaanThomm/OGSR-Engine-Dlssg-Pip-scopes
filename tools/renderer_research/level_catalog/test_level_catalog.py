import contextlib
import io
import struct
import tempfile
import unittest
from pathlib import Path

import level_catalog as lc

PRIVATE_DIR = Path(r"E:/Build/native-N0-20261213")


def chunk(ty, payload):
    return struct.pack("<II", ty, len(payload)) + payload


def decl(elems):
    out = b""
    for stream, offset, typ, method, usage, usage_index in elems:
        out += struct.pack("<HHBBBB", stream, offset, typ, method, usage, usage_index)
    out += struct.pack("<HHBBBB", 0xFF, 0, 0, 0, 0xFF, 0)
    return out


VB_ELEMS = [(0, 0, 2, 0, 0, 0), (0, 12, 4, 0, 3, 0)]  # FLOAT3 pos + D3DCOLOR normal, stride 16


def geom_bytes(with_swi):
    vb = struct.pack("<I", 1) + decl(VB_ELEMS) + struct.pack("<I", 4) + bytes(range(64))
    ib = struct.pack("<I", 1) + struct.pack("<I", 6) + struct.pack("<6H", 0, 1, 2, 1, 2, 3)
    out = chunk(lc.FS_L_VB, vb) + chunk(lc.FS_L_IB, ib)
    if with_swi:
        swi = struct.pack("<5I", 0, 0, 0, 0, 1) + struct.pack("<IHH", 0, 2, 4)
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
    ver = lc.fnv1a64(b"readback") if mode == "native" else "-"
    return [
        f"LEVELCAT buffer n v 0 4 16 {nvb_layout} {nvb_src} {ver}",
        f"LEVELCAT buffer n i 0 6 2 - {nib_src} {ver}",
        f"LEVELCAT buffer x v 0 4 16 {nvb_layout} {nvb_src} {ver}",
        f"LEVELCAT buffer x i 0 6 2 - {nib_src} {ver}",
    ]


def make_log(d, mode, ready, mutate=None):
    lines = [f"LEVELCAT begin native={'1' if mode == 'native' else '0'}"]
    lines += expected_buffers(mode)
    lines.append(ready)
    lines.append("LEVELCAT unload")
    if mutate:
        lines = mutate(lines)
    text = "".join(f"! 12:00:0{ i % 10 } thread-{i % 3} {l}\n" for i, l in enumerate(lines))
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
    # keep the tempdir alive for the whole module
    setUpModule.tmp = tmp


def run_cli(log, mode, out=None):
    argv = ["--log", str(log), "--level-dir", str(SRC), "--mode", mode]
    if out:
        argv += ["--output", str(out)]
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = lc.main(argv)
    return rc, buf.getvalue()


class SyntheticTests(unittest.TestCase):
    def test_native_pass(self):
        rc, out = run_cli(make_log(SRC, "native", ready_line()), "native")
        self.assertEqual(rc, 0, out)
        self.assertIn("OK", out)
        self.assertIn("windows=1", out)

    def test_r4_pass(self):
        rc, out = run_cli(make_log(SRC, "r4", ready_line()), "r4")
        self.assertEqual(rc, 0, out)

    def test_output_json(self):
        out_path = SRC / "report.json"
        rc, _ = run_cli(make_log(SRC, "native", ready_line()), "native", out_path)
        self.assertEqual(rc, 0)
        import json
        rep = json.loads(out_path.read_text())
        self.assertEqual(rep["visuals"], 2)

    def expect_fail(self, mode, mutate):
        log = make_log(SRC, mode, ready_line(), mutate)
        rc, _ = run_cli(log, mode)
        self.assertEqual(rc, 1)

    def test_duplicate_buffer_fails(self):
        self.expect_fail("native", lambda ls: ls[:1] + [ls[1]] + ls[1:])

    def test_reorder_fails(self):
        self.expect_fail("native", lambda ls: ls[:1] + [ls[2], ls[1]] + ls[3:])

    def test_truncated_fails(self):
        self.expect_fail("native", lambda ls: ls[:-1])

    def test_bad_src_hash_fails(self):
        def mut(ls):
            t = ls[1].split()
            t[7] = "0" * 16
            ls[1] = " ".join(t)
            return ls
        self.expect_fail("native", mut)

    def test_r4_verified_must_be_dash(self):
        rc, _ = run_cli(make_log(SRC, "native", ready_line()), "r4")
        self.assertEqual(rc, 1)

    def test_native_verified_must_be_hex(self):
        log = make_log(SRC, "r4", ready_line())
        rc, _ = run_cli(log, "native")
        self.assertEqual(rc, 1)

    def test_wrong_mode_flag_fails(self):
        rc, _ = run_cli(make_log(SRC, "r4", ready_line()), "native")
        self.assertEqual(rc, 1)

    def test_ready_mismatch_fails(self):
        bad_ready = ready_line().replace("windows=1", "windows=4")
        self.expect_fail("native", lambda ls: [bad_ready if "ready" in l else l for l in ls])


class PrivateSourceTests(unittest.TestCase):
    def test_cordon_parse(self):
        if not all((PRIVATE_DIR / n).is_file() for n in ("level", "level.geom", "level.geomx")):
            self.skipTest("private Cordon sources not present")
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
