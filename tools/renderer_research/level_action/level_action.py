#!/usr/bin/env python3
"""Offline torch interaction and identity verifier for -level_hands logs (N6 M3).

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code); route script `cordon-hands.imr` by GPT-6.3 Astra (Codex).

API-independent: Python standard library only, no graphics API, no vendor SDK, no engine code.

Verifies two engine logs of the pinned cordon torch fixture against each log's own
`<replay csv>.route.csv` (`ogsr_engine/xrGame/ImmersionReplay.cpp`, `WriteRouteSample`) and
against each other. The rows come from the exact -level_hands + reference gate
(`ImmersionReplay.cpp` SetAction and the after-dispatch route sampler, `Torch.cpp`
CTorch::Switch):

    LEVELACTION <dev> <play> <down|up> <actorID> <torchID> <onBefore>
    LEVELSWITCH <dev> <actorID> <torchID> <onBefore> <onAfter> <spotActive> <omniActive>
    LEVELTORCH <dev> <play> <actorID> <torchID> <on>
    LEVELTORCH error <dev> <play> <actorID> absent

Single spaces, canonical unsigned decimals, bools 0/1. Rows may appear bare or behind the
engine log's anchored decoration ([dd.mm.yy hh:mm:ss.mmm] [tid] ), which is stripped before
parsing. Only the three marker kinds above are evidence: every other log row (including
other workers' LEVELACTOR, LEVELIVE, renderer and control-only ISSUE rows) is noise and
ignored, while an unknown row inside the three kinds' namespaces or a malformed row fails.
The pinned fixture starts with the torch off and carries exactly two
torch presses (down 440, up 442, down 710, up 712 in 10 ms play ticks), each switching the
torch exactly 50 ticks later (play 490 on, play 760 off), over play frames 0..2550 after
the leading flash samples. Input and torch state are validated independently of arm
pictures.

Exit codes: 0 = all checks pass, 1 = at least one check failed, 2 = usage error (bad
arguments, or an input that cannot be loaded as an engine log or route CSV).
"""

from __future__ import annotations

import argparse
import csv
import json
import re
import sys
from pathlib import Path

EXPECTED_LEVEL = "l01_escape"
PLAY_FIRST, PLAY_LAST = 0, 2550
FIXED_DT_MS = 10.0
SWITCH_DELAY_TICKS = 50
ACTION_FIXTURE = ((440, "down"), (442, "up"), (710, "down"), (712, "up"))
SWITCH_FIXTURE_PLAYS = (490, 760)
SWITCH_FIXTURE_TOGGLES = ((0, 1), (1, 0))  # onBefore -> onAfter: on, then off

REQUIRED_COLUMNS = ["play_frame", "flash", "marker", "script_t_ms", "dev_frame", "level"]

UINT = r"(?:0|[1-9][0-9]*)"
BOOL = r"(?:0|1)"
UINT_RE = re.compile(UINT)
MARKER_NAMES = ("LEVELACTION", "LEVELSWITCH", "LEVELTORCH")
ACTION_RE = re.compile(rf"LEVELACTION ({UINT}) ({UINT}) (down|up) ({UINT}) ({UINT}) ({BOOL})")
SWITCH_RE = re.compile(rf"LEVELSWITCH ({UINT}) ({UINT}) ({UINT}) ({BOOL}) ({BOOL}) ({BOOL}) ({BOOL})")
TORCH_RE = re.compile(rf"LEVELTORCH ({UINT}) ({UINT}) ({UINT}) ({UINT}) ({BOOL})")
TORCH_ERROR_RE = re.compile(rf"LEVELTORCH error ({UINT}) ({UINT}) ({UINT}) absent")
INT_RE = re.compile(r"-?(?:0|[1-9][0-9]*)")
FLOAT_RE = re.compile(r"-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][-+]?[0-9]+)?")
# The engine log's own decoration ([dd.mm.yy hh:mm:ss.mmm] [tid] ) before each message.
LOG_PREFIX_RE = re.compile(r"\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[\d+\] ")


def _detail(problems, good):
    if not problems:
        return good
    head = "; ".join(problems[:5])
    if len(problems) > 5:
        head += f" (+{len(problems) - 5} more)"
    return head


def parse_log(text):
    """Split a log into strict marker rows, grammar problems and the raw marker row texts.

    The engine log decoration ([dd.mm.yy hh:mm:ss.mmm] [tid] ) is stripped before parsing;
    bare rows are accepted too. Rows are identified by their first token after the
    decoration, so unrelated log lines are ignored.
    """
    rows, problems, marker_rows = [], [], []
    for lineno, line in enumerate(text.splitlines(), 1):
        row = line
        prefix = LOG_PREFIX_RE.match(row)
        if prefix:
            row = row[prefix.end():]
        head = row.split(" ", 1)[0]
        # Only the three marker kinds are evidence; other rows are noise.
        if not any(head == name or head.startswith(name) for name in MARKER_NAMES):
            continue
        marker_rows.append(row)
        if row.startswith("LEVELTORCH error"):
            m = TORCH_ERROR_RE.fullmatch(row)
            if m:
                rows.append({"kind": "torch_error", "dev": int(m[1]), "play": int(m[2]),
                             "actor": int(m[3]), "lineno": lineno, "line": row})
            else:
                problems.append(f"line {lineno}: malformed torch error row: {row!r}")
            continue
        if head not in MARKER_NAMES:
            problems.append(f"line {lineno}: unknown marker: {row!r}")
            continue
        m = ACTION_RE.fullmatch(row)
        if m:
            rows.append({"kind": "action", "dev": int(m[1]), "play": int(m[2]), "dir": m[3],
                         "actor": int(m[4]), "torch": int(m[5]), "on_before": int(m[6]),
                         "lineno": lineno, "line": row})
            continue
        m = SWITCH_RE.fullmatch(row)
        if m:
            rows.append({"kind": "switch", "dev": int(m[1]), "actor": int(m[2]), "torch": int(m[3]),
                         "on_before": int(m[4]), "on_after": int(m[5]), "spot": int(m[6]),
                         "omni": int(m[7]), "lineno": lineno, "line": row})
            continue
        m = TORCH_RE.fullmatch(row)
        if m:
            rows.append({"kind": "torch", "dev": int(m[1]), "play": int(m[2]), "actor": int(m[3]),
                         "torch": int(m[4]), "on": int(m[5]), "lineno": lineno, "line": row})
            continue
        problems.append(f"line {lineno}: malformed marker row: {row!r}")
    return rows, problems, marker_rows


def load_route(path):
    """Parse a route CSV into strict rows plus its raw bytes. Raises ValueError on schema errors."""
    name = Path(path).name
    raw = Path(path).read_bytes()
    text = raw.decode("utf-8")
    reader = csv.DictReader(text.splitlines())
    fields = reader.fieldnames or []
    missing = [c for c in REQUIRED_COLUMNS if c not in fields]
    if missing:
        raise ValueError(f"{name}: missing columns: {', '.join(missing)}")
    rows = []
    for i, row in enumerate(reader):
        if None in row or any(row.get(c) is None for c in REQUIRED_COLUMNS):
            raise ValueError(f"{name}: row {i + 1} does not match the header width")
        if row["flash"] not in ("0", "1"):
            raise ValueError(f"{name}: row {i + 1}: flash must be 0 or 1, got {row['flash']!r}")
        if not INT_RE.fullmatch(row["play_frame"]):
            raise ValueError(f"{name}: row {i + 1}: malformed play_frame {row['play_frame']!r}")
        if not UINT_RE.fullmatch(row["dev_frame"]):
            raise ValueError(f"{name}: row {i + 1}: malformed dev_frame {row['dev_frame']!r}")
        if not FLOAT_RE.fullmatch(row["script_t_ms"]):
            raise ValueError(f"{name}: row {i + 1}: malformed script_t_ms {row['script_t_ms']!r}")
        rows.append({"i": i, "dev": int(row["dev_frame"]), "play": int(row["play_frame"]),
                     "flash": row["flash"] == "1", "t": float(row["script_t_ms"]),
                     "level": row["level"], "marker": row["marker"]})
    if not rows:
        raise ValueError(f"{name}: route CSV has no data rows")
    return rows, raw


def _link_switches(rows):
    """Link every LEVELSWITCH causally to the previous unlinked press; return (links, problems)."""
    links, problems, pending = [], [], None
    for r in rows:
        if r["kind"] == "action":
            if r["dir"] == "down":
                if pending is not None:
                    problems.append(f"press at play {pending['play']} has no switch before the next press")
                pending = r
        elif r["kind"] == "switch":
            if pending is None:
                problems.append(f"line {r['lineno']}: switch has no preceding press")
            else:
                links.append((pending, r))
                pending = None
    if pending is not None:
        problems.append(f"press at play {pending['play']} has no switch")
    return links, problems


def _walk_states(rows):
    """Follow the observed torch state in log order; return (onBefore problems, sample problems)."""
    before_problems, sample_problems, observed = [], [], 0
    for r in rows:
        if r["kind"] == "action":
            if r["on_before"] != observed:
                before_problems.append(
                    f"line {r['lineno']}: {r['dir']} at play {r['play']} claims onBefore "
                    f"{r['on_before']} but prior observed state is {observed}")
        elif r["kind"] == "switch":
            if r["on_before"] != observed:
                before_problems.append(
                    f"line {r['lineno']}: switch claims onBefore {r['on_before']} but prior "
                    f"observed state is {observed}")
            observed = r["on_after"]
        elif r["kind"] == "torch":
            if r["on"] != observed:
                sample_problems.append(
                    f"line {r['lineno']}: sample at play {r['play']} shows {r['on']} but "
                    f"observed state is {observed}")
    return before_problems, sample_problems


def verify_log(log_text, route):
    """Verify one engine log against its own route rows; returns checks, switches, counts, marker lines."""
    rows, problems, marker_lines = parse_log(log_text)
    by_dev = {}
    for r in route:
        by_dev.setdefault(r["dev"], r)
    checks = []

    def add(cid, ok, detail):
        checks.append({"id": cid, "ok": bool(ok), "detail": detail})

    # 1. Every marker row is a known row in the exact grammar (canonical numerics, single spaces).
    add("marker_grammar", not problems,
        _detail(problems, f"{len(marker_lines)} marker rows all match the strict grammar"))

    # 2. An absent or invalid torch is never silently skipped; any error row fails.
    errors = [r for r in rows if r["kind"] == "torch_error"]
    add("no_torch_error_rows", not errors,
        "no LEVELTORCH error rows" if not errors
        else f"{len(errors)} LEVELTORCH error rows: " + ", ".join(f"line {e['lineno']}" for e in errors[:5]))

    # 3. No duplicated rows (same marker, dev and play; direction is part of an action row).
    seen, dups = {}, []
    for r in rows:
        key = (r["kind"], r["dev"], r.get("play"), r.get("dir"))
        if key in seen:
            dups.append(f"line {r['lineno']} duplicates line {seen[key]}")
        else:
            seen[key] = r["lineno"]
    add("no_duplicate_rows", not dups,
        _detail(dups, f"{len(rows)} rows, no duplicates"))

    # 4. Marker rows appear in chronological emission order (dev never regresses).
    regress = [f"line {b['lineno']} dev {b['dev']} follows dev {a['dev']}"
               for a, b in zip(rows, rows[1:]) if b["dev"] < a["dev"]]
    add("event_order", not regress,
        _detail(regress, "marker rows never regress in dev"))

    # 5. Route frames: leading flash samples only, plays 0..2550 with no gaps, dev +1 per row.
    frame_problems, seen_play = [], False
    for r in route:
        if r["flash"]:
            if seen_play:
                frame_problems.append(f"row {r['i'] + 1}: flash sample after playback began")
            if r["play"] != -1:
                frame_problems.append(f"row {r['i'] + 1}: flash sample has play_frame {r['play']}")
            if r["t"] != -1.0:
                frame_problems.append(f"row {r['i'] + 1}: flash sample has script_t_ms {r['t']}")
            if r["marker"] != "flash":
                frame_problems.append(f"row {r['i'] + 1}: flash sample has marker {r['marker']!r}")
        else:
            seen_play = True
            if r["marker"] == "flash":
                frame_problems.append(f"row {r['i'] + 1}: non-flash sample carries the flash marker")
    plays = [r["play"] for r in route if not r["flash"]]
    if plays != list(range(PLAY_FIRST, PLAY_LAST + 1)):
        frame_problems.append(f"non-flash plays are not exactly {PLAY_FIRST}..{PLAY_LAST} in order "
                              f"(n={len(plays)})")
    for a, b in zip(route, route[1:]):
        if b["dev"] != a["dev"] + 1:
            frame_problems.append(f"rows {a['i'] + 1}->{b['i'] + 1}: dev {a['dev']}->{b['dev']} is not +1")
    add("route_frames", not frame_problems,
        _detail(frame_problems,
                f"leading flash samples then plays {PLAY_FIRST}..{PLAY_LAST} in order, dev clock +1"))

    # 6. Numeric 10 ms cadence over the whole route.
    cadence = []
    for r in route:
        expected = -1.0 if r["flash"] else r["play"] * FIXED_DT_MS
        if abs(r["t"] - expected) > 1e-6:
            cadence.append(f"row {r['i'] + 1}: script_t_ms {r['t']} != {expected}")
    add("route_cadence", not cadence,
        _detail(cadence, f"script_t_ms is play * {FIXED_DT_MS:g} ms (-1 on flash) on every row"))

    # 7. The whole run is one level lifetime.
    levels = sorted({r["level"] for r in route})
    add("level_lifetime", levels == [EXPECTED_LEVEL],
        f"all route rows level={EXPECTED_LEVEL}" if levels == [EXPECTED_LEVEL]
        else f"unexpected levels: {levels}")

    # 8. Every event maps to its actual route row inside real playback, with the same dev/play pair.
    map_problems = []
    for r in rows:
        rr = by_dev.get(r["dev"])
        if rr is None:
            map_problems.append(f"line {r['lineno']}: dev {r['dev']} has no route row")
        elif rr["flash"]:
            map_problems.append(f"line {r['lineno']}: dev {r['dev']} is a flash sample (outside playback)")
        elif "play" in r and r["play"] != rr["play"]:
            map_problems.append(f"line {r['lineno']}: play {r['play']} does not match route play "
                                f"{rr['play']} at dev {r['dev']}")
    add("event_route_mapping", not map_problems,
        _detail(map_problems, f"{len(rows)} events map to real playback rows with the route's dev/play"))

    # 9. One constant actorID/torchID pair for all events across the level lifetime.
    pairs = sorted({(r["actor"], r["torch"]) for r in rows if r["kind"] != "torch_error"})
    add("identity_pair", len(pairs) == 1,
        f"actorID {pairs[0][0]} torchID {pairs[0][1]} on all {len(rows)} rows" if len(pairs) == 1
        else f"{len(pairs)} distinct ID pairs: {pairs[:5]}")

    # 10. The fixture's action rows exactly: down 440, up 442, down 710, up 712 (two presses).
    actions = tuple((r["play"], r["dir"]) for r in rows if r["kind"] == "action")
    add("action_fixture", actions == ACTION_FIXTURE,
        f"actions {list(ACTION_FIXTURE)} exactly (two presses, on then off)" if actions == ACTION_FIXTURE
        else f"actions {list(actions)} != fixture {list(ACTION_FIXTURE)}")

    # 11. Every switch links to the previous press; no unmatched or gratuitous switch.
    links, link_problems = _link_switches(rows)
    add("switch_causal", not link_problems,
        _detail(link_problems, f"{len(links)} switches each linked to the previous press"))

    # 12. Each switch lands exactly 50 ticks after its press (plays 490 and 760 in this fixture).
    switch_plays, lats = [], []
    for down, sw in links:
        rr = by_dev.get(sw["dev"])
        sw_play = rr["play"] if rr is not None and not rr["flash"] else None
        switch_plays.append(sw_play)
        if sw_play is not None:
            lats.append(sw_play - down["play"])
    timing_ok = (not link_problems and switch_plays == list(SWITCH_FIXTURE_PLAYS)
                 and lats == [SWITCH_DELAY_TICKS] * len(SWITCH_FIXTURE_PLAYS))
    add("switch_timing", timing_ok,
        f"switches at plays {list(SWITCH_FIXTURE_PLAYS)}, exactly {SWITCH_DELAY_TICKS} ticks "
        f"({SWITCH_DELAY_TICKS * FIXED_DT_MS:g} ms) after each press" if timing_ok
        else f"switch plays {switch_plays}, latencies {lats} (need {list(SWITCH_FIXTURE_PLAYS)} at "
             f"{SWITCH_DELAY_TICKS} ticks); {_detail(link_problems, 'links ok')}")

    # 13. Real toggles only, spot and omni both equal the new state, on then off.
    switches = [r for r in rows if r["kind"] == "switch"]
    state_problems = []
    for r in switches:
        if r["on_before"] == r["on_after"]:
            state_problems.append(f"line {r['lineno']}: no real state change ({r['on_before']} -> {r['on_after']})")
        if r["spot"] != r["on_after"] or r["omni"] != r["on_after"]:
            state_problems.append(f"line {r['lineno']}: spot {r['spot']} omni {r['omni']} do not both "
                                  f"equal new state {r['on_after']}")
    toggles = tuple((r["on_before"], r["on_after"]) for r in switches)
    if toggles != SWITCH_FIXTURE_TOGGLES:
        state_problems.append(f"toggle sequence {toggles} is not on then off {SWITCH_FIXTURE_TOGGLES}")
    add("switch_state_fields", not state_problems,
        _detail(state_problems, "spot == omni == new state; toggles on then off"))

    # 14/16. onBefore is the prior observed state; samples agree every frame (start off, changes at
    # switches in actual log order, reflected no later than the next frame).
    before_problems, sample_problems = _walk_states(rows)
    add("on_before_prior_state", not before_problems,
        _detail(before_problems, "every onBefore equals the prior observed state"))
    add("state_agreement", not sample_problems,
        _detail(sample_problems,
                "samples start off and agree with the state machine every frame (same-frame order "
                "per log order, no later than the next frame)"))

    # 15. One LEVELTORCH sample per play 0..2550: nothing missing, nothing extra.
    samples = [r["play"] for r in rows if r["kind"] == "torch"]
    add("sample_completeness", samples == list(range(PLAY_FIRST, PLAY_LAST + 1)),
        f"one sample per play {PLAY_FIRST}..{PLAY_LAST} (n={len(samples)})" if samples == list(range(PLAY_FIRST, PLAY_LAST + 1))
        else f"sample plays are not exactly {PLAY_FIRST}..{PLAY_LAST} in order (n={len(samples)})")

    # Report data: per-switch latency and event counts.
    route_by_play = {r["play"]: r for r in route if not r["flash"]}
    switch_report = []
    for down, sw in links:
        rr = by_dev.get(sw["dev"])
        sw_play = rr["play"] if rr is not None and not rr["flash"] else None
        lat = sw_play - down["play"] if sw_play is not None else None
        if sw_play in route_by_play and down["play"] in route_by_play:
            ms = route_by_play[sw_play]["t"] - route_by_play[down["play"]]["t"]
        elif lat is not None:
            ms = lat * FIXED_DT_MS
        else:
            ms = None
        switch_report.append({"press_play": down["play"], "switch_play": sw_play,
                              "on_before": sw["on_before"], "on_after": sw["on_after"],
                              "latency_frames": lat, "latency_ms": ms})
    counts = {
        "actions": sum(1 for r in rows if r["kind"] == "action"),
        "presses": sum(1 for r in rows if r["kind"] == "action" and r["dir"] == "down"),
        "releases": sum(1 for r in rows if r["kind"] == "action" and r["dir"] == "up"),
        "switches": len(switches),
        "samples": len(samples),
        "torch_errors": len(errors),
    }
    return {"checks": checks, "switches": switch_report, "counts": counts, "marker_lines": marker_lines}


def validate(log_text, other_log_text, route, other_route, route_bytes, other_route_bytes):
    """Run all checks for both logs, their own routes and the pair; return a report dict."""
    a = verify_log(log_text, route)
    b = verify_log(other_log_text, other_route)
    checks = [{"id": "log." + c["id"], "ok": c["ok"], "detail": c["detail"]} for c in a["checks"]]
    checks += [{"id": "other_log." + c["id"], "ok": c["ok"], "detail": c["detail"]} for c in b["checks"]]

    same = a["marker_lines"] == b["marker_lines"]
    if same:
        detail = f"{len(a['marker_lines'])} marker rows identical in both logs"
    else:
        i = 0
        while i < min(len(a["marker_lines"]), len(b["marker_lines"])) and \
                a["marker_lines"][i] == b["marker_lines"][i]:
            i += 1
        left = a["marker_lines"][i] if i < len(a["marker_lines"]) else "<none>"
        right = b["marker_lines"][i] if i < len(b["marker_lines"]) else "<none>"
        detail = (f"marker rows differ at row {i + 1} (counts {len(a['marker_lines'])} vs "
                  f"{len(b['marker_lines'])}): {left!r} vs {right!r}")
    checks.append({"id": "pair.logs_exact", "ok": same, "detail": detail})
    checks.append({"id": "pair.routes_byte_identical", "ok": route_bytes == other_route_bytes,
                   "detail": f"routes byte-identical ({len(route_bytes)} bytes)" if route_bytes == other_route_bytes
                   else f"route bytes differ ({len(route_bytes)} vs {len(other_route_bytes)} bytes)"})

    passed = sum(1 for c in checks if c["ok"])
    return {
        "tool": "level_action",
        "ok": passed == len(checks),
        "checks": checks,
        "switches": a["switches"],
        "counts": a["counts"],
        "other_counts": b["counts"],
        "summary": {"total": len(checks), "passed": passed, "failed": len(checks) - passed},
    }


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Offline torch interaction and identity verifier for -level_hands logs (stdlib only).")
    parser.add_argument("--log", required=True, help="first engine log with the LEVELACTION/LEVELSWITCH/LEVELTORCH rows")
    parser.add_argument("--other-log", required=True, help="second engine log of the same fixture")
    parser.add_argument("--route", required=True, help="the first log's <*.route.csv> capture")
    parser.add_argument("--other-route", required=True, help="the second log's <*.route.csv> capture")
    parser.add_argument("--output", required=True, help="report JSON output path")
    args = parser.parse_args(argv)

    try:
        log_text = Path(args.log).read_bytes().decode("utf-8")
        other_text = Path(args.other_log).read_bytes().decode("utf-8")
        route, route_bytes = load_route(args.route)
        other_route, other_route_bytes = load_route(args.other_route)
    except (OSError, ValueError, UnicodeDecodeError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    report = validate(log_text, other_text, route, other_route, route_bytes, other_route_bytes)
    report["log"] = Path(args.log).name
    report["other_log"] = Path(args.other_log).name
    report["route"] = Path(args.route).name
    report["other_route"] = Path(args.other_route).name

    out = Path(args.output)
    try:
        out.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    except OSError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    for c in report["checks"]:
        print(f"[{'PASS' if c['ok'] else 'FAIL'}] {c['id']}: {c['detail']}")
    for i, s in enumerate(report["switches"], 1):
        print(f"switch {i}: press play {s['press_play']} -> switch play {s['switch_play']}, "
              f"latency {s['latency_frames']} frames / {s['latency_ms']} ms "
              f"(torch {s['on_before']} -> {s['on_after']})")
    print(f"summary: {report['summary']['passed']}/{report['summary']['total']} checks passed -> {out}")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
