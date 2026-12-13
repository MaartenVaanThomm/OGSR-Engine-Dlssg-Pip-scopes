#!/usr/bin/env python3
"""Synthetic positive and negative tests for tools/renderer_research/level_live/level_live.py."""


from __future__ import annotations

import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import level_live  # noqa: E402

UINT32_MAX = 0xFFFFFFFF


def f32_to_hex(val: float) -> str:
    return f"{struct.unpack('<I', struct.pack('<f', val))[0]:08x}"


def mat_to_hex_words(mat: np.ndarray) -> list[str]:
    return [f32_to_hex(float(x)) for x in mat.astype(np.float32).ravel()]


def vp_for(play: int) -> np.ndarray:
    mat = np.eye(4, dtype=np.float32)
    mat[0, 3] = float(play) * 0.5
    mat[1, 3] = float(play) * -0.25
    mat[2, 3] = 1.0 + float(play) * 0.01
    return mat


def make_draws(count: int) -> list[tuple[int, ...]]:
    return [
        (i, 100 + i, 10 + (i % 7), 0, 0, 32, 10 * i, 50, 3 * i, 30) for i in range(count)
    ]


def view_line(dev: int, play: int, view: str, sector: int, gen: int, w: int, h: int,
              draws: list[tuple[int, ...]], vp: np.ndarray, digest: str | None = None) -> str:
    if digest is None:
        digest = level_live.fnv1a64_words(draws)
    vp_str = " ".join(mat_to_hex_words(vp))
    return (
        f"LEVELIVE view {dev} {play} {view} {sector} {gen} {w} {h} {len(draws)} {digest} {vp_str}"
    )


def present_line(dev: int, play: int, main: list[tuple[int, ...]] | None,
                 pip: list[tuple[int, ...]] | None, main_digest: str | None = None,
                 pip_digest: str | None = None) -> str:
    md = main_digest if main_digest is not None else (
        level_live.fnv1a64_words(main) if main is not None else "-")
    pd = pip_digest if pip_digest is not None else (
        level_live.fnv1a64_words(pip) if pip is not None else "-")
    mc = len(main) if main is not None else 0
    pc = len(pip) if pip is not None else 0
    return f"LEVELIVE present {dev} {play} {mc} {md} {pc} {pd} import=0"


def write_sample(dump_root: Path, play: int, view: str, w: int, h: int,
                 draws: list[tuple[int, ...]], corrupt_depth: bool = False,
                 corrupt_pixels: bool = False, fg_depth_one: bool = False,
                 raw_scale: float = 1.0) -> None:
    d = dump_root / f"f{play}"
    d.mkdir(parents=True, exist_ok=True)
    issued = "".join(" ".join(str(v) for v in row) + "\n" for row in draws)
    (d / f"{view}.issued").write_bytes(issued.encode("ascii"))
    id_arr = np.zeros((h, w), dtype="<u4")
    color_arr = np.zeros((h, w), dtype="<u4")
    depth_arr = np.ones((h, w), dtype="<f4")
    if draws:
        id_arr[0, 0] = np.uint32(draws[0][1] + 1)
        color_arr[0, 0] = np.uint32(draws[0][2] | 0xFF000000)
        depth_arr[0, 0] = np.float32(1.0 if fg_depth_one else 0.5)
    if corrupt_depth and draws:
        depth_arr[0, 0] = np.float32(np.nan)
    if corrupt_pixels:
        color_arr[0, 0] = np.uint32(0xFF000001)
    if raw_scale != 1.0:
        (d / f"{view}.id.raw").write_bytes(id_arr.tobytes()[: int(len(id_arr.tobytes()) * raw_scale)])
        (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
        (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())
        return
    (d / f"{view}.id.raw").write_bytes(id_arr.tobytes())
    (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
    (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())


def build_run(root: Path, name: str, plays: range, sampled: tuple[int, ...],
              pip_plays: frozenset[int] = frozenset(), with_present: bool = True,
              w: int = 4, h: int = 4, gen: int = 7, dev0: int = 100) -> tuple[Path, Path]:
    """Build a synthetic run: ALL plays logged, only `sampled` on disk.

    pip_plays get a pip view plus pip sample files; other sampled plays are
    main-only. Returns (log_path, dump_root).
    """
    log_path = root / f"{name}.log"
    dump_root = root / f"{name}_dump"
    dump_root.mkdir(parents=True, exist_ok=True)
    lines: list[str] = []
    dev = dev0
    for play in plays:
        main_draws = make_draws(2 + (play % 2))
        has_pip = play in pip_plays
        pip_draws = make_draws(1) if has_pip else None
        vp_main = vp_for(play)
        vp_pip = vp_for(play + 1000)
        if play in sampled:
            write_sample(dump_root, play, "main", w, h, main_draws)
            if has_pip:
                write_sample(dump_root, play, "pip", w, h, pip_draws or [])
        if has_pip and pip_draws is not None:
            lines.append(view_line(dev, play, "pip", -1, gen, w, h, pip_draws, vp_pip))
        lines.append(view_line(dev, play, "main", 5, gen, w, h, main_draws, vp_main))
        if with_present:
            lines.append(present_line(dev, play, main_draws, pip_draws))
        dev += 1
    log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return log_path, dump_root


def build_realistic_pair(root: Path) -> tuple[Path, Path, Path, Path]:
    """5 plays (0..4), only plays 1 and 3 sampled; play 1 pip+main, play 3
    main-only; the R4 control log has view rows but no LEVELIVE present."""
    plays = range(0, 5)
    sampled = (1, 3)
    pip_plays = frozenset({1})
    log, dump = build_run(root, "native", plays, sampled, pip_plays, with_present=True)
    olog, odump = build_run(root, "control", plays, sampled, pip_plays, with_present=False)
    return log, dump, olog, odump


def build_control_copy(root: Path, native_log: Path, native_dump: Path,
                       name: str = "control") -> tuple[Path, Path]:
    import shutil
    log_path = root / f"{name}.log"
    dump_root = root / f"{name}_dump"
    text = native_log.read_text(encoding="utf-8")
    # R4 control: strip every LEVELIVE present row.
    text = "\n".join(
        l for l in text.splitlines() if not l.startswith("LEVELIVE present")
    ) + "\n"
    log_path.write_text(text, encoding="utf-8")
    if dump_root.exists():
        shutil.rmtree(dump_root)
    shutil.copytree(native_dump, dump_root)
    return log_path, dump_root


def issue_line(dev: int, view: str, selected: int, digest: str, progressive: int,
               prog_digest: str, submitted: int) -> str:
    return (f"LEVELISSUE {dev} {view} {selected} {digest} {progressive} "
            f"{prog_digest} {submitted}")


def lod_line(dev: int, view: str, progressive: int, prog_digest: str) -> str:
    return f"LEVELLOD {dev} {view} {progressive} {prog_digest}"


def view_rows_from_log(log: Path) -> list[tuple[int, str, int, str]]:
    """(dev, view, draws, digest) for every LEVELIVE view row, in log order."""
    rows: list[tuple[int, str, int, str]] = []
    for line in log.read_text(encoding="utf-8").splitlines():
        parts = level_live.strip_log_prefix(line).split()
        if len(parts) >= 11 and parts[0] == "LEVELIVE" and parts[1] == "view":
            rows.append((int(parts[2]), parts[4], int(parts[9]), parts[10]))
    return rows


def append_issues(log: Path, progressive: int = 2, submitted_extra: int = 5) -> None:
    """Append one matching LEVELISSUE row per view row, in the same order."""
    prog_digest = level_live.fnv1a64_words(make_draws(progressive))
    lines = log.read_text(encoding="utf-8").splitlines()
    extra = []
    for dev, view, draws, digest in view_rows_from_log(log):
        extra.append(issue_line(dev, view, draws, digest, progressive, prog_digest,
                                draws + progressive + submitted_extra))
    log.write_text("\n".join(lines + extra) + "\n", encoding="utf-8")


def append_lods(log: Path, progressive: int = 2) -> None:
    """Append one matching LEVELLOD row per view row, in the same order."""
    prog_digest = level_live.fnv1a64_words(make_draws(progressive))
    lines = log.read_text(encoding="utf-8").splitlines()
    extra = [lod_line(dev, view, progressive, prog_digest)
             for dev, view, _, _ in view_rows_from_log(log)]
    log.write_text("\n".join(lines + extra) + "\n", encoding="utf-8")


class LevelLiveTests(unittest.TestCase):
    def run_cli(self, *argv: str) -> int:
        return level_live.main(list(argv))

    def run_cli_json(self, *argv: str) -> tuple[int, dict]:
        argv = list(argv)
        rc = self.run_cli(*argv)
        if "--output" in argv:
            out = Path(argv[argv.index("--output") + 1])
            return rc, json.loads(out.read_text())
        return rc, {}

    # ---- positive ----

    def test_vp_hex8_big_endian_bits(self):
        words = ["3f800000"] + ["00000000"] * 15
        m = level_live.hex_words_to_f32(words)
        self.assertIsNotNone(m)
        self.assertEqual(float(m[0, 0]), 1.0)
        nan_words = ["7fc00000"] + ["00000000"] * 15
        m2 = level_live.hex_words_to_f32(nan_words)
        self.assertTrue(np.isnan(m2[0, 0]))

    def test_realistic_sparse_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = build_realistic_pair(root)
            out = root / "report.json"
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--other-log", str(olog), "--other-dump", str(odump),
                              "--frames", "1,3", "--last", "4", "--output", str(out))
            self.assertEqual(rc, 0, out.read_text())
            report = json.loads(out.read_text())
            self.assertTrue(report["ok"])
            self.assertEqual(report["frames"], [1, 3])
            # 5 plays logged in each run, all compared in pair mode.
            self.assertEqual(len(report["primary"]["view_rows"]), 6)  # 5 main + 1 pip
            self.assertEqual(len(report["other"]["view_rows"]), 6)
            self.assertEqual(len(report["primary"]["presents"]), 5)
            self.assertEqual(len(report["other"]["presents"]), 0)

    def test_single_run_main_only_samples(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0, 2))
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "0,2", "--last", "2")
            self.assertEqual(rc, 0)

    def test_prefixed_lines_accepted(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            lines = [
                f"[13.12.2026 10:00:00.123] [thread] {l}" if l.startswith("LEVELIVE") else l
                for l in log.read_text().splitlines()
            ]
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 0)

    def test_uint32max_edges_with_loading_gaps(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            text = log.read_text()
            # Loading-gap UINT32_MAX frames at the edges may skip device numbers.
            lead = (view_line(90, UINT32_MAX, "main", -1, 7, 4, 4, [], vp_for(0)) + "\n"
                    + present_line(90, UINT32_MAX, [], None) + "\n"
                    + view_line(95, UINT32_MAX, "main", -1, 7, 4, 4, [], vp_for(0)) + "\n"
                    + present_line(95, UINT32_MAX, [], None) + "\n")
            trail = (view_line(200, UINT32_MAX, "main", -1, 7, 4, 4, [], vp_for(0)) + "\n"
                     + present_line(200, UINT32_MAX, [], None) + "\n")
            log.write_text(lead + text + trail)
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 0)

    # ---- bug 1: disk samples vs log, present placement, control presents ----

    def test_extra_sample_folder_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0, 2))
            (dump / "f1").mkdir()  # not a sampled frame
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,2")
            self.assertEqual(rc, 1)

    def test_missing_pip_files_when_pip_logged_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,), frozenset({0}))
            for ext in ("id.raw", "color.raw", "depth.raw", "issued"):
                (dump / "f0" / f"pip.{ext}").unlink()
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_pip_files_on_main_only_sample_fail(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0, 1), frozenset({0}))
            # play 1 is main-only; planting pip files there must fail.
            write_sample(dump, 1, "pip", 4, 4, make_draws(1))
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,1")
            self.assertEqual(rc, 1)

    def test_present_in_control_log_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = build_realistic_pair(root)
            olog, odump = build_control_copy(root, log, dump)
            # R4 control must reject any LEVELIVE present row.
            olog.write_text(olog.read_text() + present_line(100, 0, make_draws(2), None) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--other-log", str(olog), "--other-dump", str(odump),
                              "--frames", "1,3", "--last", "4")
            self.assertEqual(rc, 1)

    def test_present_before_main_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,), frozenset({0}))
            lines = log.read_text().splitlines()
            # frame dev 100: [pip view, main view, present]; move present before main.
            self.assertTrue(lines[1].startswith("LEVELIVE view") and " main " in lines[1])
            lines[1], lines[2] = lines[2], lines[1]
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_duplicate_present_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            lines = log.read_text().splitlines()
            dup = next(l for l in lines if l.startswith("LEVELIVE present 100"))
            lines.insert(lines.index(dup) + 1, dup)
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    # ---- bug 2: VP hex8 bit strings ----

    def test_vp_nan_7fc00000_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0, 1))
            lines = []
            for line in log.read_text().splitlines():
                if line.startswith("LEVELIVE view") and " main " in line:
                    parts = line.split()
                    parts[11] = "7fc00000"
                    line = " ".join(parts)
                lines.append(line)
            log.write_text("\n".join(lines) + "\n")
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0,1", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("nonfinite_vp" in e for e in report["errors"]))

    # ---- bug 3: chronology, pip match, generation, contiguity ----

    def test_duplicate_main_play_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0,))
            lines = log.read_text().splitlines()
            main0 = next(l for l in lines if l.startswith("LEVELIVE view") and " main " in l)
            lines.append(main0)  # same play 0 again at the end
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_reordered_main_play_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0, 2))
            lines = log.read_text().splitlines()
            mains = [i for i, l in enumerate(lines)
                     if l.startswith("LEVELIVE view") and " main " in l]
            p1 = lines[mains[1]].split()
            p2 = lines[mains[2]].split()
            p1[3], p2[3] = p2[3], p1[3]  # swap play 1 and 2 -> out of order
            lines[mains[1]] = " ".join(p1)
            lines[mains[2]] = " ".join(p2)
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,2")
            self.assertEqual(rc, 1)

    def test_pip_play_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,), frozenset({0}))
            lines = log.read_text().splitlines()
            pip = next(l for l in lines if l.startswith("LEVELIVE view") and " pip " in l)
            parts = pip.split()
            parts[3] = str(int(parts[3]) + 1)
            lines[lines.index(pip)] = " ".join(parts)
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_zero_generation_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,), gen=0)
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_noncontiguous_dev_inside_span_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 4), (0,))
            lines = log.read_text().splitlines()
            # Drop the whole dev-102 frame (play 2); no --last so only the
            # device-contiguity check can fire.
            kept = [l for l in lines if not l.startswith("LEVELIVE view 102") and not l.startswith("LEVELIVE present 102")]
            log.write_text("\n".join(kept) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_gapless_main_required_with_last(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 4), (0, 3))
            lines = log.read_text().splitlines()
            kept = [l for l in lines if not l.startswith("LEVELIVE view 102") and not l.startswith("LEVELIVE present 102")]
            log.write_text("\n".join(kept) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "0,3", "--last", "3")
            self.assertEqual(rc, 1)

    # ---- bug 4: canonical fields, receipt rules, pixel rules ----

    def test_noncanonical_uint_field_fails(self):
        for bad in ("007", "4294967296", "+5"):
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump = build_run(root, "native", range(0, 2), (0,))
                lines = log.read_text().splitlines()
                parts = lines[0].split()
                parts[2] = bad  # dev field
                lines[0] = " ".join(parts)
                log.write_text("\n".join(lines) + "\n")
                rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
                self.assertEqual(rc, 1, bad)

    def test_bad_sector_fails(self):
        for bad in ("-2", "4294967296", "abc"):
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump = build_run(root, "native", range(0, 2), (0,))
                lines = log.read_text().splitlines()
                parts = lines[0].split()
                parts[5] = bad
                lines[0] = " ".join(parts)
                log.write_text("\n".join(lines) + "\n")
                rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
                self.assertEqual(rc, 1, bad)

    def test_non_dense_receipt_ordinal_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            draws = make_draws(2)
            shifted = [(i + 1,) + row[1:] for i, row in enumerate(draws)]
            issued = "".join(" ".join(str(v) for v in row) + "\n" for row in shifted)
            (dump / "f0" / "main.issued").write_bytes(issued.encode("ascii"))
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_out_of_range_visual_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            draws = [(0, UINT32_MAX, 10, 0, 0, 32, 0, 50, 0, 30)]
            # Keep the log consistent: 1 draw, matching digest.
            lines = log.read_text().splitlines()
            main0 = next(i for i, l in enumerate(lines)
                         if l.startswith("LEVELIVE view") and " main " in l)
            parts = lines[main0].split()
            parts[9] = "1"
            parts[10] = level_live.fnv1a64_words(draws)
            lines[main0] = " ".join(parts)
            pres = next(i for i, l in enumerate(lines) if l.startswith("LEVELIVE present 100"))
            pparts = lines[pres].split()
            pparts[4] = "1"
            pparts[5] = parts[10]
            lines[pres] = " ".join(pparts)
            log.write_text("\n".join(lines) + "\n")
            issued = " ".join(str(v) for v in draws[0]) + "\n"
            (dump / "f0" / "main.issued").write_bytes(issued.encode("ascii"))
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("out_of_range_visual" in e for e in report["errors"]))

    def test_material_over_24_bits_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            draws = [(0, 100, 0x1000000, 0, 0, 32, 0, 50, 0, 30)]
            lines = log.read_text().splitlines()
            main0 = next(i for i, l in enumerate(lines)
                         if l.startswith("LEVELIVE view") and " main " in l)
            parts = lines[main0].split()
            parts[9] = "1"
            parts[10] = level_live.fnv1a64_words(draws)
            lines[main0] = " ".join(parts)
            pres = next(i for i, l in enumerate(lines) if l.startswith("LEVELIVE present 100"))
            pparts = lines[pres].split()
            pparts[4] = "1"
            pparts[5] = parts[10]
            lines[pres] = " ".join(pparts)
            log.write_text("\n".join(lines) + "\n")
            issued = " ".join(str(v) for v in draws[0]) + "\n"
            (dump / "f0" / "main.issued").write_bytes(issued.encode("ascii"))
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("material_over_24_bits" in e for e in report["errors"]))

    def test_conflicting_material_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            draws = make_draws(2)
            # Same visual as row 0 but a different material -> conflict.
            rows = [draws[0], (1, draws[0][1], draws[0][2] + 1, 0, 0, 32, 10, 50, 3, 30)]
            lines = log.read_text().splitlines()
            main0 = next(i for i, l in enumerate(lines)
                         if l.startswith("LEVELIVE view") and " main " in l)
            parts = lines[main0].split()
            parts[9] = "2"
            parts[10] = level_live.fnv1a64_words(rows)
            lines[main0] = " ".join(parts)
            pres = next(i for i, l in enumerate(lines) if l.startswith("LEVELIVE present 100"))
            pparts = lines[pres].split()
            pparts[4] = "2"
            pparts[5] = parts[10]
            lines[pres] = " ".join(pparts)
            log.write_text("\n".join(lines) + "\n")
            issued = "".join(" ".join(str(v) for v in r) + "\n" for r in rows)
            (dump / "f0" / "main.issued").write_bytes(issued.encode("ascii"))
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("conflicting_material" in e for e in report["errors"]))

    def test_foreground_depth_one_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            write_sample(dump, 0, "main", 4, 4, make_draws(2), fg_depth_one=True)
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("fg_depth_one" in e for e in report["errors"]))

    # ---- bug 5: pair robustness, no KeyError, no large rereads ----

    def test_pair_bad_primary_receipt_fails_with_json(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = build_realistic_pair(root)
            # Corrupt the primary receipt (CRLF) -> must fail via JSON report,
            # not raise KeyError in the pair block.
            issued = (dump / "f1" / "main.issued").read_bytes()
            (dump / "f1" / "main.issued").write_bytes(issued.replace(b"\n", b"\r\n"))
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--other-log", str(olog), "--other-dump", str(odump),
                                           "--frames", "1,3", "--last", "4", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertFalse(report["ok"])
            self.assertTrue(any("crlf_in_receipt" in e for e in report["errors"]))

    def test_pair_length_invalid_raw_fails_with_json(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = build_realistic_pair(root)
            # Truncate one primary raw so its length is invalid.
            write_sample(dump, 3, "main", 4, 4, make_draws(3), raw_scale=0.5)
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--other-log", str(olog), "--other-dump", str(odump),
                                           "--frames", "1,3", "--last", "4", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("raw_size_mismatch" in e for e in report["errors"]))

    # ---- carried-over regressions ----

    def test_swapped_ordering_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,), frozenset({0}))
            lines = log.read_text().splitlines()
            lines[0], lines[1] = lines[1], lines[0]  # main before pip
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_dropped_present_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            lines = [l for l in log.read_text().splitlines()
                     if not l.startswith("LEVELIVE present 101")]
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_mismatched_digest_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            good = level_live.fnv1a64_words(make_draws(2))
            log.write_text(log.read_text().replace(good, "ffffffffffffffff", 1))
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_stale_camera_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0, 1, 2))
            same = " ".join(mat_to_hex_words(vp_for(0)))
            lines = []
            for line in log.read_text().splitlines():
                if line.startswith("LEVELIVE view") and " main " in line:
                    parts = line.split()
                    parts[11:27] = same.split()
                    line = " ".join(parts)
                lines.append(line)
            log.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,1,2")
            self.assertEqual(rc, 1)

    def test_invalid_depth_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            write_sample(dump, 0, "main", 4, 4, make_draws(2), corrupt_depth=True)
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_wrong_pixels_fail_in_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = build_realistic_pair(root)
            olog, odump = build_control_copy(root, log, dump)
            write_sample(odump, 1, "main", 4, 4, make_draws(3), corrupt_pixels=True)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--other-log", str(olog), "--other-dump", str(odump),
                              "--frames", "1,3", "--last", "4")
            self.assertEqual(rc, 1)

    def test_pair_row_value_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = build_realistic_pair(root)
            olog, odump = build_control_copy(root, log, dump)
            lines = olog.read_text().splitlines()
            # Change a width on an unsampled play row in the control log.
            for i, l in enumerate(lines):
                parts = l.split()
                if l.startswith("LEVELIVE view") and len(parts) > 7 and parts[4] == "main" and parts[3] == "2":
                    parts[7] = "8"
                    lines[i] = " ".join(parts)
                    break
            olog.write_text("\n".join(lines) + "\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--other-log", str(olog), "--other-dump", str(odump),
                              "--frames", "1,3", "--last", "4")
            self.assertEqual(rc, 1)

    def test_levelive_error_import_and_r4present_fail(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            log.write_text(log.read_text() + "LEVELIVE error boom\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

            log2, dump2 = build_run(root, "native2", range(0, 2), (0,))
            log2.write_text(log2.read_text().replace("import=0", "import=1", 1))
            rc = self.run_cli("--log", str(log2), "--dump", str(dump2), "--frames", "0")
            self.assertEqual(rc, 1)

            log3, dump3 = build_run(root, "native3", range(0, 2), (0,))
            log3.write_text(log3.read_text() + "R4PRESENT something\n")
            rc = self.run_cli("--log", str(log3), "--dump", str(dump3), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_sampled_play_missing_from_log_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0, 2))
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0,2,9")
            self.assertEqual(rc, 1)

    # ---- PS7: LEVELISSUE / LEVELLOD streams ----

    def build_issue_pair(self, root: Path, with_lod: bool = False, progressive: int = 2):
        log, dump, olog, odump = build_realistic_pair(root)
        append_issues(olog, progressive=progressive)
        if with_lod:
            append_lods(olog, progressive=progressive)
            append_lods(log, progressive=progressive)
        return log, dump, olog, odump

    def run_pair(self, root, log, dump, olog, odump, *extra):
        out = root / "r.json"
        return self.run_cli_json("--log", str(log), "--dump", str(dump),
                                 "--other-log", str(olog), "--other-dump", str(odump),
                                 "--frames", "1,3", "--last", "4",
                                 "--output", str(out), *extra)

    def test_require_issue_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["ok"])
            self.assertTrue(report["issue_lod"]["require_issue"])
            self.assertFalse(report["issue_lod"]["require_lod"])
            streams = report["issue_lod"]["streams"]
            # 5 main + 1 pip view rows in the control log -> 6 issue rows there.
            self.assertEqual(streams["other"]["main"]["issue_rows"], 5)
            self.assertEqual(streams["other"]["pip"]["issue_rows"], 1)
            self.assertEqual(streams["other"]["main"]["mismatches"], 0)
            self.assertEqual(streams["primary"]["main"]["issue_rows"], 0)
            self.assertEqual(len(report["other"]["issues"]), 6)
            self.assertEqual(len(report["primary"]["issues"]), 0)

    def test_require_issue_missing_row_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            lines = olog.read_text().splitlines()
            olog.write_text("\n".join(l for l in lines if not l.startswith("LEVELISSUE 101")) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_missing" in e for e in report["errors"]))

    def test_require_issue_extra_row_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            first = next(l for l in olog.read_text().splitlines() if l.startswith("LEVELISSUE"))
            olog.write_text(olog.read_text() + first + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_extra" in e for e in report["errors"]))

    def test_require_issue_malformed_fails(self):
        bad_lines = [
            "LEVELISSUE 100 main 2",                          # too few fields
            "LEVELISSUE 100 side 2 " + "0" * 16 + " 1 " + "0" * 16 + " 9",  # bad view
            "LEVELISSUE 100 main 007 " + "0" * 16 + " 1 " + "0" * 16 + " 9",  # non-canonical
            "LEVELISSUE 100 main 4294967296 " + "0" * 16 + " 1 " + "0" * 16 + " 9",  # > uint32
            "LEVELISSUE 100 main 2 " + "A" * 16 + " 1 " + "0" * 16 + " 9",  # uppercase digest
        ]
        for bad in bad_lines:
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump, olog, odump = self.build_issue_pair(root)
                olog.write_text(olog.read_text() + bad + "\n")
                rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
                self.assertEqual(rc, 1, bad)
                self.assertTrue(
                    any("malformed_levelissue" in e for e in report["errors"]), bad)

    def test_require_issue_wrong_mode_native_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            log.write_text(log.read_text() + issue_line(100, "main", 2, "0" * 16, 1, "0" * 16, 9) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_not_allowed_in_native" in e for e in report["errors"]))

    def test_require_issue_selected_count_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELISSUE 100 main"))
            parts = lines[idx].split()
            parts[3] = str(int(parts[3]) + 1)  # selected count no longer matches draws
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_selected_mismatch" in e for e in report["errors"]))

    def test_require_issue_digest_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELISSUE 100 main"))
            parts = lines[idx].split()
            parts[4] = "ffffffffffffffff"
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_selected_mismatch" in e for e in report["errors"]))

    def test_require_issue_order_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            lines = olog.read_text().splitlines()
            idx = [i for i, l in enumerate(lines) if l.startswith("LEVELISSUE")]
            lines[idx[0]], lines[idx[1]] = lines[idx[1]], lines[idx[0]]  # swap order
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_order_mismatch" in e for e in report["errors"]))

    def test_require_issue_sum_exceeds_submitted_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELISSUE 100 main"))
            parts = lines[idx].split()
            parts[7] = str(int(parts[3]) + int(parts[5]) - 1)  # selected+progressive > submitted
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_sum_exceeds_submitted" in e for e in report["errors"]))

    def test_require_issue_zero_count_empty_digest(self):
        # A zero-count row with the empty digest passes; any other digest fails.
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELISSUE 100 main"))
            parts = lines[idx].split()
            parts[3], parts[4], parts[5], parts[6], parts[7] = "0", level_live.EMPTY_FNV64, "0", level_live.EMPTY_FNV64, "0"
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            # selected=0 no longer matches the view's draws -> count mismatch, but
            # the zero-count digest itself must be accepted (no zero_count error).
            self.assertEqual(rc, 1)
            self.assertFalse(any("zero_count_digest" in e for e in report["errors"]))

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELISSUE 100 main"))
            parts = lines[idx].split()
            parts[3], parts[4] = "0", "ffffffffffffffff"  # zero count, wrong digest
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_zero_count_digest" in e for e in report["errors"]))

    def test_require_issue_uint32max_edge_frames_matched(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            edge_view = view_line(90, UINT32_MAX, "main", -1, 7, 4, 4, [], vp_for(0))
            edge_pres = present_line(90, UINT32_MAX, [], None)
            log.write_text(edge_view + "\n" + edge_pres + "\n" + log.read_text())
            olog.write_text(edge_view + "\n" + olog.read_text())
            # Rebuild issue rows so the edge view gets a zero-count row too.
            lines = [l for l in olog.read_text().splitlines() if not l.startswith("LEVELISSUE")]
            olog.write_text("\n".join(lines) + "\n")
            append_issues(olog)
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 0, report["errors"])
            # Corrupt the edge row's selected count -> must fail (edge frames match too).
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines)
                       if l.startswith("LEVELISSUE 90 main") )
            parts = lines[idx].split()
            parts[3] = "1"
            parts[7] = "9"
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-issue")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_selected_mismatch" in e for e in report["errors"]))

    def test_require_lod_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["issue_lod"]["require_lod"])
            self.assertTrue(report["issue_lod"]["require_issue"])  # implied
            streams = report["issue_lod"]["streams"]
            for stream in ("primary", "other"):
                self.assertEqual(streams[stream]["main"]["lod_rows"], 5)
                self.assertEqual(streams[stream]["pip"]["lod_rows"], 1)
                self.assertEqual(streams[stream]["main"]["mismatches"], 0)
                self.assertEqual(len(streams[stream]["main"]["distinct_prog_digests"]), 1)

    def test_require_lod_missing_in_native_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root)
            append_lods(olog)  # LEVELLOD only in the control log
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levellod_missing:primary" in e for e in report["errors"]))

    def test_require_lod_extra_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
            first = next(l for l in log.read_text().splitlines() if l.startswith("LEVELLOD"))
            log.write_text(log.read_text() + first + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levellod_extra" in e for e in report["errors"]))

    def test_require_lod_malformed_fails(self):
        for bad in ("LEVELLOD 100 main 2",                       # too few fields
                    "LEVELLOD 100 side 2 " + "0" * 16,           # bad view
                    "LEVELLOD 100 main 4294967296 " + "0" * 16,  # > uint32
                    "LEVELLOD 100 main 2 " + "XYZ"):             # bad digest hex
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
                log.write_text(log.read_text() + bad + "\n")
                rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
                self.assertEqual(rc, 1, bad)
                self.assertTrue(any("malformed_levellod" in e for e in report["errors"]), bad)

    def test_require_lod_prog_mismatch_vs_issue_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
            # Native LEVELLOD progressive count differs from R4 LEVELISSUE.
            lines = log.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELLOD 100 main"))
            parts = lines[idx].split()
            parts[3] = str(int(parts[3]) + 1)
            parts[4] = level_live.fnv1a64_words(make_draws(int(parts[3])))
            lines[idx] = " ".join(parts)
            log.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levellod_prog_mismatch_vs_issue" in e for e in report["errors"]))

    def test_require_lod_pair_mismatch_active_play_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
            # Control LEVELLOD differs from native on an active play key.
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines)
                       if l.startswith("LEVELLOD 101 main"))
            parts = lines[idx].split()
            parts[3] = str(int(parts[3]) + 1)
            parts[4] = level_live.fnv1a64_words(make_draws(int(parts[3])))
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levellod_pair_mismatch" in e for e in report["errors"]))

    def test_require_lod_zero_prog_digest_rule(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True, progressive=0)
            # progressive=0 everywhere -> prog digest must be the empty FNV basis.
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 0, report["errors"])
            lines = log.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELLOD 100 main"))
            parts = lines[idx].split()
            parts[4] = "ffffffffffffffff"
            lines[idx] = " ".join(parts)
            log.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levellod_zero_prog_digest" in e for e in report["errors"]))

    def test_require_lod_implies_require_issue(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = build_realistic_pair(root)
            append_lods(olog)
            append_lods(log)
            # No LEVELISSUE rows in the control log, but --require-lod implies them.
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_missing" in e for e in report["errors"]))

    def test_require_issue_requires_pair_mode(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "0", "--require-issue")
            self.assertEqual(rc, 2)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "0", "--require-lod")
            self.assertEqual(rc, 2)

    def test_levelissue_levellod_error_always_fail_without_flags(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            log.write_text(log.read_text() + "LEVELISSUE error boom\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

            log2, dump2 = build_run(root, "native2", range(0, 2), (0,))
            log2.write_text(log2.read_text() + "LEVELLOD error boom\n")
            rc = self.run_cli("--log", str(log2), "--dump", str(dump2), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_r4draw_lines_not_mixed_in(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
            log.write_text(log.read_text() + "R4DRAW 100 main 5 " + "0" * 16 + "\n")
            olog.write_text(olog.read_text() + "R4DRAW 100 main 5 " + "0" * 16 + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 0, report["errors"])

    def test_require_lod_prefixed_lines_accepted(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
            for path in (log, olog):
                lines = []
                for l in path.read_text().splitlines():
                    if l.startswith("LEVELISSUE") or l.startswith("LEVELLOD"):
                        l = f"[13.12.2026 10:00:00.123] [thread] {l}"
                    lines.append(l)
                path.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 0, report["errors"])

    def test_issue_lod_report_stats(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_issue_pair(root, with_lod=True)
            # Introduce one selected-count mismatch on the control main stream.
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELISSUE 100 main"))
            parts = lines[idx].split()
            parts[3] = str(int(parts[3]) + 1)
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_pair(root, log, dump, olog, odump, "--require-lod")
            self.assertEqual(rc, 1)
            streams = report["issue_lod"]["streams"]
            self.assertEqual(streams["other"]["main"]["issue_rows"], 5)
            self.assertEqual(streams["other"]["main"]["lod_rows"], 5)
            self.assertEqual(streams["other"]["main"]["active_play_rows"], 5)
            self.assertEqual(streams["other"]["main"]["mismatches"], 1)
            self.assertGreater(streams["other"]["main"]["total_selected"], 0)
            self.assertGreater(streams["other"]["main"]["total_progressive"], 0)
            self.assertGreater(streams["other"]["main"]["total_submitted"], 0)
            # make_draws(2 + play%2) -> 2 distinct main digests over plays 0..4.
            self.assertEqual(len(streams["other"]["main"]["distinct_selected_digests"]), 2)
            self.assertEqual(streams["primary"]["main"]["mismatches"], 0)

    # ---- PS7: parse_frames_arg and --last hardening ----

    def test_parse_frames_arg_rejects_empty_fields_and_overflow(self):
        with self.assertRaises(ValueError):
            level_live.parse_frames_arg("1,,2")
        with self.assertRaises(ValueError):
            level_live.parse_frames_arg("")
        with self.assertRaises(ValueError):
            level_live.parse_frames_arg("1,4294967296")
        with self.assertRaises(ValueError):
            level_live.parse_frames_arg("4294967295")  # UINT32_MAX reserved
        with self.assertRaises(ValueError):
            level_live.parse_frames_arg("0,1,0")  # duplicates
        with self.assertRaises(ValueError):
            level_live.parse_frames_arg(",".join(str(i) for i in range(17)))  # max 16
        self.assertEqual(level_live.parse_frames_arg("0,1,2"), [0, 1, 2])

    def test_last_huge_bound_fails_fast(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0,))
            # Huge --last must fail quickly (bounded missing-play report),
            # not build range(0, 4294967296).
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0", "--last", "4294967295",
                                           "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("non_gapless_main_plays" in e for e in report["errors"]))
            # Out-of-uint32 --last is a CLI error.
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "0", "--last", "4294967296")
            self.assertEqual(rc, 2)


    # ---- N4 M2: --surface mode ----

    SURFACE_KINDS = {1: 0, 2: 1, 3: 2}  # shader id -> kind (1 is Diagnostic)

    def surface_draws(self, count: int) -> list[tuple[int, ...]]:
        # Materials are shader ids 1..3 so every receipt resolves via LEVELMAT.
        return [
            (i, 100 + i, (i % 3) + 1, 0, 0, 32, 10 * i, 50, 3 * i, 30)
            for i in range(count)
        ]

    def mat_line(self, shader: int, kind: int = 1,
                 images: tuple[int, ...] = (0, 1, 2, 3, 4, 5),
                 scale: str = "1", alpha: str = "0") -> str:
        return (f"LEVELMAT bind {shader} {kind} "
                + " ".join(str(i) for i in images) + f" {scale} {alpha}")

    def surface_tex_lines(self, shaders: int = 4, textures: int = 8,
                          native: int = 1) -> tuple[str, str, str]:
        begin = (f"LEVELTEX begin native={native} shaders={shaders} "
                 f"textures={textures} aniso=4 bias=0")
        ready = f"LEVELTEX ready {textures} 16 4096"
        unload = f"LEVELTEX unload {textures}"
        return begin, ready, unload

    def write_surface_sample(self, dump_root: Path, play: int, view: str,
                             w: int, h: int, draws: list[tuple[int, ...]],
                             bad_alpha: bool = False, bad_diag: bool = False) -> None:
        d = dump_root / f"f{play}"
        d.mkdir(parents=True, exist_ok=True)
        issued = "".join(" ".join(str(v) for v in row) + "\n" for row in draws)
        (d / f"{view}.issued").write_bytes(issued.encode("ascii"))
        id_arr = np.zeros((h, w), dtype="<u4")
        color_arr = np.zeros((h, w), dtype="<u4")
        depth_arr = np.ones((h, w), dtype="<f4")
        if draws:
            id_arr[0, 0] = np.uint32(draws[0][1] + 1)
            kind = self.SURFACE_KINDS.get(draws[0][2], 1)
            rgb = (1, 2, 3) if (kind == 0 and bad_diag) else (
                (255, 0, 255) if kind == 0 else (7, 8, 9))
            alpha = 0 if bad_alpha else 255
            color_arr[0, 0] = np.uint32(rgb[0] | (rgb[1] << 8) | (rgb[2] << 16) | (alpha << 24))
            depth_arr[0, 0] = np.float32(0.5)
        (d / f"{view}.id.raw").write_bytes(id_arr.tobytes())
        (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
        (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())

    def build_surface_pair(self, root: Path, shaders: int = 4, textures: int = 8,
                           with_issue_lod: bool = True,
                           bad_material: int | None = None,
                           sampled: tuple[int, ...] = (1, 3)):
        """Surface pair: LEVELTEX cycle + ordered LEVELMAT binds around the view
        rows, surface pixel semantics in samples, optional issue/lod rows."""
        plays = range(0, 5)
        pip_plays = frozenset({1})
        paths = {}
        for name, with_present in (("native", True), ("control", False)):
            log_path = root / f"{name}.log"
            dump_root = root / f"{name}_dump"
            dump_root.mkdir(parents=True, exist_ok=True)
            begin, ready, unload = self.surface_tex_lines(
                shaders, textures, native=1 if with_present else 0)
            lines = [begin, ready]
            for sid in range(1, shaders):
                kind = self.SURFACE_KINDS[sid]
                lines.append(self.mat_line(
                    sid, kind,
                    images=(6, 1, 2, 3, 4, 5) if kind == 0 else (0, 1, 2, 3, 4, 5),
                    scale="2.5" if kind == 2 else "1",
                    alpha="0.5" if kind == 3 else "0"))
            dev = 100
            for play in plays:
                main_draws = self.surface_draws(2 + (play % 2))
                if bad_material is not None and play == 1:
                    main_draws = [(r[0], r[1], bad_material) + r[3:] for r in main_draws]
                has_pip = play in pip_plays
                pip_draws = self.surface_draws(1) if has_pip else None
                if play in sampled:
                    self.write_surface_sample(dump_root, play, "main", 4, 4, main_draws)
                    if has_pip:
                        self.write_surface_sample(dump_root, play, "pip", 4, 4,
                                                  pip_draws or [])
                if has_pip and pip_draws is not None:
                    lines.append(view_line(dev, play, "pip", -1, 7, 4, 4, pip_draws,
                                           vp_for(play + 1000)))
                lines.append(view_line(dev, play, "main", 5, 7, 4, 4, main_draws,
                                       vp_for(play)))
                if with_present:
                    lines.append(present_line(dev, play, main_draws, pip_draws))
                dev += 1
            lines.append(unload)
            log_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            paths[name] = (log_path, dump_root)
        if with_issue_lod:
            append_issues(paths["control"][0])
            append_lods(paths["control"][0])
            append_lods(paths["native"][0])
        return paths["native"] + paths["control"]

    def run_surface(self, root, log, dump, olog, odump, *extra):
        out = root / "r.json"
        return self.run_cli_json("--log", str(log), "--dump", str(dump),
                                 "--other-log", str(olog), "--other-dump", str(odump),
                                 "--frames", "1,3", "--last", "4",
                                 "--output", str(out), "--surface", *extra)

    def test_surface_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["ok"])
            self.assertTrue(report["surface"])
            self.assertTrue(report["require_lod"] and report["require_issue"])
            self.assertEqual(len(report["primary"]["mats"]), 3)
            self.assertEqual(len(report["other"]["mats"]), 3)
            # Per-kind visible pixel counts per sampled view, diagnostic included.
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            counts = play1["views"]["main"]["kind_pixel_counts"]
            self.assertEqual(counts.get("0"), 1)  # first draw uses shader 1 (Diagnostic)

    def test_surface_requires_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = self.build_surface_pair(root)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "1,3", "--surface")
            self.assertEqual(rc, 2)

    def test_surface_implies_issue_and_lod(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root, with_issue_lod=False)
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelissue_missing" in e for e in report["errors"]))

    def test_surface_overlap_rule_selected_and_progressive_le_submitted(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            # submitted = max(selected, progressive): sum rule would fail,
            # the surface overlap rule must pass.
            lines = olog.read_text(encoding="utf-8").splitlines()
            extra = []
            for dev, view, draws, digest in view_rows_from_log(olog):
                prog = 2
                prog_digest = level_live.fnv1a64_words(make_draws(prog))
                extra.append(issue_line(dev, view, draws, digest, prog, prog_digest,
                                        max(draws, prog)))
            olog.write_text("\n".join(
                l for l in lines if not l.startswith("LEVELISSUE")) + "\n"
                + "\n".join(extra) + "\n")
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            # Same rows fail under the default (non-surface) sum rule.
            out = root / "r2.json"
            rc2, report2 = self.run_cli_json(
                "--log", str(log), "--dump", str(dump),
                "--other-log", str(olog), "--other-dump", str(odump),
                "--frames", "1,3", "--last", "4", "--output", str(out),
                "--require-lod")
            self.assertEqual(rc2, 1)
            self.assertTrue(any("levelissue_sum_exceeds_submitted" in e
                                for e in report2["errors"]))

    def test_levelmat_missing_bind_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            for p in (log, olog):
                p.write_text("\n".join(
                    l for l in p.read_text().splitlines()
                    if not l.startswith("LEVELMAT bind 2 ")) + "\n")
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelmat_count" in e for e in report["errors"]))

    def test_levelmat_order_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            for p in (log, olog):
                lines = p.read_text().splitlines()
                idx = [i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind")]
                lines[idx[0]], lines[idx[1]] = lines[idx[1]], lines[idx[0]]
                p.write_text("\n".join(lines) + "\n")
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelmat_order_or_id" in e for e in report["errors"]))

    def test_levelmat_kind_out_of_range_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            for p in (log, olog):
                p.write_text(p.read_text().replace("LEVELMAT bind 2 1 ",
                                                   "LEVELMAT bind 2 4 ", 1))
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelmat_kind_range" in e for e in report["errors"]))

    def test_levelmat_image_out_of_range_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root, textures=8)
            for p in (log, olog):
                p.write_text(p.read_text().replace("LEVELMAT bind 1 0 6 1 2 3 4 5",
                                                   "LEVELMAT bind 1 0 8 1 2 3 4 5", 1))
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelmat_image_out_of_range" in e for e in report["errors"]))

    def test_levelmat_scale_must_be_finite_positive(self):
        for bad in ("0", "-1", "nan", "inf", "abc"):
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump, olog, odump = self.build_surface_pair(root)
                for p in (log, olog):
                    lines = p.read_text().splitlines()
                    idx = next(i for i, l in enumerate(lines)
                               if l.startswith("LEVELMAT bind 2 "))
                    parts = lines[idx].split()
                    parts[10] = bad
                    lines[idx] = " ".join(parts)
                    p.write_text("\n".join(lines) + "\n")
                rc, report = self.run_surface(root, log, dump, olog, odump)
                self.assertEqual(rc, 1, bad)
                self.assertTrue(any("levelmat_scale_invalid" in e
                                    for e in report["errors"]), bad)

    def test_levelmat_alpharef_in_unit_range(self):
        for bad in ("-0.1", "1.5", "nan"):
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump, olog, odump = self.build_surface_pair(root)
                for p in (log, olog):
                    lines = p.read_text().splitlines()
                    idx = next(i for i, l in enumerate(lines)
                               if l.startswith("LEVELMAT bind 2 "))
                    parts = lines[idx].split()
                    parts[11] = bad
                    lines[idx] = " ".join(parts)
                    p.write_text("\n".join(lines) + "\n")
                rc, report = self.run_surface(root, log, dump, olog, odump)
                self.assertEqual(rc, 1, bad)
                self.assertTrue(any("levelmat_alpharef_range" in e
                                    for e in report["errors"]), bad)

    def test_levelmat_outside_ready_unload_window_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            for p in (log, olog):
                lines = p.read_text().splitlines()
                bind = next(l for l in lines if l.startswith("LEVELMAT bind 1 "))
                lines.remove(bind)
                ready_idx = next(i for i, l in enumerate(lines)
                                 if l.startswith("LEVELTEX ready"))
                lines.insert(ready_idx, bind)  # bind before ready
                p.write_text("\n".join(lines) + "\n")
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelmat_outside_ready_unload" in e
                                for e in report["errors"]))

    def test_levelmat_pair_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            lines = olog.read_text().splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELMAT bind 3 "))
            parts = lines[idx].split()
            parts[10] = "3.5"  # scale differs from the native log
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelmat_pair_mismatch" in e for e in report["errors"]))

    def test_leveltex_ready_count_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            for p in (log, olog):
                p.write_text(p.read_text().replace("LEVELTEX ready 8 ",
                                                   "LEVELTEX ready 7 ", 1))
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltex_count_mismatch" in e for e in report["errors"]))

    def test_receipt_material_unresolved_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root, bad_material=9)
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("receipt_material_unresolved" in e
                                for e in report["errors"]))

    def test_diagnostic_pixel_must_be_magenta(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            # play 1 main has 3 draws; first draw material 1 -> Diagnostic.
            self.write_surface_sample(dump, 1, "main", 4, 4, self.surface_draws(3),
                                      bad_diag=True)
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("diagnostic_not_magenta" in e for e in report["errors"]))

    def test_foreground_alpha_must_be_255(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            self.write_surface_sample(dump, 1, "main", 4, 4, self.surface_draws(3),
                                      bad_alpha=True)
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("fg_alpha_not_255" in e for e in report["errors"]))

    def test_levelmat_and_leveltex_error_lines_fail(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            log.write_text(log.read_text() + "LEVELMAT error boom\n")
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelmat_error_line" in e for e in report["errors"]))
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_surface_pair(root)
            olog.write_text(olog.read_text() + "LEVELTEX error decode_failed\n")
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltex_error_line" in e for e in report["errors"]))


    # ---- N4 M3: --foliage mode ----

    def make_tree_batches(self, n: int, start_ord: int = 0) -> list[list[int]]:
        """Synthetic .trees batches: one instance of 16 finite floats each; the
        first batch is ST (lod=-1 bit pattern), the rest PM windows."""
        batches = []
        for i in range(n):
            inst = [float(i + j) * 0.5 for j in range(16)]
            lod = 0xFFFFFFFF if i == 0 else i
            words = [start_ord + i, lod, 1]
            words += [struct.unpack("<I", struct.pack("<f", v))[0] for v in inst]
            batches.append(words)
        return batches

    def trees_bytes(self, batches: list[list[int]]) -> bytes:
        words = [w for b in batches for w in b]
        return struct.pack(f"<{len(words)}I", *words)

    def tree_line(self, dev: int, view: str, data: bytes, batches: int,
                  zero: int = 0, tag: str = "LEVELTREE") -> str:
        words = struct.unpack(f"<{len(data) // 4}I", data)
        instances = 0
        i = 0
        while i < len(words):
            instances += words[i + 2]
            i += 3 + words[i + 2] * 16
        return (f"{tag} {dev} {view} {batches} {instances} "
                f"{level_live.trees_digest(data)} {zero}")

    def build_foliage_pair(self, root: Path, batches_per_main: int = 2,
                           with_trees: bool = True,
                           sampled: tuple[int, ...] = (1, 3)):
        """Surface pair plus one ordered LEVELTREE row per view in both logs,
        LEVELTREEISSUE rows in the control, and <view>.trees receipts in the
        sampled views of both dump roots."""
        log, dump, olog, odump = self.build_surface_pair(root, sampled=sampled)
        for name, lg, dm, issue in (("native", log, dump, False),
                                    ("control", olog, odump, True)):
            lines = lg.read_text(encoding="utf-8").splitlines()
            extra = []
            for dev, view, _, _ in view_rows_from_log(lg):
                n = batches_per_main if view == "main" else 1
                batches = self.make_tree_batches(n)
                data = self.trees_bytes(batches)
                extra.append(self.tree_line(dev, view, data, len(batches)))
                if issue:
                    extra.append(self.tree_line(dev, view, data, len(batches),
                                                tag="LEVELTREEISSUE"))
                if with_trees and dev - 100 in sampled:
                    (dm / f"f{dev - 100}" / f"{view}.trees").write_bytes(data)
            lg.write_text("\n".join(lines + extra) + "\n", encoding="utf-8")
        return log, dump, olog, odump

    def run_foliage(self, root, log, dump, olog, odump, *extra):
        out = root / "rf.json"
        return self.run_cli_json("--log", str(log), "--dump", str(dump),
                                 "--other-log", str(olog), "--other-dump", str(odump),
                                 "--frames", "1,3", "--last", "4",
                                 "--output", str(out), "--foliage", *extra)

    def test_foliage_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["foliage"])
            self.assertTrue(report["surface"])
            self.assertEqual(len(report["primary"]["trees"]), 6)
            self.assertEqual(len(report["other"]["tree_issues"]), 6)
            self.assertEqual(report["foliage_streams"]["primary"]["main"]["total_batches"], 10)
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            trees = play1["views"]["main"]["trees"]
            self.assertEqual(trees["batches"], 2)
            self.assertEqual(trees["st_batches"], 1)  # first batch ST (lod -1)
            self.assertEqual(trees["pm_batches"], 1)
            self.assertEqual(trees["instances"], 2)

    def test_foliage_requires_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = self.build_foliage_pair(root)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "1,3", "--foliage")
            self.assertEqual(rc, 2)

    def test_foliage_missing_leveltree_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            lines = log.read_text(encoding="utf-8").splitlines()
            victim = next(l for l in lines if l.startswith("LEVELTREE "))
            log.write_text("\n".join(l for l in lines if l != victim) + "\n")
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltree_missing" in e for e in report["errors"]))

    def test_foliage_treeissue_in_native_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            t = next(l for l in log.read_text().splitlines() if l.startswith("LEVELTREE "))
            log.write_text(log.read_text() + t.replace("LEVELTREE ", "LEVELTREEISSUE ") + "\n")
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltreeissue_not_allowed_in_native" in e
                                for e in report["errors"]))

    def test_foliage_treeissue_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            lines = olog.read_text(encoding="utf-8").splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELTREEISSUE "))
            parts = lines[idx].split()
            parts[4] = "999"
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltreeissue_mismatch" in e for e in report["errors"]))

    def test_foliage_pair_mismatch_active_play_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            lines = olog.read_text(encoding="utf-8").splitlines()
            idx = next(i for i, l in enumerate(lines)
                       if l.startswith("LEVELTREE ") and l.split()[1] == "101")
            parts = lines[idx].split()
            parts[4] = "77"  # instances differ from the native row for play 1
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltree_pair_mismatch" in e for e in report["errors"]))

    def test_foliage_missing_trees_file_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            (dump / "f1" / "main.trees").unlink()
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("missing_sample_files" in e for e in report["errors"]))

    def test_foliage_trees_file_extra_without_flag_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            rc, report = self.run_surface(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("extra_sample_files" in e for e in report["errors"]))

    def test_foliage_trees_pair_bytes_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            p = odump / "f1" / "main.trees"
            data = bytearray(p.read_bytes())
            data[-1] ^= 0xFF
            p.write_bytes(bytes(data))
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("pair_trees_bytes_mismatch" in e for e in report["errors"]))

    def test_foliage_zero_batches_requires_empty_digest(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root, batches_per_main=0)
            # batches=0 rows now carry the empty digest via the builder; corrupt one.
            lines = olog.read_text(encoding="utf-8").splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELTREE "))
            parts = lines[idx].split()
            parts[5] = "0" * 16
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltree_zero_batches_digest" in e
                                for e in report["errors"]))

    def test_leveltree_error_line_fails_without_flag(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 3), (0,))
            log.write_text(log.read_text() + "LEVELTREE error boom\n"
                           + "LEVELTREEISSUE error boom\n")
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltree_error_line" in e for e in report["errors"]))
            self.assertTrue(any("leveltreeissue_error_line" in e for e in report["errors"]))

    def test_parse_trees_binary_malformed_fails_closed(self):
        good = self.make_tree_batches(2)
        good_bytes = self.trees_bytes(good)

        class FakeRun:
            errors: list[str] = []

        def parse(data, total=5):
            run = FakeRun()
            run.errors = []
            return level_live.parse_trees_binary(data, total, "t", run), run.errors

        batches, errs = parse(good_bytes)
        self.assertIsNotNone(batches)
        self.assertEqual(errs, [])
        self.assertEqual(len(batches), 2)
        # Truncated batch header (not enough words for ordinal/lod/count).
        _, errs = parse(good_bytes[:-8])
        self.assertTrue(any("trees_truncated" in e for e in errs))
        # Zero instance count.
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[2] = 0
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("trees_zero_instance_count" in e for e in errs))
        # Truncated payload (count says 1 instance but floats are missing).
        _, errs = parse(good_bytes[:-4])
        self.assertTrue(any("trees_truncated" in e for e in errs))
        # Size not word aligned.
        _, errs = parse(good_bytes + b"\x01")
        self.assertTrue(any("trees_size_not_word_aligned" in e for e in errs))
        # Non-finite payload float (NaN bits).
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[3] = 0x7FC00000
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("trees_nonfinite_payload" in e for e in errs))
        # Ordinals not strictly increasing / out of range of the whole issued.
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[19] = 0  # second batch ordinal repeats 0
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("trees_ordinal" in e for e in errs))
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[19] = 5  # >= whole selected draw count 5, out of range
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("trees_ordinal" in e for e in errs))
        # Empty file is a valid zero-batch receipt.
        batches, errs = parse(b"")
        self.assertEqual(batches, [])
        self.assertEqual(errs, [])

    def test_parse_trees_binary_ordinal_indexes_whole_issued(self):
        """Tree ordinals index the ENTIRE matching .issued (all selected draws,
        trees interleaved with non-trees), not the tree-only batch list:
        ordinals 1 and 4 among 5 interleaved calls are valid and must stay
        strictly increasing, unique and < the whole draw count."""

        class FakeRun:
            errors: list[str] = []

        def parse(data, total):
            run = FakeRun()
            run.errors = []
            return level_live.parse_trees_binary(data, total, "t", run), run.errors

        def batch(ordinal, lod):
            inst = [float(ordinal + j) * 0.25 for j in range(16)]
            return [ordinal, lod, 1] + [
                struct.unpack("<I", struct.pack("<f", v))[0] for v in inst
            ]

        # Ordinals 1 and 4 among 5 interleaved draws: valid, not dense.
        data = self.trees_bytes([batch(1, 0xFFFFFFFF), batch(4, 1)])
        batches, errs = parse(data, 5)
        self.assertIsNotNone(batches)
        self.assertEqual(errs, [])
        self.assertEqual([b[0] for b in batches], [1, 4])
        # Same bytes are fine with a larger issued, rejected with a smaller one.
        batches, errs = parse(data, 6)
        self.assertIsNotNone(batches)
        self.assertEqual(errs, [])
        _, errs = parse(data, 4)  # ordinal 4 >= whole draw count 4
        self.assertTrue(any("trees_ordinal" in e for e in errs))
        # Out of range: ordinal == whole draw count.
        _, errs = parse(self.trees_bytes([batch(5, 0)]), 5)
        self.assertTrue(any("trees_ordinal" in e for e in errs))
        # Repeated ordinal.
        _, errs = parse(self.trees_bytes([batch(1, 0), batch(1, 1)]), 5)
        self.assertTrue(any("trees_ordinal" in e for e in errs))
        # Unsorted (4 then 1).
        _, errs = parse(self.trees_bytes([batch(4, 0), batch(1, 1)]), 5)
        self.assertTrue(any("trees_ordinal" in e for e in errs))

    def test_foliage_malformed_trees_file_fails_cli(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            # Truncated payload: grammar broken even though the log row is intact.
            p = dump / "f1" / "main.trees"
            p.write_bytes(p.read_bytes()[:-4])
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("trees_truncated" in e for e in report["errors"]))

    def test_foliage_tree_batches_exceed_selected_unsampled_fails(self):
        """Play 0 (dev 100) is logged but not sampled, so no .trees receipt
        exists for it; its LEVELTREE batches must still not exceed the view's
        selected draws (2 at play 0). Bump the row in both logs and the
        control LEVELTREEISSUE consistently so only this gate fires."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_foliage_pair(root)
            for path, tag in ((log, "LEVELTREE"), (olog, "LEVELTREE"),
                              (olog, "LEVELTREEISSUE")):
                lines = path.read_text(encoding="utf-8").splitlines()
                for i, l in enumerate(lines):
                    parts = l.split()
                    if (parts[:1] == [tag] and parts[1] == "100"
                            and parts[2] == "main"):
                        parts[3] = "3"  # > 2 selected draws
                        lines[i] = " ".join(parts)
                path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            rc, report = self.run_foliage(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("leveltree_batches_exceed_selected" in e
                                for e in report["errors"]))

    # ---- N4 M4: --atmosphere mode ----

    ATMOS_ENV = [0.2, 0.3, 0.5, 10.0, 0.5, 0.6, 0.7, 100.0,
                 1.0, 0.9, 0.8, -0.3, -1.0, -0.2, 0.1, 0.12, 0.15]

    def sky_words(self, env=None) -> list[str]:
        return [f32_to_hex(v) for v in (self.ATMOS_ENV if env is None else env)]

    def sky_line(self, dev: int, view: str, words=None) -> str:
        return f"LEVELSKY {dev} {view} " + " ".join(
            words if words is not None else self.sky_words())

    def append_skies(self, log: Path, words=None) -> None:
        """Append one ordered LEVELSKY row per view row, in the same order."""
        lines = log.read_text(encoding="utf-8").splitlines()
        extra = [self.sky_line(dev, view, words)
                 for dev, view, _, _ in view_rows_from_log(log)]
        log.write_text("\n".join(lines + extra) + "\n", encoding="utf-8")

    def rewrite_atmosphere_sample(self, dump_root: Path, play: int, view: str,
                                  w: int, h: int, draws: list[tuple[int, ...]],
                                  vp: np.ndarray, sky_shift: int = 0,
                                  bad_bg_alpha: bool = False,
                                  fg_at_grid: bool = False) -> None:
        """Rewrite a 4-file sample with a sky background: every background
        pixel carries the oracle RGBA8 (optionally shifted) with alpha 255;
        one foreground pixel at (1, 1) (or at the (0, 0) grid point when
        fg_at_grid) keeps the surface foreground semantics."""
        d = dump_root / f"f{play}"
        issued = "".join(" ".join(str(v) for v in row) + "\n" for row in draws)
        (d / f"{view}.issued").write_bytes(issued.encode("ascii"))
        vals = level_live.sky_words_to_f32(tuple(self.sky_words()))
        id_arr = np.zeros((h, w), dtype="<u4")
        color_arr = np.zeros((h, w), dtype="<u4")
        depth_arr = np.ones((h, w), dtype="<f4")
        for y in range(h):
            for x in range(w):
                r, g, b, _a, _c = level_live.sky_pixel_rgba(vp, vals, x, y, w, h)
                r = min(255, max(0, r + sky_shift))
                g = min(255, max(0, g + sky_shift))
                b = min(255, max(0, b + sky_shift))
                alpha = 0 if bad_bg_alpha else 255
                color_arr[y, x] = np.uint32(
                    r | (g << 8) | (b << 16) | (alpha << 24))
        if draws:
            fy, fx = (0, 0) if fg_at_grid else (min(1, h - 1), min(1, w - 1))
            id_arr[fy, fx] = np.uint32(draws[0][1] + 1)
            kind = self.SURFACE_KINDS.get(draws[0][2], 1)
            rgb = (255, 0, 255) if kind == 0 else (7, 8, 9)
            color_arr[fy, fx] = np.uint32(
                rgb[0] | (rgb[1] << 8) | (rgb[2] << 16) | (255 << 24))
            depth_arr[fy, fx] = np.float32(0.5)
        (d / f"{view}.id.raw").write_bytes(id_arr.tobytes())
        (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
        (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())

    def build_atmosphere_pair(self, root: Path, sky_shift: int = 0,
                              bad_bg_alpha: bool = False,
                              fg_at_grid: bool = False, with_skies: bool = True,
                              sampled: tuple[int, ...] = (1, 3)):
        """Foliage pair whose sampled views are rewritten with a sky
        background matching the oracle, plus one ordered LEVELSKY row per
        view row in each log."""
        log, dump, olog, odump = self.build_foliage_pair(root, sampled=sampled)
        for lg, dm in ((log, dump), (olog, odump)):
            if with_skies:
                self.append_skies(lg)
            for dev, view, _, _ in view_rows_from_log(lg):
                play = dev - 100
                if play not in sampled:
                    continue
                draws = (self.surface_draws(2 + (play % 2)) if view == "main"
                    else self.surface_draws(1))
                vp = vp_for(play + 1000) if view == "pip" else vp_for(play)
                self.rewrite_atmosphere_sample(
                    dm, play, view, 4, 4, draws, vp,
                    sky_shift=sky_shift, bad_bg_alpha=bad_bg_alpha,
                    fg_at_grid=fg_at_grid)
        return log, dump, olog, odump

    def run_atmosphere(self, root, log, dump, olog, odump, *extra):
        out = root / "ra.json"
        return self.run_cli_json("--log", str(log), "--dump", str(dump),
                                 "--other-log", str(olog), "--other-dump", str(odump),
                                 "--frames", "1,3", "--last", "4",
                                 "--output", str(out), "--atmosphere", *extra)

    def test_atmosphere_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root)
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["atmosphere"])
            self.assertTrue(report["foliage"] and report["surface"])
            self.assertTrue(report["require_lod"] and report["require_issue"])
            self.assertEqual(len(report["primary"]["skies"]), 6)
            self.assertEqual(len(report["other"]["skies"]), 6)
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            oracle = play1["views"]["main"]["sky_oracle"]
            self.assertEqual(oracle["checked"], 1)  # 4x4 grid: only (0, 0) is sky
            self.assertEqual(oracle["max_byte_diff"], 0)

    def test_atmosphere_requires_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = self.build_atmosphere_pair(root)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "1,3", "--atmosphere")
            self.assertEqual(rc, 2)

    def test_atmosphere_implies_foliage_and_gates(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            # Foliage pair without any LEVELSKY rows: --atmosphere must demand them.
            log, dump, olog, odump = self.build_atmosphere_pair(root, with_skies=False)
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(report["atmosphere"] and report["foliage"])
            self.assertTrue(any("levelsky_missing" in e for e in report["errors"]))

    def test_atmosphere_malformed_row_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root)
            for p in (log, olog):
                lines = p.read_text().splitlines()
                idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELSKY "))
                parts = lines[idx].split()
                lines[idx] = " ".join(parts[:-1])  # drop one env word
                p.write_text("\n".join(lines) + "\n")
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("malformed_levelsky" in e for e in report["errors"]))

    def test_atmosphere_nonfinite_word_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root)
            bad = self.sky_words()
            bad[0] = "7fc00000"  # NaN sky[0]
            for p in (log, olog):
                lines = p.read_text().splitlines()
                for i, l in enumerate(lines):
                    if l.startswith("LEVELSKY "):
                        parts = l.split()
                        lines[i] = " ".join(parts[:3] + bad)
                p.write_text("\n".join(lines) + "\n")
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelsky_nonfinite_words" in e for e in report["errors"]))

    def test_atmosphere_invalid_env_fails(self):
        cases = {
            "negative_sky_rgb": (0, -0.5),
            "fog_far_not_greater_fog_near": (7, 10.0),  # fogFar == fogNear
            "negative_fog_near": (3, -1.0),
        }
        for name, (idx, val) in cases.items():
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump, olog, odump = self.build_atmosphere_pair(root)
                env = list(self.ATMOS_ENV)
                env[idx] = val
                words = self.sky_words(env)
                for p in (log, olog):
                    lines = p.read_text().splitlines()
                    for i, l in enumerate(lines):
                        if l.startswith("LEVELSKY "):
                            parts = l.split()
                            lines[i] = " ".join(parts[:3] + words)
                    p.write_text("\n".join(lines) + "\n")
                rc, report = self.run_atmosphere(root, log, dump, olog, odump)
                self.assertEqual(rc, 1, name)
                self.assertTrue(any(f"levelsky_" in e for e in report["errors"]), name)
        # Zero direction (all three components 0).
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root)
            env = list(self.ATMOS_ENV)
            env[11] = env[12] = env[13] = 0.0
            words = self.sky_words(env)
            for p in (log, olog):
                lines = p.read_text().splitlines()
                for i, l in enumerate(lines):
                    if l.startswith("LEVELSKY "):
                        parts = l.split()
                        lines[i] = " ".join(parts[:3] + words)
                p.write_text("\n".join(lines) + "\n")
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelsky_zero_direction" in e for e in report["errors"]))

    def test_atmosphere_pair_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root)
            words = self.sky_words()
            words[0] = f32_to_hex(0.21)  # control env differs in one word
            lines = olog.read_text().splitlines()
            for i, l in enumerate(lines):
                if l.startswith("LEVELSKY "):
                    parts = l.split()
                    lines[i] = " ".join(parts[:3] + words)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelsky_pair_mismatch" in e for e in report["errors"]))

    def test_levelsky_error_line_fails_without_flag(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            log.write_text(log.read_text() + "LEVELSKY error boom\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_atmosphere_bg_alpha_not_255_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root, bad_bg_alpha=True)
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("bg_alpha_not_255" in e for e in report["errors"]))

    def test_atmosphere_oracle_rejects_wrong_sky_even_when_pair_agrees(self):
        """Both runs carry the same wrong sky bytes (pair compare passes), but
        the independent oracle must still reject >1 code per channel away
        from the solar rim."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root, sky_shift=2)
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("sky_oracle_mismatch" in e for e in report["errors"]))
            self.assertFalse(any("pair_raw_bytes_mismatch" in e for e in report["errors"]))

    def test_atmosphere_sky_off_by_one_passes(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_atmosphere_pair(root, sky_shift=1)
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            self.assertEqual(play1["views"]["main"]["sky_oracle"]["max_byte_diff"], 1)

    def test_atmosphere_no_sky_coverage_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            # Foreground on the only grid point of every sampled view: zero
            # sky pixels checked across the whole run.
            log, dump, olog, odump = self.build_atmosphere_pair(root, fg_at_grid=True)
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("no_sky_coverage_across_run" in e for e in report["errors"]))


    # ---- N6 M1: --rigid mode ----

    def rigid_rows_for(self, play: int, view: str, gen: int = 7,
                       stale_history: bool = False,
                       history_plays: tuple[int, ...] = (2,),
                       drop_history: bool = False,
                       extra_main: int = 0,
                       new_key_history: bool = False) -> list[list[int]]:
        """Synthetic 46-word .rigid rows: dense ordinals, valid B fields,
        affine identity matrices. Main views at the sampled history plays
        (default play 2, adjacent to sampled play 1) carry history=1 with
        previous equal to play 1's world (adjacent proof) and a moved world
        (moving history); stale_history breaks the proof by making previous
        equal the moved world instead; drop_history keeps history=0 on the
        persistent keys; new_key_history adds a fresh key with history=1."""
        n = (2 if view == "main" else 1) + (extra_main if view == "main" else 0)
        rows = []
        for i in range(n):
            world = np.eye(4, dtype=np.float32)
            prev = np.eye(4, dtype=np.float32)
            history = 0
            if play in history_plays and view == "main" and not drop_history:
                history = 1
                world[3, 0] = 1.0  # moved since play 1 (index 12, affine-safe)
                if stale_history:
                    prev = world.copy()  # not play 1's world: no proof
            words = [i, 10 + i, 100 + i, 0xABCD + i, 0x1234, 0, 0,
                     0xF00D + i, 0, 0, 6, 8, history, gen]
            words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                      for x in world.ravel()]
            words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                      for x in prev.ravel()]
            rows.append(words)
        if new_key_history and play in history_plays and view == "main":
            # Brand-new key absent from the previous adjacent sampled frame.
            world = np.eye(4, dtype=np.float32)
            world[3, 0] = 2.0
            prev = np.eye(4, dtype=np.float32)
            words = [n, 10 + n, 100 + n, 0xABCD + n, 0x1234, 0, 0,
                     0xF00D + n, 0, 0, 6, 8, 1, gen]
            words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                      for x in world.ravel()]
            words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                      for x in prev.ravel()]
            rows.append(words)
        return rows

    def rigid_bytes(self, rows: list[list[int]]) -> bytes:
        words = [w for r in rows for w in r]
        return struct.pack(f"<{len(words)}I", *words)

    def rigid_log_lines(self, dev: int, view: str, rows: list[list[int]],
                        issue: bool) -> list[str]:
        tuples = [tuple(r) for r in rows]
        selected = len(tuples)
        history = sum(1 for r in tuples if r[12] == 1)
        digest = level_live.fnv1a64_words(tuples)
        khash = level_live.rigid_key_hash(tuples)
        lines = [f"LEVELRIGID {dev} {view} {selected + 2} {selected} 1 1 {history} {digest}",
                 f"LEVELRIGIDKEY {dev} {view} {selected} {khash}"]
        if issue:
            lines.append(f"LEVELRIGIDISSUE {dev} {view} {selected} {khash}")
        return lines

    def write_rigid_sample(self, dump_root: Path, play: int, view: str,
                           w: int, h: int, draws: list[tuple[int, ...]],
                           vp: np.ndarray, rigid_ordinal: int = 0,
                           rigid_alpha: int = 255, no_rigid: bool = False) -> None:
        """Sky-background sample (rigid implies atmosphere) with one static
        foreground pixel at (1, 1) and one high-bit rigid pixel at (0, 0)."""
        d = dump_root / f"f{play}"
        issued = "".join(" ".join(str(v) for v in row) + "\n" for row in draws)
        (d / f"{view}.issued").write_bytes(issued.encode("ascii"))
        vals = level_live.sky_words_to_f32(tuple(self.sky_words()))
        id_arr = np.zeros((h, w), dtype="<u4")
        color_arr = np.zeros((h, w), dtype="<u4")
        depth_arr = np.ones((h, w), dtype="<f4")
        for y in range(h):
            for x in range(w):
                r, g, b, _a, _c = level_live.sky_pixel_rgba(vp, vals, x, y, w, h)
                color_arr[y, x] = np.uint32(r | (g << 8) | (b << 16) | (255 << 24))
        if draws:
            id_arr[1, 1] = np.uint32(draws[0][1] + 1)
            kind = self.SURFACE_KINDS.get(draws[0][2], 1)
            rgb = (255, 0, 255) if kind == 0 else (7, 8, 9)
            color_arr[1, 1] = np.uint32(rgb[0] | (rgb[1] << 8) | (rgb[2] << 16) | (255 << 24))
            depth_arr[1, 1] = np.float32(0.5)
        if not no_rigid:
            # (0, 1), not (0, 0): the (0, 0) grid point must stay sky so the
            # atmosphere oracle keeps coverage across the run.
            id_arr[0, 1] = np.uint32(0x80000000 | rigid_ordinal)
            color_arr[0, 1] = np.uint32(9 | (8 << 8) | (7 << 16) | (rigid_alpha << 24))
            depth_arr[0, 1] = np.float32(0.25)
        (d / f"{view}.id.raw").write_bytes(id_arr.tobytes())
        (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
        (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())

    def build_rigid_pair(self, root: Path, stale_history: bool = False,
                         no_rigid_pixels: bool = False,
                         sampled: tuple[int, ...] = (1, 2),
                         **row_kwargs):
        """Atmosphere pair plus ordered LEVELRIGID/LEVELRIGIDKEY rows per view
        in both logs, LEVELRIGIDISSUE rows in the control, <view>.rigid
        receipts in the sampled views of both dumps, and one high-bit rigid
        pixel per sampled view. Sampled plays are adjacent (1, 2) so the
        history proof runs on consecutive device frames."""
        log, dump, olog, odump = self.build_atmosphere_pair(root, sampled=sampled)
        for lg, dm, issue in ((log, dump, False), (olog, odump, True)):
            lines = lg.read_text(encoding="utf-8").splitlines()
            extra = []
            for dev, view, _, _ in view_rows_from_log(lg):
                play = dev - 100
                rows = self.rigid_rows_for(play, view, stale_history=stale_history,
                                           **row_kwargs)
                extra.extend(self.rigid_log_lines(dev, view, rows, issue))
                if play in sampled:
                    (dm / f"f{play}" / f"{view}.rigid").write_bytes(self.rigid_bytes(rows))
            lg.write_text("\n".join(lines + extra) + "\n", encoding="utf-8")
        for dm in (dump, odump):
            for dev, view, _, _ in view_rows_from_log(log):
                play = dev - 100
                if play not in sampled:
                    continue
                draws = (self.surface_draws(2 + (play % 2)) if view == "main"
                         else self.surface_draws(1))
                vp = vp_for(play + 1000) if view == "pip" else vp_for(play)
                self.write_rigid_sample(dm, play, view, 4, 4, draws, vp,
                                        no_rigid=no_rigid_pixels)
        return log, dump, olog, odump

    def run_rigid(self, root, log, dump, olog, odump, *extra, frames="1,2"):
        out = root / "rr.json"
        return self.run_cli_json("--log", str(log), "--dump", str(dump),
                                 "--other-log", str(olog), "--other-dump", str(odump),
                                 "--frames", frames, "--last", "4",
                                 "--output", str(out), "--rigid", *extra)

    def test_rigid_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["rigid"])
            self.assertTrue(report["atmosphere"] and report["foliage"] and report["surface"])
            self.assertEqual(len(report["primary"]["rigids"]), 6)
            self.assertEqual(len(report["primary"]["rigid_keys"]), 6)
            self.assertEqual(len(report["primary"]["rigid_issues"]), 0)
            self.assertEqual(len(report["other"]["rigid_issues"]), 6)
            self.assertEqual(report["rigid_streams"]["primary"]["main"]["total_selected"], 10)
            self.assertEqual(report["rigid_streams"]["primary"]["main"]["total_history"], 2)
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            rigid = play1["views"]["main"]["rigid"]
            self.assertEqual(rigid["draws"], 2)
            self.assertEqual(rigid["history"], 0)
            self.assertEqual(rigid["digest"], rigid["recomputed"])
            self.assertEqual(play1["views"]["main"]["rigid_foreground_pixels"], 1)
            play2 = next(s for s in report["samples"] if s["play"] == 2)
            self.assertEqual(play2["views"]["main"]["rigid"]["history"], 2)

    def test_rigid_requires_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = self.build_rigid_pair(root)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "1,3", "--rigid")
            self.assertEqual(rc, 2)

    def test_rigid_implies_atmosphere_and_gates(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            # Strip the LEVELSKY rows: --rigid implies --atmosphere, so the sky
            # gate must fire too.
            for p in (log, olog):
                p.write_text("\n".join(
                    l for l in p.read_text().splitlines()
                    if not l.startswith("LEVELSKY")) + "\n")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(report["rigid"] and report["atmosphere"])
            self.assertTrue(any("levelsky_missing" in e for e in report["errors"]))

    def test_rigid_missing_row_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            lines = log.read_text(encoding="utf-8").splitlines()
            victim = next(l for l in lines if l.startswith("LEVELRIGID "))
            log.write_text("\n".join(l for l in lines if l != victim) + "\n")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigid_missing" in e for e in report["errors"]))

    def test_rigidissue_in_native_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            k = next(l for l in log.read_text().splitlines() if l.startswith("LEVELRIGIDKEY "))
            log.write_text(log.read_text() + k.replace("LEVELRIGIDKEY", "LEVELRIGIDISSUE") + "\n")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigidissue_not_allowed_in_native" in e
                                for e in report["errors"]))

    def test_rigid_sum_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            lines = log.read_text(encoding="utf-8").splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELRIGID "))
            parts = lines[idx].split()
            parts[3] = str(int(parts[3]) + 5)  # total != selected+multi+other
            lines[idx] = " ".join(parts)
            log.write_text("\n".join(lines) + "\n")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigid_sum_mismatch" in e for e in report["errors"]))

    def test_rigid_key_issue_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            lines = olog.read_text(encoding="utf-8").splitlines()
            idx = next(i for i, l in enumerate(lines) if l.startswith("LEVELRIGIDISSUE "))
            parts = lines[idx].split()
            parts[4] = "0" * 16
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigidissue_mismatch" in e for e in report["errors"]))

    def test_rigid_pair_mismatch_active_play_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            lines = olog.read_text(encoding="utf-8").splitlines()
            idx = next(i for i, l in enumerate(lines)
                       if l.startswith("LEVELRIGID ") and l.split()[1] == "101")
            parts = lines[idx].split()
            parts[8] = "0" * 16  # digest differs from the native row for play 1
            lines[idx] = " ".join(parts)
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigid_pair_mismatch" in e for e in report["errors"]))

    def test_rigid_matching_wrong_receipt_fails(self):
        """Both dumps carry the same corrupted .rigid (pair bytes agree), but
        the recomputed 46-word and 26-word FNV hashes no longer match the log
        rows, so the receipt itself is rejected."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            for dm in (dump, odump):
                p = dm / "f1" / "main.rigid"
                data = bytearray(p.read_bytes())
                data[9 * 4] ^= 0x01  # first of draw 0: structurally valid, both hashes change
                p.write_bytes(bytes(data))
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigid_digest_mismatch" in e for e in report["errors"]))
            self.assertTrue(any("levelrigidkey_hash_mismatch" in e for e in report["errors"]))
            self.assertFalse(any("pair_rigid_bytes_mismatch" in e for e in report["errors"]))

    def test_rigid_stale_history_fails(self):
        """history=1 whose previous matrix is not the previous sampled frame's
        world: no adjacent proof and no moving history."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root, stale_history=True)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("rigid_history_without_adjacent_proof" in e
                                for e in report["errors"]))
            self.assertTrue(any("no_moving_history_across_run" in e
                                for e in report["errors"]))

    def test_rigid_invalid_pixel_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            draws = self.surface_draws(3)
            self.write_rigid_sample(dump, 1, "main", 4, 4, draws, vp_for(1),
                                    rigid_ordinal=99)  # >= 2 selected rigid draws
            self.write_rigid_sample(odump, 1, "main", 4, 4, draws, vp_for(1),
                                    rigid_ordinal=99)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("rigid_id_ordinal_out_of_range" in e
                                for e in report["errors"]))
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            draws = self.surface_draws(3)
            self.write_rigid_sample(dump, 1, "main", 4, 4, draws, vp_for(1),
                                    rigid_alpha=0)  # not opaque
            self.write_rigid_sample(odump, 1, "main", 4, 4, draws, vp_for(1),
                                    rigid_alpha=0)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("rigid_alpha_not_255" in e for e in report["errors"]))

    def test_rigid_no_foreground_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root, no_rigid_pixels=True)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("no_rigid_foreground_across_run" in e
                                for e in report["errors"]))

    def test_rigid_error_lines_fail_without_flag(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            log.write_text(log.read_text()
                           + "LEVELRIGID error boom\n"
                           + "LEVELRIGIDKEY error boom\n"
                           + "LEVELRIGIDISSUE error boom\n")
            out = root / "r.json"
            rc, report = self.run_cli_json("--log", str(log), "--dump", str(dump),
                                           "--frames", "0", "--output", str(out))
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigid_error_line" in e for e in report["errors"]))
            self.assertTrue(any("levelrigidkey_error_line" in e for e in report["errors"]))
            self.assertTrue(any("levelrigidissue_error_line" in e for e in report["errors"]))

    def test_rigid_file_extra_without_flag_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            rc, report = self.run_atmosphere(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("extra_sample_files" in e for e in report["errors"]))

    def test_rigid_pair_bytes_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            p = odump / "f1" / "main.rigid"
            data = bytearray(p.read_bytes())
            data[-1] ^= 0xFF
            p.write_bytes(bytes(data))
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("pair_rigid_bytes_mismatch" in e for e in report["errors"]))

    def test_rigid_sparse_frames_with_motion_pass(self):
        """Sampled frames 1,2,4: the 2->4 gap has unknown intermediate views,
        so the moving history at play 4 is never compared across the gap;
        the adjacent 1->2 pair still provides the mandatory real proof."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(
                root, sampled=(1, 2, 4), history_plays=(2, 4))
            rc, report = self.run_rigid(root, log, dump, olog, odump, frames="1,2,4")
            self.assertEqual(rc, 0, report["errors"])
            play4 = next(s for s in report["samples"] if s["play"] == 4)
            self.assertEqual(play4["views"]["main"]["rigid"]["history"], 2)

    def test_rigid_dropped_history_on_persistent_key_fails(self):
        """Adjacent sampled frames where a key present in both drops to
        history=0: rejected as missing history for a persistent key."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root, drop_history=True)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("rigid_history_missing_for_persistent_key" in e
                                for e in report["errors"]))

    def test_rigid_history_on_new_key_fails(self):
        """A history=1 draw whose key is absent from the previous adjacent
        sampled frame is rejected as history on a new key."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root, new_key_history=True)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("rigid_history_on_new_key" in e
                                for e in report["errors"]))

    def test_rigid_more_dynamic_than_static_valid(self):
        """selected may exceed the LEVELIVE draws count (static-only) as long
        as it stays within the 4096 dynamic bound."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root, extra_main=4)
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            # 6 rigid draws against 3 static LEVELIVE draws: valid.
            self.assertEqual(play1["views"]["main"]["rigid"]["draws"], 6)

    def test_rigid_selected_over_limit_rejected_before_decode(self):
        """selected > 4096 is rejected from the log row and before the .rigid
        receipt is decoded (garbage receipt bytes are never parsed)."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            for lg in (log, olog):
                out = []
                for l in lg.read_text(encoding="utf-8").splitlines():
                    parts = l.split()
                    if len(parts) > 4 and parts[0] == "LEVELRIGID" and parts[1] == "101" \
                            and parts[2] == "main":
                        parts[3] = "5002"  # total = selected+multi+other
                        parts[4] = "5000"
                        l = " ".join(parts)
                    elif len(parts) == 5 and parts[0] == "LEVELRIGIDKEY" \
                            and parts[1] == "101" and parts[2] == "main":
                        parts[3] = "5000"
                        l = " ".join(parts)
                    out.append(l)
                lg.write_text("\n".join(out) + "\n", encoding="utf-8")
            for dm in (dump, odump):
                (dm / "f1" / "main.rigid").write_bytes(b"\x01\x02\x03")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelrigid_selected_over_limit" in e
                                for e in report["errors"]))
            self.assertTrue(any("levelrigid_selected_exceeds_limit" in e
                                for e in report["errors"]))
            # The unaligned garbage receipt was never decoded.
            self.assertFalse(any("rigid_size_not_row_aligned" in e
                                 for e in report["errors"]))

    def test_parse_rigid_binary_fail_closed(self):
        good = self.rigid_rows_for(1, "main")
        good_bytes = self.rigid_bytes(good)

        class FakeRun:
            errors: list[str] = []

        def parse(data, gen=7):
            run = FakeRun()
            run.errors = []
            rows = level_live.parse_rigid_binary(data, gen, "t", run)
            return rows, run.errors

        rows, errs = parse(good_bytes)
        self.assertIsNotNone(rows)
        self.assertEqual(errs, [])
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0][0], 0)
        self.assertEqual(rows[1][0], 1)

        def corrupt(word_idx, value):
            bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
            bad[word_idx] = value
            return struct.pack(f"<{len(bad)}I", *bad)

        # Size not word aligned / not row aligned.
        _, errs = parse(good_bytes + b"\x01")
        self.assertTrue(any("rigid_size_not_word_aligned" in e for e in errs))
        _, errs = parse(good_bytes[:-4])
        self.assertTrue(any("rigid_size_not_row_aligned" in e for e in errs))
        # Non-dense ordinal.
        _, errs = parse(corrupt(46, 5))
        self.assertTrue(any("rigid_non_dense_ordinal" in e for e in errs))
        # Zero lifetime / zero model / count not a multiple of 3 / bad history.
        _, errs = parse(corrupt(2, 0))
        self.assertTrue(any("rigid_zero_lifetime" in e for e in errs))
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[3] = 0  # modelLo := 0
        bad[4] = 0  # modelHi := 0 -> model == 0
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("rigid_zero_model" in e for e in errs))
        _, errs = parse(corrupt(10, 4))
        self.assertTrue(any("rigid_count_not_positive" in e for e in errs))
        # first+count widened past the uint32 domain (no wraparound allowed).
        _, errs = parse(corrupt(9, 0xFFFFFFFF))
        self.assertTrue(any("rigid_first_count_uint32_overflow" in e for e in errs))
        _, errs = parse(corrupt(12, 2))
        self.assertTrue(any("rigid_history_not_0_or_1" in e for e in errs))
        # Generation mismatch.
        _, errs = parse(good_bytes, gen=8)
        self.assertTrue(any("rigid_generation_mismatch" in e for e in errs))
        # Non-finite and non-affine world.
        _, errs = parse(corrupt(14, 0x7FC00000))
        self.assertTrue(any("rigid_nonfinite_matrix" in e for e in errs))
        _, errs = parse(corrupt(14 + 15, 0x3F800001))
        self.assertTrue(any("rigid_world_not_affine" in e for e in errs))
        # history=0 with previous != world.
        _, errs = parse(corrupt(30, 0x3F800001))
        self.assertTrue(any("rigid_no_history_previous_differs" in e for e in errs))
        # Duplicate (object,lifetime,model,child) key in draw 1.
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[46 + 1] = 10      # draw 1 object := draw 0 object
        bad[46 + 2] = 100     # draw 1 lifetime := draw 0 lifetime
        bad[46 + 3] = 0xABCD  # draw 1 modelLo := draw 0 modelLo
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("rigid_duplicate_draw_key" in e for e in errs))
        # Empty file is a valid zero-draw receipt.
        rows, errs = parse(b"")
        self.assertEqual(rows, [])
        self.assertEqual(errs, [])


    # ---- N6 M2: --skin mode ----

    def skin_rows_for(self, play: int, view: str, gen: int = 7,
                      stale_history: bool = False,
                      history_plays: tuple[int, ...] = (2,),
                      drop_history: bool = False,
                      bone_count: int = 4, influences: int = 3,
                      move_palette: bool = True) -> list[list[int]]:
        """Synthetic variable-length .skin rows. Main views carry 2 draws;
        pip views carry zero (empty receipt, empty digests). Main views at
        the sampled history plays (default play 2, adjacent to sampled play
        1) carry history=1 with previous equal to play 1's world and palette
        (adjacent proof) and a moved world; with move_palette (default) the
        current palette also moves numerically since play 1 (moving bone
        history); move_palette=False leaves the palette static (world-only
        motion, which must NOT count as moving). stale_history breaks the
        proof by making previous the moved world and palette; drop_history
        keeps history=0 on the persistent keys."""
        n = 2 if view == "main" else 0
        rows = []
        for i in range(n):
            world = np.eye(4, dtype=np.float32)
            prev = np.eye(4, dtype=np.float32)
            palette = (np.arange(bone_count * 12, dtype=np.float32) * 0.01 + 1.0)
            prev_palette = palette.copy()
            history = 0
            if play in history_plays and view == "main" and not drop_history:
                history = 1
                world[3, 0] = 1.0  # moved since play 1 (index 15+12, affine-safe)
                if stale_history:
                    prev = world.copy()  # not play 1's world: no proof
                    prev_palette = palette + 1.0  # not play 1's palette either
                elif move_palette:
                    palette = palette + 0.5  # numeric bone motion since play 1
            words = [i, 20 + i, 200 + i, 0xBEEF + i, 0x5678, 0,
                     0xCAFE + i, 0, 0, 6, 8, influences, bone_count, history, gen]
            for mat in (world, prev):
                words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                          for x in mat.ravel()]
            for pal in (palette, prev_palette):
                words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                          for x in pal.ravel()]
            rows.append(words)
        return rows

    def skin_bytes(self, rows: list[list[int]]) -> bytes:
        words = [w for r in rows for w in r]
        return struct.pack(f"<{len(words)}I", *words)

    def skin_log_lines(self, dev: int, view: str, rows: list[list[int]],
                       issue: bool, corrupt_key_digest: bool = False) -> list[str]:
        tuples = [tuple(r) for r in rows]
        selected = len(tuples)
        history = sum(1 for r in tuples if r[13] == 1)
        digest = level_live.fnv1a64_words(tuples)
        kdigest = level_live.skin_key_digest(tuples)
        if corrupt_key_digest:
            kdigest = f"{int(kdigest, 16) ^ 1:016x}"
        lines = [f"LEVELSKIN {dev} {view} {selected} {history} {digest} {kdigest}"]
        if issue:
            lines.append(f"LEVELSKINISSUE {dev} {view} {selected} {kdigest}")
        return lines

    def write_skin_sample(self, dump_root: Path, play: int, view: str,
                          w: int, h: int, draws: list[tuple[int, ...]],
                          vp: np.ndarray, skin_ordinal: int = 0,
                          skin_alpha: int = 255, no_skin: bool = False) -> None:
        """Sky-background sample (skin implies rigid implies atmosphere) with
        one static foreground pixel at (1, 1), one high-bit rigid pixel at
        (0, 1) and one skin (0xc0000000) pixel at (0, 2)."""
        d = dump_root / f"f{play}"
        issued = "".join(" ".join(str(v) for v in row) + "\n" for row in draws)
        (d / f"{view}.issued").write_bytes(issued.encode("ascii"))
        vals = level_live.sky_words_to_f32(tuple(self.sky_words()))
        id_arr = np.zeros((h, w), dtype="<u4")
        color_arr = np.zeros((h, w), dtype="<u4")
        depth_arr = np.ones((h, w), dtype="<f4")
        for y in range(h):
            for x in range(w):
                r, g, b, _a, _c = level_live.sky_pixel_rgba(vp, vals, x, y, w, h)
                color_arr[y, x] = np.uint32(r | (g << 8) | (b << 16) | (255 << 24))
        if draws:
            id_arr[1, 1] = np.uint32(draws[0][1] + 1)
            kind = self.SURFACE_KINDS.get(draws[0][2], 1)
            rgb = (255, 0, 255) if kind == 0 else (7, 8, 9)
            color_arr[1, 1] = np.uint32(rgb[0] | (rgb[1] << 8) | (rgb[2] << 16) | (255 << 24))
            depth_arr[1, 1] = np.float32(0.5)
        # (0, 1) rigid pixel: the (0, 0) grid point must stay sky so the
        # atmosphere oracle keeps coverage across the run.
        id_arr[0, 1] = np.uint32(0x80000000 | 0)
        color_arr[0, 1] = np.uint32(9 | (8 << 8) | (7 << 16) | (255 << 24))
        depth_arr[0, 1] = np.float32(0.25)
        if not no_skin:
            id_arr[0, 2] = np.uint32(0xC0000000 | skin_ordinal)
            color_arr[0, 2] = np.uint32(5 | (6 << 8) | (7 << 16) | (skin_alpha << 24))
            depth_arr[0, 2] = np.float32(0.25)
        (d / f"{view}.id.raw").write_bytes(id_arr.tobytes())
        (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
        (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())

    def build_skin_pair(self, root: Path, stale_history: bool = False,
                        drop_history: bool = False,
                        sampled: tuple[int, ...] = (1, 2),
                        no_skin_pixels: bool = False, skin_ordinal: int = 0,
                        skin_alpha: int = 255,
                        corrupt_key_digest: bool = False,
                        move_palette: bool = True) -> tuple[Path, Path, Path, Path]:
        """Rigid pair plus ordered LEVELSKIN rows per view in both logs,
        LEVELSKINISSUE rows in the control, <view>.skin receipts in the
        sampled views of both dumps (empty for pip), the LEVELRIGID multi
        field rewritten to the skin selected count, and one 0xc0000000 skin
        pixel per sampled view. Sampled plays are adjacent (1, 2)."""
        log, dump, olog, odump = self.build_rigid_pair(root, sampled=sampled)
        for lg, dm, issue in ((log, dump, False), (olog, odump, True)):
            lines = lg.read_text(encoding="utf-8").splitlines()
            skin_rows: dict[tuple[int, str], list[list[int]]] = {}
            for dev, view, _, _ in view_rows_from_log(lg):
                play = dev - 100
                rows = self.skin_rows_for(play, view, stale_history=stale_history,
                                          drop_history=drop_history,
                                          move_palette=move_palette)
                skin_rows[(dev, view)] = rows
                if play in sampled:
                    (dm / f"f{play}" / f"{view}.skin").write_bytes(self.skin_bytes(rows))
            out = []
            for line in lines:
                parts = line.split()
                if parts[:1] == ["LEVELRIGID"] and parts[2] in ("main", "pip"):
                    dev, view = int(parts[1]), parts[2]
                    multi = len(skin_rows[(dev, view)])
                    selected, other = int(parts[4]), int(parts[6])
                    parts[3] = str(selected + multi + other)  # total
                    parts[5] = str(multi)
                    line = " ".join(parts)
                out.append(line)
            extra = []
            for dev, view, _, _ in view_rows_from_log(lg):
                extra.extend(self.skin_log_lines(dev, view, skin_rows[(dev, view)],
                                                 issue,
                                                 corrupt_key_digest=corrupt_key_digest))
            lg.write_text("\n".join(out + extra) + "\n", encoding="utf-8")
        for dm in (dump, odump):
            for dev, view, _, _ in view_rows_from_log(log):
                play = dev - 100
                if play not in sampled:
                    continue
                draws = (self.surface_draws(2 + (play % 2)) if view == "main"
                         else self.surface_draws(1))
                vp = vp_for(play + 1000) if view == "pip" else vp_for(play)
                self.write_skin_sample(dm, play, view, 4, 4, draws, vp,
                                       no_skin=no_skin_pixels or view == "pip",
                                       skin_ordinal=skin_ordinal,
                                       skin_alpha=skin_alpha)
        return log, dump, olog, odump

    def run_skin(self, root, log, dump, olog, odump, *extra, frames="1,2"):
        out = root / "rs.json"
        return self.run_cli_json("--log", str(log), "--dump", str(dump),
                                 "--other-log", str(olog), "--other-dump", str(odump),
                                 "--frames", frames, "--last", "4",
                                 "--output", str(out), "--skin", *extra)

    def test_skin_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["skin"] and report["rigid"])
            self.assertEqual(len(report["primary"]["skins"]), 6)
            self.assertEqual(len(report["primary"]["skin_issues"]), 0)
            self.assertEqual(len(report["other"]["skin_issues"]), 6)
            self.assertEqual(report["skin_streams"]["primary"]["main"]["total_selected"], 10)
            self.assertEqual(report["skin_streams"]["primary"]["main"]["total_history"], 2)
            # Pip views carry zero skin draws with the empty digests.
            pip = next(r for r in report["primary"]["skins"] if r["view"] == "pip")
            self.assertEqual(pip["selected"], 0)
            self.assertEqual(pip["digest"], "cbf29ce484222325")
            self.assertEqual(pip["key_digest"], "cbf29ce484222325")
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            skin = play1["views"]["main"]["skin"]
            self.assertEqual(skin["draws"], 2)
            self.assertEqual(skin["history"], 0)
            self.assertEqual(skin["digest"], skin["recomputed"])
            self.assertEqual(skin["key_digest"], skin["recomputed_key"])
            self.assertEqual(play1["views"]["main"]["skin_foreground_pixels"], 1)
            play2 = next(s for s in report["samples"] if s["play"] == 2)
            self.assertEqual(play2["views"]["main"]["skin"]["history"], 2)

    def test_skin_requires_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = self.build_skin_pair(root)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "1,2", "--skin")
            self.assertEqual(rc, 2)

    def test_skin_implies_rigid_and_gates(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            # Strip the LEVELRIGID rows: --skin implies --rigid, so the rigid
            # gate must fire too.
            for p in (log, olog):
                p.write_text("\n".join(
                    l for l in p.read_text().splitlines()
                    if not l.startswith("LEVELRIGID ")) + "\n", encoding="utf-8")
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(report["skin"] and report["rigid"])
            self.assertTrue(any("levelrigid_missing" in e for e in report["errors"]))

    def test_skinissue_in_native_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            srow = next(l for l in log.read_text().splitlines()
                        if l.startswith("LEVELSKIN "))
            parts = srow.split()
            issue = f"LEVELSKINISSUE {parts[1]} {parts[2]} {parts[3]} {parts[6]}"
            log.write_text(log.read_text() + issue + "\n")
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelskinissue_not_allowed_in_native" in e
                                for e in report["errors"]))

    def test_skinissue_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            lines = olog.read_text().splitlines()
            for i, l in enumerate(lines):
                if l.startswith("LEVELSKINISSUE "):
                    parts = l.split()
                    parts[4] = "0" if parts[4] != "0" else "1"
                    lines[i] = " ".join(parts)
                    break
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelskinissue_mismatch" in e for e in report["errors"]))

    def test_skin_selected_not_rigid_multi_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            # Same wrong selected on both sides: the pair compare agrees, but
            # the within-log multi equality must fail.
            for p in (log, olog):
                lines = p.read_text().splitlines()
                for i, l in enumerate(lines):
                    parts = l.split()
                    if parts[:1] == ["LEVELSKIN"] and parts[2] == "main":
                        parts[3] = str(int(parts[3]) + 1)  # wrong selected
                        lines[i] = " ".join(parts)
                        break
                p.write_text("\n".join(lines) + "\n")
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelskin_selected_not_rigid_multi" in e
                                for e in report["errors"]))

    def test_skin_corrupted_key_digest_agrees_both_sides_fails(self):
        """Both logs carry the same wrong keyDigest (pair compare passes), but
        the internally recomputed key digest from the .skin receipt must fail."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root, corrupt_key_digest=True)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelskin_key_digest_mismatch" in e
                                for e in report["errors"]))
            self.assertFalse(any("levelskin_pair_mismatch" in e for e in report["errors"]))
            self.assertFalse(any("pair_skin_bytes_mismatch" in e for e in report["errors"]))

    def test_skin_corrupted_history_agrees_both_sides_fails(self):
        """Stale history written identically into both runs: the byte-exact
        pair compare and the recomputed digests agree, but the adjacent-frame
        history proof must still reject it on internally recomputed data."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root, stale_history=True)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("skin_history_without_adjacent_proof" in e
                                for e in report["errors"]))
            self.assertFalse(any("pair_skin_bytes_mismatch" in e for e in report["errors"]))
            self.assertFalse(any("levelskin_digest_mismatch" in e for e in report["errors"]))
            self.assertFalse(any("levelskin_pair_mismatch" in e for e in report["errors"]))

    def test_skin_dropped_history_on_persistent_key_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root, drop_history=True)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("skin_history_missing_for_persistent_key" in e
                                for e in report["errors"]))

    def test_skin_error_lines_fail_without_flag(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            log.write_text(log.read_text() + "LEVELSKIN error boom\n"
                           + "LEVELSKINISSUE error boom\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_skin_file_extra_without_flag_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_rigid_pair(root)
            (dump / "f1" / "main.skin").write_bytes(b"")
            rc, report = self.run_rigid(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("extra_sample_files" in e for e in report["errors"]))

    def test_skin_pair_bytes_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            data = bytearray((odump / "f1" / "main.skin").read_bytes())
            data[0] ^= 0xFF
            (odump / "f1" / "main.skin").write_bytes(bytes(data))
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("pair_skin_bytes_mismatch" in e for e in report["errors"]))

    def test_skin_id_ordinal_out_of_range_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root, skin_ordinal=5)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("skin_id_ordinal_out_of_range" in e
                                for e in report["errors"]))

    def test_skin_alpha_not_255_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root, skin_alpha=128)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("skin_alpha_not_255" in e for e in report["errors"]))

    def test_skin_no_foreground_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root, no_skin_pixels=True)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("no_skin_foreground_across_run" in e
                                for e in report["errors"]))

    def test_skin_zero_selected_wrong_digest_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            # Corrupt the zero-selected pip LEVELSKIN digest identically on
            # both sides: the pair compare agrees, the empty-digest rule fails.
            for p in (log, olog):
                lines = p.read_text().splitlines()
                for i, l in enumerate(lines):
                    parts = l.split()
                    if parts[:1] == ["LEVELSKIN"] and parts[2] == "pip" and parts[3] == "0":
                        parts[5] = "0000000000000001"
                        parts[6] = "0000000000000001"
                        lines[i] = " ".join(parts)
                p.write_text("\n".join(lines) + "\n")
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelskin_zero_selected_digest" in e
                                for e in report["errors"]))
            self.assertTrue(any("levelskin_zero_key_digest" in e
                                for e in report["errors"]))

    def test_skin_selected_over_limit_rejected_before_decode(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            for p in (log, olog):
                lines = p.read_text().splitlines()
                for i, l in enumerate(lines):
                    parts = l.split()
                    if parts[:1] == ["LEVELSKIN"] and parts[1] == "101" and parts[2] == "main":
                        parts[3] = "5000"
                        lines[i] = " ".join(parts)
                p.write_text("\n".join(lines) + "\n")
            for dm in (dump, odump):
                (dm / "f1" / "main.skin").write_bytes(b"\x01\x02\x03")
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelskin_selected_over_limit" in e
                                for e in report["errors"]))
            self.assertTrue(any("levelskin_selected_exceeds_limit" in e
                                for e in report["errors"]))
            # The unaligned garbage receipt was never decoded.
            self.assertFalse(any("skin_size_not_word_aligned" in e
                                 for e in report["errors"]))

    def test_skin_world_only_motion_not_moving_fails(self):
        """All observed draws carry world motion with history=1 but no bone
        palette change, with both files and hashes self-consistent: the run
        must fail with no_moving_skin_history_across_run and no history-proof
        errors (the adjacent bitwise checks still pass)."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root, move_palette=False)
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("no_moving_skin_history_across_run" in e
                                for e in report["errors"]))
            # Files and hashes are self-consistent: digests, pair bytes and
            # the adjacent bitwise history proofs all pass.
            self.assertFalse(any("levelskin_digest_mismatch" in e
                                 for e in report["errors"]))
            self.assertFalse(any("levelskin_key_digest_mismatch" in e
                                 for e in report["errors"]))
            self.assertFalse(any("pair_skin_bytes_mismatch" in e
                                 for e in report["errors"]))
            self.assertFalse(any("skin_history_without_adjacent_proof" in e
                                 for e in report["errors"]))
            self.assertFalse(any("no_adjacent_skin_history_proof_across_run" in e
                                 for e in report["errors"]))

    def test_skin_draw_moved_numeric_palette_only(self):
        """skin_draw_moved requires an actual numeric bone palette change on
        a history=1 draw: world-only motion and signed-zero bit flips in the
        palette are not motion."""
        rows = self.skin_rows_for(2, "main")  # history=1, world+palette moved
        moved = tuple(rows[0])
        self.assertEqual(moved[13], 1)
        self.assertTrue(level_live.skin_draw_moved(moved))

        # World-only motion: static palette -> not moving.
        rows = self.skin_rows_for(2, "main", move_palette=False)
        world_only = tuple(rows[0])
        self.assertEqual(world_only[13], 1)
        self.assertNotEqual(tuple(world_only[15:31]), tuple(world_only[31:47]))
        self.assertFalse(level_live.skin_draw_moved(world_only))

        # Signed-zero bit flip in the previous palette is not motion (base
        # row has bitwise-identical palettes; flip +0.0 to -0.0 on one word).
        row = list(world_only)
        row[47] = 0x00000000  # current palette word = +0.0
        row[47 + world_only[12] * 12] = 0x80000000  # previous palette word = -0.0
        self.assertNotEqual(tuple(row[47:47 + world_only[12] * 12]),
                            tuple(row[47 + world_only[12] * 12:]))
        self.assertFalse(level_live.skin_draw_moved(tuple(row)))

        # history=0 never counts as moving, even with a palette difference
        # (which the parser would reject anyway).
        row = list(moved)
        row[13] = 0
        self.assertFalse(level_live.skin_draw_moved(tuple(row)))

    def test_parse_skin_binary_record_and_size_caps(self):
        """The parser rejects decoding more than 4096 records even when the
        named count is low, and a tightened max_bytes bound rejects the file
        before the word tuple is allocated."""
        class FakeRun:
            errors: list[str] = []

        def parse(data, gen=7, max_bytes=None):
            run = FakeRun()
            run.errors = []
            rows = level_live.parse_skin_binary(data, gen, "t", run,
                                                max_bytes=max_bytes)
            return rows, run.errors

        # 4097 minimal valid rows (bone_count=1): excess rejected at record 4096.
        row_len = 47 + 2 * 1 * 12
        words = []
        eye = list(np.eye(4, dtype=np.float32).ravel())
        pal = [1.0] * 12
        for i in range(level_live.MAX_SKIN_DRAWS + 1):
            head = [i, i, 1, 0xBEEF, 0x5678, 0, 0xCAFE, 0, 0, 3, 8, 1, 1, 0, 7]
            vals = head + eye + eye + pal + pal
            words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                      if j >= 15 else x for j, x in enumerate(vals)]
        data = struct.pack(f"<{len(words)}I", *words)
        rows, errs = parse(data)
        self.assertIsNone(rows)
        self.assertTrue(any("skin_too_many_draws" in e for e in errs))

        # Exactly 4096 records still parse.
        words = words[:4096 * row_len]
        data = struct.pack(f"<{len(words)}I", *words)
        rows, errs = parse(data)
        self.assertIsNotNone(rows)
        self.assertEqual(len(rows), 4096)
        self.assertEqual(errs, [])

        # Tightened allocation bound: min(format cap, max_bytes) applies.
        good = self.skin_bytes(self.skin_rows_for(1, "main"))
        rows, errs = parse(good, max_bytes=len(good) - 4)
        self.assertIsNone(rows)
        self.assertTrue(any("skin_oversize" in e for e in errs))
        rows, errs = parse(good, max_bytes=len(good))
        self.assertIsNotNone(rows)
        self.assertEqual(errs, [])

    def test_parse_skin_binary_fail_closed(self):
        good = self.skin_rows_for(1, "main")
        good_bytes = self.skin_bytes(good)

        class FakeRun:
            errors: list[str] = []

        def parse(data, gen=7):
            run = FakeRun()
            run.errors = []
            rows = level_live.parse_skin_binary(data, gen, "t", run)
            return rows, run.errors

        rows, errs = parse(good_bytes)
        self.assertIsNotNone(rows)
        self.assertEqual(errs, [])
        self.assertEqual(len(rows), 2)
        self.assertEqual(len(rows[0]), 47 + 2 * 4 * 12)
        self.assertEqual(level_live.skin_key_digest(rows),
                         level_live.skin_key_digest([tuple(r) for r in good]))

        def corrupt(word_idx, value):
            bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
            bad[word_idx] = value
            return struct.pack(f"<{len(bad)}I", *bad)

        # Not word aligned / truncated row / truncated palette.
        _, errs = parse(good_bytes + b"\x01")
        self.assertTrue(any("skin_size_not_word_aligned" in e for e in errs))
        _, errs = parse(good_bytes[:-4])
        self.assertTrue(any("skin_truncated_palette" in e for e in errs))
        _, errs = parse(good_bytes[:100])
        self.assertTrue(any("skin_truncated_row" in e for e in errs))
        # Non-dense ordinal.
        _, errs = parse(corrupt(47 + 96, 5))
        self.assertTrue(any("skin_non_dense_ordinal" in e for e in errs))
        # Zero lifetime / zero model / bad count / first+count overflow.
        _, errs = parse(corrupt(2, 0))
        self.assertTrue(any("skin_zero_lifetime" in e for e in errs))
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[3] = 0
        bad[4] = 0
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("skin_zero_model" in e for e in errs))
        _, errs = parse(corrupt(9, 4))
        self.assertTrue(any("skin_count_not_positive" in e for e in errs))
        _, errs = parse(corrupt(8, 0xFFFFFFFF))
        self.assertTrue(any("skin_first_count_uint32_overflow" in e for e in errs))
        # Influences 0 / 5, boneCount 0 / 129 (fail closed over 128).
        _, errs = parse(corrupt(11, 0))
        self.assertTrue(any("skin_influences_out_of_range" in e for e in errs))
        _, errs = parse(corrupt(11, 5))
        self.assertTrue(any("skin_influences_out_of_range" in e for e in errs))
        _, errs = parse(corrupt(12, 0))
        self.assertTrue(any("skin_bone_count_out_of_range" in e for e in errs))
        _, errs = parse(corrupt(12, 129))
        self.assertTrue(any("skin_bone_count_out_of_range" in e for e in errs))
        # History / generation.
        _, errs = parse(corrupt(13, 2))
        self.assertTrue(any("skin_history_not_0_or_1" in e for e in errs))
        _, errs = parse(good_bytes, gen=8)
        self.assertTrue(any("skin_generation_mismatch" in e for e in errs))
        # Non-finite world / palette.
        _, errs = parse(corrupt(15, 0x7FC00000))
        self.assertTrue(any("skin_nonfinite_matrix" in e for e in errs))
        _, errs = parse(corrupt(47, 0x7FC00000))
        self.assertTrue(any("skin_nonfinite_palette" in e for e in errs))
        # Non-affine world.
        _, errs = parse(corrupt(15 + 15, 0x3F800001))
        self.assertTrue(any("skin_world_not_affine" in e for e in errs))
        # history=0 with previous palette differing (prev palette starts at
        # 47 + boneCount*12 = 95 for boneCount=4).
        _, errs = parse(corrupt(47 + 48, 0x3F800001))
        self.assertTrue(any("skin_no_history_previous_differs" in e for e in errs))
        # Duplicate (object,lifetime,model,child) key in draw 1.
        row_len = 47 + 2 * 4 * 12
        bad = list(struct.unpack(f"<{len(good_bytes)//4}I", good_bytes))
        bad[row_len + 1] = 20
        bad[row_len + 2] = 200
        bad[row_len + 3] = 0xBEEF
        _, errs = parse(struct.pack(f"<{len(bad)}I", *bad))
        self.assertTrue(any("skin_duplicate_draw_key" in e for e in errs))
        # Empty file is a valid zero-draw receipt.
        rows, errs = parse(b"")
        self.assertEqual(rows, [])
        self.assertEqual(errs, [])


    # ---- N6 M3: --hands mode ----

    def hands_projection(self) -> np.ndarray:
        """Valid HUD handsProjection: [12],[13],[15] zero, [14] = -0.005,
        perspective axis [3],[7],[11] = (0,0,1) unit, differs from world VP."""
        m = np.eye(4, dtype=np.float32)
        m[0, 0] = 2.0
        m[1, 1] = 2.5
        m[2, 2] = 1.0002
        m[2, 3] = 1.0      # flat index 11
        m[3, 2] = -0.005   # flat index 14
        m[3, 3] = 0.0      # flat index 15 must be zero
        return m

    def hands_rows_for(self, play: int, gen: int = 7,
                       stale_history: bool = False,
                       history_plays: tuple[int, ...] = (2,),
                       drop_history: bool = False,
                       move_palette: bool = True,
                       pair_lifetime: int = 500,
                       slot2_lifetime: int | None = None,
                       history_slots: tuple[int, ...] = (1, 2)) -> list[list[int]]:
        """Two .hands rows (arm slots 1 and 2) sharing the pair lifetime.
        At the sampled history plays (default play 2, adjacent to sampled
        play 1) the slots in history_slots carry history=1 with previous
        equal to play 1's world and palette and a numerically moved palette
        (moving joints)."""
        rows = []
        for i in (0, 1):
            slot = i + 1
            lifetime = pair_lifetime if slot2_lifetime is None or slot == 1 \
                else slot2_lifetime
            world = np.eye(4, dtype=np.float32)
            prev = np.eye(4, dtype=np.float32)
            palette = (np.arange(4 * 12, dtype=np.float32) * 0.01 + 2.0)
            prev_palette = palette.copy()
            history = 0
            if play in history_plays and slot in history_slots and not drop_history:
                history = 1
                world[3, 0] = 1.0 + slot  # moved since play 1
                if stale_history:
                    prev = world.copy()
                    prev_palette = palette + 1.0
                elif move_palette:
                    palette = palette + 0.5
            words = [i, slot, lifetime, 0xAAAA + i, 0x1111, i,
                     0xBEEF + i, 0, 0, 6, 8, 3, 4, history, gen]
            for mat in (world, prev):
                words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                          for x in mat.ravel()]
            for pal in (palette, prev_palette):
                words += [struct.unpack("<I", struct.pack("<f", float(x)))[0]
                          for x in pal.ravel()]
            rows.append(words)
        return rows

    def hands_log_lines(self, dev: int, rows: list[list[int]], issue: bool,
                        proj: np.ndarray | None = None,
                        corrupt_key_digest: bool = False) -> list[str]:
        tuples = [tuple(r) for r in rows]
        selected = len(tuples)
        history = sum(1 for r in tuples if r[13] == 1)
        digest = level_live.fnv1a64_words(tuples)
        kdigest = level_live.skin_key_digest(tuples)
        if corrupt_key_digest:
            kdigest = f"{int(kdigest, 16) ^ 1:016x}"
        words = " ".join(mat_to_hex_words(proj if proj is not None
                                          else self.hands_projection()))
        lines = [f"LEVELHANDS {dev} main {selected} {history} {digest} {kdigest} {words}"]
        if issue:
            lines.append(f"LEVELHANDSISSUE {dev} main {selected} {kdigest} {words}")
        return lines

    def add_hands_pixel(self, dump_root: Path, play: int, view: str,
                        ordinal: int = 0, alpha: int = 255,
                        depth: float = 0.01) -> None:
        """Add one 0xe0000000 hands pixel at (0, 3) to an existing sample."""
        d = dump_root / f"f{play}"
        w = 4
        id_arr = np.frombuffer((d / f"{view}.id.raw").read_bytes(),
                               dtype="<u4").reshape(4, w).copy()
        color_arr = np.frombuffer((d / f"{view}.color.raw").read_bytes(),
                                  dtype="<u4").reshape(4, w).copy()
        depth_arr = np.frombuffer((d / f"{view}.depth.raw").read_bytes(),
                                  dtype="<f4").reshape(4, w).copy()
        id_arr[0, 3] = np.uint32(0xE0000000 | ordinal)
        color_arr[0, 3] = np.uint32(3 | (4 << 8) | (5 << 16) | (alpha << 24))
        depth_arr[0, 3] = np.float32(depth)
        (d / f"{view}.id.raw").write_bytes(id_arr.tobytes())
        (d / f"{view}.color.raw").write_bytes(color_arr.tobytes())
        (d / f"{view}.depth.raw").write_bytes(depth_arr.tobytes())

    def build_hands_pair(self, root: Path, sampled: tuple[int, ...] = (1, 2),
                         no_hands_pixels: bool = False,
                         hands_ordinal: int = 0, hands_alpha: int = 255,
                         hands_depth: float = 0.01,
                         corrupt_key_digest: bool = False,
                         stale_history: bool = False, drop_history: bool = False,
                         move_palette: bool = True,
                         slot2_lifetime: int | None = None,
                         history_slots: tuple[int, ...] = (1, 2),
                         neg_zero_proj: bool = False,
                         bad_proj: str | None = None) -> tuple[Path, Path, Path, Path]:
        """Skin pair plus ordered main-only LEVELHANDS rows in both logs,
        LEVELHANDSISSUE rows in the control, main.hands receipts in the
        sampled main views of both dumps, and one 0xe0000000 hands pixel
        per sampled main view."""
        log, dump, olog, odump = self.build_skin_pair(
            root, sampled=sampled, stale_history=stale_history,
            drop_history=drop_history, move_palette=move_palette)
        for lg, dm, issue in ((log, dump, False), (olog, odump, True)):
            lines = lg.read_text(encoding="utf-8").splitlines()
            hands_rows: dict[int, list[list[int]]] = {}
            for dev, view, _, _ in view_rows_from_log(lg):
                if view != "main":
                    continue
                play = dev - 100
                rows = self.hands_rows_for(play, stale_history=stale_history,
                                           drop_history=drop_history,
                                           move_palette=move_palette,
                                           slot2_lifetime=slot2_lifetime,
                                           history_slots=history_slots)
                hands_rows[dev] = rows
                if play in sampled:
                    (dm / f"f{play}" / "main.hands").write_bytes(self.skin_bytes(rows))
            proj = self.hands_projection()
            if neg_zero_proj:
                # Indices [12],[13],[15] as IEEE -0.0 (0x80000000): still
                # numerically zero, accepted by the portable checks.
                proj = proj.copy()
                proj[3, 0] = -0.0
                proj[3, 1] = -0.0
                proj[3, 3] = -0.0
            if bad_proj == "z":
                proj = proj.copy()
                proj[3, 2] = -0.006
            elif bad_proj == "world_vp":
                proj = vp_for(1)
            extra = []
            for dev, view, _, _ in view_rows_from_log(lg):
                if view == "main":
                    extra.extend(self.hands_log_lines(
                        dev, hands_rows[dev], issue, proj=proj,
                        corrupt_key_digest=corrupt_key_digest))
            lg.write_text("\n".join(lines + extra) + "\n", encoding="utf-8")
        for dm in (dump, odump):
            for play in sampled:
                if not no_hands_pixels:
                    self.add_hands_pixel(dm, play, "main", ordinal=hands_ordinal,
                                         alpha=hands_alpha, depth=hands_depth)
        return log, dump, olog, odump

    def run_hands(self, root, log, dump, olog, odump, *extra, frames="1,2"):
        out = root / "rh.json"
        return self.run_cli_json("--log", str(log), "--dump", str(dump),
                                 "--other-log", str(olog), "--other-dump", str(odump),
                                 "--frames", frames, "--last", "4",
                                 "--output", str(out), "--hands", *extra)

    def test_hands_positive(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            self.assertTrue(report["hands"] and report["skin"] and report["rigid"])
            self.assertEqual(len(report["primary"]["hands_rows"]), 5)
            self.assertEqual(len(report["primary"]["hands_issues"]), 0)
            self.assertEqual(len(report["other"]["hands_issues"]), 5)
            self.assertEqual(report["hands_streams"]["primary"]["total_selected"], 10)
            self.assertEqual(report["hands_streams"]["primary"]["total_history"], 2)
            play1 = next(s for s in report["samples"] if s["play"] == 1)
            hands = play1["views"]["main"]["hands"]
            self.assertEqual(hands["draws"], 2)
            self.assertEqual(hands["history"], 0)
            self.assertEqual(hands["slots"], [1, 2])
            self.assertEqual(hands["digest"], hands["recomputed"])
            self.assertEqual(hands["key_digest"], hands["recomputed_key"])
            self.assertEqual(play1["views"]["main"]["hands_foreground_pixels"], 1)
            self.assertNotIn("hands", play1["views"].get("pip", {}))
            play2 = next(s for s in report["samples"] if s["play"] == 2)
            self.assertEqual(play2["views"]["main"]["hands"]["history"], 2)

    def test_hands_requires_pair(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, _, _ = self.build_hands_pair(root)
            rc = self.run_cli("--log", str(log), "--dump", str(dump),
                              "--frames", "1,2", "--hands")
            self.assertEqual(rc, 2)

    def test_hands_implies_skin_and_gates(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            # Strip the LEVELSKIN rows: --hands implies --skin, so the skin
            # gate must fire too.
            for p in (log, olog):
                p.write_text("\n".join(
                    l for l in p.read_text().splitlines()
                    if not l.startswith("LEVELSKIN ")) + "\n", encoding="utf-8")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(report["hands"] and report["skin"])
            self.assertTrue(any("levelskin_missing" in e for e in report["errors"]))

    def test_hands_missing_row_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            lines = log.read_text().splitlines()
            victim = next(l for l in lines if l.startswith("LEVELHANDS "))
            log.write_text("\n".join(l for l in lines if l != victim) + "\n")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelhands_missing" in e for e in report["errors"]))

    def test_hands_pip_row_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            h = next(l for l in log.read_text().splitlines()
                     if l.startswith("LEVELHANDS "))
            parts = h.split()
            pip_row = " ".join([parts[0], parts[1], "pip"] + parts[3:])
            log.write_text(log.read_text() + pip_row + "\n")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("malformed_levelhands_line" in e
                                for e in report["errors"]))

    def test_handsissue_in_native_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            h = next(l for l in log.read_text().splitlines()
                     if l.startswith("LEVELHANDS "))
            parts = h.split()
            issue = " ".join(["LEVELHANDSISSUE", parts[1], "main", parts[3],
                              parts[6]] + parts[7:])
            log.write_text(log.read_text() + issue + "\n")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelhandsissue_not_allowed_in_native" in e
                                for e in report["errors"]))

    def test_handsissue_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            lines = olog.read_text().splitlines()
            for i, l in enumerate(lines):
                if l.startswith("LEVELHANDSISSUE "):
                    parts = l.split()
                    parts[4] = "0" if parts[4] != "0" else "1"
                    lines[i] = " ".join(parts)
                    break
            olog.write_text("\n".join(lines) + "\n")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelhandsissue_mismatch" in e
                                for e in report["errors"]))

    def test_hands_corrupted_key_digest_agrees_both_sides_fails(self):
        """Both logs carry the same wrong keyDigest (pair compare passes),
        but the internally recomputed key digest from main.hands must fail."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root,
                                                           corrupt_key_digest=True)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelhands_key_digest_mismatch" in e
                                for e in report["errors"]))
            self.assertFalse(any("levelhands_pair_mismatch" in e
                                 for e in report["errors"]))
            self.assertFalse(any("pair_hands_bytes_mismatch" in e
                                 for e in report["errors"]))

    def test_hands_stale_history_agrees_both_sides_fails(self):
        """Stale history written identically into both runs: the byte-exact
        pair compare and recomputed digests agree, but the adjacent-frame
        hands history proof must reject it on internally recomputed data."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, stale_history=True)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("hands_history_without_adjacent_proof" in e
                                for e in report["errors"]))
            self.assertFalse(any("pair_hands_bytes_mismatch" in e
                                 for e in report["errors"]))
            self.assertFalse(any("levelhands_digest_mismatch" in e
                                 for e in report["errors"]))
            self.assertFalse(any("levelhands_pair_mismatch" in e
                                 for e in report["errors"]))

    def test_hands_dropped_history_on_persistent_key_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, drop_history=True)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("hands_history_missing_for_persistent_key" in e
                                for e in report["errors"]))

    def test_hands_bad_projection_agrees_both_sides_fails(self):
        """A wrong handsProjection written identically into both logs (pair
        compare passes) must still fail the portable projection checks."""
        for bad, code in (("z", "levelhands_projection_z_not_minus_0_005"),
                          ("world_vp", "levelhands_projection_equals_world_vp")):
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                log, dump, olog, odump = self.build_hands_pair(root, bad_proj=bad)
                rc, report = self.run_hands(root, log, dump, olog, odump)
                self.assertEqual(rc, 1)
                self.assertTrue(any(code in e for e in report["errors"]),
                                (bad, report["errors"]))
                self.assertFalse(any("levelhands_pair_mismatch" in e
                                     for e in report["errors"]))

    def test_hands_pair_lifetime_mismatch_fails(self):
        """Slot 2 carrying a different lifetime than slot 1 in the same view
        (identically on both sides) violates the common pair lifetime."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, slot2_lifetime=999)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("hands_pair_lifetime_mismatch" in e
                                for e in report["errors"]))
            self.assertFalse(any("pair_hands_bytes_mismatch" in e
                                 for e in report["errors"]))

    def test_hands_error_lines_fail_without_flag(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump = build_run(root, "native", range(0, 2), (0,))
            log.write_text(log.read_text() + "LEVELHANDS error boom\n"
                           + "LEVELHANDSISSUE error boom\n")
            rc = self.run_cli("--log", str(log), "--dump", str(dump), "--frames", "0")
            self.assertEqual(rc, 1)

    def test_hands_file_extra_without_flag_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_skin_pair(root)
            (dump / "f1" / "main.hands").write_bytes(b"")
            rc, report = self.run_skin(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("extra_sample_files" in e for e in report["errors"]))

    def test_hands_missing_receipt_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            (dump / "f1" / "main.hands").unlink()
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("missing_sample_files" in e for e in report["errors"]))

    def test_hands_pair_bytes_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            data = bytearray((odump / "f1" / "main.hands").read_bytes())
            data[0] ^= 0xFF
            (odump / "f1" / "main.hands").write_bytes(bytes(data))
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("pair_hands_bytes_mismatch" in e
                                for e in report["errors"]))

    def test_hands_id_ordinal_out_of_range_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, hands_ordinal=5)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("hands_id_ordinal_out_of_range" in e
                                for e in report["errors"]))

    def test_hands_alpha_not_255_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, hands_alpha=128)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("hands_alpha_not_255" in e for e in report["errors"]))

    def test_hands_depth_out_of_range_fails(self):
        """Hands pixels render at rmNear: depth must be in [0, 0.02]."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, hands_depth=0.5)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("hands_depth_out_of_range" in e
                                for e in report["errors"]))

    def test_hands_id_in_pip_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            for dm in (dump, odump):
                self.add_hands_pixel(dm, 1, "pip")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("hands_id_in_non_main_view" in e
                                for e in report["errors"]))

    def test_hands_no_foreground_fails(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, no_hands_pixels=True)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("no_hands_foreground_across_run" in e
                                for e in report["errors"]))

    def test_hands_world_only_motion_not_moving_fails(self):
        """history=1 with world-only motion on both slots (self-consistent
        files and hashes): no moving joint per slot across the run."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, move_palette=False)
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("no_moving_hands_slot1_across_run" in e
                                for e in report["errors"]))
            self.assertTrue(any("no_moving_hands_slot2_across_run" in e
                                for e in report["errors"]))
            self.assertFalse(any("pair_hands_bytes_mismatch" in e
                                 for e in report["errors"]))
            self.assertFalse(any("hands_history_without_adjacent_proof" in e
                                 for e in report["errors"]))

    def test_hands_selected_over_limit_rejected_before_decode(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root)
            for p in (log, olog):
                lines = p.read_text().splitlines()
                for i, l in enumerate(lines):
                    parts = l.split()
                    if parts[:1] == ["LEVELHANDS"] and parts[1] == "101":
                        parts[3] = "5000"
                        lines[i] = " ".join(parts)
                p.write_text("\n".join(lines) + "\n")
            for dm in (dump, odump):
                (dm / "f1" / "main.hands").write_bytes(b"\x01\x02\x03")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelhands_selected_over_limit" in e
                                for e in report["errors"]))
            self.assertTrue(any("levelhands_selected_exceeds_limit" in e
                                for e in report["errors"]))
            # The unaligned garbage receipt was never decoded.
            self.assertFalse(any("skin_size_not_word_aligned" in e
                                 for e in report["errors"]))

    def test_hands_projection_checks_unit(self):
        proj = self.hands_projection()
        bits = tuple(mat_to_hex_words(proj))
        f32 = level_live.hex_words_to_f32(list(bits))
        self.assertEqual(level_live.hands_projection_problems(bits, f32, tuple(mat_to_hex_words(vp_for(1)))), [])
        # [14] out of tolerance.
        bad = proj.copy()
        bad[3, 2] = -0.006
        bbits = tuple(mat_to_hex_words(bad))
        self.assertIn("projection_z_not_minus_0_005",
                      level_live.hands_projection_problems(bbits, level_live.hex_words_to_f32(list(bbits)), tuple(mat_to_hex_words(vp_for(1)))))
        # Axis not unit.
        bad = proj.copy()
        bad[2, 3] = 2.0
        bbits = tuple(mat_to_hex_words(bad))
        self.assertIn("projection_axis_not_unit",
                      level_live.hands_projection_problems(bbits, level_live.hex_words_to_f32(list(bbits)), tuple(mat_to_hex_words(vp_for(1)))))
        # Nonzero [15].
        bad = proj.copy()
        bad[3, 3] = 1.0
        bbits = tuple(mat_to_hex_words(bad))
        self.assertIn("projection_row3_not_zero",
                      level_live.hands_projection_problems(bbits, level_live.hex_words_to_f32(list(bbits)), tuple(mat_to_hex_words(vp_for(1)))))
        # NaN word.
        bbits = list(bits)
        bbits[0] = "7fc00000"
        self.assertIn("nonfinite_projection",
                      level_live.hands_projection_problems(tuple(bbits), level_live.hex_words_to_f32(bbits), tuple(mat_to_hex_words(vp_for(1)))))


    def test_hands_negative_zero_projection_agrees_passes(self):
        """Indices [12],[13],[15] as IEEE -0.0 (0x80000000) on BOTH sides are
        numerically zero and accepted; the pair/issue compare is bitwise, so
        identical signed zeros agree."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, neg_zero_proj=True)
            # Sanity: the logs really carry the negative-zero words.
            self.assertIn("80000000", next(
                l for l in log.read_text().splitlines()
                if l.startswith("LEVELHANDS ")))
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 0, report["errors"])
            self.assertFalse(any("projection_row3_not_zero" in e
                                 for e in report["errors"]))
            self.assertFalse(any("levelhands_pair_mismatch" in e
                                 for e in report["errors"]))

    def test_hands_signed_zero_disagreement_across_pair_fails(self):
        """Primary carries +0.0 (0x00000000) at index [12] while the control
        carries -0.0 (0x80000000): both are numerically zero for the portable
        checks, but the exact bitwise pair equality must reject the sign
        disagreement."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root, neg_zero_proj=True)
            lines = log.read_text().splitlines()
            out = []
            for l in lines:
                parts = l.split()
                if parts[:1] in (["LEVELHANDS"], ["LEVELHANDSISSUE"]):
                    # Flip every 0x80000000 projection word back to +0.0.
                    start = 7 if parts[0] == "LEVELHANDS" else 5
                    parts[start:] = ["00000000" if w == "80000000" else w
                                     for w in parts[start:]]
                    l = " ".join(parts)
                out.append(l)
            log.write_text("\n".join(out) + "\n")
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("levelhands_pair_mismatch" in e
                                for e in report["errors"]))
            # The portable projection checks themselves accept both signs.
            self.assertFalse(any("projection_row3_not_zero" in e
                                 for e in report["errors"]))

    def test_hands_adjacent_proof_requires_both_slots(self):
        """History=1 on slot 1 only at the adjacent history play: the
        adjacent-frame proof must cover BOTH arm slots across the run."""
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            log, dump, olog, odump = self.build_hands_pair(root,
                                                           history_slots=(1,))
            rc, report = self.run_hands(root, log, dump, olog, odump)
            self.assertEqual(rc, 1)
            self.assertTrue(any("no_adjacent_hands_proof_slot2_across_run" in e
                                for e in report["errors"]))
            self.assertFalse(any("no_adjacent_hands_proof_slot1_across_run" in e
                                 for e in report["errors"]))


if __name__ == "__main__":
    unittest.main()
