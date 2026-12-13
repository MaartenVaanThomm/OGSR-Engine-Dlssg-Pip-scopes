#!/usr/bin/env python3
"""Synthetic tests for level_actor.py, including failure controls.

Python standard library only. Run:
    py -3.11 -B -m unittest discover -s tools/renderer_research/level_actor -p "test_*.py"
"""

from __future__ import annotations

import json
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import level_actor as la  # noqa: E402

TARGET = 34022
LIFETIME = 1
ADD_DEV = 8
REMOVE_DEV = 20
W, H = 8, 4
SAMPLE_PLAYS = [2, 10, 15, 25]  # before, inside, inside, after (play == dev here)


def ts(msg: str) -> str:
    return f"[13.12.26 22:59:27.251] [95056] {msg}"


def ref_fnv1a64(words) -> int:
    """Independent FNV-1a64 reference written for these tests only."""
    h = 0xCBF29CE484222325
    for w in words:
        for b in range(4):
            h ^= (w >> (8 * b)) & 0xFF
            h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def ref_key_digest(rows) -> str:
    """Independent keyDigest reference: selects fields by name per the frozen
    N6 M2 grammar (ordinal object lifetime modelLo modelHi child first count
    vertices influences boneCount, world[16], current palette) and hashes one
    FNV stream across ordered rows. Never calls la.skin_key_digest."""
    all_key_words: list[int] = []
    for row in rows:
        (ordinal, obj, life, mlo, mhi, child, _mesh_lo, _mesh_hi,
         first, count, verts, infl, bones, _hist, _gen) = row[:15]
        all_key_words += [ordinal, obj, life, mlo, mhi, child,
                          first, count, verts, infl, bones]
        all_key_words += list(row[15:31])
        all_key_words += list(row[47:47 + bones * 12])
    return f"{ref_fnv1a64(all_key_words):016x}"


def make_draw(ordinal: int, obj: int, bone_count: int = 2, lifetime: int = LIFETIME,
              gen: int = 1) -> tuple[int, ...]:
    head = [ordinal, obj, lifetime, 1, 0, 0, 2, 0, 0, 3, 4, 2, bone_count, 0, gen]
    return tuple(head + [0] * (16 + 16 + 2 * bone_count * 12))


def write_skin(folder: str, rows: list[tuple[int, ...]]) -> None:
    words = [w for row in rows for w in row]
    with open(os.path.join(folder, "main.skin"), "wb") as fh:
        fh.write(struct.pack(f"<{len(words)}I", *words))
    return words


def write_id(folder: str, pixel_ids: list[int]) -> None:
    words = [0] * (W * H)
    for i, pid in enumerate(pixel_ids):
        words[i] = pid
    with open(os.path.join(folder, "main.id.raw"), "wb") as fh:
        fh.write(struct.pack(f"<{len(words)}I", *words))


def make_scenario(root: str, *, target_rows_inside=True, pixel=True,
                  extra_log: list[str] | None = None,
                  drop_after=False, inside_bones=2, before_target=False,
                  sel_override=None, truncate_skin=False,
                  add_dev=ADD_DEV, remove_dev=REMOVE_DEV,
                  remove_life=LIFETIME, last_main=30,
                  sample_plays=None, hist_override=None,
                  row_life=LIFETIME, row_gen=1,
                  single_bone_pixel_only=False) -> dict:
    log_path = os.path.join(root, "game.log")
    dump = os.path.join(root, "live")
    os.makedirs(dump)
    lines = []
    for dev in range(0, last_main + 1):
        lines.append(ts(f"LEVELIVE view {dev} {dev} main 15 1 2560 1440 100 abc 00"))
    lines.append(ts(f"LEVELACTOR {add_dev} add {TARGET} {LIFETIME}"))
    if extra_log:
        lines.extend(extra_log)
    lines.append(ts(f"LEVELACTOR {remove_dev} remove {TARGET} {remove_life}"))
    with open(log_path, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")
    plays = sample_plays if sample_plays is not None else SAMPLE_PLAYS
    for play in plays:
        if drop_after and play > remove_dev:
            continue
        folder = os.path.join(dump, f"f{play}")
        os.makedirs(folder)
        inside = add_dev < play < remove_dev
        rows = [make_draw(0, 7, bone_count=1)]
        if inside and target_rows_inside:
            if single_bone_pixel_only:
                rows.append(make_draw(1, TARGET, bone_count=1, lifetime=row_life, gen=row_gen))
                rows.append(make_draw(2, TARGET, bone_count=inside_bones, lifetime=row_life, gen=row_gen))
            else:
                rows.append(make_draw(1, TARGET, bone_count=inside_bones, lifetime=row_life, gen=row_gen))
        elif before_target and not inside:
            rows.append(make_draw(1, TARGET, bone_count=2))
        words = write_skin(folder, rows)
        sel = sel_override if sel_override is not None else len(rows)
        dig = la.fnv1a64_hex(words)
        key = ref_key_digest(rows)
        hist = hist_override if hist_override is not None else sum(r[13] for r in rows)
        with open(log_path, "a", encoding="utf-8") as fh:
            fh.write(ts(f"LEVELSKIN {play} main {sel} {hist} {dig} {key}") + "\n")
        if truncate_skin:
            p = os.path.join(folder, "main.skin")
            with open(p, "r+b") as fh:
                fh.truncate(os.path.getsize(p) - 4)
        write_id(folder, [0xC0000000 | 1] if (pixel and inside and target_rows_inside) else [])
    return {"log": log_path, "dump": dump}


class LevelActorTests(unittest.TestCase):
    def run_cli(self, log, dump, obj=TARGET):
        with tempfile.TemporaryDirectory() as tmp:
            out = os.path.join(tmp, "report.json")
            code = la.main(["--log", log, "--dump", dump, "--object", str(obj), "--output", out])
            with open(out, encoding="utf-8") as fh:
                report = json.load(fh)
        return code, report

    def test_happy_path(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 0)
        self.assertTrue(rep["ok"])
        self.assertEqual(rep["add_frame"], ADD_DEV)
        self.assertEqual(rep["remove_frame"], REMOVE_DEV)
        self.assertEqual(rep["lifetime"], LIFETIME)
        self.assertEqual(rep["generation"], 1)
        self.assertEqual(rep["first_appearance"], {"play": 10, "dev": 10})
        self.assertEqual(rep["last_appearance"], {"play": 15, "dev": 15})
        self.assertGreaterEqual(rep["total_target_pixels"], 1)
        by_play = {s["play"]: s for s in rep["samples"]}
        self.assertEqual(by_play[2]["class"], "before")
        self.assertEqual(by_play[2]["target_draws"], 0)
        self.assertEqual(by_play[25]["class"], "after")
        self.assertEqual(by_play[25]["target_draws"], 0)
        self.assertEqual(by_play[10]["target_draws"], 1)
        self.assertEqual(by_play[10]["max_target_bones"], 2)

    def test_malformed_levelactor(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, extra_log=[ts(f"LEVELACTOR {ADD_DEV} spawn {TARGET} 1")])
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("malformed LEVELACTOR", rep["error"])

    def test_extra_add_for_target(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, extra_log=[ts(f"LEVELACTOR 12 add {TARGET} {LIFETIME}")])
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("exactly one add and one remove", rep["error"])

    def test_stale_lifetime(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, remove_life=2)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("stale lifetime", rep["error"])

    def test_remove_before_add(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, add_dev=REMOVE_DEV, remove_dev=ADD_DEV)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)

    def test_unload_between(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, extra_log=[ts("LEVELLIFE unload gen=1 buffers=0")])
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("unload between", rep["error"])

    def test_target_draw_outside_interval(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, before_target=True)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("outside registration interval", rep["error"])

    def test_visibility_gap_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, target_rows_inside=False)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("visibility gap", rep["error"])

    def test_no_multibone_draw(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, inside_bones=1)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn(">1 bones", rep["error"])

    def test_no_target_pixel(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, pixel=False)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("strict interior witness", rep["error"])

    def test_pixel_only_on_singlebone_row_insufficient(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, single_bone_pixel_only=True)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("strict interior witness", rep["error"])

    def test_history_sum_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, hist_override=5)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("history row sum", rep["error"])

    def test_target_row_stale_lifetime(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, row_life=9)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("lifetime", rep["error"])

    def test_target_row_wrong_generation(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, row_gen=5)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("generation", rep["error"])

    def test_first_last_appearance_numeric_not_lexicographic(self):
        # Lexicographic folder order would list f1020 before f9.
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, add_dev=8, remove_dev=2000, last_main=3000,
                              sample_plays=[2, 9, 1020, 3000])
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 0)
        self.assertEqual(rep["first_appearance"], {"play": 9, "dev": 9})
        self.assertEqual(rep["last_appearance"], {"play": 1020, "dev": 1020})


    def test_selected_count_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, sel_override=99)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("selected", rep["error"])

    def test_bad_skin_framing(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, truncate_skin=True)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)

    def test_not_bracketed_after_final(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, last_main=REMOVE_DEV)  # remove == final main dev
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("bracketed", rep["error"])

    def test_missing_after_sample(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp, drop_after=True)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("after remove", rep["error"])

    def test_generation_change_inside(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = make_scenario(tmp)
            with open(s["log"], encoding="utf-8") as fh:
                text = fh.read()
            text = text.replace("LEVELIVE view 12 12 main 15 1",
                                "LEVELIVE view 12 12 main 15 2", 1)
            with open(s["log"], "w", encoding="utf-8") as fh:
                fh.write(text)
            code, rep = self.run_cli(s["log"], s["dump"])
        self.assertEqual(code, 1)
        self.assertIn("generation", rep["error"])


def distinct_row(ordinal: int, obj: int, bones: int) -> tuple[int, ...]:
    """Row whose 15 header words and all payload words are distinct values."""
    head = [ordinal, obj, 101, 102, 103, 104, 105, 106, 107, 108, 109, 4, bones, 1, 7]
    body = list(range(1000, 1000 + 16 + 16 + 2 * bones * 12))
    return tuple(head + body)


class KeyDigestReferenceTests(unittest.TestCase):
    """skin_key_digest checked against an independent reference over distinct
    fields; expected digests never come from the function under test."""

    def test_matches_independent_reference_distinct_fields(self):
        rows = [distinct_row(0, 7, 1), distinct_row(1, TARGET, 3), distinct_row(2, 9, 2)]
        self.assertEqual(la.skin_key_digest(rows), ref_key_digest(rows))

    def test_mesh_history_generation_and_previous_excluded(self):
        base = distinct_row(0, TARGET, 2)
        for idx in (6, 7, 13, 14, 31, 46, 71):  # meshLo meshHi history generation previous[0] previous[15] prevPalette[0]
            changed = list(base)
            changed[idx] += 500
            self.assertEqual(la.skin_key_digest([base]), la.skin_key_digest([tuple(changed)]),
                             f"word {idx} must not affect key digest")

    def test_key_fields_included(self):
        base = distinct_row(0, TARGET, 2)
        for idx in (0, 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 15, 30, 47, 70):  # header key words, world[0], world[15], palette[0], palette[last]
            changed = list(base)
            changed[idx] += 500
            self.assertNotEqual(la.skin_key_digest([base]), la.skin_key_digest([tuple(changed)]),
                                f"word {idx} must affect key digest")


if __name__ == "__main__":
    unittest.main()
