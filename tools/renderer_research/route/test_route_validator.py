#!/usr/bin/env python3
"""Synthetic positive and negative tests for route_validator.py.

Author: Claude Sonnet 5.5 (AI-generated).

All fixtures are generated in memory and written to a temp directory. No game data, no private
assets. Run: python -I -m unittest -v test_route_validator   (from this directory)
"""
import copy
import csv
import io
import json
import math
import os
import tempfile
import unittest
from pathlib import Path

import route_validator as rv

HERE = Path(__file__).resolve().parent
PORTAL_PATH = HERE / "portals" / "l01_escape_portal39.json"
PROFILE_TEMPLATE = HERE / "profile.template.json"
DT = 1.0 / 60.0
PLANE = -135.99
CAM_H = 1.5  # synthetic eye height above the actor origin; keeps the camera inside the portal y range


def make_profile(**over):
    p = json.loads(PROFILE_TEMPLATE.read_text())
    p.update(min_rows=100, fixed_dt_s=DT, **over)
    return p


def gen_states(*, stand=40, turn=30, pip_on=20, walk_to_z=-133.0, step=0.05, x=-170.1, y=-19.5,
               start_z=-140.0, lag=3, level="l01_escape", weather="clear", sector_from=15, sector_to=4,
               yaw_turn=math.pi / 2, pip_exit=True, markers=True, flash=2):
    """Physical route: stand, turn in place, back, PiP in/out standing, walk across the portal."""
    S = []

    def add(**kw):
        d = dict(pos=(x, y, start_z), yaw=0.0, pip=0, zoomed=0, sector=sector_from, weather=weather,
                 level=level, marker="", flash=0)
        if S:
            d.update(pos=S[-1]["pos"], yaw=S[-1]["yaw"], pip=S[-1]["pip"], zoomed=S[-1]["zoomed"])
        d.update(kw)
        S.append(d)

    for _ in range(flash):
        add(flash=1, marker="flash")
    for i in range(stand):
        add(marker="route_start" if (i == 0 and markers) else "")
    for i in range(turn):
        add(yaw=yaw_turn * (i + 1) / turn)
    for i in range(turn):
        add(yaw=yaw_turn * (turn - i - 1) / turn)
    for _ in range(10):
        add()  # pip off before entry
    for i in range(pip_on):
        add(pip=1, zoomed=1)
    if pip_exit:
        for _ in range(10):
            add(pip=0, zoomed=0)
    z = start_z
    cross = None
    sgn = 1.0 if walk_to_z >= start_z else -1.0
    while (z < walk_to_z) if sgn > 0 else (z > walk_to_z):
        z += sgn * step
        add(pos=(x, y, z))
        if cross is None and sgn > 0 and z >= PLANE:
            cross = len(S) - 1
            if markers:
                S[-1]["marker"] = "portal_cross"
    for _ in range(20):
        add()
    if markers:
        S[-1]["marker"] = "route_end"
    for i, s in enumerate(S):
        if cross is not None and i >= cross + lag:
            s["sector"] = sector_to
    return S


def build_rows(S, *, level_name="l01_escape"):
    rows = []
    play = 0
    t = 5.0
    dev = 100
    prev = None
    for i, s in enumerate(S):
        x, y, z = s["pos"]
        ex, ey, ez = x, y + CAM_H, z
        c, sn = math.cos(s["yaw"]), math.sin(s["yaw"])
        r, u, f = (c, 0.0, -sn), (0.0, 1.0, 0.0), (sn, 0.0, c)
        tr = tuple(-(ex * a[0] + ey * a[1] + ez * a[2]) for a in (r, u, f))
        view = [r[0], u[0], f[0], 0, r[1], u[1], f[1], 0, r[2], u[2], f[2], 0, tr[0], tr[1], tr[2], 1.0]
        proj = [1.5, 0, 0, 0, 0, 2.0, 0, 0, 0, 0, 1.001, 1.0, 0, 0, -0.1, 0]
        row = {"route_idx": i, "replay_frame": i, "play_frame": -1 if s["flash"] else play, "flash": s["flash"],
               "marker": s["marker"], "script_t_ms": -1.0 if s["flash"] else play * DT * 1000.0,
               "dev_frame": dev + i, "dev_time_global_s": t + i * DT, "dev_time_ms": int(round((t + i * DT) * 1000)),
               "game_h": 12, "game_m": 0, "game_s": i // 60, "level": s["level"], "sector": s["sector"],
               "weather": s["weather"], "env": "env_a", "pip": s["pip"], "pip_cvar": 1, "zoomed": s["zoomed"],
               "pip_fov": 10.0, "zoom_factor": 4.0 if s["zoomed"] else 1.0, "state": 0,
               "actor_x": x, "actor_y": y, "actor_z": z, "actor_dir_x": f[0], "actor_dir_y": 0.0, "actor_dir_z": f[2],
               "cam_x": ex, "cam_y": ey, "cam_z": ez,
               "ray_fwd": 2.5, "ray_right": None, "ray_back": 1.0, "ray_left": None, "ray_up": None, "ray_down": 0.9}
        for k in range(16):
            row[f"view{k}"] = view[k]
            row[f"proj{k}"] = proj[k]
        if not s["flash"]:
            play += 1
        ev = []
        if prev is None:
            row["cam_jump"] = 0.0
        else:
            row["cam_jump"] = math.dist((ex, ey, ez), (prev["cam_x"], prev["cam_y"], prev["cam_z"]))
            if row["pip"] != prev["pip"]:
                ev.append("pip_on" if row["pip"] else "pip_off")
            if row["zoomed"] != prev["zoomed"]:
                ev.append("zoom_on" if row["zoomed"] else "zoom_off")
            if row["sector"] != prev["sector"]:
                ev.append("sector")
            if row["weather"] != prev["weather"]:
                ev.append("weather")
            if row["cam_jump"] > 2.0:
                ev.append("cut")
        row["events"] = "+".join(ev)
        rows.append(row)
        prev = row
    return rows


def fmt(v):
    if v is None:
        return ""
    if isinstance(v, float):
        return repr(v)
    return str(v)


def to_text(rows, header=None):
    buf = io.StringIO(newline="")
    w = csv.writer(buf, lineterminator="\n")
    w.writerow(header or rv.COLUMNS)
    for r in rows:
        w.writerow([fmt(r[c]) for c in rv.COLUMNS])
    return buf.getvalue()


class Base(unittest.TestCase):
    def setUp(self):
        self._td = tempfile.TemporaryDirectory()
        self.td = Path(self._td.name)
        self.addCleanup(self._td.cleanup)
        self.prof = make_profile()
        self.portal = rv.load_portal(PORTAL_PATH)

    def write(self, name, text):
        p = self.td / name
        p.write_bytes(text.encode("utf-8"))
        return p

    def run_states(self, S, prof=None, name="a.csv"):
        return self.run_rows(build_rows(S), prof, name)

    def run_rows(self, rows, prof=None, name="a.csv"):
        rep, parsed = rv.validate_run(self.write(name, to_text(rows)), prof or self.prof, self.portal)
        return rep, parsed

    def run_text(self, text, prof=None):
        return rv.validate_run(self.write("t.csv", text), prof or self.prof, self.portal)[0]

    def assertFails(self, rep, code):
        self.assertFalse(rep.ok, "expected failure")
        self.assertIn(code, {e["code"] for e in rep.errors}, rep.errors[:5])

    def good_rows(self):
        return build_rows(gen_states())


class Positive(Base):
    def test_good_route_passes(self):
        rep, rows = self.run_states(gen_states())
        self.assertTrue(rep.ok, rep.errors[:5])
        w = rep.info["windows"]
        self.assertTrue(w["stationary"] and w["turn"] and w["walk"])
        self.assertEqual(len(w["pip_entries"]), 1)
        self.assertEqual(len(w["pip_exits"]), 1)
        self.assertEqual(w["portal"]["sector_lag_frames"], 3)
        self.assertIn("frame_metrics", rep.info)

    def test_shipped_files_load(self):
        self.assertEqual(self.portal["plane"], PLANE)
        rv.load_profile(PROFILE_TEMPLATE)

    def test_sector_lag_within_limit(self):
        rep, _ = self.run_states(gen_states(lag=8))
        self.assertTrue(rep.ok, rep.errors[:5])

    def test_allowed_cut(self):
        S = gen_states()
        i = next(k for k, s in enumerate(S) if s["marker"] == "route_end") - 10
        # teleport on the last stretch (inside, after the crossing): the cut is declared in the profile
        for s in S[i:]:
            s["pos"] = (s["pos"][0] + 3.0, s["pos"][1], s["pos"][2])
        # x jump of 3 m leaves the rectangle only after the crossing, so portal checks are unaffected
        rows = build_rows(S)
        play = rows[i]["play_frame"]
        prof = make_profile(allowed_cut_play_frames=[play])
        rep, _ = self.run_rows(rows, prof)
        self.assertTrue(rep.ok, rep.errors[:5])


class Malformed(Base):
    def test_wrong_field_count(self):
        text = to_text(self.good_rows()).splitlines(keepends=True)
        text[10] = text[10].rsplit(",", 3)[0] + "\n"
        self.assertFails(self.run_text("".join(text)), "malformed")

    def test_bad_header(self):
        hdr = list(rv.COLUMNS)
        hdr[3] = "flashy"
        self.assertFails(self.run_text(to_text(self.good_rows(), hdr)), "header")

    def test_empty_and_header_only(self):
        self.assertFails(self.run_text(""), "empty")
        self.assertFails(self.run_text(to_text([])), "empty")

    def test_nan_inf(self):
        for bad in ("nan", "inf", "-inf"):
            rows = self.good_rows()
            text = to_text(rows).splitlines(keepends=True)
            parts = text[20].split(",")
            parts[rv.COLUMNS.index("cam_x")] = bad
            text[20] = ",".join(parts)
            self.assertFails(self.run_text("".join(text)), "nonfinite")

    def test_non_numeric(self):
        text = to_text(self.good_rows()).splitlines(keepends=True)
        parts = text[20].split(",")
        parts[rv.COLUMNS.index("sector")] = "abc"
        text[20] = ",".join(parts)
        self.assertFails(self.run_text("".join(text)), "malformed")

    def test_bool_out_of_range(self):
        text = to_text(self.good_rows()).splitlines(keepends=True)
        parts = text[20].split(",")
        parts[rv.COLUMNS.index("pip")] = "2"
        text[20] = ",".join(parts)
        self.assertFails(self.run_text("".join(text)), "malformed")

    def test_truncated_mid_row(self):
        text = to_text(self.good_rows())
        self.assertFails(self.run_text(text[:-40]), "truncated")

    def test_truncated_missing_rows(self):
        S = gen_states()
        prof = make_profile(expected_play_frames=sum(1 for s in S if not s["flash"]))
        rows = build_rows(S)[:-30]
        rep, _ = self.run_rows(rows, prof)
        self.assertFails(rep, "truncated")

    def test_bom_and_nul(self):
        text = to_text(self.good_rows())
        self.assertFails(self.run_text("﻿" + text), "malformed")
        self.assertFails(self.run_text(text[:500] + "\x00" + text[500:]), "malformed")


class Inconsistent(Base):
    def test_dropped_row(self):
        rows = self.good_rows()
        del rows[50]
        self.assertFails(self.run_rows(rows)[0], "discontinuity")

    def test_dev_frame_repeat_and_gap(self):
        rows = self.good_rows()
        rows[60]["dev_frame"] = rows[59]["dev_frame"]
        self.assertFails(self.run_rows(rows)[0], "discontinuity")
        rows = self.good_rows()
        for r in rows[60:]:
            r["dev_frame"] += 5
        self.assertFails(self.run_rows(rows)[0], "discontinuity")

    def test_time_backwards(self):
        rows = self.good_rows()
        rows[70]["dev_time_global_s"] -= 1.0
        rows[70]["dev_time_ms"] = int(rows[70]["dev_time_global_s"] * 1000)
        self.assertFails(self.run_rows(rows)[0], "discontinuity")

    def test_script_time_inconsistent(self):
        rows = self.good_rows()
        rows[50]["script_t_ms"] += 3.0
        self.assertFails(self.run_rows(rows)[0], "timing")

    def test_wrong_level(self):
        self.assertFails(self.run_states(gen_states(level="l02_garbage"))[0], "level")

    def test_flash_inconsistent(self):
        rows = self.good_rows()
        rows[0]["marker"] = ""
        self.assertFails(self.run_rows(rows)[0], "inconsistent")

    def test_flash_after_start(self):
        rows = self.good_rows()
        rows[40].update(flash=1, marker="flash", play_frame=-1, script_t_ms=-1.0)
        self.assertFails(self.run_rows(rows)[0], "inconsistent")

    def test_events_do_not_match_columns(self):
        rows = self.good_rows()
        rows[30]["events"] = "pip_on"
        self.assertFails(self.run_rows(rows)[0], "events")

    def test_cam_jump_field_wrong(self):
        rows = self.good_rows()
        rows[30]["cam_jump"] = 0.5
        self.assertFails(self.run_rows(rows)[0], "events")

    def test_weather_change(self):
        S = gen_states()
        for s in S[100:]:
            s["weather"] = "rain"
        self.assertFails(self.run_states(S)[0], "weather")

    def test_view_not_orthonormal(self):
        rows = self.good_rows()
        rows[40]["view0"] *= 1.5
        self.assertFails(self.run_rows(rows)[0], "matrix")

    def test_view_mirrored(self):
        rows = self.good_rows()
        for r in rows:
            r["view0"] = -r["view0"]
            r["view4"] = -r["view4"]
            r["view8"] = -r["view8"]
        self.assertFails(self.run_rows(rows)[0], "matrix")

    def test_camera_disagrees_with_view(self):
        rows = self.good_rows()
        rows[40]["view12"] += 0.5
        self.assertFails(self.run_rows(rows)[0], "matrix")

    def test_degenerate_projection(self):
        rows = self.good_rows()
        rows[40]["proj0"] = 0.0
        self.assertFails(self.run_rows(rows)[0], "matrix")

    def test_unknown_event(self):
        rows = self.good_rows()
        rows[30]["events"] = "teleport"
        self.assertFails(self.run_rows(rows)[0], "events")


class Route(Base):
    def test_unexpected_cut(self):
        S = gen_states()
        S[150]["pos"] = (S[150]["pos"][0] + 5.0, S[150]["pos"][1], S[150]["pos"][2])
        self.assertFails(self.run_states(S)[0], "cut")

    def test_recorded_cut_event_not_allowed(self):
        rows = self.good_rows()
        rows[90]["events"] = "cut"
        rep, _ = self.run_rows(rows)
        self.assertFails(rep, "cut")

    def test_no_stationary_view(self):
        S = gen_states()
        rows = build_rows(S)
        for i, r in enumerate(rows):  # sway the camera 0..15 mm on a 4-frame cycle: never still for 25 frames
            r["cam_x"] += 0.005 * (i % 4)
        # keep camera consistent with view by moving the eye in both
        for r in rows:
            e = (r["cam_x"], r["cam_y"], r["cam_z"])
            axes = [(r["view0"], r["view4"], r["view8"]), (r["view1"], r["view5"], r["view9"]), (r["view2"], r["view6"], r["view10"])]
            for k, a in enumerate(axes):
                r[f"view{12 + k}"] = -sum(e[j] * a[j] for j in range(3))
        prof = make_profile()
        prof["stationary"]["min_frames"] = 25
        rep, _ = self.run_rows(rows, prof)
        self.assertFails(rep, "phase")
        self.assertTrue(any("stationary" in e["message"] for e in rep.errors))

    def test_no_turn(self):
        rep, _ = self.run_states(gen_states(yaw_turn=math.radians(10)))
        self.assertTrue(any("turn" in e["message"] for e in rep.errors))

    def test_no_walk(self):
        rep, _ = self.run_states(gen_states(walk_to_z=-139.0))
        self.assertTrue(any("walk" in e["message"] or "portal" in e["code"] for e in rep.errors))
        self.assertFalse(rep.ok)

    def test_no_pip_entry(self):
        rep, _ = self.run_states(gen_states(pip_on=0))
        self.assertTrue(any("PiP entries" in e["message"] for e in rep.errors))

    def test_no_pip_exit(self):
        rep, _ = self.run_states(gen_states(pip_exit=False))
        self.assertTrue(any("PiP exits" in e["message"] for e in rep.errors))

    def test_pip_flicker_not_counted(self):
        rep, _ = self.run_states(gen_states(pip_on=3))
        self.assertTrue(any("PiP" in e["message"] for e in rep.errors))

    def test_missing_marker(self):
        rep, _ = self.run_states(gen_states(markers=False))
        self.assertTrue(any(e["code"] == "marker" for e in rep.errors))

    def test_marker_order(self):
        rows = self.good_rows()
        idx = {r["marker"]: i for i, r in enumerate(rows) if r["marker"] in ("route_start", "route_end")}
        rows[idx["route_start"]]["marker"], rows[idx["route_end"]]["marker"] = "route_end", "route_start"
        self.assertFails(self.run_rows(rows)[0], "marker")

    def test_portal_not_crossed(self):
        rep, _ = self.run_states(gen_states(walk_to_z=-137.0))
        self.assertTrue(any(e["code"] == "portal" and "valid outside-to-inside" in e["message"] for e in rep.errors))

    def test_portal_crossed_outside_rectangle(self):
        rep, _ = self.run_states(gen_states(x=-165.0))
        self.assertTrue(any("outside the rectangle" in e["message"] for e in rep.errors))
        self.assertFalse(rep.ok)

    def test_portal_crossed_above_rectangle(self):
        rep, _ = self.run_states(gen_states(y=-17.0))
        self.assertTrue(any("outside the rectangle" in e["message"] for e in rep.errors))

    def test_camera_outside_rectangle_actor_inside(self):
        # actor chest y = -18.7 is inside, camera y = -17.2 is above the rectangle
        rep, _ = self.run_states(gen_states(y=-18.7))
        self.assertTrue(any("camera crossed the portal plane outside" in e["message"] for e in rep.errors))

    def test_portal_wrong_direction(self):
        # start inside (z > plane) and walk backwards across the plane to the outside
        rep, _ = self.run_states(gen_states(start_z=-132.0, walk_to_z=-140.0))
        self.assertTrue(any("wrong direction" in e["message"] for e in rep.errors), rep.errors[:6])

    def test_sector_lag_too_large(self):
        rep, _ = self.run_states(gen_states(lag=15))
        self.assertTrue(any("expected 4" in e["message"] for e in rep.errors))

    def test_sector_early(self):
        S = gen_states(lag=-2)
        rep, _ = self.run_states(S)
        self.assertTrue(any("already" in e["message"] for e in rep.errors))

    def test_wrong_from_sector(self):
        rep, _ = self.run_states(gen_states(sector_from=9))
        self.assertTrue(any("sector before crossing" in e["message"] for e in rep.errors))

    def test_phase_order(self):
        prof = make_profile(phase_order=["portal", "stationary"])
        rep, _ = self.run_states(gen_states(), prof)
        self.assertTrue(any("must start before" in e["message"] for e in rep.errors))


class Config(unittest.TestCase):
    def test_profile_missing_key(self):
        with tempfile.TemporaryDirectory() as td:
            p = json.loads(PROFILE_TEMPLATE.read_text())
            del p["fixed_dt_s"]
            f = Path(td) / "p.json"
            f.write_text(json.dumps(p))
            with self.assertRaises(rv.ConfigError):
                rv.load_profile(f)

    def test_profile_nonfinite_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            f = Path(td) / "p.json"
            f.write_text(PROFILE_TEMPLATE.read_text().replace('"fixed_dt_s": 0.016666667', '"fixed_dt_s": NaN'))
            with self.assertRaises(rv.ConfigError):
                rv.load_profile(f)

    def test_tolerances_all_required(self):
        with tempfile.TemporaryDirectory() as td:
            t = {k: 0.1 for k in rv.TOL_KEYS}
            f = Path(td) / "t.json"
            f.write_text(json.dumps(t))
            rv.load_tolerances(f)
            del t["view_abs"]
            f.write_text(json.dumps(t))
            with self.assertRaises(rv.ConfigError):
                rv.load_tolerances(f)
            t.update(view_abs=-1)
            f.write_text(json.dumps(t))
            with self.assertRaises(rv.ConfigError):
                rv.load_tolerances(f)


def tol(**over):
    t = {k: 0.0 for k in rv.TOL_KEYS}
    t.update(cam_pos_m=0.01, actor_pos_m=0.01, actor_dir=0.01, view_abs=0.01, proj_abs=0.001, cam_jump_m=0.01,
             drift_slope_m_per_frame=0.0005, script_t_ms=0.01, dev_time_global_s=0.002, dev_time_step_s=0.002,
             game_time_s=1, ray_m=0.05, pip_fov=0.01, zoom_factor=0.01, marker_frame=0, window_frame=0,
             sector_lag_frames=0, row_count=0)
    t.update(over)
    return t


class Pair(Base):
    def pair(self, rows_b=None, rows_a=None, t=None, prof=None):
        rows_a = rows_a if rows_a is not None else self.good_rows()
        rows_b = rows_b if rows_b is not None else copy.deepcopy(rows_a)
        p = prof or self.prof
        ra, pa = rv.validate_run(self.write("a.csv", to_text(rows_a)), p, self.portal)
        rb, pb = rv.validate_run(self.write("b.csv", to_text(rows_b)), p, self.portal)
        rep = rv.Report("pair")
        if pa and pb:
            rep.info["metrics"] = rv.compare_runs(pa, pb, t or tol(), rep)
            rv.compare_windows(ra, rb, t or tol(), rep)
        else:
            rep.err("pair_unusable", "unparsed")
        return rep

    def test_identical_passes(self):
        rep = self.pair()
        self.assertTrue(rep.ok, rep.errors[:5])
        self.assertEqual(rep.info["metrics"]["cam_pos_m"]["max"], 0.0)

    def test_small_noise_within_tolerance(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        for r in b:
            r["dev_time_global_s"] += 0.0005
            r["dev_time_ms"] = int(round(r["dev_time_global_s"] * 1000))
            r["ray_fwd"] += 0.01
        self.assertTrue(self.pair(b, a).ok)

    def test_camera_offset_over_tolerance(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        for r in b[80:]:
            r["cam_x"] += 0.05
            r["view12"] -= 0.05 * r["view0"]
            r["view13"] -= 0.05 * r["view1"]
            r["view14"] -= 0.05 * r["view2"]
        rep = self.pair(b, a)
        self.assertTrue(any(e["code"] == "pair_cam_pos_m" for e in rep.errors))
        self.assertIn("first over at replay_frame 80", rep.errors[0]["message"] + " ".join(e["message"] for e in rep.errors))

    def test_accumulating_drift_each_frame_in_tolerance(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        for i, r in enumerate(b):
            d = 0.00002 * i
            r["cam_x"] += d
            r["view12"] -= d * r["view0"]
            r["view13"] -= d * r["view1"]
            r["view14"] -= d * r["view2"]
        rep = self.pair(b, a, tol(cam_pos_m=0.1, view_abs=0.1, drift_slope_m_per_frame=0.00001, cam_jump_m=0.1))
        self.assertTrue(any(e["code"] == "pair_drift" for e in rep.errors), rep.errors)

    def test_no_silent_realignment(self):
        a = self.good_rows()
        b = a[1:]  # same data, shifted by one row
        rep = self.pair(b, a, tol(row_count=5))
        self.assertTrue(any(e["code"] in ("pair_alignment", "pair_unusable") for e in rep.errors), rep.errors)

    def test_row_count_difference(self):
        a = self.good_rows()
        rep = self.pair(a[:-5], a)
        self.assertTrue(any(e["code"] == "pair_rows" for e in rep.errors))

    def test_weather_differs(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        for r in b:
            r["weather"] = "rain"
        self.assertTrue(any(e["code"] == "pair_weather" for e in self.pair(b, a).errors))

    def test_marker_frame_moved(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        i = next(k for k, r in enumerate(b) if r["marker"] == "portal_cross")
        b[i + 1]["marker"], b[i]["marker"] = "portal_cross", ""
        self.assertTrue(any(e["code"] == "pair_markers" for e in self.pair(b, a).errors))
        self.assertFalse(any(e["code"] == "pair_markers" for e in self.pair(b, a, tol(marker_frame=1)).errors))

    def test_marker_missing(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        for r in b:
            if r["marker"] == "route_end":
                r["marker"] = ""
        self.assertTrue(any(e["code"] == "pair_markers" for e in self.pair(b, a).errors))

    def test_event_differs(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        i = next(k for k, r in enumerate(b) if "pip_on" in r["events"])
        b[i]["events"] = "pip_on"
        self.assertTrue(any(e["code"] == "pair_events" for e in self.pair(b, a).errors))

    def test_sector_lag_pairing(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        i = next(k for k, r in enumerate(b) if r["events"] == "sector")
        b[i]["sector"] = 15
        b[i]["events"] = ""
        b[i + 1]["events"] = "sector"
        self.assertTrue(any(e["code"] == "pair_sector" for e in self.pair(b, a).errors))
        rep = self.pair(b, a, tol(sector_lag_frames=2))
        self.assertFalse(any(e["code"] == "pair_sector" for e in rep.errors))

    def test_timing_step(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        b[100]["dev_time_global_s"] += 0.01
        for r in b[101:]:
            r["dev_time_global_s"] += 0.01
        rep = self.pair(b, a, tol(dev_time_global_s=1.0))
        self.assertTrue(any(e["code"] == "pair_dev_time_step_s" for e in rep.errors))

    def test_ray_hit_vs_miss(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        b[70]["ray_right"] = 2.0
        self.assertTrue(any(e["code"] == "pair_ray_m" for e in self.pair(b, a).errors))

    def test_window_shift(self):
        a = self.good_rows()
        S = gen_states(stand=44)
        b = build_rows(S)
        rep = self.pair(b, a, tol(row_count=10, window_frame=0))
        self.assertTrue(any(e["code"] in ("pair_windows", "pair_alignment", "pair_markers", "pair_sector") for e in rep.errors))

    def test_zero_tolerance_means_exact(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        b[50]["cam_x"] += 1e-9
        self.assertTrue(any(e["code"] == "pair_cam_pos_m" for e in self.pair(b, a, tol(cam_pos_m=0.0)).errors))


class Cli(Base):
    def args(self, *csvs, tolerances=None, portal=True):
        prof = self.td / "profile.json"
        prof.write_text(json.dumps(self.prof))
        a = ["--profile", str(prof)]
        if portal:
            a += ["--portal", str(PORTAL_PATH)]
        if tolerances is not None:
            f = self.td / "tol.json"
            f.write_text(json.dumps(tolerances))
            a += ["--tolerances", str(f)]
        return list(map(str, csvs)) + a

    def test_cli_exit_codes(self):
        good = self.write("g.csv", to_text(self.good_rows()))
        bad = self.write("b.csv", to_text(self.good_rows())[:-40])
        out = self.td / "r.json"
        self.assertEqual(rv.run_cli(self.args(good) + ["--out", str(out)]), 0)
        rep = json.loads(out.read_text())
        self.assertTrue(rep["ok"])
        self.assertIn("deterministic draw", rep["note"])
        self.assertEqual(rv.run_cli(self.args(bad)), 1)

    def test_cli_pair_requires_tolerances(self):
        g = self.write("g.csv", to_text(self.good_rows()))
        h = self.write("h.csv", to_text(self.good_rows()))
        self.assertEqual(rv.run_cli(self.args(g, h)), 2)
        self.assertEqual(rv.run_cli(self.args(g, h, tolerances=tol())), 0)
        broken = tol()
        del broken["cam_pos_m"]
        self.assertEqual(rv.run_cli(self.args(g, h, tolerances=broken)), 2)

    def test_cli_pair_fails_when_one_run_invalid(self):
        g = self.write("g.csv", to_text(self.good_rows()))
        h = self.write("h.csv", "garbage\n")
        self.assertEqual(rv.run_cli(self.args(g, h, tolerances=tol())), 1)

    def test_cli_missing_file(self):
        self.assertEqual(rv.run_cli(self.args(self.td / "nope.csv")), 1)


if __name__ == "__main__":
    unittest.main()
