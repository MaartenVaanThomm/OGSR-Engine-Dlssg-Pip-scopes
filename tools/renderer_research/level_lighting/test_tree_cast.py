#!/usr/bin/env python3
"""Tests for tree_cast.py using synthetic TEMP fixtures only.

Author: Muse Spark 1.3 (Meta, T3 Code)

Every fixture is generated under the system temporary directory; nothing is
read from or written to the repository. Run with ``py -3.11 -B``::

    py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting \\
        -p "test_tree_cast.py"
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
import tree_cast

PLAY = 9
DEV = 51
GENS = {"pip": (11, 12, 13), "main": (21, 22, 23)}
STATIC_TAIL = "10 0 3 n 0 0 50 0 12 - - - - - ok"
ACCUM_SUFFIX = static_cast.ACCUM_SUFFIX


def cast_row(view, casc, gen, ordinal, reason, tail):
    return f"LEVELINV cast {view} {casc} {gen} {ordinal} {reason} 0 {tail}"


def instanced_tail(vbase, start, count):
    return f"- - - - - - {vbase} {start} {count} - - - - - unk"


def instance_rows(seed, num):
    return [[float(seed * 64 + num * 16 + slot + 1) for slot in range(16)]
            for _ in range(num)]


def pack_batch(ordinal, shader, vb, ib, bv, nv, bi, ni, lod, mode, image,
               alpha, uv, kind, rows):
    header = struct.pack("<10Ii7I", ordinal, 5, shader, vb, ib, 32, bv, nv,
                         bi, ni, lod, 0, mode, image, alpha, uv, kind,
                         len(rows))
    body = b"".join(struct.pack("<16f", *row) for row in rows)
    return header + body, tree_cast._fnv1a32(body)


def tree_line(view, dev, ctx, ordinal, kind, vb, ib, vbase, ibase, shader,
              countV, startI, pc, lod, lodCount, swoff, inst, digest,
              name="tree_vis"):
    if kind == "st":
        swverts, swtris = 0, 0
    else:
        swverts, swtris = countV, pc
    return (f"TREEINV tree {view} {dev} {ctx} {ordinal} {kind} {vb} {ib} "
            f"{vbase} {ibase} {shader} {countV} {startI} {pc} {lod} "
            f"{lodCount} {swoff} {swverts} {swtris} {inst} {digest} {name}")


def slot_spec(view, casc, ordinal=1, kind="pm", inst=2, batch_kind=1):
    """One synthetic slot: cast tail, tree record fields and trees bytes."""
    idx = static_cast.LISTS.index((view, casc))
    vbase = 1000 + idx * 100
    ibase = 5000 + idx * 200
    shader = 507
    countV, pc = 10, 6
    if kind == "st":
        lod, lodCount, swoff, startI = -1, 0, 0, ibase
    else:
        lod, lodCount, swoff, startI = 2, 4, 30, ibase + 30
    rows = instance_rows(idx + 1, inst)
    if batch_kind == 3:
        mode, image, alpha, uv = 2, 7, static_cast.ALPHAREF_CUTOUT_BITS, 24
    else:
        mode, image, alpha, uv = 1, 0xFFFFFFFF, 0, 0
    # Native firstIndex carries the slid window start, not the member base.
    blob, digest = pack_batch(ordinal, shader, 0, 0, vbase, countV, startI,
                              pc * 3, lod, mode, image, alpha, uv, batch_kind,
                              rows)
    rec = {"view": view, "ctx": casc, "ordinal": ordinal, "kind": kind,
           "vbase": vbase, "ibase": ibase, "shader": shader, "countV": countV,
           "startI": startI, "pc": pc, "lod": lod, "lodCount": lodCount,
           "swoff": swoff, "inst": inst, "digest": digest}
    return rec, blob


WORLD_KINDS = {("pip", 0): ("st", 2), ("main", 0): ("pm", 3),
               ("pip", 1): ("pm", 1), ("main", 1): ("st", 1),
               ("pip", 2): ("pm", 1), ("main", 2): ("pm", 1)}


def world_specs(skip=()):
    """Per-list (cast rows, tree record or None, trees blob or None)."""
    specs = {}
    for view, casc in static_cast.LISTS:
        gen = GENS[view][casc]
        rows = [cast_row(view, casc, gen, 0, "ok", STATIC_TAIL)]
        ordinal = 1
        rec, blob = None, None
        if (view, casc) not in skip:
            kind, batch_kind = WORLD_KINDS[(view, casc)]
            rec, blob = slot_spec(view, casc, ordinal, kind, 2, batch_kind)
            rows.append(cast_row(view, casc, gen, ordinal, "instanced",
                                 instanced_tail(rec["vbase"], rec["startI"],
                                                rec["pc"] * 3)))
            ordinal += 1
        for _ in range(ACCUM_SUFFIX[casc]):
            rows.append(cast_row(view, casc, gen, ordinal, "accumulation",
                                 instanced_tail(18, 0, 6)))
            ordinal += 1
        specs[(view, casc)] = (rows, rec, blob)
    return specs


def log_text(specs, frame=DEV, dev=DEV, extra_tail=True, mutate=None):
    rows = []
    for view, casc in static_cast.LISTS:
        rows.extend(specs[(view, casc)][0])
    total = len(rows)
    lines = [f"LEVELINV begin cast {frame} 100"]
    lines.extend(rows)
    lines.append("LEVELINV shader 3 def_shaders/def_vertex/mtl/synthetic")
    lines.append(f"LEVELINV end cast {frame} {total}")
    tree_ord = {}
    for view, casc in static_cast.LISTS:
        rec = specs[(view, casc)][1]
        if rec is None:
            continue
        tree_ord.setdefault(casc, 0)
        line = tree_line(view, dev, casc, tree_ord[casc], rec["kind"], 0, 0,
                         rec["vbase"], rec["ibase"], rec["shader"],
                         rec["countV"], rec["startI"], rec["pc"], rec["lod"],
                         rec["lodCount"], rec["swoff"], rec["inst"],
                         rec["digest"])
        tree_ord[casc] += 1
        lines.append(line)
    if extra_tail:
        lines.append(tree_line("main", dev, 2, tree_ord.get(2, 0), "st", 0, 0, 9999,
                               8888, 507, 10, 8888, 6, -1, 0, 0, 1,
                               "deadbeef", "tail extra words here"))
        lines.append(f"TREEINV tree pip {dev} 9 0 st 0 0 1 2 507 3 2 1 -1 0 0 "
                     f"0 0 1 cafebabe some non-shadow context tail")
        lines.append(f"TREEINV tree frame {dev} 0 0 st 0 0 1 2 507 3 2 1 -1 0 "
                     f"0 0 0 1 cafebabe frame view")
        lines.append(f"TREEINV tree pip 999 0 0 st 0 0 1 2 507 3 2 1 -1 0 0 0 "
                     f"0 1 cafebabe other device")
    if mutate is not None:
        lines = mutate(lines)
    return "\n".join(lines) + "\n"


def write_world(root, play=PLAY, dev=DEV, skip=(), route_pairs=None,
                mutate=None, drop_blobs=(), extra_root=(), no_blobs=False,
                corrupt=None, extra_tail=True):
    specs = world_specs(skip=skip)
    ref = root / "ref.log"
    ref.write_text(log_text(specs, dev=dev, mutate=mutate,
                            extra_tail=extra_tail), encoding="utf-8")
    with (root / "route.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["play_frame", "dev_frame"])
        writer.writerows([(play, dev)] if route_pairs is None else route_pairs)
    dump = root / "dump"
    play_dir = dump / f"f{play}"
    play_dir.mkdir(parents=True)
    for view, casc in static_cast.LISTS:
        if (view, casc) in drop_blobs:
            continue
        blob = specs[(view, casc)][2]
        if blob is None or no_blobs:
            continue
        data = corrupt(blob, view, casc) if corrupt else blob
        (play_dir / f"{view}.sun{casc}.trees").write_bytes(data)
    for name in extra_root:
        (dump / name).write_bytes((play_dir / name).read_bytes())
    return ref, dump


def run_checker(ref, dump, play=PLAY, extra=(), route=None):
    out = ref.parent / "report.json"
    route_path = Path(route) if route is not None else ref.parent / "route.csv"
    code = tree_cast.main(["--dump", str(dump), "--reference", str(ref),
                           "--play", str(play), "--route", str(route_path),
                           "--output", str(out)] + list(extra))
    return code, json.loads(out.read_text(encoding="utf-8"))


def run_cli(args):
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        try:
            code = tree_cast.main(args)
        except SystemExit as stop:
            code = stop.code
    return code, err.getvalue()


def codes(report):
    return [failure["code"] for failure in report["failures"]]


class ValidWorldTest(unittest.TestCase):
    def test_valid_world(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_valid_"))
        ref, dump = write_world(root)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "valid")
        self.assertEqual(report["play"], PLAY)
        self.assertEqual(report["device_frame"], DEV)
        self.assertEqual(len(report["groups"]), 6)
        self.assertTrue(all(group["match"] for group in report["groups"]))
        self.assertEqual(report["totals"]["tree_batches"], 6)
        self.assertEqual(report["totals"]["tree_instances"], 12)
        self.assertEqual(report["totals"]["tree_records"], 7)
        kinds = {(group["view"], group["cascade"]): group["tree_batches"]
                 for group in report["groups"]}
        self.assertTrue(all(count == 1 for count in kinds.values()))

    def test_zero_tree_group_is_valid(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_zero_"))
        ref, dump = write_world(root, skip=(("main", 2),), extra_tail=False)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "valid")
        group = [item for item in report["groups"]
                 if (item["view"], item["cascade"]) == ("main", 2)][0]
        self.assertTrue(group["match"])
        self.assertEqual(group["tree_batches"], 0)
        self.assertIsNone(group["trees_file"])
        self.assertEqual(report["totals"]["tree_batches"], 5)


class InputErrorTest(unittest.TestCase):
    def test_route_missing_play(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_noroute_"))
        ref, dump = write_world(root, route_pairs=[(PLAY, DEV)])
        code, _ = run_cli(["--dump", str(dump), "--reference", str(ref),
                           "--play", "4", "--route", str(root / "route.csv"),
                           "--output", str(root / "r.json")])
        self.assertEqual(code, 2)

    def test_bad_play(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_badplay_"))
        ref, dump = write_world(root)
        code, _ = run_cli(["--dump", str(dump), "--reference", str(ref),
                           "--play", "x", "--route", str(root / "route.csv"),
                           "--output", str(root / "r.json")])
        self.assertEqual(code, 2)

    def test_play_not_found(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_noblock_"))
        ref, dump = write_world(root, route_pairs=[(PLAY, 999)])
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("play_not_found", codes(report))


class CastGateTest(unittest.TestCase):
    def test_cast_ordinal_gap(self):
        def mutate(lines):
            return [line.replace("LEVELINV cast pip 0 11 1 instanced",
                                  "LEVELINV cast pip 0 11 9 instanced", 1)
                    for line in lines]
        root = Path(tempfile.mkdtemp(prefix="tree_cast_gap_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("cast_ordinal_gap", codes(report))

    def test_unknown_cast_reason(self):
        def mutate(lines):
            out = []
            done = False
            for line in lines:
                if not done and " 1 instanced 0 - -" in line:
                    out.append(line.replace(" 1 instanced 0 - -",
                                            " 1 puzzling 0 - -", 1))
                    done = True
                else:
                    out.append(line)
            return out
        root = Path(tempfile.mkdtemp(prefix="tree_cast_reason_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("unknown_cast_reason", codes(report))


class TreeGrammarTest(unittest.TestCase):
    def _mutate_first_tree(self, root_name, needle, replacement):
        def mutate(lines):
            out = []
            done = False
            for line in lines:
                if not done and line.startswith("TREEINV tree pip") and \
                        needle in line:
                    out.append(line.replace(needle, replacement, 1))
                    done = True
                else:
                    out.append(line)
            return out
        root = Path(tempfile.mkdtemp(prefix=root_name))
        ref, dump = write_world(root, mutate=mutate)
        return run_checker(ref, dump)

    def test_unknown_selection(self):
        code, report = self._mutate_first_tree("tree_cast_sel_", " 0 pm ",
                                               " 0 xx ")
        self.assertEqual(code, 1)
        self.assertIn("malformed_tree_row", codes(report))

    def test_st_with_pm_lod(self):
        def mutate(lines):
            out = []
            for line in lines:
                if line.startswith(f"TREEINV tree pip {DEV} 0 0 st"):
                    parts = line.split()
                    parts[15] = "2"
                    out.append(" ".join(parts))
                else:
                    out.append(line)
            return out
        root = Path(tempfile.mkdtemp(prefix="tree_cast_stlod_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("malformed_tree_row", codes(report))

    def test_pm_offset_mismatch(self):
        def mutate(lines):
            out = []
            for line in lines:
                if line.startswith(f"TREEINV tree main {DEV} 0 1 pm"):
                    parts = line.split()
                    parts[13] = str(int(parts[13]) + 1)
                    out.append(" ".join(parts))
                else:
                    out.append(line)
            return out
        root = Path(tempfile.mkdtemp(prefix="tree_cast_pmoff_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("malformed_tree_row", codes(report))

    def test_pm_lod_at_limit(self):
        def mutate(lines):
            out = []
            for line in lines:
                if line.startswith(f"TREEINV tree main {DEV} 0 1 pm"):
                    parts = line.split()
                    parts[15] = parts[16]
                    out.append(" ".join(parts))
                else:
                    out.append(line)
            return out
        root = Path(tempfile.mkdtemp(prefix="tree_cast_lodlim_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("malformed_tree_row", codes(report))

    def test_pm_lod_above_limit(self):
        def mutate(lines):
            out = []
            for line in lines:
                if line.startswith(f"TREEINV tree main {DEV} 0 1 pm"):
                    parts = line.split()
                    parts[15] = str(int(parts[16]) + 1)
                    out.append(" ".join(parts))
                else:
                    out.append(line)
            return out
        root = Path(tempfile.mkdtemp(prefix="tree_cast_lodhi_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("malformed_tree_row", codes(report))

    def test_garbage_frame_tokens_ignored(self):
        def mutate(lines):
            lines = list(lines)
            lines.append(f"TREEINV tree pip {'9' * 5000} 0 0 st 0 0 1 2 507 "
                         f"3 2 1 -1 0 0 0 0 1 cafebabe huge frame")
            lines.append(f"TREEINV tree pip notaframe 0 0 st 0 0 1 2 507 3 2 "
                         f"1 -1 0 0 0 0 1 cafebabe bad frame")
            return lines
        root = Path(tempfile.mkdtemp(prefix="tree_cast_badframe_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 0)
        self.assertEqual(report["status"], "valid")

    def test_tree_ordinal_gap(self):
        def mutate(lines):
            return [line for line in lines
                    if not line.startswith(f"TREEINV tree pip {DEV} 1 0 ")]
        root = Path(tempfile.mkdtemp(prefix="tree_cast_tgap_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("tree_ordinal_gap", codes(report))

    def test_window_mismatch(self):
        def mutate(lines):
            out = []
            for line in lines:
                if line.startswith(f"TREEINV tree pip {DEV} 0 0 "):
                    parts = line.split()
                    parts[9] = str(int(parts[9]) + 1)
                    out.append(" ".join(parts))
                else:
                    out.append(line)
            return out
        root = Path(tempfile.mkdtemp(prefix="tree_cast_window_"))
        ref, dump = write_world(root, mutate=mutate)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("tree_window_mismatch", codes(report))


def repack(blob, **overrides):
    header = list(struct.unpack_from("<10Ii7I", blob, 0))
    fields = ("ordinal", "visual", "shader", "vb", "ib", "stride", "bv", "nv",
              "bi", "ni", "lod", "alt", "mode", "image", "alpha", "uv",
              "kind", "num")
    for key, value in overrides.items():
        header[fields.index(key)] = value
    return struct.pack("<10Ii7I", *header) + blob[72:]


class TreesFileTest(unittest.TestCase):
    def test_trees_count_mismatch(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("pip", 0):
                return blob + blob
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_count_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_count_mismatch", codes(report))

    def test_trees_ordinal_mismatch(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("main", 1):
                return repack(blob, ordinal=999)
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_ord_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("tree_batch_mismatch", codes(report))
        group = [item for item in report["groups"]
                 if (item["view"], item["cascade"]) == ("main", 1)][0]
        self.assertFalse(group["match"])
        self.assertEqual(group["mismatches"][0]["fields"][0]["field"],
                         "ordinal")

    def test_digest_mismatch(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("pip", 1):
                rows = bytearray(blob[72:])
                rows[0] ^= 0x40
                return blob[:72] + bytes(rows)
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_digest_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("tree_batch_mismatch", codes(report))
        group = [item for item in report["groups"]
                 if (item["view"], item["cascade"]) == ("pip", 1)][0]
        fields = [entry["field"] for entry in
                  group["mismatches"][0]["fields"]]
        self.assertIn("digest", fields)

    def test_bad_stride(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("pip", 2):
                return repack(blob, stride=16)
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_stride_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_bad_header", codes(report))

    def test_branch_words_wrong(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("main", 0):
                return repack(blob, mode=1, image=0xFFFFFFFF, alpha=0, uv=0)
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_branch_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_bad_header", codes(report))

    def test_opaque_words_wrong(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("pip", 1):
                return repack(blob, uv=24)
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_opaque_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_bad_header", codes(report))

    def test_truncated(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("main", 2):
                return blob[:-32]
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_trunc_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_truncated", codes(report))

    def test_nonfinite(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("pip", 0):
                rows = bytearray(blob[72:])
                rows[0:4] = struct.pack("<f", float("inf"))
                return blob[:72] + bytes(rows)
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_inf_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_nonfinite", codes(report))

    def test_missing_trees(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_missing_"))
        ref, dump = write_world(root, drop_blobs=(("pip", 0),))
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_missing", codes(report))

    def test_duplicate_trees(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_dup_"))
        ref, dump = write_world(root, extra_root=["pip.sun0.trees"])
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_duplicate", codes(report))

    def test_unslid_start_rejected(self):
        def corrupt(blob, view, casc):
            if (view, casc) == ("main", 0):
                header = list(struct.unpack_from("<10Ii7I", blob, 0))
                header[8] -= 30  # rewind the PM slide: ibase, not startI
                return struct.pack("<10Ii7I", *header) + blob[72:]
            return blob
        root = Path(tempfile.mkdtemp(prefix="tree_cast_unslid_"))
        ref, dump = write_world(root, corrupt=corrupt)
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("tree_batch_mismatch", codes(report))
        group = [item for item in report["groups"]
                 if (item["view"], item["cascade"]) == ("main", 0)][0]
        fields = [entry["field"] for entry in
                  group["mismatches"][0]["fields"]]
        self.assertIn("firstIndex", fields)

    def test_zero_tree_with_stray_batches(self):
        root = Path(tempfile.mkdtemp(prefix="tree_cast_stray_"))
        ref, dump = write_world(root, skip=(("main", 2),), extra_tail=False)
        specs = world_specs()
        (dump / f"f{PLAY}" / "main.sun2.trees").write_bytes(
            specs[("main", 2)][2])
        code, report = run_checker(ref, dump)
        self.assertEqual(code, 1)
        self.assertIn("trees_count_mismatch", codes(report))


if __name__ == "__main__":
    unittest.main()
