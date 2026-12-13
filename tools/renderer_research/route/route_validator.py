#!/usr/bin/env python3
"""Offline validator and pair comparator for immersion_route_capture CSVs.

Author: Claude Sonnet 5.5 (AI-generated).
Revised by Claude Sonnet 5.5 (claude-sonnet-5-5), 13 December 2026: optional `pip_policy` ("forbidden" for the Vulkan N0
preview), `ads` phase, optional camera-path check. Profiles without the new keys behave exactly as before.

API-independent: Python standard library only, no graphics API, no vendor SDK, no engine code.
Reads the `<replay csv>.route.csv` files written by ogsr_engine/xrGame/ImmersionReplay.cpp
(WriteRouteSample, commit e46dd55dc; `sector` is the renderer main-camera sector since fd293314a,
-1 = none) and checks them against two separate JSON inputs:

* a portal file (geometry and sectors of the portal to cross, decoded from the level portals chunk):
  see portals/*.json;
* a profile (route expectations and numeric limits): see profiles/*.json and profile.template.json.

Logic holds no portal coordinates, no route thresholds and no pair tolerances. A missing key is an
error (exit 2), never a silent default. Pair tolerances are supplied by the user (--tolerances).

Pair comparison pairs rows strictly by replay_frame. It never shifts, resamples or re-aligns. Device
clock values are compared as a relative clock (each run minus its own first row), because the device
timer starts after a variable load time; the absolute offset between the runs is reported, not judged.
A route/timing/camera match says nothing about draw determinism or image equality.

Exit codes: 0 pass, 1 validation or comparison failure, 2 usage / configuration error.
"""
from __future__ import annotations

import argparse
import csv
import io
import json
import math
import sys
from dataclasses import dataclass, field
from pathlib import Path

# ---------------------------------------------------------------- schema (defined by the CSV writer)

BASE_COLUMNS = [
    "route_idx", "replay_frame", "play_frame", "flash", "marker", "events", "script_t_ms", "dev_frame",
    "dev_time_global_s", "dev_time_ms", "game_h", "game_m", "game_s", "level", "sector", "weather", "env",
    "pip", "pip_cvar", "zoomed", "pip_fov", "zoom_factor", "state",
    "actor_x", "actor_y", "actor_z", "actor_dir_x", "actor_dir_y", "actor_dir_z",
    "cam_x", "cam_y", "cam_z", "cam_jump",
    "ray_fwd", "ray_right", "ray_back", "ray_left", "ray_up", "ray_down",
]
COLUMNS = BASE_COLUMNS + [f"view{i}" for i in range(16)] + [f"proj{i}" for i in range(16)]
INT_COLS = ["route_idx", "replay_frame", "play_frame", "dev_frame", "dev_time_ms", "game_h", "game_m", "game_s",
            "sector", "pip_cvar", "state"]
BOOL_COLS = ["flash", "pip", "zoomed"]
FLOAT_COLS = ["script_t_ms", "dev_time_global_s", "pip_fov", "zoom_factor", "actor_x", "actor_y", "actor_z",
              "actor_dir_x", "actor_dir_y", "actor_dir_z", "cam_x", "cam_y", "cam_z", "cam_jump"] + \
             [f"view{i}" for i in range(16)] + [f"proj{i}" for i in range(16)]
RAY_COLS = ["ray_fwd", "ray_right", "ray_back", "ray_left", "ray_up", "ray_down"]  # empty = no hit within cap
STR_COLS = ["marker", "events", "level", "weather", "env"]
INVALID_SECTORS = {-1, 4294967295}  # -1: renderer has none (fd293314a); 4294967295: pre-fd293314a actor sector
KNOWN_EVENTS = {"pip_on", "pip_off", "zoom_on", "zoom_off", "sector", "weather", "cut"}

PROFILE_KEYS = {
    "level": str,
    "fixed_dt_s": float,              # script fixed step; script_t_ms must equal play_frame*dt*1000
    "dev_time_step_ms": int,          # exact dev_time_ms step per row (simulated clock); -1 = do not check
    "expected_weather": str,          # exact weather identity on every row; "" = do not check
    "script_t_tol_ms": float,
    "min_rows": int, "max_rows": int,
    "expected_play_frames": int,      # exact count of non-flash rows (truncation check); -1 = do not check
    "max_leading_flash_rows": int,
    "max_cam_jump_m": float,          # a per-frame camera step above this is a cut unless allowed
    "cam_jump_tol_m": float,          # recorded cam_jump vs recomputed
    "allowed_cut_play_frames": list,  # play_frame indices where a cut is expected; [] = none
    "max_dev_frame_gap": int,         # dev_frame increment per row must be in [1, this]
    "max_dev_time_step_s": float,     # dev_time_global_s step per row must be in [0, this]
    "dev_time_ms_tol_ms": float,      # dev_time_ms vs dev_time_global_s*1000
    "weather_may_change": bool,
    "view_orthonormal_tol": float,    # |R R^T - I| and |det R - 1| limit
    "view_position_tol_m": float,     # -t R^T vs cam_x..z; < 0 disables (unverified engine assumption)
    "proj_min_abs_diag": float,       # |proj0| and |proj5| must exceed this
    "dir_norm_tol": float,            # |actor_dir| - 1
    "required_markers": list,
    "markers_ordered": bool,
    "phase_order": list,              # subset of stationary/turn/walk/pip/portal, in required order; [] = unordered
    "stationary": dict, "turn": dict, "walk": dict, "pip": dict,
}
STATIONARY_KEYS = {"min_frames": int, "max_cam_drift_m": float, "max_actor_drift_m": float, "max_view_abs_delta": float}
TURN_KEYS = {"min_yaw_deg": float, "min_frames": int, "max_cam_drift_m": float,
             "min_step_deg": float,        # per-row yaw change at or above this counts as turning
             "max_gap_frames": int}        # non-turning steps tolerated inside one turn
WALK_KEYS = {"min_path_m": float, "min_frames": int, "min_step_m": float, "max_step_m": float}
PIP_KEYS = {"min_entries": int, "min_exits": int, "min_on_frames": int, "min_off_frames_before_entry": int,
            "min_off_frames_after_exit": int}
# Optional profile key. Absent = "required": the frozen full profile (profiles/cordon.json) is unchanged.
# "forbidden": the PiP pass must never be active (r_3dss_pip 0); the ADS input is verified through the weapon
# zoom factor instead (profile.ads). Any other value is a configuration error.
PIP_POLICIES = ("required", "forbidden")
# Required when pip_policy is "forbidden" or "ads" is in phase_order. zoom_factor is the weapon aim progress 0..1
# (CWeapon::GetZRotatingFactor, written to the route CSV independent of r_3dss_pip).
ADS_KEYS = {"min_zoom_factor": float, "min_frames": int, "min_off_frames_before": int, "min_off_frames_after": int,
            "require_zoomed_flag": bool}
PHASES = ("stationary", "turn", "walk", "pip", "portal", "ads")

PORTAL_KEYS = {
    "id": object, "level": str, "axis": str, "plane": float, "direction": int,
    "u_axis": str, "u_range": list, "v_axis": str, "v_range": list,
    "chest_offset_y": float, "from_sector": int, "to_sector": int,
    "min_frames_outside": int, "min_frames_inside": int,
    "sector_lag_frames": int, "sector_early_frames": int, "max_crossing_gap_frames": int,
    "allow_reverse_crossing": bool,
}

TOL_KEYS = [  # every key is mandatory and user-supplied; values are absolute, >= 0
    "row_count", "marker_frame", "window_frame", "sector_lag_frames",
    "cam_pos_m", "actor_pos_m", "actor_dir", "view_abs", "proj_abs", "cam_jump_m",
    "drift_slope_m_per_frame", "script_t_ms", "dev_time_global_s", "dev_time_step_s", "game_time_s",
    "ray_m", "pip_fov", "zoom_factor",
]


class ConfigError(Exception):
    pass


# ---------------------------------------------------------------- configuration

def _load_json(path):
    try:
        with open(path, "rb") as fh:
            data = json.loads(fh.read().decode("utf-8"), parse_constant=_reject_constant)
    except (OSError, ValueError) as exc:
        raise ConfigError(f"{path}: {exc}") from exc
    if not isinstance(data, dict):
        raise ConfigError(f"{path}: top level must be an object")
    return data


def _reject_constant(name):
    raise ValueError(f"non-finite JSON constant {name}")


def _check_keys(data, spec, where):
    for key, typ in spec.items():
        if key not in data:
            raise ConfigError(f"{where}: missing key '{key}'")
        v = data[key]
        if typ is float:
            ok = isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v)
        elif typ is int:
            ok = isinstance(v, int) and not isinstance(v, bool)
        elif typ is object:
            ok = True
        else:
            ok = isinstance(v, typ)
        if not ok:
            raise ConfigError(f"{where}: key '{key}' must be {typ.__name__}, got {v!r}")


def load_profile(path):
    p = _load_json(path)
    _check_keys(p, PROFILE_KEYS, f"profile {path}")
    _check_keys(p["stationary"], STATIONARY_KEYS, "profile.stationary")
    _check_keys(p["turn"], TURN_KEYS, "profile.turn")
    _check_keys(p["walk"], WALK_KEYS, "profile.walk")
    _check_keys(p["pip"], PIP_KEYS, "profile.pip")
    if p["dev_time_step_ms"] < -1 or p["dev_time_step_ms"] == 0:
        raise ConfigError("profile.dev_time_step_ms: a positive step in ms, or -1 to disable")
    if p["turn"]["min_step_deg"] <= 0 or p["turn"]["max_gap_frames"] < 0:
        raise ConfigError("profile.turn: min_step_deg must be > 0 and max_gap_frames >= 0")
    if not p["required_markers"] or not all(isinstance(m, str) and m for m in p["required_markers"]):
        raise ConfigError("profile.required_markers: a non-empty list of marker names is required")
    for ph in p["phase_order"]:
        if ph not in PHASES:
            raise ConfigError(f"profile.phase_order: unknown phase '{ph}'")
    policy = p.get("pip_policy", "required")
    if policy not in PIP_POLICIES:
        raise ConfigError(f"profile.pip_policy: must be one of {PIP_POLICIES}, got {policy!r}")
    if policy == "forbidden":
        if "pip" in p["phase_order"]:
            raise ConfigError("profile: pip_policy 'forbidden' cannot have 'pip' in phase_order")
        if p["pip"]["min_entries"] != 0 or p["pip"]["min_exits"] != 0:
            raise ConfigError("profile: pip_policy 'forbidden' needs pip.min_entries and pip.min_exits 0")
    if policy == "forbidden" or "ads" in p["phase_order"]:
        if "ads" not in p:
            raise ConfigError("profile: missing key 'ads' (needed for pip_policy 'forbidden' or an 'ads' phase)")
        _check_keys(p["ads"], ADS_KEYS, "profile.ads")
        a = p["ads"]
        if not 0.0 < a["min_zoom_factor"] <= 1.0 or a["min_frames"] < 1 or a["min_off_frames_before"] < 1                 or a["min_off_frames_after"] < 1:
            raise ConfigError("profile.ads: min_zoom_factor in (0, 1], other counts >= 1")
    if "min_cam_path_m" in p["walk"]:
        v = p["walk"]["min_cam_path_m"]
        if not (isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) and v > 0):
            raise ConfigError("profile.walk.min_cam_path_m: a finite number > 0")
    return p


def load_portal(path):
    p = _load_json(path)
    _check_keys(p, PORTAL_KEYS, f"portal {path}")
    if p["axis"] not in "xyz" or len(p["axis"]) != 1 or p["direction"] not in (-1, 1):
        raise ConfigError("portal: axis must be x|y|z and direction +1|-1")
    for k in ("u_axis", "v_axis"):
        if p[k] not in ("x", "y", "z") or p[k] == p["axis"]:
            raise ConfigError(f"portal.{k}: must be an axis different from portal.axis")
    if p["u_axis"] == p["v_axis"]:
        raise ConfigError("portal: u_axis and v_axis must differ")
    for k in ("u_range", "v_range"):
        r = p[k]
        if len(r) != 2 or not all(isinstance(x, (int, float)) and math.isfinite(x) for x in r) or r[0] >= r[1]:
            raise ConfigError(f"portal.{k}: need [min, max] with min < max")
    return p


def load_tolerances(path):
    t = _load_json(path)
    for key in TOL_KEYS:
        if key not in t:
            raise ConfigError(f"tolerances {path}: missing key '{key}' (all tolerances must be user-supplied)")
        v = t[key]
        if not isinstance(v, (int, float)) or isinstance(v, bool) or not math.isfinite(v) or v < 0:
            raise ConfigError(f"tolerances {path}: '{key}' must be a finite number >= 0, got {v!r}")
    return {k: t[k] for k in TOL_KEYS}


# ---------------------------------------------------------------- findings

@dataclass
class Report:
    name: str
    errors: list = field(default_factory=list)
    warnings: list = field(default_factory=list)
    info: dict = field(default_factory=dict)

    def err(self, code, msg, row=None):
        self.errors.append({"code": code, "row": row, "message": msg})

    @property
    def ok(self):
        return not self.errors

    def as_dict(self):
        return {"name": self.name, "ok": self.ok, "errors": self.errors, "warnings": self.warnings, **self.info}


# ---------------------------------------------------------------- parsing

def parse_route_csv(path, rep: Report):
    """Return a list of row dicts, or None if the file is unusable. Never raises on bad data."""
    try:
        raw = Path(path).read_bytes()
    except OSError as exc:
        rep.err("io", str(exc))
        return None
    if not raw:
        rep.err("empty", "file is empty")
        return None
    if raw.startswith(b"\xef\xbb\xbf"):
        rep.err("malformed", "unexpected UTF-8 BOM")
        return None
    if b"\x00" in raw:
        rep.err("malformed", "NUL byte in file")
        return None
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        rep.err("malformed", f"not valid UTF-8: {exc}")
        return None
    if not text.endswith("\n"):
        rep.err("truncated", "file does not end with a newline: last row cut off")
    reader = csv.reader(io.StringIO(text, newline=""))
    try:
        records = list(reader)
    except csv.Error as exc:
        rep.err("malformed", f"CSV syntax error: {exc}")
        return None
    if not records or records[0] != COLUMNS:
        got = records[0] if records else []
        extra = [c for c in got if c not in COLUMNS][:4]
        missing = [c for c in COLUMNS if c not in got][:4]
        rep.err("header", f"header differs from the writer schema (missing {missing}, unexpected {extra}, "
                          f"{len(got)} vs {len(COLUMNS)} columns)")
        return None
    rows = []
    bad = 0
    for lineno, rec in enumerate(records[1:], start=2):
        if len(rec) != len(COLUMNS):
            rep.err("malformed", f"line {lineno}: {len(rec)} fields, expected {len(COLUMNS)}", lineno)
            bad += 1
            continue
        row, ok = {"_line": lineno}, True
        for col, val in zip(COLUMNS, rec):
            try:
                if col in INT_COLS:
                    row[col] = int(val)
                elif col in BOOL_COLS:
                    if val not in ("0", "1"):
                        raise ValueError(f"expected 0|1, got {val!r}")
                    row[col] = int(val)
                elif col in RAY_COLS:
                    if val == "":
                        row[col] = None
                    else:
                        row[col] = float(val)
                        if not math.isfinite(row[col]) or row[col] < 0:
                            raise ValueError(f"non-finite or negative ray {val!r}")
                elif col in FLOAT_COLS:
                    row[col] = float(val)
                    if not math.isfinite(row[col]):
                        raise ValueError(f"non-finite value {val!r}")
                else:
                    row[col] = val
            except ValueError as exc:
                code = "nonfinite" if "non-finite" in str(exc) else "malformed"
                rep.err(code, f"line {lineno} column {col}: {exc}", lineno)
                ok = False
                break
        if ok:
            rows.append(row)
        else:
            bad += 1
        if bad > 50:
            rep.err("malformed", "too many bad rows, stopping")
            break
    if bad:
        return None  # numeric checks below would be meaningless on partial data
    if not rows:
        rep.err("empty", "header only, no data rows")
        return None
    return rows


# ---------------------------------------------------------------- per-run validation

def _vec(r, a, b, c):
    return (r[a], r[b], r[c])


def _dist(a, b):
    return math.dist(a, b)


def cam(r):
    return _vec(r, "cam_x", "cam_y", "cam_z")


def actor(r):
    return _vec(r, "actor_x", "actor_y", "actor_z")


def view(r):
    return [r[f"view{i}"] for i in range(16)]


def view_forward_yaw(r):
    # Row-vector convention (D3D / Fmatrix): view columns are the camera axes in world space; the look
    # axis is column 2 = (_13, _23, _33) = view2, view6, view10. Yaw is measured in the xz plane.
    fx, fz = r["view2"], r["view10"]
    return math.atan2(fx, fz) if (fx or fz) else None


def check_structure(rows, prof, rep: Report):
    n = len(rows)
    if n < prof["min_rows"] or n > prof["max_rows"]:
        rep.err("rowcount", f"{n} rows outside [{prof['min_rows']}, {prof['max_rows']}]")
    prev = None
    leading = True
    flash_rows = 0
    play_rows = 0
    bad_sectors = []
    pip_rows = []
    for i, r in enumerate(rows):
        ln = r["_line"]
        if r["route_idx"] != i or r["replay_frame"] != i:
            rep.err("discontinuity", f"route_idx/replay_frame {r['route_idx']}/{r['replay_frame']} != row index {i}", ln)
        if r["level"] != prof["level"]:
            rep.err("level", f"level '{r['level']}' != expected '{prof['level']}'", ln)
        if prof["expected_weather"] and r["weather"] != prof["expected_weather"]:
            rep.err("weather", f"weather '{r['weather']}' != expected '{prof['expected_weather']}'", ln)
        if not r["flash"] and r["sector"] in INVALID_SECTORS:
            bad_sectors.append(ln)
        if prof.get("pip_policy", "required") == "forbidden" and (r["pip"] or r["pip_cvar"] != 0 or r["pip_fov"] != 0.0):
            pip_rows.append(ln)
        if (r["marker"] == "flash") != bool(r["flash"]):
            rep.err("inconsistent", "flash flag and marker 'flash' disagree", ln)
        if r["flash"]:
            flash_rows += 1
            if not leading:
                rep.err("inconsistent", "flash row after the replay started", ln)
            if r["play_frame"] != -1 or r["script_t_ms"] != -1:
                rep.err("inconsistent", "flash row must have play_frame=-1 and script_t_ms=-1", ln)
        else:
            leading = False
            if r["play_frame"] != play_rows:
                rep.err("discontinuity", f"play_frame {r['play_frame']} expected {play_rows}", ln)
            exp_t = r["play_frame"] * prof["fixed_dt_s"] * 1000.0
            if abs(r["script_t_ms"] - exp_t) > prof["script_t_tol_ms"]:
                rep.err("timing", f"script_t_ms {r['script_t_ms']} != play_frame*dt = {exp_t}", ln)
            play_rows += 1
        if abs(r["dev_time_ms"] - r["dev_time_global_s"] * 1000.0) > prof["dev_time_ms_tol_ms"]:
            rep.err("timing", "dev_time_ms and dev_time_global_s disagree", ln)
        if not (0 <= r["game_h"] < 24 and 0 <= r["game_m"] < 60 and 0 <= r["game_s"] < 60):
            rep.err("inconsistent", f"game time {r['game_h']}:{r['game_m']}:{r['game_s']} out of range", ln)
        if prev is not None:
            dfr = r["dev_frame"] - prev["dev_frame"]
            if not 1 <= dfr <= prof["max_dev_frame_gap"]:
                rep.err("discontinuity", f"dev_frame step {dfr} outside [1, {prof['max_dev_frame_gap']}]", ln)
            dms = r["dev_time_ms"] - prev["dev_time_ms"]
            if prof["dev_time_step_ms"] > 0 and dms != prof["dev_time_step_ms"]:
                rep.err("timing", f"dev_time_ms step {dms} != exact {prof['dev_time_step_ms']}", ln)
            dt = r["dev_time_global_s"] - prev["dev_time_global_s"]
            if abs(dt * 1000.0 - dms) > prof["dev_time_ms_tol_ms"]:
                rep.err("timing", f"dev_time_global_s step {dt * 1000.0:.6g} ms disagrees with raw dev_time_ms step {dms}", ln)
            if not 0 <= dt <= prof["max_dev_time_step_s"]:
                rep.err("discontinuity", f"dev_time_global_s step {dt:.6g} outside [0, {prof['max_dev_time_step_s']}]", ln)
            if r["weather"] != prev["weather"] and not prof["weather_may_change"]:
                rep.err("weather", f"weather changed '{prev['weather']}' -> '{r['weather']}'", ln)
            back = _game_seconds(prev) - _game_seconds(r)
            if 0 < back <= 43200:  # a larger drop is a midnight wrap
                rep.err("timing", "game time went backwards", ln)
        prev = r
    if bad_sectors:
        rep.err("sector", f"{len(bad_sectors)} non-flash rows carry an invalid sector (-1 or 4294967295: no renderer "
                          f"camera sector was captured); first at line {bad_sectors[0]}", bad_sectors[0])
    if pip_rows:
        rep.err("pip_active", f"{len(pip_rows)} rows show PiP (pip, pip_cvar or pip_fov nonzero) but the profile "
                              f"forbids it (r_3dss_pip 0 expected); first at line {pip_rows[0]}", pip_rows[0])
    if flash_rows > prof["max_leading_flash_rows"]:
        rep.err("flash", f"{flash_rows} flash rows > {prof['max_leading_flash_rows']}")
    exp = prof["expected_play_frames"]
    if exp >= 0 and play_rows != exp:
        rep.err("truncated" if play_rows < exp else "overlong", f"{play_rows} non-flash rows, expected {exp}")
    rep.info["rows"] = n
    rep.info["flash_rows"] = flash_rows
    rep.info["play_rows"] = play_rows


def _game_seconds(r):
    return r["game_h"] * 3600 + r["game_m"] * 60 + r["game_s"]


def check_matrices_and_events(rows, prof, rep: Report):
    allowed_cuts = set(prof["allowed_cut_play_frames"])
    tol = prof["view_orthonormal_tol"]
    for i, r in enumerate(rows):
        ln = r["_line"]
        v = view(r)
        R = [[v[0], v[1], v[2]], [v[4], v[5], v[6]], [v[8], v[9], v[10]]]
        for a in range(3):
            for b in range(3):
                dot = sum(R[a][k] * R[b][k] for k in range(3))
                if abs(dot - (1.0 if a == b else 0.0)) > tol:
                    rep.err("matrix", "view rotation not orthonormal", ln)
                    break
            else:
                continue
            break
        det = (R[0][0] * (R[1][1] * R[2][2] - R[1][2] * R[2][1]) - R[0][1] * (R[1][0] * R[2][2] - R[1][2] * R[2][0])
               + R[0][2] * (R[1][0] * R[2][1] - R[1][1] * R[2][0]))
        if abs(det - 1.0) > tol:
            rep.err("matrix", f"view rotation determinant {det:.6g} (mirrored or degenerate)", ln)
        if prof["view_position_tol_m"] >= 0:
            t = (v[12], v[13], v[14])
            # eye = -t * R^T for an orthonormal rotation in the row-vector convention
            eye = tuple(-sum(t[k] * R[j][k] for k in range(3)) for j in range(3))
            if _dist(eye, cam(r)) > prof["view_position_tol_m"]:
                rep.err("matrix", f"cam_x/y/z differs from the eye position encoded in view by {_dist(eye, cam(r)):.4g} m", ln)
        if abs(r["proj0"]) <= prof["proj_min_abs_diag"] or abs(r["proj5"]) <= prof["proj_min_abs_diag"]:
            rep.err("matrix", "projection diagonal degenerate", ln)
        dn = math.hypot(*_vec(r, "actor_dir_x", "actor_dir_y", "actor_dir_z"))
        if abs(dn - 1.0) > prof["dir_norm_tol"]:
            rep.err("inconsistent", f"actor_dir norm {dn:.6g}", ln)
        # events
        recorded = [e for e in r["events"].split("+") if e]
        for e in recorded:
            if e not in KNOWN_EVENTS:
                rep.err("events", f"unknown event '{e}'", ln)
        if i == 0:
            if recorded or r["cam_jump"] != 0.0:
                rep.err("events", "first row must have no events and cam_jump 0", ln)
            continue
        p = rows[i - 1]
        jump = _dist(cam(r), cam(p))
        if abs(jump - r["cam_jump"]) > prof["cam_jump_tol_m"]:
            rep.err("events", f"cam_jump {r['cam_jump']:.6g} != recomputed {jump:.6g}", ln)
        exp = set()
        if r["pip"] != p["pip"]:
            exp.add("pip_on" if r["pip"] else "pip_off")
        if r["zoomed"] != p["zoomed"]:
            exp.add("zoom_on" if r["zoomed"] else "zoom_off")
        if r["sector"] != p["sector"]:
            exp.add("sector")
        if r["weather"] != p["weather"]:
            exp.add("weather")
        if "cut" in recorded or jump > prof["max_cam_jump_m"]:
            if r["play_frame"] not in allowed_cuts or r["flash"]:
                rep.err("cut", f"unexpected camera cut ({jump:.4g} m) at play_frame {r['play_frame']}", ln)
        got = set(recorded) - {"cut"}
        if got != exp:
            rep.err("events", f"events {sorted(got)} do not match columns (expected {sorted(exp)})", ln)


def check_markers(rows, prof, rep: Report):
    seen = [(r["marker"], i) for i, r in enumerate(rows) if r["marker"] and r["marker"] != "flash"]
    names = [m for m, _ in seen]
    rep.info["markers"] = [{"name": m, "replay_frame": i} for m, i in seen]
    req = prof["required_markers"]
    for m in req:
        if m not in names:
            rep.err("marker", f"required marker '{m}' not found")
    if prof["markers_ordered"]:
        pos = -1
        for m in req:
            if m in names:
                idx = next((k for k, n in enumerate(names) if n == m and k > pos), None)
                if idx is None:
                    rep.err("marker", f"required marker '{m}' out of order")
                else:
                    pos = idx


def _runs(rows, accept):
    """Windows of consecutive rows (inclusive start,end) grown greedily while accept(first, cur) holds."""
    out = []
    i = 0
    n = len(rows)
    while i < n:
        j = i
        while j + 1 < n and accept(rows[i], rows[j + 1]):
            j += 1
        out.append((i, j))
        i = j + 1
    return out


def find_stationary(rows, prof):
    s = prof["stationary"]

    def acc(a, b):
        return (not a["flash"] and not b["flash"] and _dist(cam(a), cam(b)) <= s["max_cam_drift_m"]
                and _dist(actor(a), actor(b)) <= s["max_actor_drift_m"]
                and max(abs(x - y) for x, y in zip(view(a), view(b))) <= s["max_view_abs_delta"])
    return [(a, b) for a, b in _runs(rows, acc) if b - a + 1 >= s["min_frames"] and not rows[a]["flash"]]


def find_turn(rows, prof):
    """Windows [start, end] (row indices) where the view yaw actually changes.

    A step (row i-1 -> i) is turning when |yaw change| >= turn.min_step_deg. A turn is a maximal run of turning
    steps with at most turn.max_gap_frames quiet steps in a row; it starts at the last row before the first turning
    step and ends at the last turning step, so a still view before the turn is never part of it. A flash row, an
    undefined yaw or a reversal of the turning direction ends a turn. Kept when the net yaw change >= min_yaw_deg, it spans >= min_frames rows and the
    camera stays within max_cam_drift_m of the start row (turning in place).
    """
    t = prof["turn"]
    n = len(rows)
    yaw = [None if r["flash"] else view_forward_yaw(r) for r in rows]
    step = [None] * n  # step[i]: signed yaw change in degrees from row i-1 to i, None = undefined
    for i in range(1, n):
        if yaw[i] is not None and yaw[i - 1] is not None:
            step[i] = math.degrees((yaw[i] - yaw[i - 1] + math.pi) % (2 * math.pi) - math.pi)
    wins = []
    i = 1
    while i < n:
        if step[i] is None or abs(step[i]) < t["min_step_deg"]:
            i += 1
            continue
        last = i
        j = i + 1
        while j < n and step[j] is not None and j - last <= t["max_gap_frames"] + 1:
            if abs(step[j]) >= t["min_step_deg"]:
                if step[j] * step[last] < 0:
                    break  # direction reversal: the next turn starts here
                last = j
            j += 1
        start = i - 1
        net = abs(sum(step[k] for k in range(i, last + 1)))
        in_place = all(_dist(cam(rows[start]), cam(rows[k])) <= t["max_cam_drift_m"] for k in range(start, last + 1))
        if net >= t["min_yaw_deg"] and last - start + 1 >= t["min_frames"] and in_place:
            wins.append((start, last))
        i = last + 1
    return wins


def find_walk(rows, prof):
    w = prof["walk"]

    def step_ok(a, b):
        d = math.hypot(b["actor_x"] - a["actor_x"], b["actor_z"] - a["actor_z"])
        return not a["flash"] and not b["flash"] and w["min_step_m"] <= d <= w["max_step_m"]
    wins = []
    i = 0
    n = len(rows)
    while i < n - 1:
        j = i
        while j + 1 < n and step_ok(rows[j], rows[j + 1]):
            j += 1
        if j > i:
            path = sum(math.hypot(rows[k + 1]["actor_x"] - rows[k]["actor_x"], rows[k + 1]["actor_z"] - rows[k]["actor_z"])
                       for k in range(i, j))
            if path >= w["min_path_m"] and j - i + 1 >= w["min_frames"]:
                wins.append((i, j))
        i = max(j, i + 1)
    return wins


def find_pip(rows, prof):
    p = prof["pip"]
    entries, exits = [], []
    # contiguous pip states
    segs = _runs(rows, lambda a, b: a["pip"] == b["pip"])
    for k, (a, b) in enumerate(segs):
        if rows[a]["pip"]:
            entered = k > 0
            exited = k + 1 < len(segs)
            off_before = (segs[k - 1][1] - segs[k - 1][0] + 1) if entered else 0
            off_after = (segs[k + 1][1] - segs[k + 1][0] + 1) if exited else 0
            on_len = b - a + 1
            if entered and off_before >= p["min_off_frames_before_entry"] and on_len >= p["min_on_frames"]:
                entries.append(a)
            if exited and off_after >= p["min_off_frames_after_exit"] and on_len >= p["min_on_frames"]:
                exits.append(b + 1)
    return entries, exits


def find_ads(rows, prof):
    """ADS windows from the weapon aim progress (zoom_factor, 0..1), which the writer records with r_3dss_pip 0 too.

    A window is a run of non-flash rows with zoom_factor >= ads.min_zoom_factor that has at least
    ads.min_off_frames_before rows below the threshold before it and ads.min_off_frames_after after it, so a route
    that starts or ends aimed is not an ADS entry and exit. With ads.require_zoomed_flag the `zoomed` column
    (a 3D scope is attached and enabled) must be set on at least min_frames rows of the window.
    """
    a = prof["ads"]
    out = []
    segs = _runs(rows, lambda x, y: (x["zoom_factor"] >= a["min_zoom_factor"]) == (y["zoom_factor"] >= a["min_zoom_factor"]))
    for k, (i, j) in enumerate(segs):
        if rows[i]["zoom_factor"] < a["min_zoom_factor"] or rows[i]["flash"]:
            continue
        if k == 0 or k + 1 >= len(segs):
            continue
        before = segs[k - 1][1] - segs[k - 1][0] + 1
        after = segs[k + 1][1] - segs[k + 1][0] + 1
        if before < a["min_off_frames_before"] or after < a["min_off_frames_after"] or j - i + 1 < a["min_frames"]:
            continue
        if a["require_zoomed_flag"] and sum(1 for r in rows[i:j + 1] if r["zoomed"]) < a["min_frames"]:
            continue
        out.append((i, j))
    return out


def find_portal_crossings(rows, portal):
    """Yield dicts for every crossing of the portal plane by actor chest or camera, row-pair by row-pair."""
    ax = {"x": 0, "y": 1, "z": 2}
    k, u, v = ax[portal["axis"]], ax[portal["u_axis"]], ax[portal["v_axis"]]
    plane = portal["plane"]
    out = []

    def pts(r):
        a = actor(r)
        chest = (a[0], a[1] + portal["chest_offset_y"], a[2])
        return {"actor_chest": chest, "camera": cam(r)}

    for i in range(1, len(rows)):
        pa, pb = pts(rows[i - 1]), pts(rows[i])
        for who in ("actor_chest", "camera"):
            a, b = pa[who], pb[who]
            sa, sb = a[k] - plane, b[k] - plane
            if sa < 0 <= sb or sa >= 0 > sb:  # sign change, touching from the "inside" counts as inside
                direction = 1 if sb > sa else -1
                t = sa / (sa - sb)
                uu = a[u] + t * (b[u] - a[u])
                vv = a[v] + t * (b[v] - a[v])
                inside = (portal["u_range"][0] <= uu <= portal["u_range"][1]
                          and portal["v_range"][0] <= vv <= portal["v_range"][1])
                out.append({"who": who, "row": i, "direction": direction, "u": uu, "v": vv, "in_rect": inside})
    return out


def check_portal(rows, portal, prof, rep: Report):
    """Geometry from the actor chest and the camera; the sector transition is measured against the camera crossing.

    The CSV sector column is the renderer main-camera sector, so it follows the camera, not the actor.
    """
    if portal["level"] != prof["level"]:
        rep.err("config", f"portal level '{portal['level']}' != profile level '{prof['level']}'")
        return None
    cross = find_portal_crossings(rows, portal)
    d = portal["direction"]
    good = {w: [c for c in cross if c["who"] == w and c["direction"] == d and c["in_rect"]]
            for w in ("actor_chest", "camera")}
    for c in cross:
        if not c["in_rect"]:
            rep.err("portal", f"{c['who']} crossed the portal plane outside the rectangle at "
                              f"({portal['u_axis']}={c['u']:.4g}, {portal['v_axis']}={c['v']:.4g})", rows[c["row"]]["_line"])
        elif c["direction"] != d and not portal["allow_reverse_crossing"]:
            rep.err("portal", f"{c['who']} crossed the portal in the wrong direction", rows[c["row"]]["_line"])
    for w, lst in good.items():
        if len(lst) != 1:
            rep.err("portal", f"{w}: {len(lst)} valid outside-to-inside crossings, expected exactly 1")
    info = {"crossings": cross}
    if len(good["actor_chest"]) == 1 and len(good["camera"]) == 1:
        ia, ic = good["actor_chest"][0]["row"], good["camera"][0]["row"]
        info["actor_crossing_row"], info["camera_crossing_row"] = ia, ic
        if abs(ia - ic) > portal["max_crossing_gap_frames"]:
            rep.err("portal", f"actor chest and camera crossed {abs(ia - ic)} frames apart "
                              f"(limit {portal['max_crossing_gap_frames']})")
        # outside before / inside after, measured on actor chest
        k = {"x": 0, "y": 1, "z": 2}[portal["axis"]]

        def side(r):
            return (actor(r)[k] + (portal["chest_offset_y"] if k == 1 else 0) - portal["plane"]) * d
        before = 0
        for r in reversed(rows[:ia]):
            if side(r) < 0:
                before += 1
            else:
                break
        after = 0
        for r in rows[ia:]:
            if side(r) >= 0:
                after += 1
            else:
                break
        if before < portal["min_frames_outside"]:
            rep.err("portal", f"only {before} frames outside before crossing (need {portal['min_frames_outside']})")
        if after < portal["min_frames_inside"]:
            rep.err("portal", f"only {after} frames inside after crossing (need {portal['min_frames_inside']})")
        # Renderer camera sector against the camera crossing row ic: from_sector just before it, to_sector not
        # earlier than sector_early_frames before it and reached within sector_lag_frames after it.
        early, lagmax = portal["sector_early_frames"], portal["sector_lag_frames"]
        ref = max(0, ic - early - 1)
        if rows[ref]["sector"] != portal["from_sector"]:
            rep.err("portal", f"camera sector at row {ref} (just before the camera crossing at row {ic}) is "
                              f"{rows[ref]['sector']}, expected {portal['from_sector']}")
        for idx in range(0, max(0, ic - early)):
            if rows[idx]["sector"] == portal["to_sector"]:
                rep.err("portal", f"camera sector already {portal['to_sector']} at row {idx}, "
                                  f"more than {early} frames before the camera crossing at row {ic}", rows[idx]["_line"])
                break
        lag_row = min(len(rows) - 1, ic + lagmax)
        if rows[lag_row]["sector"] != portal["to_sector"]:
            rep.err("portal", f"camera sector {rows[lag_row]['sector']} at {lagmax} frames after the camera "
                              f"crossing (row {ic}), expected {portal['to_sector']}")
        lag = next((j - ic for j in range(len(rows)) if rows[j]["sector"] == portal["to_sector"]), None)
        info["sector_lag_frames"] = lag
        info["actor_crossing_replay_frame"] = rows[ia]["replay_frame"]
        info["camera_crossing_replay_frame"] = rows[ic]["replay_frame"]
    return info


def check_phases(rows, prof, portal, rep: Report):
    st, tu, wa = find_stationary(rows, prof), find_turn(rows, prof), find_walk(rows, prof)
    pe, px = find_pip(rows, prof)
    p = prof["pip"]
    wins = {"stationary": st, "turn": tu, "walk": wa}
    use_ads = prof.get("pip_policy", "required") == "forbidden" or "ads" in prof["phase_order"]
    if use_ads:
        ads = find_ads(rows, prof)
        wins["ads"] = ads
        if not ads:
            rep.err("phase", f"no actual ADS entry and exit: zoom_factor >= {prof['ads']['min_zoom_factor']} for "
                             f">= {prof['ads']['min_frames']} frames"
                             + (" with the zoomed flag" if prof["ads"]["require_zoomed_flag"] else ""))
    if not st:
        rep.err("phase", f"no actual stationary view of >= {prof['stationary']['min_frames']} frames")
    if not tu:
        rep.err("phase", f"no actual turn of >= {prof['turn']['min_yaw_deg']} deg in place")
    if not wa:
        rep.err("phase", f"no actual walk of >= {prof['walk']['min_path_m']} m")
    if len(pe) < p["min_entries"]:
        rep.err("phase", f"{len(pe)} PiP entries, need {p['min_entries']}")
    if len(px) < p["min_exits"]:
        rep.err("phase", f"{len(px)} PiP exits, need {p['min_exits']}")
    order_all = prof["phase_order"]
    wcp = prof["walk"].get("min_cam_path_m")
    if wcp is not None and wa:
        cam_paths = [sum(math.hypot(rows[k + 1]["cam_x"] - rows[k]["cam_x"], rows[k + 1]["cam_z"] - rows[k]["cam_z"])
                         for k in range(a, b)) for a, b in wa]
        rep.info["walk_cam_path_m"] = cam_paths
        if max(cam_paths) < wcp:
            rep.err("phase", f"camera moved {max(cam_paths):.4g} m horizontally in the best walk window, "
                             f"need >= {wcp} m (the actor moved but the view did not follow)")
    if "walk" in order_all and "turn" in order_all and order_all.index("walk") < order_all.index("turn") and wa and tu:
        # the turn must be a separate turn after the first walk, not the walk's own steering
        after = [w for w in tu if w[0] >= wa[0][1]]
        if not after:
            rep.err("phase", f"no turn of >= {prof['turn']['min_yaw_deg']} deg starting after the first walk "
                             f"ends (row {wa[0][1]})")
        wins["turn"] = after
    first = {k: v[0][0] for k, v in wins.items() if v}
    if pe:
        first["pip"] = pe[0]
    pinfo = None
    if portal is not None:
        pinfo = check_portal(rows, portal, prof, rep)
        if pinfo and "actor_crossing_row" in pinfo:
            first["portal"] = pinfo["actor_crossing_row"]
    order = [ph for ph in prof["phase_order"] if ph in first]
    for a, b in zip(order, order[1:]):
        if first[a] > first[b]:
            rep.err("phase", f"phase '{a}' (row {first[a]}) must start before '{b}' (row {first[b]})")
    for ph in prof["phase_order"]:
        if ph not in first:
            rep.err("phase", f"ordered phase '{ph}' not present")
    rep.info["windows"] = {
        **{k: [{"start_replay_frame": rows[a]["replay_frame"], "end_replay_frame": rows[b]["replay_frame"]}
              for a, b in v] for k, v in wins.items()},
        "pip_entries": [rows[i]["replay_frame"] for i in pe],
        "pip_exits": [rows[i]["replay_frame"] for i in px],
        "portal": pinfo,
    }
    rep.info["frame_metrics"] = frame_metrics(rows)


def frame_metrics(rows):
    jumps = [r["cam_jump"] for r in rows[1:]]
    dts = [rows[i]["dev_time_global_s"] - rows[i - 1]["dev_time_global_s"] for i in range(1, len(rows))]
    return {
        "max_cam_jump_m": max(jumps) if jumps else 0.0,
        "mean_cam_step_m": sum(jumps) / len(jumps) if jumps else 0.0,
        "min_dev_dt_s": min(dts) if dts else 0.0, "max_dev_dt_s": max(dts) if dts else 0.0,
        "mean_dev_dt_s": sum(dts) / len(dts) if dts else 0.0,
        "sectors": sorted({r["sector"] for r in rows}),
    }


def validate_run(path, prof, portal=None):
    rep = Report(str(path))
    rows = parse_route_csv(path, rep)
    if rows is None:
        return rep, None
    check_structure(rows, prof, rep)
    check_markers(rows, prof, rep)
    check_matrices_and_events(rows, prof, rep)
    check_phases(rows, prof, portal, rep)
    return rep, rows


# ---------------------------------------------------------------- pair comparison

def _drift_stats(vals):
    n = len(vals)
    if not n:
        return {"max": 0.0, "mean": 0.0, "slope_per_frame": 0.0, "first_frame_over": None}
    mean_x = (n - 1) / 2
    mean_y = sum(vals) / n
    den = sum((i - mean_x) ** 2 for i in range(n))
    slope = sum((i - mean_x) * (v - mean_y) for i, v in enumerate(vals)) / den if den else 0.0
    return {"max": max(vals), "mean": mean_y, "slope_per_frame": slope}


def compare_runs(rows_a, rows_b, tol, rep: Report):
    """Pair rows strictly by index (== replay_frame, verified). No shifting, resampling or re-alignment."""
    na, nb = len(rows_a), len(rows_b)
    if abs(na - nb) > tol["row_count"]:
        rep.err("pair_rows", f"row counts differ: {na} vs {nb} (tolerance {tol['row_count']})")
    n = min(na, nb)
    metrics = {}

    def per_frame(name, fn, limit, skip=lambda a, b: False):
        vals = []
        worst = (0.0, None)
        for i in range(n):
            a, b = rows_a[i], rows_b[i]
            if skip(a, b):
                continue
            d = fn(a, b)
            vals.append(d)
            if d > worst[0]:
                worst = (d, a["replay_frame"])
        s = _drift_stats(vals)
        s["worst_at_replay_frame"] = worst[1]
        over = next((rows_a[i]["replay_frame"] for i in range(n) if not skip(rows_a[i], rows_b[i])
                     and fn(rows_a[i], rows_b[i]) > limit), None)
        s["first_frame_over"] = over
        metrics[name] = s
        if s["max"] > limit:
            rep.err("pair_" + name, f"max {name} difference {s['max']:.6g} exceeds tolerance {limit:.6g} "
                                    f"(first over at replay_frame {over}, worst at {worst[1]})")
        return s

    for i in range(n):
        if rows_a[i]["replay_frame"] != rows_b[i]["replay_frame"] or rows_a[i]["flash"] != rows_b[i]["flash"] \
                or rows_a[i]["play_frame"] != rows_b[i]["play_frame"]:
            rep.err("pair_alignment", f"row {i}: replay_frame/play_frame/flash differ; frames are not paired by shifting",
                    rows_a[i]["_line"])
            break
    if rep.errors and any(e["code"] == "pair_alignment" for e in rep.errors):
        return metrics
    for k in ("level", "weather", "env", "state"):
        diff = next((i for i in range(n) if rows_a[i][k] != rows_b[i][k]), None)
        if diff is not None:
            rep.err("pair_" + k, f"{k} differs at replay_frame {diff}: {rows_a[diff][k]!r} vs {rows_b[diff][k]!r}")
    for k in ("pip", "zoomed", "pip_cvar"):
        diff = next((i for i in range(n) if rows_a[i][k] != rows_b[i][k]), None)
        if diff is not None:
            rep.err("pair_" + k, f"{k} differs at replay_frame {diff}")
    # events: exact per frame
    diff = next((i for i in range(n) if sorted(rows_a[i]["events"].split("+")) != sorted(rows_b[i]["events"].split("+"))), None)
    if diff is not None:
        rep.err("pair_events", f"events differ at replay_frame {diff}: {rows_a[diff]['events']!r} vs {rows_b[diff]['events']!r}")
    # markers: exact name/frame match within an explicit frame tolerance
    ma = [(r["marker"], r["replay_frame"]) for r in rows_a if r["marker"] and r["marker"] != "flash"]
    mb = [(r["marker"], r["replay_frame"]) for r in rows_b if r["marker"] and r["marker"] != "flash"]
    if [m for m, _ in ma] != [m for m, _ in mb]:
        rep.err("pair_markers", f"marker sequences differ: {[m for m, _ in ma]} vs {[m for m, _ in mb]}")
    else:
        for (m, fa), (_, fb) in zip(ma, mb):
            if abs(fa - fb) > tol["marker_frame"]:
                rep.err("pair_markers", f"marker '{m}' at replay_frame {fa} vs {fb} exceeds {tol['marker_frame']}")
    # sector with explicit lag tolerance: b's sector at frame i must equal a's sector at some frame within +-lag
    lag = int(tol["sector_lag_frames"])
    for i in range(n):
        lo, hi = max(0, i - lag), min(na - 1, i + lag)
        if rows_b[i]["sector"] not in {rows_a[j]["sector"] for j in range(lo, hi + 1)}:
            rep.err("pair_sector", f"sector {rows_b[i]['sector']} at replay_frame {i} not within +-{lag} frames of A")
            break
    per_frame("cam_pos_m", lambda a, b: _dist(cam(a), cam(b)), tol["cam_pos_m"])
    per_frame("actor_pos_m", lambda a, b: _dist(actor(a), actor(b)), tol["actor_pos_m"])
    per_frame("actor_dir", lambda a, b: _dist(_vec(a, "actor_dir_x", "actor_dir_y", "actor_dir_z"),
                                              _vec(b, "actor_dir_x", "actor_dir_y", "actor_dir_z")), tol["actor_dir"])
    per_frame("view_abs", lambda a, b: max(abs(x - y) for x, y in zip(view(a), view(b))), tol["view_abs"])
    per_frame("proj_abs", lambda a, b: max(abs(a[f"proj{i}"] - b[f"proj{i}"]) for i in range(16)), tol["proj_abs"])
    per_frame("cam_jump_m", lambda a, b: abs(a["cam_jump"] - b["cam_jump"]), tol["cam_jump_m"])
    per_frame("script_t_ms", lambda a, b: abs(a["script_t_ms"] - b["script_t_ms"]), tol["script_t_ms"])
    # Device clock: the timer starts after a variable load time, so the absolute values of two runs differ by an
    # arbitrary offset. Report that offset (b - a) separately and judge only the relative clock error: each run's time
    # since its own first row. Rows are never shifted to hide the offset.
    if n:
        off_t = [rows_b[i]["dev_time_global_s"] - rows_a[i]["dev_time_global_s"] for i in range(n)]
        off_f = [rows_b[i]["dev_frame"] - rows_a[i]["dev_frame"] for i in range(n)]
        metrics["dev_clock_offset"] = {
            "dev_time_global_s_first": off_t[0], "dev_time_global_s_min": min(off_t), "dev_time_global_s_max": max(off_t),
            "dev_time_ms_first": rows_b[0]["dev_time_ms"] - rows_a[0]["dev_time_ms"],
            "dev_frame_first": off_f[0], "dev_frame_min": min(off_f), "dev_frame_max": max(off_f),
            "note": "absolute device clock/frame offset between the runs (b - a); reported, not judged"}
        t0a, t0b = rows_a[0]["dev_time_global_s"], rows_b[0]["dev_time_global_s"]
        per_frame("dev_time_global_s", lambda a, b: abs((b["dev_time_global_s"] - t0b) - (a["dev_time_global_s"] - t0a)),
                  tol["dev_time_global_s"])
    per_frame("game_time_s", lambda a, b: abs(_game_seconds(a) - _game_seconds(b)), tol["game_time_s"])
    per_frame("pip_fov", lambda a, b: abs(a["pip_fov"] - b["pip_fov"]), tol["pip_fov"])
    per_frame("zoom_factor", lambda a, b: abs(a["zoom_factor"] - b["zoom_factor"]), tol["zoom_factor"])
    # timing: per-row step difference (frame pacing), independent of the clock offset
    steps = [abs((rows_a[i]["dev_time_global_s"] - rows_a[i - 1]["dev_time_global_s"])
                 - (rows_b[i]["dev_time_global_s"] - rows_b[i - 1]["dev_time_global_s"])) for i in range(1, n)]
    metrics["dev_time_step_s"] = {"max": max(steps) if steps else 0.0}
    if steps and max(steps) > tol["dev_time_step_s"]:
        rep.err("pair_dev_time_step_s", f"max frame-step difference {max(steps):.6g} s exceeds {tol['dev_time_step_s']}")

    # Rays: a hit/miss mismatch is an explicit failure, never a distance. Those frames are excluded from the ray_m
    # statistics, so every reported number stays finite and the JSON report stays strict.
    def ray_mismatch_cols(a, b):
        return [c for c in RAY_COLS if (a[c] is None) != (b[c] is None)]

    mismatches = [(rows_a[i]["replay_frame"], ray_mismatch_cols(rows_a[i], rows_b[i])) for i in range(n)]
    mismatches = [(f, cols) for f, cols in mismatches if cols]
    metrics["ray_hit_mismatch"] = {
        "frames": len(mismatches),
        "first_replay_frame": mismatches[0][0] if mismatches else None,
        "per_column": {c: sum(1 for _, cols in mismatches if c in cols) for c in RAY_COLS},
    }
    if mismatches:
        rep.err("pair_ray_hit", f"ray hit/miss differs on {len(mismatches)} frame(s), first at replay_frame "
                                f"{mismatches[0][0]} (columns {mismatches[0][1]}); distances not compared on those frames")

    def ray_diff(a, b):
        worst = 0.0
        for c in RAY_COLS:
            if a[c] is not None and b[c] is not None:
                worst = max(worst, abs(a[c] - b[c]))
        return worst
    per_frame("ray_m", ray_diff, tol["ray_m"], skip=lambda a, b: bool(ray_mismatch_cols(a, b)))
    # drift per frame: slope of camera separation over the run (accumulating drift even when each frame is in tolerance)
    s = metrics["cam_pos_m"]
    if abs(s["slope_per_frame"]) > tol["drift_slope_m_per_frame"]:
        rep.err("pair_drift", f"camera separation grows {s['slope_per_frame']:.3g} m/frame, "
                              f"limit {tol['drift_slope_m_per_frame']}")
    return metrics


def compare_windows(rep_a: Report, rep_b: Report, tol, rep: Report):
    wa, wb = rep_a.info.get("windows"), rep_b.info.get("windows")
    if not wa or not wb:
        rep.err("pair_windows", "windows unavailable (run did not parse)")
        return
    for name in ("stationary", "turn", "walk") + (("ads",) if "ads" in wa and "ads" in wb else ()):
        la, lb = wa[name], wb[name]
        if len(la) != len(lb):
            rep.err("pair_windows", f"{name}: {len(la)} vs {len(lb)} windows")
            continue
        for x, y in zip(la, lb):
            for edge in ("start_replay_frame", "end_replay_frame"):
                if abs(x[edge] - y[edge]) > tol["window_frame"]:
                    rep.err("pair_windows", f"{name} {edge} {x[edge]} vs {y[edge]} exceeds {tol['window_frame']} frames")
    for name in ("pip_entries", "pip_exits"):
        if len(wa[name]) != len(wb[name]) or any(abs(a - b) > tol["window_frame"] for a, b in zip(wa[name], wb[name])):
            rep.err("pair_windows", f"{name} differ: {wa[name]} vs {wb[name]}")
    pa, pb = wa.get("portal"), wb.get("portal")
    if pa and pb and "actor_crossing_row" in pa and "actor_crossing_row" in pb:
        if abs(pa["actor_crossing_row"] - pb["actor_crossing_row"]) > tol["window_frame"]:
            rep.err("pair_windows", f"portal crossing frame {pa['actor_crossing_row']} vs {pb['actor_crossing_row']}")
    elif bool(pa and "actor_crossing_row" in pa) != bool(pb and "actor_crossing_row" in pb):
        rep.err("pair_windows", "portal crossing present in only one run")


# ---------------------------------------------------------------- CLI

NOTE = ("Route, camera, timing and event agreement only. This does not show deterministic draw submission, "
        "identical images or object/LOD identity; those need the separate capture checks.")


def run_cli(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("route_csv", nargs="+", help="one or two *.route.csv files")
    ap.add_argument("--profile", required=True)
    ap.add_argument("--portal", help="portal JSON; omit to skip the portal check")
    ap.add_argument("--tolerances", help="user-supplied pair tolerances JSON; required with two CSVs")
    ap.add_argument("--out", help="write the JSON report here")
    args = ap.parse_args(argv)
    if len(args.route_csv) > 2:
        ap.error("at most two route CSVs")
    try:
        prof = load_profile(args.profile)
        portal = load_portal(args.portal) if args.portal else None
        tol = load_tolerances(args.tolerances) if args.tolerances else None
        if len(args.route_csv) == 2 and tol is None:
            raise ConfigError("two CSVs given: --tolerances is required (explicit user-supplied tolerances)")
    except ConfigError as exc:
        print(f"config error: {exc}", file=sys.stderr)
        return 2
    runs = [validate_run(p, prof, portal) for p in args.route_csv]
    reports = [r for r, _ in runs]
    pair = None
    if len(runs) == 2:
        pair = Report("pair")
        if all(rows is not None for _, rows in runs):
            pair.info["metrics"] = compare_runs(runs[0][1], runs[1][1], tol, pair)
            compare_windows(runs[0][0], runs[1][0], tol, pair)
        else:
            pair.err("pair_unusable", "a run failed to parse; no comparison made")
        pair.info["tolerances"] = tol
    result = {"profile": args.profile, "portal": args.portal, "note": NOTE,
              "runs": [r.as_dict() for r in reports], "pair": pair.as_dict() if pair else None}
    ok = all(r.ok for r in reports) and (pair.ok if pair else True)
    result["ok"] = ok
    if args.out:
        # Strict JSON: any NaN/Infinity that reaches here is a bug and must fail loudly, not be written.
        Path(args.out).write_text(json.dumps(result, indent=1, allow_nan=False), encoding="utf-8")
    for r in reports + ([pair] if pair else []):
        print(f"{'PASS' if r.ok else 'FAIL'} {r.name}")
        for e in r.errors[:40]:
            loc = f" line {e['row']}" if e["row"] else ""
            print(f"  [{e['code']}]{loc} {e['message']}")
        if len(r.errors) > 40:
            print(f"  ... {len(r.errors) - 40} more")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(run_cli())
