#!/usr/bin/env python3
"""Synthetic unit tests for level_action.py (N6 M3). All fixtures generated in memory.

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code); route script `cordon-hands.imr` by GPT-6.3 Astra (Codex).

Run: py -3.11 -B -m unittest discover -s . -p "test_*.py"

The only captured data used here is the byte-exact `cordon-hands.imr` (SHA-256 pinned).
"""

from __future__ import annotations

import csv
import hashlib
import io
import json
import os
import tempfile
import unittest
from pathlib import Path

import level_action

HERE = Path(__file__).resolve().parent
IMR_SHA256 = "90a97de7300e906f45ee9556bdc6a660dd312432887e0eb91af8b062fc2d8466"

FLASH = 10
DEV_BASE = 387
ACTOR, TORCH = 7, 12

# The actual N5/N6 route CSV header (ogsr_engine/xrGame/ImmersionReplay.cpp, WriteRouteSample).
ENGINE_ROUTE_HEADER = (
    ["route_idx", "replay_frame", "play_frame", "flash", "marker", "events", "script_t_ms",
     "dev_frame", "dev_time_global_s", "dev_time_ms",
     "game_h", "game_m", "game_s", "level", "sector", "weather", "env",
     "pip", "pip_cvar", "zoomed", "pip_fov", "zoom_factor", "state",
     "actor_x", "actor_y", "actor_z", "actor_dir_x", "actor_dir_y", "actor_dir_z",
     "cam_x", "cam_y", "cam_z", "cam_jump",
     "ray_fwd", "ray_right", "ray_back", "ray_left", "ray_up", "ray_down"]
    + [f"view{i}" for i in range(16)] + [f"proj{i}" for i in range(16)]
)

ACTION_ON_BEFORE = {440: 0, 442: 0, 710: 1, 712: 1}
ACTIONS_BY_PLAY = dict(level_action.ACTION_FIXTURE)


NOISE = ["LEVELACTOR 500 1 23", "LEVELIVE 501 9", "ISSUE control only",
         "renderer row without marker", "LEVELWAT 1 2"]


def decorate(lines, stamp, tid, noise=NOISE):
    """Wrap rows in the engine's anchored log decoration and interleave noise rows."""
    out = [f"[{stamp}] [{tid}] {l}" for l in lines]
    for pos, n in zip((10, 500, 1500, 2500, 3500), noise):
        out.insert(pos, f"[{stamp}] [{tid}] {n}")
    return out


def dev_of(play):
    return DEV_BASE + FLASH + play


def sample_state(play, variant):
    if variant == "switch_first":
        return 0 if play < 490 else (1 if play < 760 else 0)
    return 0 if play <= 490 else (1 if play < 761 else 0)


def make_route_rows():
    rows = []
    for i in range(FLASH):
        rows.append({"i": i, "dev": DEV_BASE + i, "play": -1, "flash": True, "t": -1.0,
                     "level": level_action.EXPECTED_LEVEL, "marker": "flash"})
    for p in range(level_action.PLAY_FIRST, level_action.PLAY_LAST + 1):
        rows.append({"i": FLASH + p, "dev": dev_of(p), "play": p, "flash": False,
                     "t": float(p * 10), "level": level_action.EXPECTED_LEVEL, "marker": ""})
    return rows


def route_csv_bytes(rows):
    buf = io.StringIO()
    writer = csv.writer(buf, lineterminator="\n")
    writer.writerow(ENGINE_ROUTE_HEADER)
    for r in rows:
        row = {c: "0" for c in ENGINE_ROUTE_HEADER}
        row.update({
            "route_idx": str(r["i"]), "replay_frame": str(r["i"]),
            "play_frame": str(r["play"]), "flash": "1" if r["flash"] else "0",
            "marker": r["marker"], "script_t_ms": repr(r["t"]),
            "dev_frame": str(r["dev"]), "level": r["level"],
        })
        writer.writerow([row[c] for c in ENGINE_ROUTE_HEADER])
    return buf.getvalue().encode("utf-8")


def make_log_lines(variant="switch_first", actor=ACTOR, torch=TORCH):
    lines = []
    for p in range(level_action.PLAY_FIRST, level_action.PLAY_LAST + 1):
        if p in ACTIONS_BY_PLAY:
            lines.append(f"LEVELACTION {dev_of(p)} {p} {ACTIONS_BY_PLAY[p]} {actor} {torch} "
                         f"{ACTION_ON_BEFORE[p]}")
        sample = f"LEVELTORCH {dev_of(p)} {p} {actor} {torch} {sample_state(p, variant)}"
        if p in level_action.SWITCH_FIXTURE_PLAYS:
            on_before, on_after = (0, 1) if p == 490 else (1, 0)
            switch = (f"LEVELSWITCH {dev_of(p)} {actor} {torch} {on_before} {on_after} "
                      f"{on_after} {on_after}")
            lines += [sample, switch] if variant == "sample_first" else [switch, sample]
        else:
            lines.append(sample)
    return lines


def log_text(lines):
    return "\n".join(lines) + "\n"


def find_line(lines, prefix):
    return next(i for i, l in enumerate(lines) if l.startswith(prefix))


def run_verify(lines, rows):
    return level_action.verify_log(log_text(lines), rows)


def run_validate(lines, other_lines, rows, other_rows=None, raw=None, other_raw=None):
    raw = route_csv_bytes(rows) if raw is None else raw
    other_rows = rows if other_rows is None else other_rows
    other_raw = raw if other_raw is None else other_raw
    return level_action.validate(log_text(lines), log_text(other_lines), rows, other_rows,
                                 raw, other_raw)


class PositiveTests(unittest.TestCase):
    def test_switch_before_sample_passes(self):
        report = run_validate(make_log_lines(), make_log_lines(), make_route_rows())
        failed = [c["id"] for c in report["checks"] if not c["ok"]]
        self.assertEqual(failed, [], f"unexpected failures: {failed}")
        self.assertTrue(report["ok"])
        self.assertEqual(report["summary"]["total"], 34)

    def test_sample_before_switch_same_frame_passes(self):
        # The toggle after the frame was sampled is legal; the new state must appear next frame.
        lines = make_log_lines("sample_first")
        report = run_validate(lines, lines, make_route_rows())
        failed = [c["id"] for c in report["checks"] if not c["ok"]]
        self.assertEqual(failed, [], f"unexpected failures: {failed}")

    def test_actor_id_zero_is_valid(self):
        lines = make_log_lines(actor=0)
        report = run_validate(lines, lines, make_route_rows())
        failed = [c["id"] for c in report["checks"] if not c["ok"]]
        self.assertEqual(failed, [], f"unexpected failures: {failed}")
        self.assertEqual(report["counts"], report["other_counts"])

    def test_noise_rows_are_ignored(self):
        # LEVELACTOR, LEVELIVE, ISSUE and other renderer rows are noise, not markers.
        lines = make_log_lines()
        for pos, n in zip((3, 600, 1600, 2600, 3600), NOISE):
            lines.insert(pos, n)
        report = run_validate(lines, lines, make_route_rows())
        failed = [c["id"] for c in report["checks"] if not c["ok"]]
        self.assertEqual(failed, [], f"unexpected failures: {failed}")

    def test_engine_decoration_with_noise_passes(self):
        lines = decorate(make_log_lines(), "14.12.26 00:26:05.166", 36280)
        report = run_validate(lines, lines, make_route_rows())
        failed = [c["id"] for c in report["checks"] if not c["ok"]]
        self.assertEqual(failed, [], f"unexpected failures: {failed}")

    def test_report_latency_frames_ms_and_counts(self):
        report = run_validate(make_log_lines(), make_log_lines(), make_route_rows())
        self.assertEqual([s["press_play"] for s in report["switches"]], [440, 710])
        self.assertEqual([s["switch_play"] for s in report["switches"]], [490, 760])
        self.assertEqual([s["latency_frames"] for s in report["switches"]], [50, 50])
        self.assertEqual([s["latency_ms"] for s in report["switches"]], [500.0, 500.0])
        self.assertEqual(report["counts"], {
            "actions": 4, "presses": 2, "releases": 2, "switches": 2,
            "samples": 2551, "torch_errors": 0})
        self.assertEqual(report["other_counts"], report["counts"])


class NegativeTests(unittest.TestCase):
    def assert_check_fails(self, cid, mutate_log=None, mutate_route=None):
        lines, rows = make_log_lines(), make_route_rows()
        if mutate_log:
            mutate_log(lines)
        if mutate_route:
            mutate_route(rows)
        report = run_verify(lines, rows)
        check = next(c for c in report["checks"] if c["id"] == cid)
        self.assertFalse(check["ok"], f"{cid} unexpectedly passed")

    def test_unknown_marker(self):
        # Unknown rows inside the three kinds' namespaces fail; unrelated rows are noise.
        self.assert_check_fails("marker_grammar", lambda l: l.insert(5, "LEVELSWITCHX 1 2 3 4 5 6 7"))

    def test_malformed_marker(self):
        def fn(l):
            i = find_line(l, f"LEVELACTION {dev_of(440)} 440 down")
            l[i] = l[i].replace(" down ", " down  ")
        self.assert_check_fails("marker_grammar", fn)

    def test_noncanonical_number(self):
        def fn(l):
            i = find_line(l, f"LEVELACTION {dev_of(440)} 440 down")
            l[i] = l[i].replace(f"{dev_of(440)} ", f"0{dev_of(440)} ", 1)
        self.assert_check_fails("marker_grammar", fn)

    def test_torch_error_row(self):
        self.assert_check_fails(
            "no_torch_error_rows",
            lambda l: l.insert(find_line(l, f"LEVELTORCH {dev_of(50)} 50"),
                               f"LEVELTORCH error {dev_of(50)} 50 {ACTOR} absent"))

    def test_duplicate_row(self):
        def fn(l):
            i = find_line(l, f"LEVELACTION {dev_of(440)} 440 down")
            l.insert(i + 1, l[i])
        self.assert_check_fails("no_duplicate_rows", fn)

    def test_event_order_regression(self):
        def fn(l):
            a = find_line(l, f"LEVELTORCH {dev_of(300)} 300")
            b = find_line(l, f"LEVELTORCH {dev_of(301)} 301")
            l[a], l[b] = l[b], l[a]
        self.assert_check_fails("event_order", fn)

    def test_route_gap(self):
        self.assert_check_fails("route_frames",
                                mutate_route=lambda r: r.pop(FLASH + 100))

    def test_route_cadence(self):
        def fn(r):
            r[FLASH + 500]["t"] = 4990.0
        self.assert_check_fails("route_cadence", mutate_route=fn)

    def test_level_lifetime(self):
        def fn(r):
            r[FLASH + 300]["level"] = "l02_garbage"
        self.assert_check_fails("level_lifetime", mutate_route=fn)

    def test_dev_play_mismatch(self):
        def fn(l):
            i = find_line(l, f"LEVELTORCH {dev_of(440)} 440")
            l[i] = l[i].replace(f"{dev_of(440)} 440 ", f"{dev_of(440)} 441 ", 1)
        self.assert_check_fails("event_route_mapping", fn)

    def test_identity_pair(self):
        def fn(l):
            i = find_line(l, f"LEVELTORCH {dev_of(1000)} 1000")
            l[i] = l[i].replace(f" {ACTOR} {TORCH} ", f" {ACTOR} {TORCH + 1} ", 1)
        self.assert_check_fails("identity_pair", fn)

    def test_action_extra(self):
        def fn(l):
            i = find_line(l, f"LEVELTORCH {dev_of(800)} 800")
            l.insert(i, f"LEVELACTION {dev_of(800)} 800 down {ACTOR} {TORCH} 0")
        self.assert_check_fails("action_fixture", fn)

    def test_action_missing(self):
        def fn(l):
            del l[find_line(l, f"LEVELACTION {dev_of(710)} 710 down")]
        self.assert_check_fails("action_fixture", fn)

    def test_switch_unmatched(self):
        def fn(l):
            del l[find_line(l, f"LEVELSWITCH {dev_of(490)}")]
        self.assert_check_fails("switch_causal", fn)

    def test_switch_gratuitous(self):
        def fn(l):
            i = find_line(l, f"LEVELTORCH {dev_of(900)} 900")
            l.insert(i + 1, f"LEVELSWITCH {dev_of(900)} {ACTOR} {TORCH} 0 1 1 1")
        self.assert_check_fails("switch_causal", fn)

    def test_switch_timing(self):
        def fn(l):
            i = find_line(l, f"LEVELSWITCH {dev_of(490)}")
            l[i] = f"LEVELSWITCH {dev_of(491)} {ACTOR} {TORCH} 0 1 1 1"
        self.assert_check_fails("switch_timing", fn)

    def test_switch_spot_mismatch(self):
        def fn(l):
            i = find_line(l, f"LEVELSWITCH {dev_of(490)}")
            l[i] = f"LEVELSWITCH {dev_of(490)} {ACTOR} {TORCH} 0 1 0 1"
        self.assert_check_fails("switch_state_fields", fn)

    def test_switch_no_state_change(self):
        def fn(l):
            i = find_line(l, f"LEVELSWITCH {dev_of(760)}")
            l[i] = f"LEVELSWITCH {dev_of(760)} {ACTOR} {TORCH} 1 1 1 1"
        self.assert_check_fails("switch_state_fields", fn)

    def test_on_before_wrong(self):
        def fn(l):
            i = find_line(l, f"LEVELACTION {dev_of(442)} 442 up")
            l[i] = f"LEVELACTION {dev_of(442)} 442 up {ACTOR} {TORCH} 1"
        self.assert_check_fails("on_before_prior_state", fn)

    def test_missing_sample(self):
        def fn(l):
            del l[find_line(l, f"LEVELTORCH {dev_of(1000)} 1000")]
        self.assert_check_fails("sample_completeness", fn)

    def test_wrong_state(self):
        def fn(l):
            i = find_line(l, f"LEVELTORCH {dev_of(1000)} 1000")
            l[i] = f"LEVELTORCH {dev_of(1000)} 1000 {ACTOR} {TORCH} 1"
        self.assert_check_fails("state_agreement", fn)


class PairTests(unittest.TestCase):
    def test_logs_exact(self):
        lines, other = make_log_lines(), make_log_lines()
        i = find_line(other, f"LEVELTORCH {dev_of(1000)} 1000")
        other[i] = f"LEVELTORCH {dev_of(1000)} 1000 {ACTOR} {TORCH} 1"
        report = run_validate(lines, other, make_route_rows())
        check = next(c for c in report["checks"] if c["id"] == "pair.logs_exact")
        self.assertFalse(check["ok"])

    def test_logs_exact_ignores_decoration_and_noise(self):
        # Only the three marker kinds are compared, modulo the engine log decoration.
        a = decorate(make_log_lines(), "14.12.26 00:26:05.166", 36280)
        b = decorate(make_log_lines(), "14.12.26 00:28:05.121", 27704,
                     noise=[f"other {n}" for n in NOISE])
        report = run_validate(a, b, make_route_rows())
        failed = [c["id"] for c in report["checks"] if not c["ok"]]
        self.assertEqual(failed, [], f"unexpected failures: {failed}")

    def test_routes_byte_identical(self):
        rows = make_route_rows()
        raw = route_csv_bytes(rows)
        report = run_validate(make_log_lines(), make_log_lines(), rows,
                              raw=raw, other_raw=raw + b"\n")
        check = next(c for c in report["checks"] if c["id"] == "pair.routes_byte_identical")
        self.assertFalse(check["ok"])

    def test_matching_wrong_data_still_fails(self):
        # Both logs and both routes agree with each other but not with the fixture.
        lines = make_log_lines()
        i = find_line(lines, f"LEVELTORCH {dev_of(1000)} 1000")
        lines[i] = f"LEVELTORCH {dev_of(1000)} 1000 {ACTOR} {TORCH} 1"
        report = run_validate(lines, lines, make_route_rows())
        self.assertFalse(report["ok"])
        pair = next(c for c in report["checks"] if c["id"] == "pair.logs_exact")
        self.assertTrue(pair["ok"], "logs must match for this test to be meaningful")
        for cid in ("log.state_agreement", "other_log.state_agreement"):
            check = next(c for c in report["checks"] if c["id"] == cid)
            self.assertFalse(check["ok"], f"{cid} unexpectedly passed")


class CliTests(unittest.TestCase):
    def _write_pair(self, td, lines=None, other=None):
        lines = make_log_lines() if lines is None else lines
        other = lines if other is None else other
        raw = route_csv_bytes(make_route_rows())
        paths = {}
        for name, data in (("log", log_text(lines).encode("utf-8")),
                           ("other", log_text(other).encode("utf-8")),
                           ("route", raw), ("other_route", raw)):
            path = os.path.join(td, name + ".txt")
            with open(path, "wb") as f:
                f.write(data)
            paths[name] = path
        return paths

    def test_exit_codes_and_deterministic_report(self):
        with tempfile.TemporaryDirectory() as td:
            p = self._write_pair(td)
            out = os.path.join(td, "report.json")
            argv = ["--log", p["log"], "--other-log", p["other"], "--route", p["route"],
                    "--other-route", p["other_route"], "--output", out]
            self.assertEqual(level_action.main(argv), 0)
            first = Path(out).read_bytes()
            self.assertEqual(level_action.main(argv), 0)
            self.assertEqual(Path(out).read_bytes(), first)
            report = json.loads(first)
            self.assertTrue(report["ok"])
            self.assertEqual([s["latency_frames"] for s in report["switches"]], [50, 50])
            self.assertEqual([s["latency_ms"] for s in report["switches"]], [500.0, 500.0])
            p = self._write_pair(td, other=make_log_lines("sample_first"))
            argv = ["--log", p["log"], "--other-log", p["other"], "--route", p["route"],
                    "--other-route", p["other_route"], "--output", out]
            self.assertEqual(level_action.main(argv), 1)

    def test_usage_error(self):
        with self.assertRaises(SystemExit) as ctx:
            level_action.main([])
        self.assertEqual(ctx.exception.code, 2)

    def test_load_errors(self):
        with tempfile.TemporaryDirectory() as td:
            out = os.path.join(td, "report.json")
            p = self._write_pair(td)
            argv = ["--log", p["log"], "--other-log", p["other"], "--route", p["route"],
                    "--other-route", os.path.join(td, "missing.route.csv"), "--output", out]
            self.assertEqual(level_action.main(argv), 2)
            bad = os.path.join(td, "bad.route.csv")
            with open(bad, "wb") as f:
                f.write(b"a,b\n1,2\n")
            argv[5] = bad
            self.assertEqual(level_action.main(argv), 2)
            broken = os.path.join(td, "broken.route.csv")
            raw = route_csv_bytes(make_route_rows()).decode("utf-8")
            with open(broken, "wb") as f:
                f.write(raw.replace("387,", "x,", 1).encode("utf-8"))
            argv[5] = broken
            self.assertEqual(level_action.main(argv), 2)


class FixtureTests(unittest.TestCase):
    def test_cordon_hands_imr_byte_exact(self):
        data = (HERE / "cordon-hands.imr").read_bytes()
        self.assertEqual(hashlib.sha256(data).hexdigest(), IMR_SHA256)

    def test_readme_documents_every_check(self):
        readme = (HERE / "README.md").read_text(encoding="utf-8")
        rows = make_route_rows()
        report = run_validate(make_log_lines(), make_log_lines(), rows)
        for c in report["checks"]:
            self.assertIn(c["id"], readme, f"README does not document {c['id']}")


if __name__ == "__main__":
    unittest.main()
