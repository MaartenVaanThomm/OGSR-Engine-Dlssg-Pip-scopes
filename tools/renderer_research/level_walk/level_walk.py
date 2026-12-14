#!/usr/bin/env python3
"""Offline cordon wall-push validator for immersion_route_capture route CSVs (N5 M1).

Author: Mistral Large 4 (validator); route script by GPT-6.3 Astra (Codex).

API-independent: Python standard library only, no graphics API, no vendor SDK, no engine code.

Reads a `<replay csv>.route.csv` written by `immersion_route_capture 1`
(ogsr_engine/xrGame/ImmersionReplay.cpp, WriteRouteSample) and checks the cordon
wall-push walk: 10 leading flash rows, play frames 0..2550 in order, continuous
dev clock with no cuts, level l01_escape, finite canonical motion/rays (an empty
ray field means no hit within the cap), exact byte identity between two runs of
the same route, sector 15->4 at play 1769 ->3 at play 1972 only, >20 m horizontal
displacement by play 1342, doorway left/right ray widths at play 1769, held
forward (state & 1) over plays 1900..2299 with marker seg:push, travel >5 m then
a stop at the static wall, forward ray 0.30..0.40 m with <2 cm horizontal drift
and the view direction projecting the wall plane z=-128.31 within 2 cm over
plays 2125..2299, then seg:retreat with back (state & 2) over plays 2340..2469
and >3 m away from the wall by play 2500.

Limitations: the rays are cast at actor origin + 0.9 m in y
(ImmersionReplay.cpp:706-709), and this tool validates the recorded route CSV,
not physics contact callbacks.

Exit codes: 0 = all checks pass, 1 = at least one check failed, 2 = usage error.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import sys
from pathlib import Path

EXPECTED_LEVEL = "l01_escape"
FLASH_ROWS = 10
PLAY_FIRST, PLAY_LAST = 0, 2550
SECTOR_TURNS = {1769: (15, 4), 1972: (4, 3)}
LANDMARK_PLAY = 1342
LANDMARK_MIN_M = 20.0
DOORWAY_PLAY = 1769
PUSH_MARKER_PLAY = 1900
PUSH_HELD_LAST = 2299
PUSH_STOP_PLAY = 2125
PUSH_TRAVEL_MIN_M = 5.0
PUSH_RAY_PLAY_FIRST, PUSH_RAY_PLAY_LAST = 2125, 2299
PUSH_RAY_MIN_M, PUSH_RAY_MAX_M = 0.30, 0.40
PUSH_DRIFT_MAX_M = 0.02
WALL_Z = -128.31
WALL_PROJ_MAX_M = 0.02
RETREAT_MARKER_PLAY = 2340
RETREAT_LAST = 2469
RETREAT_CHECK_PLAY = 2500
RETREAT_MIN_M = 3.0

REQUIRED_COLUMNS = [
    "route_idx", "replay_frame", "play_frame", "flash", "marker", "events", "dev_frame",
    "level", "sector", "state",
    "actor_x", "actor_y", "actor_z", "actor_dir_x", "actor_dir_y", "actor_dir_z",
    "ray_fwd", "ray_right", "ray_back", "ray_left", "ray_up", "ray_down",
]
INT_COLUMNS = ["route_idx", "replay_frame", "play_frame", "flash", "dev_frame", "sector", "state"]
FLOAT_COLUMNS = [
    "actor_x", "actor_y", "actor_z", "actor_dir_x", "actor_dir_y", "actor_dir_z",
]
RAY_COLUMNS = ["ray_fwd", "ray_right", "ray_back", "ray_left", "ray_up", "ray_down"]  # empty = no hit


def _num(row, col):
    raw = row.get(col, "")
    if raw == "":
        return None
    return float(raw)


def _finite(value):
    return value is not None and math.isfinite(value)


def load_route(path):
    """Parse a route CSV into (rows, raw_bytes). Raises ValueError on schema errors."""
    raw = Path(path).read_bytes()
    text = raw.decode("utf-8")
    reader = csv.DictReader(text.splitlines())
    missing = [c for c in REQUIRED_COLUMNS if c not in (reader.fieldnames or [])]
    if missing:
        raise ValueError(f"missing columns: {', '.join(missing)}")
    rows = list(reader)
    if not rows:
        raise ValueError("route CSV has no data rows")
    return rows, raw


def _play_rows(rows):
    return [r for r in rows if _num(r, "flash") != 1.0]


def _by_play(rows):
    out = {}
    for r in _play_rows(rows):
        out[int(float(r["play_frame"]))] = r
    return out


def _horiz_m(a, b):
    return math.hypot(float(a["actor_x"]) - float(b["actor_x"]),
                      float(a["actor_z"]) - float(b["actor_z"]))


def validate(rows, route_bytes, other_bytes, wall=True, play_last=PLAY_LAST):
    """Run all checks; return a report dict. Never raises on bad data, only on schema errors.

    wall=False (N6.2 actor route, MiMo-V2.6-Pro) runs only the generic route
    structure checks 1-6 (flash rows, play frames 0..play_last in order,
    continuous dev clock with no cuts, level identity, finite canonical
    motion/rays, byte-identical route pair) and skips the wall-push pins
    7-13 (sector turns, landmark, doorway, push, travel, wall ray, retreat);
    the default keeps the N5 wall behaviour unchanged.
    """
    checks = []

    def add(cid, ok, detail):
        checks.append({"id": cid, "ok": bool(ok), "detail": detail})

    plays = _by_play(rows)

    # 1. flash rows: exactly 10, all leading, play_frame -1.
    flash_rows = [r for r in rows if _num(r, "flash") == 1.0]
    flash_ok = (len(flash_rows) == FLASH_ROWS
                and all(_num(r, "play_frame") == -1.0 for r in flash_rows)
                and rows[:FLASH_ROWS] == flash_rows)
    add("flash_rows", flash_ok,
        f"{len(flash_rows)} flash rows, all leading with play_frame=-1" if flash_ok
        else f"expected {FLASH_ROWS} leading flash rows with play_frame=-1, got {len(flash_rows)}")

    # 2. play frames 0..play_last in order.
    play_frames = [int(float(r["play_frame"])) for r in _play_rows(rows)]
    order_ok = play_frames == list(range(PLAY_FIRST, play_last + 1))
    add("play_frames_order", order_ok,
        f"plays {PLAY_FIRST}..{play_last} strictly in order, {len(play_frames)} rows" if order_ok
        else f"play frames not exactly {PLAY_FIRST}..{play_last} in order (n={len(play_frames)})")

    # 3. continuous dev clock, no cuts.
    cuts = []
    prev_dev = None
    for r in rows:
        dev = _num(r, "dev_frame")
        if prev_dev is not None and dev is not None and dev != prev_dev + 1:
            cuts.append((r.get("route_idx"), dev, prev_dev))
        if prev_dev is not None:
            prev_dev = dev
        else:
            prev_dev = dev
        if "cut" in (r.get("events") or ""):
            cuts.append((r.get("route_idx"), "event:cut", None))
    add("continuous_dev_no_cuts", not cuts,
        "dev_frame increments by exactly 1 on every row, no cut events" if not cuts
        else f"cuts/gaps: {cuts[:5]}")

    # 4. level identity.
    bad_levels = sorted({r.get("level", "") for r in rows} - {EXPECTED_LEVEL})
    add("level", not bad_levels,
        f"all rows level={EXPECTED_LEVEL}" if not bad_levels else f"unexpected levels: {bad_levels}")

    # 5. finite canonical motion and rays (empty ray = no hit).
    nonfinite = []
    for r in rows:
        for col in INT_COLUMNS + FLOAT_COLUMNS:
            if col in ("flash",):
                continue
            raw = r.get(col, "")
            if raw == "":
                if col not in ("play_frame",):
                    nonfinite.append((r.get("route_idx"), col, "empty"))
                continue
            v = float(raw)
            if not math.isfinite(v):
                nonfinite.append((r.get("route_idx"), col, raw))
        for col in RAY_COLUMNS:
            raw = r.get(col, "")
            if raw != "" and not math.isfinite(float(raw)):
                nonfinite.append((r.get("route_idx"), col, raw))
    add("finite_motion_rays", not nonfinite,
        "all motion fields finite; rays empty (no hit) or finite" if not nonfinite
        else f"non-finite fields: {nonfinite[:5]}")

    # 6. exact route bytes between the two runs.
    add("route_bytes_identical", route_bytes == other_bytes,
        "route and other-route are byte-identical" if route_bytes == other_bytes
        else f"route bytes differ ({len(route_bytes)} vs {len(other_bytes)} bytes)")

    if not wall:
        # N6.2 actor route (MiMo-V2.6-Pro): the generic structure checks
        # above are the whole contract here - the wall-push pins below do
        # not apply to the stock cordon-actor.imr replay.
        passed = sum(1 for c in checks if c["ok"])
        return {
            "tool": "level_walk",
            "ok": passed == len(checks),
            "checks": checks,
            "summary": {"total": len(checks), "passed": passed, "failed": len(checks) - passed},
        }

    # 7. sector transitions: 15 -> 4 at 1769 -> 3 at 1972 only.
    transitions = []
    prev_sector, prev_play = None, None
    for r in _play_rows(rows):
        sector = int(float(r["sector"]))
        play = int(float(r["play_frame"]))
        if prev_sector is not None and sector != prev_sector:
            transitions.append((play, prev_sector, sector))
        prev_sector, prev_play = sector, play
    expected = [(p, a, b) for p, (a, b) in sorted(SECTOR_TURNS.items())]
    add("sector_transitions", transitions == expected,
        f"sector transitions {expected}" if transitions == expected else f"sector transitions {transitions}")

    # 8. landmark: >20 m horizontal displacement by play 1342.
    landmark = None
    if PLAY_FIRST in plays and LANDMARK_PLAY in plays:
        landmark = _horiz_m(plays[PLAY_FIRST], plays[LANDMARK_PLAY])
        add("landmark_displacement", landmark > LANDMARK_MIN_M,
            f"horizontal displacement play {PLAY_FIRST} -> {LANDMARK_PLAY}: {landmark:.3f} m > {LANDMARK_MIN_M} m"
            if landmark > LANDMARK_MIN_M else
            f"horizontal displacement play {PLAY_FIRST} -> {LANDMARK_PLAY}: {landmark:.3f} m <= {LANDMARK_MIN_M} m")
    else:
        add("landmark_displacement", False, f"missing play {PLAY_FIRST} or {LANDMARK_PLAY}")

    # 9. doorway left/right widths at play 1769.
    if DOORWAY_PLAY in plays:
        r = plays[DOORWAY_PLAY]
        left, right = _num(r, "ray_left"), _num(r, "ray_right")
        ok = _finite(left) and left > 0 and _finite(right) and right > 0
        add("doorway_widths_1769", ok,
            f"play {DOORWAY_PLAY}: ray_left={left} m, ray_right={right} m" if ok
            else f"play {DOORWAY_PLAY}: ray_left={left}, ray_right={right} (need finite > 0)")
    else:
        add("doorway_widths_1769", False, f"missing play {DOORWAY_PLAY}")

    # 10. held forward (state & 1) over 1900..2299 with marker seg:push at 1900.
    marker_ok = PUSH_MARKER_PLAY in plays and plays[PUSH_MARKER_PLAY].get("marker") == "seg:push"
    held_bad = [p for p in range(PUSH_MARKER_PLAY, PUSH_HELD_LAST + 1)
                if p not in plays or int(float(plays[p]["state"])) & 1 == 0]
    add("push_forward_held", marker_ok and not held_bad,
        f"seg:push at {PUSH_MARKER_PLAY}, state&1 held on all plays {PUSH_MARKER_PLAY}..{PUSH_HELD_LAST}"
        if marker_ok and not held_bad
        else f"marker_ok={marker_ok}, frames without state&1: {held_bad[:5]}")

    # 11. travel >5 m then stop at the static wall (drift <2 cm over 2125..2299).
    if PUSH_MARKER_PLAY in plays and PUSH_STOP_PLAY in plays:
        travel = _horiz_m(plays[PUSH_MARKER_PLAY], plays[PUSH_STOP_PLAY])
        drift = 0.0
        for p in range(PUSH_RAY_PLAY_FIRST, PUSH_RAY_PLAY_LAST + 1):
            if p in plays:
                drift = max(drift, _horiz_m(plays[PUSH_STOP_PLAY], plays[p]))
        ok = travel > PUSH_TRAVEL_MIN_M and drift < PUSH_DRIFT_MAX_M
        add("push_travel_then_stop", ok,
            f"travel {PUSH_MARKER_PLAY}->{PUSH_STOP_PLAY}: {travel:.3f} m > {PUSH_TRAVEL_MIN_M} m; "
            f"max drift {PUSH_RAY_PLAY_FIRST}..{PUSH_RAY_PLAY_LAST}: {drift*1000:.2f} mm < {PUSH_DRIFT_MAX_M*1000:.0f} mm"
            if ok else
            f"travel {travel:.3f} m, drift {drift*1000:.2f} mm (need > {PUSH_TRAVEL_MIN_M} m and < {PUSH_DRIFT_MAX_M*1000:.0f} mm)")
    else:
        add("push_travel_then_stop", False, "missing push frames")

    # 12. during 2125..2299: forward ray 0.30..0.40, <2 cm drift, direction projects wall z=-128.31 within 2 cm.
    bad_ray, bad_proj, drift2 = [], [], 0.0
    for p in range(PUSH_RAY_PLAY_FIRST, PUSH_RAY_PLAY_LAST + 1):
        if p not in plays:
            bad_ray.append((p, "missing"))
            continue
        r = plays[p]
        ray = _num(r, "ray_fwd")
        if not _finite(ray) or not (PUSH_RAY_MIN_M <= ray <= PUSH_RAY_MAX_M):
            bad_ray.append((p, ray))
        drift2 = max(drift2, _horiz_m(plays[PUSH_STOP_PLAY], r))
        proj = float(r["actor_z"]) + (ray or 0.0) * float(r["actor_dir_z"])
        if abs(proj - WALL_Z) > WALL_PROJ_MAX_M:
            bad_proj.append((p, round(proj, 4)))
    ok = not bad_ray and not bad_proj and drift2 < PUSH_DRIFT_MAX_M
    add("push_wall_ray", ok,
        (f"plays {PUSH_RAY_PLAY_FIRST}..{PUSH_RAY_PLAY_LAST}: ray_fwd in "
         f"[{PUSH_RAY_MIN_M}, {PUSH_RAY_MAX_M}] m, drift {drift2*1000:.2f} mm, "
         f"projected wall z within {WALL_PROJ_MAX_M*1000:.0f} mm of {WALL_Z}")
        if ok else
        f"bad rays: {bad_ray[:5]}, bad wall projections: {bad_proj[:5]}, drift {drift2*1000:.2f} mm")

    # 13. seg:retreat at 2340, back (state & 2) through 2469, >3 m away by 2500.
    r_marker_ok = RETREAT_MARKER_PLAY in plays and plays[RETREAT_MARKER_PLAY].get("marker") == "seg:retreat"
    back_bad = [p for p in range(RETREAT_MARKER_PLAY, RETREAT_LAST + 1)
                if p not in plays or int(float(plays[p]["state"])) & 2 == 0]
    away = None
    if RETREAT_MARKER_PLAY in plays and RETREAT_CHECK_PLAY in plays:
        away = _horiz_m(plays[RETREAT_MARKER_PLAY], plays[RETREAT_CHECK_PLAY])
    ok = r_marker_ok and not back_bad and away is not None and away > RETREAT_MIN_M
    add("retreat", ok,
        f"seg:retreat at {RETREAT_MARKER_PLAY}, state&2 on {RETREAT_MARKER_PLAY}..{RETREAT_LAST}, "
        f"{away:.3f} m away by play {RETREAT_CHECK_PLAY} > {RETREAT_MIN_M} m" if ok
        else f"marker_ok={r_marker_ok}, frames without state&2: {back_bad[:5]}, away={away}")

    passed = sum(1 for c in checks if c["ok"])
    return {
        "tool": "level_walk",
        "ok": passed == len(checks),
        "checks": checks,
        "summary": {"total": len(checks), "passed": passed, "failed": len(checks) - passed},
    }


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Offline cordon wall-push validator for immersion route CSVs (stdlib only).")
    parser.add_argument("--route", required=True, help="first <*.route.csv> capture")
    parser.add_argument("--other-route", required=True, help="second <*.route.csv> capture of the same route")
    parser.add_argument("--output", required=True, help="report JSON output path")
    args = parser.parse_args(argv)

    try:
        rows, route_bytes = load_route(args.route)
        _, other_bytes = load_route(args.other_route)
    except (OSError, ValueError, UnicodeDecodeError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    report = validate(rows, route_bytes, other_bytes)
    report["route"] = str(Path(args.route).name)
    report["other_route"] = str(Path(args.other_route).name)

    out = Path(args.output)
    out.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    for c in report["checks"]:
        print(f"[{'PASS' if c['ok'] else 'FAIL'}] {c['id']}: {c['detail']}")
    print(f"summary: {report['summary']['passed']}/{report['summary']['total']} checks passed -> {out}")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
