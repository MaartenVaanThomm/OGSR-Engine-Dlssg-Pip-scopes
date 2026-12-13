#!/usr/bin/env python3
"""Synthetic positive and negative tests for route_validator.py.

Author: Claude Sonnet 5.5 (AI-generated).
Vulkan N0 preview tests (class VulkanPreview, helpers preview_*) added by Claude Sonnet 5.5 (claude-sonnet-5-5), 13 December 2026.

All fixtures are generated in memory and written to a temp directory. No game data, no private
assets. The one optional test that reads a real capture (the invalid-sector negative control) is skipped
unless the file exists. Run: python -I -m unittest -v test_route_validator   (from this directory)
"""
import copy
import csv
import hashlib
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
CORDON_PROFILE = HERE / "profiles" / "cordon.json"
PREVIEW_PROFILE = HERE / "profiles" / "cordon-vulkan-n0-preview.json"
CORDON_IMR = HERE / "fixtures" / "cordon.imr"
CORDON_IMR_SHA256 = "ce35bb79d0cd6ded20c2296e851a6e7087d9458b1e94c3067765e6e79e18c296"
# Real capture made before the camera-sector column existed (actor sector 4294967295 on every row). Not committed.
NEG_CONTROL = Path(os.environ.get("ROUTE_NEG_CONTROL", "E:/Build/native-N0-20261213/walk1/walk1_20261213_111557.csv.route.csv"))
DT = 1.0 / 60.0
PLANE = -135.99
CAM_H = 1.5  # synthetic eye height above the actor origin; keeps the camera inside the portal y range


def make_profile(**over):
    p = json.loads(PROFILE_TEMPLATE.read_text())
    p.update(min_rows=100, fixed_dt_s=DT, **over)
    return p


def gen_states(*, stand=40, turn=30, pip_on=20, walk_to_z=-133.0, step=0.05, x=-170.1, y=-19.5,
               start_z=-140.0, lag=0, level="l01_escape", weather="clear", sector_from=15, sector_to=4,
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


def gen_cordon(*, big_turn_deg=90.0, big_turn="after_walk", lag=0,weather="default_swtc_etalon", pip_yaw_drift_deg=0.002):
    """Cordon-like route at 10 ms: still, PiP (with a tiny yaw creep), small turn, walk, large turn, walk across portal 39.

    The 0.002 deg/row creep after PiP entry copies the real capture, where the view starts to change by
    thousandths of a degree before the PiP-on frame, long before any turn.
    """
    x0, y, z0 = -182.0, -19.5, -140.0
    S = []

    def add(**kw):
        d = dict(pos=(x0, y, z0), yaw=0.0, pip=0, zoomed=0, sector=15, weather=weather, level="l01_escape",
                 marker="", flash=0)
        if S:
            d.update(pos=S[-1]["pos"], yaw=S[-1]["yaw"], pip=S[-1]["pip"], zoomed=S[-1]["zoomed"])
        d.update(kw)
        S.append(d)

    def ramp(deg, frames):
        y0 = S[-1]["yaw"]
        for i in range(frames):
            add(yaw=y0 + math.radians(deg) * (i + 1) / frames)

    def turn_big():
        for _ in range(20):
            add()
        ramp(big_turn_deg, 70)
        for _ in range(20):
            add()

    for _ in range(10):
        add(flash=1, marker="flash")
    for i in range(130):
        add(marker="seg:still" if i == 0 else "")
    y0 = S[-1]["yaw"]
    for i in range(100):
        add(pip=1, zoomed=1, yaw=y0 + math.radians(pip_yaw_drift_deg) * (i + 1))
    for _ in range(10):
        add(pip=0, zoomed=0)
    add(marker="seg:turn")
    ramp(9.0, 54)
    for _ in range(20):
        add()
    if big_turn == "before_walk":
        turn_big()
    add(marker="seg:walk")
    n1 = 397
    for i in range(n1):
        add(pos=(x0 + 0.03 * (i + 1), y, z0))
    if big_turn == "after_walk":
        turn_big()
    xs = S[-1]["pos"][0]
    add(marker="seg:door")
    z, cross = z0, None
    while z < -133.0:
        z += 0.05
        add(pos=(xs, y, z))
        if cross is None and z >= PLANE:
            cross = len(S) - 1
    for _ in range(20):
        add()
    for i, s in enumerate(S):
        if cross is not None and i >= cross + lag:
            s["sector"] = 4
    return S


def cordon_profile(S, **over):
    p = json.loads(CORDON_PROFILE.read_text())
    n = len(S)
    p.update(min_rows=n, max_rows=n, expected_play_frames=sum(1 for s in S if not s["flash"]))
    p.update(over)
    return p


def build_rows(S, *, dt=DT, level_name="l01_escape"):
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
               "marker": s["marker"], "script_t_ms": -1.0 if s["flash"] else play * dt * 1000.0,
               "dev_frame": dev + i, "dev_time_global_s": t + i * dt, "dev_time_ms": int(round((t + i * dt) * 1000)),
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

    def run_states(self, S, prof=None, name="a.csv", dt=DT):
        return self.run_rows(build_rows(S, dt=dt), prof, name)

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
        self.assertEqual(w["portal"]["sector_lag_frames"], 0)
        self.assertIn("frame_metrics", rep.info)

    def test_shipped_files_load(self):
        self.assertEqual(self.portal["plane"], PLANE)
        rv.load_profile(PROFILE_TEMPLATE)

    def test_sector_lag_within_limit(self):
        rep, _ = self.run_states(gen_states(lag=self.portal["sector_lag_frames"]))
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
        for lag in (self.portal["sector_lag_frames"] + 1, 15):
            rep, _ = self.run_states(gen_states(lag=lag))
            self.assertTrue(any("expected 4" in e["message"] for e in rep.errors), lag)

    def test_sector_early(self):
        S = gen_states(lag=-2)
        rep, _ = self.run_states(S)
        self.assertTrue(any("already" in e["message"] for e in rep.errors))

    def test_wrong_from_sector(self):
        rep, _ = self.run_states(gen_states(sector_from=9))
        self.assertTrue(any("expected 15" in e["message"] for e in rep.errors))

    def test_phase_order(self):
        prof = make_profile(phase_order=["portal", "stationary"])
        rep, _ = self.run_states(gen_states(), prof)
        self.assertTrue(any("must start before" in e["message"] for e in rep.errors))


class Cordon(Base):
    """The shipped Cordon profile against a synthetic route with the same phase structure and 10 ms steps."""

    def run_cordon(self, S=None, **over):
        S = S or gen_cordon()
        prof = cordon_profile(S, **over)
        return self.run_states(S, prof, dt=0.01), S, prof

    def test_cordon_route_passes(self):
        (rep, rows), S, prof = self.run_cordon()
        self.assertTrue(rep.ok, rep.errors[:5])
        w = rep.info["windows"]
        self.assertEqual(len(w["turn"]), 1)
        self.assertGreaterEqual(w["turn"][0]["start_replay_frame"], w["walk"][0]["end_replay_frame"])
        self.assertEqual(w["portal"]["sector_lag_frames"], 0)

    def test_turn_window_is_the_actual_yaw_change(self):
        S = gen_cordon()
        rows = build_rows(S, dt=0.01)
        prof = cordon_profile(S)
        wins = rv.find_turn(rows, prof)
        # exactly the 90 deg ramp: it starts on the last still row and ends on the last row of the ramp
        first_big = next(i for i in range(1, len(rows)) if abs(rows[i]["view2"] - rows[i - 1]["view2"]) > 0.01
                         and i > 500)
        self.assertEqual(len(wins), 1)
        self.assertEqual(wins[0], (first_big - 1, first_big + 69))

    def test_still_before_pip_not_part_of_a_turn(self):
        S = gen_cordon()
        rows = build_rows(S, dt=0.01)
        pip_on = next(i for i, r in enumerate(rows) if r["pip"])
        for a, b in rv.find_turn(rows, cordon_profile(S)):
            self.assertGreater(a, pip_on + 100)

    def test_small_turn_not_counted_as_the_large_turn(self):
        (rep, _), _, _ = self.run_cordon(gen_cordon(big_turn_deg=40.0))
        self.assertFails(rep, "phase")
        self.assertTrue(any("no actual turn" in e["message"] for e in rep.errors))

    def test_turn_before_first_walk_rejected(self):
        (rep, _), _, _ = self.run_cordon(gen_cordon(big_turn="before_walk"))
        self.assertFails(rep, "phase")
        self.assertTrue(any("after the first walk" in e["message"] for e in rep.errors), rep.errors[:4])

    def test_turn_direction_reversal_splits_turns(self):
        rows = build_rows(gen_states(turn=30, yaw_turn=math.pi / 2), dt=0.01)  # 90 deg out, 90 deg back
        prof = make_profile()
        prof["turn"].update(min_yaw_deg=45.0)
        self.assertEqual(len(rv.find_turn(rows, prof)), 2)

    def test_dev_time_ms_step_must_be_exact(self):
        S = gen_cordon()
        rows = build_rows(S, dt=0.01)
        for r in rows[300:]:
            r["dev_time_ms"] += 1
            r["dev_time_global_s"] += 0.001
        rep, _ = self.run_rows(rows, cordon_profile(S))
        self.assertFails(rep, "timing")
        self.assertTrue(any("exact 10" in e["message"] for e in rep.errors))

    def test_raw_delta_consistency(self):
        S = gen_cordon()
        rows = build_rows(S, dt=0.01)
        rows[300]["dev_time_global_s"] += 0.0004  # float step off by 0.4 ms: inside the 1.5 ms limit
        self.assertTrue(self.run_rows(rows, cordon_profile(S))[0].ok)
        rows[300]["dev_time_global_s"] += 0.004  # raw ms says 10, seconds say 14.4
        rep, _ = self.run_rows(rows, cordon_profile(S, dev_time_ms_tol_ms=1.5))
        self.assertTrue(any("raw dev_time_ms step" in e["message"] for e in rep.errors), rep.errors[:4])

    def test_weather_identity(self):
        S = gen_cordon(weather="rain")
        rep, _ = self.run_states(S, cordon_profile(S), dt=0.01)
        self.assertTrue(any(e["code"] == "weather" and "expected 'default_swtc_etalon'" in e["message"] for e in rep.errors))

    def test_exact_frame_counts(self):
        S = gen_cordon()
        rows = build_rows(S, dt=0.01)
        prof = cordon_profile(S)
        rep, _ = self.run_rows(rows[:-1], prof)
        self.assertTrue(any(e["code"] == "rowcount" for e in rep.errors))
        self.assertTrue(any(e["code"] == "truncated" for e in rep.errors))

    def test_invalid_sector_sentinels_rejected(self):
        for bad in (-1, 4294967295):
            S = gen_cordon()
            for s in S:
                s["sector"] = bad
            rep, _ = self.run_states(S, cordon_profile(S), dt=0.01)
            self.assertFails(rep, "sector")
            self.assertTrue(any(e["code"] == "portal" for e in rep.errors), bad)

    def test_sector_follows_camera_crossing_not_actor(self):
        # camera trails the actor by 0.11 m (two rows at 0.05 m/row): it crosses the plane two rows after the chest
        S = gen_cordon(lag=0)
        rows = build_rows(S, dt=0.01)
        for i, r in enumerate(rows):
            r["cam_z"] -= 0.11
            r["_line"] = i + 2
        info = rv.check_portal(rows, self.portal, cordon_profile(S), rv.Report("x"))
        ia, ic = info["actor_crossing_row"], info["camera_crossing_row"]
        self.assertEqual(ic - ia, 2)
        for r in rows:  # sector switches on the actor crossing row: two rows before the camera crossing
            r["sector"] = 4 if r["replay_frame"] >= ia else 15
        rep = rv.Report("x")
        rv.check_portal(rows, self.portal, cordon_profile(S), rep)
        self.assertTrue(any("camera sector already 4" in e["message"] for e in rep.errors), rep.errors)
        for r in rows:  # switches on the camera crossing row: passes
            r["sector"] = 4 if r["replay_frame"] >= ic else 15
        rep = rv.Report("x")
        info = rv.check_portal(rows, self.portal, cordon_profile(S), rep)
        self.assertEqual(rep.errors, [])
        self.assertEqual(info["sector_lag_frames"], 0)

    def test_real_invalid_sector_capture_still_fails_portal(self):
        if not NEG_CONTROL.exists():
            self.skipTest(f"{NEG_CONTROL} not present")
        rep, _ = rv.validate_run(NEG_CONTROL, json.loads(CORDON_PROFILE.read_text()), self.portal)
        self.assertFalse(rep.ok)
        codes = {e["code"] for e in rep.errors}
        self.assertIn("portal", codes)
        self.assertIn("sector", codes)
        self.assertNotIn("phase", codes, "the route itself is valid: only the sector column is")


class Fixtures(unittest.TestCase):
    def test_cordon_imr_frozen(self):
        data = CORDON_IMR.read_bytes()
        self.assertEqual(hashlib.sha256(data).hexdigest(), CORDON_IMR_SHA256)
        lines = data.decode("utf-8").splitlines()
        self.assertIn("fixed_dt 0.01", lines)
        prof = rv.load_profile(CORDON_PROFILE)
        self.assertEqual(prof["fixed_dt_s"], 0.01)
        markers = [ln.split(" ", 1)[1] for ln in lines if ln.startswith("marker ")]
        for m in prof["required_markers"]:
            self.assertIn(m, markers)

    def test_cordon_profile_limits(self):
        p = rv.load_profile(CORDON_PROFILE)
        self.assertEqual(p["phase_order"], ["stationary", "pip", "walk", "turn", "portal"])
        self.assertEqual(p["turn"]["min_yaw_deg"], 45)
        self.assertEqual((p["min_rows"], p["max_rows"], p["expected_play_frames"]), (1911, 1911, 1901))
        self.assertEqual((p["dev_time_step_ms"], p["expected_weather"]), (10, "default_swtc_etalon"))

    def test_portal_provenance(self):
        note = json.loads(PORTAL_PATH.read_text())["_note"]
        self.assertIn("chunk 4", note)
        self.assertNotIn("Owner-supplied", note)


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


def _reject_nonfinite(token):
    raise ValueError(f"non-finite JSON token {token!r}")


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

    def test_absolute_clock_offset_reported_not_judged(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        for r in b:  # run B loaded 3.7 s longer: its device clock and frame counter start later
            r["dev_time_global_s"] += 3.7
            r["dev_time_ms"] += 3700
            r["dev_frame"] += 222
        rep = self.pair(b, a)
        self.assertTrue(rep.ok, rep.errors[:5])
        off = rep.info["metrics"]["dev_clock_offset"]
        self.assertAlmostEqual(off["dev_time_global_s_first"], 3.7, places=6)
        self.assertEqual(off["dev_time_ms_first"], 3700)
        self.assertEqual((off["dev_frame_first"], off["dev_frame_min"], off["dev_frame_max"]), (222, 222, 222))
        self.assertLess(rep.info["metrics"]["dev_time_global_s"]["max"], 1e-9)

    def test_relative_clock_error_judged(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        for i, r in enumerate(b):
            r["dev_time_global_s"] += 3.7 + 0.0001 * i  # offset plus a slowly growing clock error
            r["dev_time_ms"] = int(round(r["dev_time_global_s"] * 1000))
        rep = self.pair(b, a, tol(dev_time_global_s=0.005, dev_time_step_s=1.0))
        self.assertTrue(any(e["code"] == "pair_dev_time_global_s" for e in rep.errors), rep.errors)
        self.assertGreater(rep.info["metrics"]["dev_clock_offset"]["dev_time_global_s_max"], 3.7)

    def test_ray_hit_vs_miss(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        b[70]["ray_right"] = 2.0  # a misses ray_right on row 70, b hits
        rep = self.pair(b, a)
        errs = [e for e in rep.errors if e["code"] == "pair_ray_hit"]
        self.assertEqual(len(errs), 1)
        self.assertIn("1 frame(s), first at replay_frame 70", errs[0]["message"])
        self.assertFalse(any(e["code"] == "pair_ray_m" for e in rep.errors))
        self.assertEqual(rep.info["metrics"]["ray_hit_mismatch"]["frames"], 1)
        self.assertEqual(rep.info["metrics"]["ray_hit_mismatch"]["per_column"]["ray_right"], 1)

    def test_ray_hit_mismatch_count_and_first_frame(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        b[200]["ray_fwd"] = None  # hit in a, miss in b
        b[71]["ray_up"] = 1.0
        b[200]["ray_up"] = 0.5
        rep = self.pair(b, a)
        hm = rep.info["metrics"]["ray_hit_mismatch"]
        self.assertEqual(hm["frames"], 2)
        self.assertEqual(hm["first_replay_frame"], 71)
        self.assertEqual(hm["per_column"], {"ray_fwd": 1, "ray_right": 0, "ray_back": 0, "ray_left": 0,
                                            "ray_up": 2, "ray_down": 0})
        self.assertIn("2 frame(s), first at replay_frame 71", next(e for e in rep.errors if e["code"] == "pair_ray_hit")["message"])

    def test_ray_distance_still_compared_when_both_hit(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        b[50]["ray_fwd"] += 0.2  # both hit, beyond ray_m 0.05
        rep = self.pair(b, a)
        self.assertTrue(any(e["code"] == "pair_ray_m" for e in rep.errors))
        self.assertFalse(any(e["code"] == "pair_ray_hit" for e in rep.errors))
        self.assertEqual(rep.info["metrics"]["ray_hit_mismatch"]["frames"], 0)

    def test_ray_mismatch_report_is_strict_json(self):
        a = self.good_rows()
        b = copy.deepcopy(a)
        b[70]["ray_right"] = 2.0
        b[300]["ray_back"] = None
        ca = self.write("a.csv", to_text(a))
        cb = self.write("b.csv", to_text(b))
        tf = self.td / "tol.json"
        tf.write_text(json.dumps(tol()))
        pf = self.td / "profile.json"
        pf.write_text(json.dumps(self.prof))
        out = self.td / "pair.json"
        rc = rv.run_cli([str(ca), str(cb), "--profile", str(pf), "--portal", str(PORTAL_PATH),
                         "--tolerances", str(tf), "--out", str(out)])
        self.assertEqual(rc, 1)
        text = out.read_text(encoding="utf-8")
        self.assertNotIn("Infinity", text)
        self.assertNotIn("NaN", text)
        report = json.loads(text, parse_constant=_reject_nonfinite)  # raises on any NaN/Infinity token
        codes = [e["code"] for e in report["pair"]["errors"]]
        self.assertIn("pair_ray_hit", codes)
        hm = report["pair"]["metrics"]["ray_hit_mismatch"]
        self.assertEqual(hm["frames"], 2)
        self.assertEqual(hm["first_replay_frame"], 70)
        self.assertEqual(report["pair"]["metrics"]["ray_m"]["max"], 0.0)

    def test_nonfinite_never_reaches_report(self):
        with self.assertRaises(ValueError):
            json.dumps({"x": math.inf}, allow_nan=False)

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


# ---------------------------------------------------------------- Vulkan N0 preview (PiP off)

def preview_states(**kw):
    """The Cordon route with the PiP pass off: ADS still happens (zoomed, weapon zoom factor), pip stays 0."""
    S = gen_cordon(**kw)
    for s in S:
        s["pip"] = 0
    return S


def preview_rows(S=None, *, cvar=0, fov=0.0, zoomed_flag=True):
    """Rows as the writer produces them with r_3dss_pip 0: pip, pip_cvar and pip_fov are 0, zoom_factor is the aim
    progress 0..1 (it follows the ADS rows), `zoomed` stays set because the 3D scope is still attached."""
    S = S or preview_states()
    rows = build_rows(S, dt=0.01)
    for r, s in zip(rows, S):
        r["pip_cvar"] = cvar
        r["pip_fov"] = fov
        r["zoom_factor"] = 1.0 if s["zoomed"] else 0.0
        if not zoomed_flag:
            r["zoomed"] = 0
    return preview_fix_events(rows) if not zoomed_flag else rows


def preview_fix_events(rows):
    prev = None
    for r in rows:
        ev = []
        if prev is not None:
            for col, on, off in (("pip", "pip_on", "pip_off"), ("zoomed", "zoom_on", "zoom_off")):
                if r[col] != prev[col]:
                    ev.append(on if r[col] else off)
            if r["sector"] != prev["sector"]:
                ev.append("sector")
        r["events"] = "+".join(ev)
        prev = r
    return rows


def preview_profile(S=None, **over):
    S = S or preview_states()
    p = json.loads(PREVIEW_PROFILE.read_text())
    n = len(S)
    p.update(min_rows=n, max_rows=n, expected_play_frames=sum(1 for s in S if not s["flash"]))
    p.update(over)
    return p


class VulkanPreview(Base):
    def setUp(self):
        super().setUp()
        self.S = preview_states()
        self.prof = preview_profile(self.S)

    def check(self, rows, prof=None):
        return self.run_rows(rows, prof or self.prof)[0]

    # ---- positives

    def test_preview_route_passes(self):
        rep = self.check(preview_rows(self.S))
        self.assertTrue(rep.ok, rep.errors[:5])
        w = rep.info["windows"]
        self.assertEqual(len(w["ads"]), 1)
        self.assertEqual((w["pip_entries"], w["pip_exits"]), ([], []))
        self.assertTrue(w["stationary"] and w["walk"] and len(w["turn"]) == 1)
        self.assertEqual(w["portal"]["sector_lag_frames"], 0)
        self.assertGreaterEqual(max(rep.info["walk_cam_path_m"]), 10)
        self.assertEqual(rep.info["frame_metrics"]["sectors"], [4, 15])

    def test_ads_window_is_the_zoom_factor_run(self):
        rows = preview_rows(self.S)
        (i, j), = rv.find_ads(rows, self.prof)
        on = [k for k, r in enumerate(rows) if r["zoom_factor"] >= 0.95]
        self.assertEqual((i, j), (on[0], on[-1]))

    def test_ads_runs_with_the_scope_flag_off_when_not_required(self):
        prof = preview_profile(self.S)
        prof["ads"]["require_zoomed_flag"] = False
        self.assertTrue(self.check(preview_rows(self.S, zoomed_flag=False), prof).ok)

    def test_preview_profile_differs_from_full_profile_only_where_intended(self):
        full, prev = json.loads(CORDON_PROFILE.read_text()), json.loads(PREVIEW_PROFILE.read_text())
        changed = {k for k in set(full) | set(prev) if full.get(k) != prev.get(k)}
        self.assertEqual(changed, {"_note", "pip_policy", "phase_order", "pip", "ads", "walk"})
        self.assertEqual({k: v for k, v in prev["walk"].items() if k != "min_cam_path_m"}, full["walk"])
        self.assertEqual(prev["phase_order"], ["stationary", "ads", "walk", "turn", "portal"])
        self.assertEqual((prev["pip"]["min_entries"], prev["pip"]["min_exits"]), (0, 0))
        for k in ("level", "fixed_dt_s", "min_rows", "max_rows", "expected_play_frames", "required_markers",
                  "dev_time_step_ms", "expected_weather", "turn", "stationary", "allowed_cut_play_frames"):
            self.assertEqual(prev[k], full[k], k)
        rv.load_profile(PREVIEW_PROFILE)

    def test_full_profile_unchanged_by_the_new_options(self):
        S = gen_cordon()
        prof = cordon_profile(S)
        self.assertNotIn("pip_policy", prof)
        rep = self.run_states(S, prof, dt=0.01)[0]
        self.assertTrue(rep.ok, rep.errors[:5])
        self.assertNotIn("ads", rep.info["windows"])
        self.assertNotIn("walk_cam_path_m", rep.info)
        self.assertEqual(len(rep.info["windows"]["pip_entries"]), 1)

    def test_full_profile_still_requires_pip(self):
        # the preview route (no PiP) fails the shipped full profile: the preview does not weaken the delivery gate
        rep = self.run_rows(preview_rows(self.S), cordon_profile(self.S))[0]
        self.assertFails(rep, "phase")
        self.assertTrue(any("PiP entries" in e["message"] for e in rep.errors))

    def test_pip_route_fails_the_preview_profile(self):
        S = gen_cordon()  # PiP on during ADS, as the full profile records it
        rep = self.check(build_rows(S, dt=0.01), preview_profile(S))
        self.assertFails(rep, "pip_active")

    # ---- PiP must be off

    def test_pip_on_row_rejected(self):
        rows = preview_rows(self.S)
        i = next(k for k, r in enumerate(rows) if r["zoomed"]) + 5
        rows[i]["pip"] = 1
        self.assertFails(self.check(rows), "pip_active")

    def test_pip_cvar_left_on_rejected(self):
        self.assertFails(self.check(preview_rows(self.S, cvar=1)), "pip_active")

    def test_pip_fov_nonzero_rejected(self):
        self.assertFails(self.check(preview_rows(self.S, fov=10.0)), "pip_active")

    # ---- ADS must really happen

    def test_no_ads_rejected(self):
        S = preview_states()
        for s in S:
            s["zoomed"] = 0
        rows = preview_rows(S)
        rep = self.check(rows)
        self.assertFails(rep, "phase")
        self.assertTrue(any("no actual ADS" in e["message"] for e in rep.errors))

    def test_ads_without_scope_flag_rejected(self):
        rep = self.check(preview_rows(self.S, zoomed_flag=False))
        self.assertTrue(any("no actual ADS" in e["message"] and "zoomed flag" in e["message"] for e in rep.errors), rep.errors[:3])

    def test_ads_too_short_rejected(self):
        rows = preview_rows(self.S)
        on = [k for k, r in enumerate(rows) if r["zoom_factor"] >= 0.95]
        for k in on[10:]:
            rows[k]["zoom_factor"] = 0.0
            rows[k]["zoomed"] = 0  # keep events consistent: rebuild them below
        self.assertFails(self.check(self.fix_events(rows)), "phase")

    def test_ads_must_have_an_entry_and_exit(self):
        rows = preview_rows(self.S)
        prof = preview_profile(self.S)
        prof["ads"]["min_off_frames_before"] = 500  # only 140 rows precede the ADS in the script
        rep = self.check(rows, prof)
        self.assertTrue(any("no actual ADS" in e["message"] for e in rep.errors))

    def test_ads_after_walk_violates_phase_order(self):
        S = preview_states()
        prof = preview_profile(S, phase_order=["stationary", "walk", "ads", "turn", "portal"])
        rep = self.check(preview_rows(S), prof)
        self.assertTrue(any("must start before" in e["message"] for e in rep.errors), rep.errors[:3])

    fix_events = staticmethod(preview_fix_events)

    # ---- actor and camera must really move

    def test_actor_never_moves_rejected(self):
        S = preview_states()
        for s in S:
            s["pos"] = (-182.0, -19.5, -140.0)
        rep = self.check(preview_rows(S), preview_profile(S))
        self.assertFails(rep, "phase")
        self.assertTrue(any("no actual walk" in e["message"] for e in rep.errors))
        self.assertFails(rep, "portal")

    def test_camera_frozen_while_actor_walks_rejected(self):
        rows = preview_rows(self.S)
        start = next(r["replay_frame"] for r in rows if r["marker"] == "seg:walk")
        cx, cz = rows[start]["cam_x"], rows[start]["cam_z"]
        for r in rows[start:]:
            r["cam_x"], r["cam_z"], r["cam_jump"] = cx, cz, 0.0
        rep = self.check(rows)
        self.assertTrue(any("camera moved" in e["message"] for e in rep.errors), rep.errors[:4])

    def test_small_turn_rejected(self):
        S = preview_states(big_turn_deg=40.0)
        rep = self.check(preview_rows(S), preview_profile(S))
        self.assertTrue(any("no actual turn" in e["message"] for e in rep.errors), rep.errors[:3])

    def test_turn_before_walk_rejected(self):
        S = preview_states(big_turn="before_walk")
        rep = self.check(preview_rows(S), preview_profile(S))
        self.assertTrue(any("after the first walk" in e["message"] for e in rep.errors), rep.errors[:3])

    # ---- sectors

    def test_invalid_sector_sentinels_rejected(self):
        for bad in (-1, 4294967295):
            S = preview_states()
            for s in S:
                s["sector"] = bad
            rep = self.check(preview_rows(S), preview_profile(S))
            self.assertFails(rep, "sector")
            self.assertFails(rep, "portal")

    def test_sector_never_changes_rejected(self):
        S = preview_states()
        for s in S:
            s["sector"] = 15
        rep = self.check(preview_rows(S), preview_profile(S))
        self.assertTrue(any(e["code"] == "portal" and "expected 4" in e["message"] for e in rep.errors), rep.errors[:3])

    def test_wrong_target_sector_rejected(self):
        S = preview_states()
        for s in S:
            if s["sector"] == 4:
                s["sector"] = 7
        rep = self.check(preview_rows(S), preview_profile(S))
        self.assertFails(rep, "portal")

    def test_sector_lag_beyond_limit_rejected(self):
        S = preview_states(lag=1)
        rep = self.check(preview_rows(S), preview_profile(S))
        self.assertTrue(any(e["code"] == "portal" and "expected 4" in e["message"] for e in rep.errors), rep.errors[:3])

    def test_sector_early_change_rejected(self):
        rows = preview_rows(self.S)
        ic = rv.find_portal_crossings(rows, self.portal)
        cam_row = next(c["row"] for c in ic if c["who"] == "camera")
        for r in rows[cam_row - 3:cam_row]:
            r["sector"] = 4
        self.fix_events(rows)
        rep = self.check(rows)
        self.assertFails(rep, "portal")

    def test_flash_rows_with_no_sector_are_ignored(self):
        rows = preview_rows(self.S)
        for r in rows:
            if r["flash"]:
                r["sector"] = -1
        self.fix_events(rows)
        self.assertTrue(self.check(rows).ok)

    # ---- pairs and drift

    def pair(self, rows_b, rows_a=None, t=None):
        rows_a = rows_a if rows_a is not None else preview_rows(self.S)
        ra, pa = rv.validate_run(self.write("a.csv", to_text(rows_a)), self.prof, self.portal)
        rb, pb = rv.validate_run(self.write("b.csv", to_text(rows_b)), self.prof, self.portal)
        rep = rv.Report("pair")
        self.assertIsNotNone(pa)
        self.assertIsNotNone(pb)
        rep.info["metrics"] = rv.compare_runs(pa, pb, t or tol(), rep)
        rv.compare_windows(ra, rb, t or tol(), rep)
        return rep, (ra, rb)

    def test_identical_preview_runs_pair(self):
        rep, (ra, rb) = self.pair(preview_rows(self.S))
        self.assertTrue(rep.ok, rep.errors[:4])
        self.assertTrue(ra.ok and rb.ok)

    def test_camera_drift_between_preview_runs_rejected(self):
        rows = preview_rows(self.S)
        b = copy.deepcopy(rows)
        for i, r in enumerate(b):
            d = 0.00002 * i
            r["cam_x"] += d
            r["view12"] -= d * r["view0"]
            r["view13"] -= d * r["view1"]
            r["view14"] -= d * r["view2"]
        rep, _ = self.pair(b, rows, tol(cam_pos_m=0.1, view_abs=0.1, drift_slope_m_per_frame=0.00001, cam_jump_m=0.1))
        self.assertTrue(any(e["code"] == "pair_drift" for e in rep.errors), rep.errors[:4])

    def test_ads_window_shift_between_runs_rejected(self):
        rows = preview_rows(self.S)
        b = copy.deepcopy(rows)
        on = [k for k, r in enumerate(b) if r["zoom_factor"] >= 0.95]
        for k in on[-3:]:
            b[k]["zoom_factor"] = 0.0  # ADS ends 3 rows early
        rep, _ = self.pair(b, rows)
        self.assertTrue(any(e["code"] in ("pair_windows", "pair_zoom_factor") for e in rep.errors), rep.errors[:4])

    def test_pip_run_against_preview_run_rejected(self):
        a = preview_rows(self.S)
        full_rows = build_rows(gen_cordon(), dt=0.01)  # a PiP-on run (pip=1, pip_cvar=1) over the same route
        rv_a = rv.validate_run(self.write("a.csv", to_text(a)), self.prof, self.portal)
        rv_b = rv.validate_run(self.write("b.csv", to_text(full_rows)), cordon_profile(gen_cordon()), self.portal)
        rep = rv.Report("pair")
        rv.compare_runs(rv_a[1], rv_b[1], tol(), rep)
        codes = {e["code"] for e in rep.errors}
        self.assertTrue({"pair_pip", "pair_pip_cvar"} <= codes, codes)

    # ---- configuration errors

    def load(self, **edit):
        p = json.loads(PREVIEW_PROFILE.read_text())
        for k, v in edit.items():
            if v is None:
                p.pop(k, None)
            else:
                p[k] = v
        f = self.td / "prof.json"
        f.write_text(json.dumps(p))
        return rv.load_profile(f)

    def test_policy_config_errors(self):
        p = json.loads(PREVIEW_PROFILE.read_text())
        with self.assertRaises(rv.ConfigError):
            self.load(pip_policy="off")
        with self.assertRaises(rv.ConfigError):
            self.load(phase_order=["stationary", "pip", "walk", "turn", "portal"])
        with self.assertRaises(rv.ConfigError):
            self.load(pip=dict(p["pip"], min_entries=1))
        with self.assertRaises(rv.ConfigError):
            self.load(pip=dict(p["pip"], min_exits=1))
        with self.assertRaises(rv.ConfigError):
            self.load(ads=None)
        for bad in ({"min_zoom_factor": 0.0}, {"min_zoom_factor": 1.5}, {"min_frames": 0}, {"min_off_frames_after": 0}):
            with self.assertRaises(rv.ConfigError):
                self.load(ads=dict(p["ads"], **bad))
        with self.assertRaises(rv.ConfigError):
            self.load(ads={k: v for k, v in p["ads"].items() if k != "require_zoomed_flag"})
        for bad in (0, -1, "10", True):
            with self.assertRaises(rv.ConfigError):
                self.load(walk=dict(p["walk"], min_cam_path_m=bad))
        self.load()  # the shipped preview profile itself is valid

    def test_ads_phase_without_block_rejected(self):
        full = json.loads(CORDON_PROFILE.read_text())
        full["phase_order"] = ["stationary", "ads", "walk", "turn", "portal"]
        f = self.td / "p.json"
        f.write_text(json.dumps(full))
        with self.assertRaises(rv.ConfigError):
            rv.load_profile(f)

    # ---- CLI

    def test_cli_preview(self):
        good = self.write("g.csv", to_text(preview_rows(self.S)))
        bad = self.write("b.csv", to_text(preview_rows(self.S, cvar=1)))
        prof = self.td / "p.json"
        prof.write_text(json.dumps(self.prof))
        out = self.td / "r.json"
        base = ["--profile", str(prof), "--portal", str(PORTAL_PATH)]
        self.assertEqual(rv.run_cli([str(good)] + base + ["--out", str(out)]), 0)
        rep = json.loads(out.read_text())
        self.assertTrue(rep["ok"])
        self.assertEqual(len(rep["runs"][0]["windows"]["ads"]), 1)
        self.assertEqual(rv.run_cli([str(bad)] + base), 1)

    def test_preview_fixture_is_the_frozen_cordon_script(self):
        self.assertEqual(hashlib.sha256(CORDON_IMR.read_bytes()).hexdigest(), CORDON_IMR_SHA256)
        lines = CORDON_IMR.read_bytes().decode("utf-8").splitlines()
        self.assertIn("cmd pip_bench replay", lines)
        self.assertNotIn("cmd r_3dss_pip 0", lines)  # PiP is switched off in the install config, not in the script
        for m in json.loads(PREVIEW_PROFILE.read_text())["required_markers"]:
            self.assertIn("marker " + m, lines)


if __name__ == "__main__":
    unittest.main()
