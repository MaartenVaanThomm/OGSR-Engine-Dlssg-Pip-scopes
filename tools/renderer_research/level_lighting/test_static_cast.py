#!/usr/bin/env python3
"""Tests for static_cast.py using synthetic TEMP fixtures only.

Author: Muse Spark 1.3 (Meta, T3 Code)

Every fixture is generated under the system temporary directory; nothing is
read from or written to the repository. Run with ``py -3.11 -B``::

    py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting \\
        -p "test_static_cast.py"
"""

import contextlib
import csv
import io
import json
import struct
import tempfile
import unittest
from pathlib import Path

import static_cast

PLAY = 7
DEV = 647
GENS = {"pip": (1, 2, 3), "main": (4, 5, 6)}
ROW_A = "10 0 3 n 0 0 50 0 12 - - - - - ok"
ROW_B = "11 0 5 x 2 2 60 120 36 - - - - - ok"
ROW_C = "12 2 4 n 1 1 50 100 36 1 4 100 20 12 ok"
ROW_UNK = "- - - - - - 18 0 6 - - - - - unk"


def cast_row(view, casc, gen, ordinal, reason, tail):
    return f"LEVELINV cast {view} {casc} {gen} {ordinal} {reason} 0 {tail}"


def world_rows(view, casc):
    gen = GENS[view][casc]
    rows = [cast_row(view, casc, gen, 0, "ok", ROW_A),
            cast_row(view, casc, gen, 1, "instanced", ROW_UNK),
            cast_row(view, casc, gen, 2, "ok", ROW_B),
            cast_row(view, casc, gen, 3, "missing", ROW_UNK),
            cast_row(view, casc, gen, 4, "unsupported", ROW_C)]
    ordinal = 5
    for _ in range(static_cast.ACCUM_SUFFIX[casc]):
        rows.append(cast_row(view, casc, gen, ordinal, "accumulation", ROW_UNK))
        ordinal += 1
    return rows


def log_text(frame=DEV, rows_fn=None):
    rows = []
    for view, casc in static_cast.LISTS:
        rows.extend((rows_fn or world_rows)(view, casc))
    total = len(rows)
    lines = [f"LEVELINV begin cast {frame} 100"]
    lines.extend(rows)
    lines.append("LEVELINV shader 3 def_shaders/def_vertex/mtl/synthetic")
    lines.append(f"LEVELINV end cast {frame} {total}")
    return "\n".join(lines) + "\n"


def issued_records():
    return [(0, 10, 3, 0, 0, 32, 50, 200, 0, 12, 0xFFFFFFFF, 0, 1, 0xFFFFFFFF, 0, 0),
            (2, 11, 5, 2, 2, 12, 60, 210, 120, 36, 0xFFFFFFFF, 1, 1, 0xFFFFFFFF, 0, 0),
            (4, 12, 4, 1, 1, 32, 50, 20, 100, 36, 1, 0, 2, 7,
             static_cast.ALPHAREF_CUTOUT_BITS, 24)]


def write_route(path, pairs, header=("play_frame", "dev_frame")):
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(list(header))
        writer.writerows(pairs)


def write_world(root, play=PLAY, dev=DEV, rows_fn=None, records_fn=None,
                drop=(), extra_root=(), route_pairs=None):
    ref = root / "ref.log"
    ref.write_text(log_text(dev, rows_fn), encoding="utf-8")
    write_route(root / "route.csv",
                [(play, dev)] if route_pairs is None else route_pairs)
    dump = root / "dump"
    play_dir = dump / f"f{play}"
    play_dir.mkdir(parents=True)
    for view, casc in static_cast.LISTS:
        name = f"{view}.sun{casc}.issued"
        if (view, casc) in drop:
            continue
        records = (records_fn or (lambda _v, _c: issued_records()))(view, casc)
        (play_dir / name).write_bytes(b"".join(struct.pack("<16I", *rec) for rec in records))
    for name in extra_root:
        (dump / name).write_bytes((dump / f"f{play}" / name).read_bytes())
    return ref, dump


def run_checker(ref, dump, play=PLAY, extra=(), route=None):
    out = ref.parent / "report.json"
    route_path = Path(route) if route is not None else ref.parent / "route.csv"
    code = static_cast.main(["--dump", str(dump), "--reference", str(ref),
                             "--play", str(play), "--route", str(route_path),
                             "--output", str(out)] + list(extra))
    return code, json.loads(out.read_text(encoding="utf-8"))


def run_cli(args):
    """Run the CLI for input-error paths that write no JSON report."""
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        try:
            code = static_cast.main(args)
        except SystemExit as stop:
            code = stop.code
    return code, err.getvalue()


def codes(report):
    return [failure["code"] for failure in report["failures"]]


class StaticCastTests(unittest.TestCase):
    def test_baseline_valid(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 0)
            self.assertEqual(report["status"], "valid")
            self.assertEqual(report["play"], PLAY)
            self.assertEqual(report["device_frame"], DEV)
            self.assertNotEqual(report["play"], report["device_frame"])
            self.assertEqual(len(report["groups"]), 6)
            self.assertEqual(report["totals"],
                             {"submitted": 38, "static": 18, "instanced": 6,
                              "missing": 6, "accumulation": 8, "issued_records": 18})
            first = report["groups"][0]
            self.assertEqual((first["view"], first["cascade"], first["generation"]),
                             ("pip", 0, 1))
            self.assertTrue(first["match"])
            self.assertEqual(first["mismatches"], [])

    def test_malformed_row(self):
        def rows(view, casc):
            out = world_rows(view, casc)
            if (view, casc) == ("pip", 0):
                out[0] = out[0].rsplit(" ", 1)[0]
            return out
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=rows)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("malformed_cast_row", codes(report))

    def test_unknown_reason(self):
        def rows(view, casc):
            return [row.replace(" missing ", " nonindexed ", 1) if (view, casc) == ("main", 1)
                    else row for row in world_rows(view, casc)]
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=rows)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("unknown_cast_reason", codes(report))

    def test_wrong_geometry(self):
        def records(view, casc):
            recs = [list(rec) for rec in issued_records()]
            if (view, casc) == ("pip", 0):
                recs[0][6] += 1
            return recs
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), records_fn=records)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("static_range_mismatch", codes(report))
            group = next(g for g in report["groups"] if g["view"] == "pip" and g["cascade"] == 0)
            self.assertFalse(group["match"])
            self.assertEqual(group["mismatches"][0]["fields"][0]["field"], "baseVertex")

    def test_lod_mismatch(self):
        def records(view, casc):
            recs = [list(rec) for rec in issued_records()]
            if (view, casc) == ("main", 2):
                recs[2][10] = 2
            return recs
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), records_fn=records)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("static_range_mismatch", codes(report))

    def test_vertex_count_mismatch_on_progressive(self):
        def records(view, casc):
            recs = [list(rec) for rec in issued_records()]
            if (view, casc) == ("pip", 1):
                recs[2][7] = 21
            return recs
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), records_fn=records)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("static_range_mismatch", codes(report))

    def test_ordinal_gap_in_r4(self):
        def rows(view, casc):
            out = world_rows(view, casc)
            if (view, casc) == ("pip", 2):
                out[2] = out[2].replace(" 2 ok ", " 9 ok ", 1)
            return out
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=rows)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("cast_ordinal_gap", codes(report))

    def test_omitted_list(self):
        def rows(view, casc):
            return [] if (view, casc) == ("main", 2) else world_rows(view, casc)
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=rows)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("cast_lists_missing", codes(report))

    def test_missing_issued_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), drop={("pip", 1)})
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("issued_missing", codes(report))

    def test_reordered_receipts(self):
        def records(view, casc):
            recs = issued_records()
            if (view, casc) == ("main", 0):
                recs = [recs[1], recs[0], recs[2]]
            return recs
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), records_fn=records)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("static_reordered", codes(report))

    def test_cutout_violations(self):
        for field, bad in (("alphaRef", 0), ("image", 0xFFFFFFFF), ("uvOffset", 0)):
            with self.subTest(field=field):
                def records(view, casc, field=field, bad=bad):
                    recs = [list(rec) for rec in issued_records()]
                    if (view, casc) == ("pip", 0):
                        recs[2][{"alphaRef": 14, "image": 13, "uvOffset": 15}[field]] = bad
                    return recs
                with tempfile.TemporaryDirectory() as tmp:
                    ref, dump = write_world(Path(tmp), records_fn=records)
                    code, report = run_checker(ref, dump)
                    self.assertEqual(code, 1)
                    self.assertIn("static_range_mismatch", codes(report))

    def test_truncated_and_short_receipts(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            target = dump / f"f{PLAY}" / "pip.sun0.issued"
            target.write_bytes(target.read_bytes() + b"\x00")
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("issued_truncated", codes(report))
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            target = dump / f"f{PLAY}" / "main.sun2.issued"
            target.write_bytes(target.read_bytes()[:-64])
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("issued_count_mismatch", codes(report))

    def test_duplicate_block(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            with ref.open("a", encoding="utf-8") as stream:
                stream.write(log_text())
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("reference_malformed", codes(report))

    def test_duplicate_issued(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), extra_root=("pip.sun0.issued",))
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("issued_duplicate", codes(report))

    def test_play_not_found(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            code, err = run_cli(["--dump", str(dump), "--reference", str(ref),
                                 "--play", "250",
                                 "--route", str(ref.parent / "route.csv")])
            self.assertEqual(code, 2)
            self.assertIn("--route", err)
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            route = ref.parent / "route999.csv"
            write_route(route, [(PLAY, 999)])
            code, report = run_checker(ref, dump, route=route)
            self.assertEqual(code, 1)
            self.assertIn("play_not_found", codes(report))
            self.assertIn("999", report["failures"][0]["detail"])

    def test_route_selects_device_block_not_play_block(self):
        def altered(view, casc):
            out = world_rows(view, casc)
            if (view, casc) == ("pip", 0):
                out[0] = out[0].replace("10 0 3", "11 0 3", 1)
            return out
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            real = ref.read_text(encoding="utf-8")
            ref.write_text(log_text(frame=PLAY, rows_fn=altered) + real,
                           encoding="utf-8")
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 0)
            self.assertEqual(report["status"], "valid")
            self.assertEqual(report["play"], PLAY)
            self.assertEqual(report["device_frame"], DEV)

    def test_route_sentinel_rows_ignored(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), route_pairs=[("-1", "387"), ("-1", "388"),
                                                             (PLAY, DEV)])
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 0)
            self.assertEqual(report["status"], "valid")

    def test_route_rejects(self):
        bad = {
            "missing_play_column": (("dev_frame",), [("647",)]),
            "missing_dev_column": (("play_frame",), [("7",)]),
            "duplicated_play_column": (("play_frame", "play_frame", "dev_frame"),
                                       [("7", "7", "647")]),
            "duplicated_dev_column": (("play_frame", "dev_frame", "dev_frame"),
                                      [("7", "647", "647")]),
            "duplicate_target": (("play_frame", "dev_frame"),
                                 [("7", "647"), ("7", "648")]),
            "missing_target": (("play_frame", "dev_frame"), [("8", "647")]),
            "malformed_play": (("play_frame", "dev_frame"), [("abc", "647")]),
            "malformed_dev": (("play_frame", "dev_frame"), [("7", "")]),
            "out_of_range_play": (("play_frame", "dev_frame"), [("4294967296", "647")]),
            "out_of_range_dev": (("play_frame", "dev_frame"), [("7", "99999999999")]),
            "negative_dev": (("play_frame", "dev_frame"), [("7", "-1")]),
            "negative_play": (("play_frame", "dev_frame"), [("-2", "647")]),
            "sentinel_bad_dev": (("play_frame", "dev_frame"), [("-1", "abc")]),
            "sentinel_negative_dev": (("play_frame", "dev_frame"), [("-1", "-1")]),
            "sentinel_out_of_range_dev": (("play_frame", "dev_frame"),
                                          [("-1", "4294967296")]),
            "huge_digits": (("play_frame", "dev_frame"), [("7", "9" * 5000)]),
            "conflicting_reverse": (("play_frame", "dev_frame"),
                                    [("7", "647"), ("8", "647")]),
            "extra_field": (("play_frame", "dev_frame"), [("7", "647", "x")]),
        }
        for name, (header, rows) in bad.items():
            with self.subTest(name=name):
                with tempfile.TemporaryDirectory() as tmp:
                    ref, dump = write_world(Path(tmp))
                    route = ref.parent / "route.csv"
                    write_route(route, rows, header=header)
                    code, err = run_cli(["--dump", str(dump), "--reference", str(ref),
                                         "--play", str(PLAY), "--route", str(route)])
                    self.assertEqual(code, 2, name)
                    self.assertIn("--route", err, name)

    def test_route_empty_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            route = ref.parent / "route.csv"
            route.write_text("", encoding="utf-8")
            code, err = run_cli(["--dump", str(dump), "--reference", str(ref),
                                 "--play", str(PLAY), "--route", str(route)])
            self.assertEqual(code, 2)
            self.assertIn("--route", err)

    def test_route_cli_errors(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            route = str(ref.parent / "route.csv")
            code, _err = run_cli(["--dump", str(dump), "--reference", str(ref),
                                  "--play", str(PLAY)])
            self.assertEqual(code, 2)
            code, err = run_cli(["--dump", str(dump), "--reference", str(ref),
                                 "--play", str(PLAY),
                                 "--route", str(ref.parent / "missing.csv")])
            self.assertEqual(code, 2)
            self.assertIn("--route", err)
            code, err = run_cli(["--dump", str(dump), "--reference", str(ref),
                                 "--play", str(PLAY), "--route", str(dump)])
            self.assertEqual(code, 2)
            self.assertIn("--route", err)

    def test_accumulation_suffix_rules(self):
        def short(view, casc):
            out = world_rows(view, casc)
            return out[:-1] if (view, casc) == ("pip", 0) else out
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=short)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("accumulation_suffix", codes(report))

        def renumber(out):
            fixed = []
            for index, row in enumerate(out):
                parts = row.split()
                parts[5] = str(index)
                fixed.append(" ".join(parts))
            return fixed

        def mid(view, casc):
            out = world_rows(view, casc)
            if (view, casc) == ("main", 1):
                out.insert(1, out.pop())
                out = renumber(out)
            return out
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=mid)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("accumulation_suffix", codes(report))

    def test_fallback_claiming_buffers(self):
        def rows(view, casc):
            out = world_rows(view, casc)
            if (view, casc) == ("pip", 0):
                out[1] = out[1].replace(ROW_UNK, ROW_A, 1)
            return out
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=rows)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("fallback_with_range", codes(report))

    def test_static_type_rules(self):
        def rows(view, casc):
            out = world_rows(view, casc)
            if (view, casc) == ("main", 0):
                out[0] = out[0].replace("10 0 3", "10 2 3", 1)
            return out
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp), rows_fn=rows)
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("static_type_mismatch", codes(report))

    def test_end_total_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            text = ref.read_text(encoding="utf-8").replace(f"end cast {DEV} 38",
                                                           f"end cast {DEV} 37")
            ref.write_text(text, encoding="utf-8")
            code, report = run_checker(ref, dump)
            self.assertEqual(code, 1)
            self.assertIn("cast_end_total_mismatch", codes(report))

    def test_usage_errors(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref, dump = write_world(Path(tmp))
            route = str(ref.parent / "route.csv")
            self.assertEqual(static_cast.main(["--dump", str(dump), "--reference", str(ref),
                                              "--play", "x", "--route", route]), 2)
            self.assertEqual(static_cast.main(["--dump", str(dump / "nope"),
                                              "--reference", str(ref),
                                              "--play", "7", "--route", route]), 2)


if __name__ == "__main__":
    unittest.main()
