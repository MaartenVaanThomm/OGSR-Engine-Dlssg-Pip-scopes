#!/usr/bin/env python3
"""Synthetic CPU tests for gbuffer.py. No private data, paths or shader text is
copied or named here; every dump is generated into a temp directory.

Author: Qwen 3.8 Flash (OpenAI)
"""

import json
import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np

import gbuffer as gb

W, H = 4, 2
PIX = W * H

# IEEE-754 half bit patterns reused by the mutations.
H_ZERO = 0x0000
H_ONE = 0x3C00     # half 1.0
H_1_5 = 0x3E00     # half 1.5
H_NAN = 0x7E00     # half NaN

NORMALS = [(0, 0, 1), (1, 0, 0), (0, 1, 0), (-1, 0, 0),
           (0, -1, 0), (0, 0, -1), (-0.577, -0.577, -0.577), (0.577, 0.577, 0.577)]

TAA_MAIN = {"aa_mode": "taa", "jitter_valid": True, "jitter_px": [0.1, -0.2],
            "jitter_ndc": [4e-05, -8e-05], "jitter_phase": 3.5}
TAA_PIP = {"aa_mode": "none", "jitter_valid": False, "jitter_px": [0, 0],
           "jitter_ndc": [0, 0], "jitter_phase": -1}


def patch_half(data, idx, bits):
    b = bytearray(data)
    b[idx * 2:idx * 2 + 2] = struct.pack("<H", bits)
    return bytes(b)


def position_bytes(bg=()):
    """Valid foreground pixels; indices in `bg` become all-zero background pixels."""
    out = bytearray()
    for i in range(PIX):
        if i in bg:
            out += struct.pack("<4H", 0, 0, 0, 0)
            continue
        ox, oy = gb.pack_oct_normal(NORMALS[i % len(NORMALS)])
        bits = gb.pack_hemi_mtl_bits((i * 31) % 256, (i * 7) % 32)
        out += struct.pack("<2e", ox, oy) + struct.pack("<e", 0.5 + 0.1 * i) \
            + struct.pack("<H", gb.f32_bits_to_half_words(bits))
    return bytes(out)


def color_bytes():
    return b"".join(struct.pack("<4B", (i * 7) % 256, 255 - i, (i * 29) % 256, (i * 31) % 256)
                    for i in range(PIX))


def depth_bytes(stencil=1, bg=()):
    out = bytearray()
    for i in range(PIX):
        st = 0 if i in bg else stencil
        out += struct.pack("<I", (st << 24) | (1000 + i))
    return bytes(out)


def velocity_bytes():
    return b"\x00\x00\x80\xbf" * PIX


def dump_record(frame, view, seq, stage, role, fmt, data, taa, device, hreset=0):
    bpp, comps, bits, numeric = gb.FORMATS[fmt]
    rec = {
        "kind": "dump", "play_frame": frame, "device_frame": device, "view": view, "seq": seq,
        "stage": stage, "role": role, "width": W, "height": H, "format": fmt,
        "bytes_per_pixel": bpp, "components": comps, "component_bits": bits, "numeric": numeric,
        "array_slice0": False, "byte_size": len(data),
        "file": f"f{frame}_{view}_{seq:02d}_{stage}_{role}.raw",
        "fnv1a64": f"{gb.fnv1a64(data):016x}", "taa": taa, "history_reset_pending": hreset,
        "render_size": [W, H], "display_size": [W, H],
    }
    return rec, data


def error_record(frame, view, stage, role, reason, detail=""):
    return ({"kind": "error", "play_frame": frame, "view": view, "stage": stage, "role": role,
             "reason": reason, "detail": detail},)


def base_entries():
    """Manifest order: f1 main (velocity + an extra stage allowed), f2 pip (with the
    tolerated velocity error) BEFORE f2 main."""
    return [
        dump_record(1, "main", 0, "gbuffer", "position", "r16g16b16a16_float", position_bytes(), TAA_MAIN, 10),
        dump_record(1, "main", 1, "gbuffer", "color", "r8g8b8a8_unorm", color_bytes(), TAA_MAIN, 10),
        dump_record(1, "main", 2, "gbuffer", "depth", "d24_unorm_s8_uint", depth_bytes(), TAA_MAIN, 10),
        dump_record(1, "main", 3, "gbuffer", "velocity", "r16g16_float", velocity_bytes(), TAA_MAIN, 10),
        dump_record(1, "main", 4, "pre_aa", "depth", "d24_unorm_s8_uint", depth_bytes(), TAA_MAIN, 10),
        dump_record(2, "pip", 0, "gbuffer", "position", "r16g16b16a16_float", position_bytes(), TAA_PIP, 20, -1),
        dump_record(2, "pip", 1, "gbuffer", "color", "r8g8b8a8_unorm", color_bytes(), TAA_PIP, 20, -1),
        dump_record(2, "pip", 2, "gbuffer", "depth", "d24_unorm_s8_uint", depth_bytes(), TAA_PIP, 20, -1),
        error_record(2, "pip", "gbuffer", "velocity", "velocity_unbound_pip"),
        dump_record(2, "main", 0, "gbuffer", "position", "r16g16b16a16_float",
                    position_bytes(bg=(PIX - 1,)), TAA_MAIN, 20),
        dump_record(2, "main", 1, "gbuffer", "color", "r8g8b8a8_unorm", color_bytes(), TAA_MAIN, 20),
        dump_record(2, "main", 2, "gbuffer", "depth", "d24_unorm_s8_uint",
                    depth_bytes(bg=(PIX - 1,)), TAA_MAIN, 20),
    ]


def run_header(frames=(1, 2)):
    return {"kind": "run", "schema": 1, "tool": "r4_attachment_dump", "byte_budget": 1 << 30,
            "frames": list(frames)}


def make_dump(d: Path, entries=None, frames=(1, 2), header=None, text_mutate=None):
    """Write raw plane files + manifest.jsonl into d."""
    d.mkdir(parents=True, exist_ok=True)
    entries = base_entries() if entries is None else entries
    lines = [json.dumps(header or run_header(frames), separators=(",", ":"))]
    for rec, *data in entries:
        if data:
            (d / rec["file"]).write_bytes(data[0])
        lines.append(json.dumps(rec, separators=(",", ":")))
    text = "\n".join(lines) + "\n"
    if text_mutate:
        text = text_mutate(text)
    (d / "manifest.jsonl").write_text(text, encoding="utf-8")
    return d


def replace_plane(entries, view, role, mutate):
    i = next(k for k, (r, *_ ) in enumerate(entries)
             if r["kind"] == "dump" and r["view"] == view and r["stage"] == "gbuffer" and r["role"] == role)
    rec, data = entries[i]
    data = mutate(data)
    entries[i] = (dict(rec, fnv1a64=f"{gb.fnv1a64(data):016x}"), data)
    return i


def analyze(entries=None, frames=(1, 2), pip=(2,), size=(W, H), header=None, text_mutate=None):
    with tempfile.TemporaryDirectory() as td:
        d = make_dump(Path(td) / "dump", entries, frames, header, text_mutate)
        return gb.analyze_dump(d, list(frames), list(pip), tuple(size))


def codes(rep):
    return [f["code"] for f in rep["failures"]]


def with_entries(mutate):
    e = base_entries()
    mutate(e)
    return e


# ----------------------------------------------------------------------------- decoders
class PackedWordTests(unittest.TestCase):
    def test_hardcoded_packed_words(self):
        # Independently computed float32 bit words for (hemi_code, material_code):
        # 0x40000000 | hemi<<13 | mtl<<21, plus the exponent guard bit 26 when bit 25
        # (material bit 4) is clear, plus the sign bit 31 when material >= 16.
        self.assertEqual(gb.pack_hemi_mtl_bits(175, 31), 0xC3F5E000)
        self.assertEqual(gb.pack_hemi_mtl_bits(255, 17), 0xC23FE000)
        self.assertEqual(gb.pack_hemi_mtl_bits(128, 5), 0x44B00000)
        self.assertEqual(gb.pack_hemi_mtl_bits(0, 0), 0x44000000)
        self.assertEqual(gb.pack_hemi_mtl_bits(255, 0), 0x441FE000)

    def test_hardcoded_word_decode(self):
        bits = np.array([0xC3F5E000, 0xC23FE000, 0x44B00000, 0x44000000], dtype=np.uint32)
        hc, mc = gb.decode_hemi_mtl(bits)
        self.assertEqual(list(hc), [175, 255, 128, 0])
        self.assertEqual(list(mc), [31, 17, 5, 0])
        self.assertAlmostEqual(float(gb.hemi_value(hc)[0]), 175 / 254.8, places=9)
        self.assertAlmostEqual(float(gb.mtl_value(mc)[1]), 17 / 31 * 1.333333333, places=9)
        self.assertAlmostEqual(float(gb.hemi_value(np.array([255]))[0]), 255.0 / 254.8, places=9)

    def test_hemisphere_material_sign_handling(self):
        # Material >= 16 stores the word negative (bit 31); material < 16 carries the
        # exponent guard in bit 26 instead. The word must survive the half round-trip.
        for code in range(32):
            bits = gb.pack_hemi_mtl_bits(100, code)
            self.assertEqual((bits >> 31) & 1, 1 if code >= 16 else 0)
            self.assertEqual((bits >> 26) & 1, 1 if code < 16 else 0)
            half_bits = gb.f32_bits_to_half_words(bits)
            widened = struct.unpack("<I", struct.pack("<f", struct.unpack("<e",
                              struct.pack("<H", half_bits))[0]))[0]
            self.assertEqual(widened, bits)
            hc, mc = gb.decode_hemi_mtl(np.array([widened], dtype=np.uint32))
            self.assertEqual(int(mc[0]), code)
            self.assertEqual(int(hc[0]), 100)

    def test_packed_structure_counts(self):
        good = np.array([gb.pack_hemi_mtl_bits(9, 20)], dtype=np.uint32)
        self.assertEqual(sum(gb.packed_structure_counts(good).values()), 0)
        bad = np.array([0x3F800000], dtype=np.uint32)  # widened half 1.0
        counts = gb.packed_structure_counts(bad)
        self.assertEqual(counts["must_be_set_clear"], 1)
        self.assertEqual(counts["exponent_all_ones"], 1)


class OctNormalTests(unittest.TestCase):
    def test_roundtrip_all_octants_and_axes(self):
        dirs = NORMALS + [(0.6, -0.8, 0.0), (-0.25, 0.5, -0.75), (1, 1, 1), (-1, 1, -1),
                          (0, -1, -1), (-1, 0, 1)]
        xy = np.array([gb.pack_oct_normal(n) for n in dirs], dtype=np.float64)
        self.assertTrue(((xy >= 0.0) & (xy <= 1.0)).all())
        n, ln = gb.decode_oct_normal(xy)
        for i, d in enumerate(dirs):
            m = (d[0] ** 2 + d[1] ** 2 + d[2] ** 2) ** 0.5
            self.assertAlmostEqual(float(n[i, 0]), d[0] / m, places=9)
            self.assertAlmostEqual(float(n[i, 1]), d[1] / m, places=9)
            self.assertAlmostEqual(float(n[i, 2]), d[2] / m, places=9)
            self.assertAlmostEqual(float(np.linalg.norm(n[i])), 1.0, places=12)

    def test_lower_hemisphere_wrap_signs(self):
        # xy values produced by the wrapped (negative z) branch must decode with z < 0
        # on both negative-axis sides.
        for d in [(-0.5, -0.5, -0.7), (-0.9, 0.1, -0.2), (0.1, -0.9, -0.2)]:
            m = (d[0] ** 2 + d[1] ** 2 + d[2] ** 2) ** 0.5
            xy = np.array([gb.pack_oct_normal(d)], dtype=np.float64)
            n, _ = gb.decode_oct_normal(xy)
            self.assertLess(float(n[0, 2]), 0.0)
            self.assertAlmostEqual(float(n[0, 0]), d[0] / m, places=6)
            self.assertAlmostEqual(float(n[0, 1]), d[1] / m, places=6)
            self.assertAlmostEqual(float(n[0, 2]), d[2] / m, places=6)
            self.assertAlmostEqual(float(np.linalg.norm(n[0])), 1.0, places=12)


class RawDecodeTests(unittest.TestCase):
    def test_position_color_depth_planes(self):
        xy, z, bits = gb.decode_position_plane(position_bytes(), PIX)
        self.assertEqual(xy.shape, (PIX, 2))
        self.assertTrue((z > 0).all())
        hc, mc = gb.decode_hemi_mtl(bits)
        self.assertEqual(list(hc[:PIX]), [(i * 31) % 256 for i in range(PIX)])
        self.assertEqual(list(mc[:PIX]), [(i * 7) % 32 for i in range(PIX)])
        codes = gb.decode_color_plane(color_bytes(), PIX)
        self.assertEqual(int(codes[2, 3]), (2 * 31) % 256)
        dc, st, fg = gb.decode_depth_plane(depth_bytes(bg=(2,)), PIX)
        self.assertTrue(bool(fg[0]) and not bool(fg[2]))
        self.assertEqual(int(dc[3]), 1003)
        self.assertEqual(int(st[0]), 1)


# ----------------------------------------------------------------------------- validation
class ValidationTests(unittest.TestCase):
    def assert_valid(self, rep):
        self.assertEqual(rep["status"], "valid", rep["failures"])
        self.assertEqual(rep["failures"], [])

    def assert_failed(self, rep, code):
        self.assertEqual(rep["status"], "invalid", rep["failures"])
        self.assertIn(code, codes(rep))

    def test_base_dump_valid(self):
        rep = analyze()
        self.assert_valid(rep)
        self.assertEqual([v["target"] for v in rep["views"]], ["f1/main", "f2/pip", "f2/main"])
        self.assertFalse(rep["parity_claimed"])
        v = rep["views"][0]
        self.assertEqual(v["pixels"], PIX)
        self.assertEqual(v["foreground_pixels"], PIX)
        p = v["planes"]["position"]
        self.assertTrue(p["raw_verified"])
        self.assertIn("0", p["mtl_code_histogram"])
        self.assertEqual(sum(p["hemi_code_histogram"].values()), PIX)
        self.assertEqual(len(v["planes"]["color"]["samples"]), 25)
        self.assertEqual(v["planes"]["depth"]["stencil_histogram"], {"1": PIX})
        self.assertEqual(sum(gb.packed_structure_counts(
            np.array([gb.pack_hemi_mtl_bits(3, 4)], dtype=np.uint32)).values()), 0)
        # background pixel in f2/main is reported, not failed
        w2 = rep["views"][2]
        self.assertEqual(w2["foreground_pixels"], PIX - 1)

    def test_other_stages_velocity_and_pip_error_allowed(self):
        self.assert_valid(analyze())  # base set already carries velocity, pre_aa and the pip error

    def test_missing_record(self):
        self.assert_failed(analyze(with_entries(lambda e: e.remove(e[11]))), "missing_record")

    def test_duplicate_record(self):
        rep = analyze(with_entries(lambda e: e.insert(11, (dict(e[10][0]), e[10][1]))))
        self.assert_failed(rep, "duplicate_record")

    def test_reordered_pip_after_main(self):
        def move(e):
            pip = e[5:9]
            e[:] = e[:5] + e[9:] + pip
        self.assert_failed(analyze(with_entries(move)), "order_violation")

    def test_reordered_roles_within_view(self):
        self.assert_failed(analyze(with_entries(lambda e: e.__setitem__(slice(0, 2), [e[1], e[0]]))),
                           "order_violation")

    def test_wrong_format(self):
        rep = analyze(with_entries(lambda e: e[1][0].update(format="r8g8b8a8_unorm_srgb",
                                                            numeric="unorm_srgb")))
        self.assert_failed(rep, "wrong_format")

    def test_size_mismatch(self):
        self.assert_failed(analyze(size=(8, 2)), "size_mismatch")

    def test_device_frame_mismatch(self):
        self.assert_failed(analyze(with_entries(lambda e: e[10][0].update(device_frame=21))),
                           "device_frame_mismatch")

    def test_jitter_mismatch(self):
        bad = dict(TAA_MAIN, jitter_px=[0.2, -0.2])
        self.assert_failed(analyze(with_entries(lambda e: e[1][0].update(taa=bad))), "jitter_mismatch")

    def test_bad_filename(self):
        self.assert_failed(analyze(with_entries(lambda e: e[0][0].update(file="evil.raw"))),
                           "dump_record_invalid")

    def test_byte_size_inconsistent(self):
        e = with_entries(lambda x: x[0][0].update(byte_size=x[0][0]["byte_size"] - 4))
        self.assert_failed(analyze(e), "dump_record_invalid")

    def test_array_slice0(self):
        self.assert_failed(analyze(with_entries(lambda e: e[0][0].update(array_slice0=True))),
                           "array_slice0")

    def test_fnv_mismatch(self):
        # byte changed on disk without touching the manifest checksum
        entries = base_entries()
        rec, data = entries[0]
        entries[0] = (rec, patch_half(data, 3, H_1_5))
        self.assert_failed(analyze(entries), "fnv_mismatch")

    def test_file_truncated(self):
        entries = base_entries()
        rec, data = entries[1]
        entries[1] = (rec, data[:-4])
        self.assert_failed(analyze(entries), "file_truncated")

    def test_file_oversize(self):
        entries = base_entries()
        rec, data = entries[2]
        entries[2] = (rec, data + b"\x00\x00\x00\x00")
        self.assert_failed(analyze(entries), "file_oversize")

    def test_nonfinite_float(self):
        entries = base_entries()
        replace_plane(entries, "pip", "position", lambda d: patch_half(d, 2, H_NAN))  # z of pixel 0
        self.assert_failed(analyze(entries), "nonfinite_float")

    def test_oct_out_of_range(self):
        entries = base_entries()
        replace_plane(entries, "pip", "position", lambda d: patch_half(d, 1, H_1_5))  # oy of pixel 0
        self.assert_failed(analyze(entries), "oct_out_of_range")

    def test_view_depth_nonpositive(self):
        entries = base_entries()
        replace_plane(entries, "pip", "position", lambda d: patch_half(d, 2, H_ZERO))
        self.assert_failed(analyze(entries), "view_depth_nonpositive")

    def test_packed_word_structure(self):
        entries = base_entries()
        replace_plane(entries, "pip", "position", lambda d: patch_half(d, 3, H_ONE))
        self.assert_failed(analyze(entries), "packed_word_structure")

    def test_no_foreground(self):
        entries = base_entries()
        replace_plane(entries, "pip", "depth", lambda d: depth_bytes(stencil=0))
        self.assert_failed(analyze(entries), "no_foreground")

    def test_unexpected_gbuffer_record(self):
        rep = analyze(with_entries(lambda e: e.insert(4, dump_record(
            1, "pip", 9, "gbuffer", "color", "r8g8b8a8_unorm", color_bytes(), TAA_PIP, 10, -1))))
        self.assert_failed(rep, "unexpected_gbuffer_record")

    def test_unexpected_error_record(self):
        def sub(e):
            i = next(k for k, (r, *_ ) in enumerate(e) if r["kind"] == "error")
            e[i] = (dict(e[i][0], reason="boom"),)
        self.assert_failed(analyze(with_entries(sub)), "unexpected_error")

    def test_manifest_truncated(self):
        self.assert_failed(analyze(text_mutate=lambda t: t.rstrip("\n")), "manifest_truncated")

    def test_manifest_nan_literal(self):
        rep = analyze(text_mutate=lambda t: t.replace('"jitter_phase":3.5', '"jitter_phase":NaN'))
        self.assert_failed(rep, "manifest_bad_json")

    def test_manifest_duplicate_key(self):
        rep = analyze(text_mutate=lambda t: t.replace('"schema":1', '"schema":1,"schema":1', 1))
        self.assert_failed(rep, "manifest_bad_json")

    def test_frame_list_mismatch(self):
        self.assert_failed(analyze(header=run_header(frames=(1, 3))), "frame_list_mismatch")

    def test_pip_frame_without_records(self):
        self.assert_failed(analyze(pip=(1, 2)), "missing_record")

    def test_bad_input_raises(self):
        with tempfile.TemporaryDirectory() as td:
            with self.assertRaises(gb.InputError):
                gb.analyze_dump(Path(td), [1, 2], [3], (W, H))
            with self.assertRaises(gb.InputError):
                gb.analyze_dump(Path(td), [], [], (W, H))


# ----------------------------------------------------------------------------- CLI
class CliTests(unittest.TestCase):
    def test_main_success_then_failure(self):
        with tempfile.TemporaryDirectory() as td:
            d = make_dump(Path(td) / "dump")
            out = Path(td) / "report.json"
            rc = gb.main(["--dump", str(d), "--frames", "1,2", "--pip", "2",
                          "--size", "4x2", "--output", str(out)])
            self.assertEqual(rc, 0)
            rep = json.loads(out.read_text(encoding="utf-8"))
            self.assertEqual(rep["status"], "valid")
            self.assertFalse(rep["parity_claimed"])
            (d / "f2_pip_00_gbuffer_position.raw").write_bytes(b"\x00" * 8)
            rc = gb.main(["--dump", str(d), "--frames", "1,2", "--pip", "2",
                          "--size", "4x2", "--output", str(out)])
            self.assertEqual(rc, 1)

    def test_main_bad_size(self):
        self.assertEqual(gb.main(["--dump", ".", "--frames", "1", "--size", "0x2"]), 2)

    def test_main_bad_frames(self):
        self.assertEqual(gb.main(["--dump", ".", "--frames", "x", "--size", "4x2"]), 2)

    def test_main_pip_not_subset(self):
        with tempfile.TemporaryDirectory() as td:
            d = make_dump(Path(td) / "dump")
            self.assertEqual(gb.main(["--dump", str(d), "--frames", "1,2", "--pip", "7",
                                      "--size", "4x2", "--output", str(Path(td) / "r.json")]), 2)


if __name__ == "__main__":
    unittest.main()
