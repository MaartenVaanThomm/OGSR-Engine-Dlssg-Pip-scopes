#!/usr/bin/env python3
"""R5AUDIT checker for N8 M2.

Authors - Muse Spark 1.3 (Muse Code harness, T3 Code) - 21 December 2026 (v1
preparation checker); Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3
Code) - 22 December 2026 (v2 whole-process attribution).

Schema v=2 (the 2A build) is checked for attribution, and hybrid, r4 and native
acceptance need --reconcile (CDB log of the same run) and --exe (the binary that
ran). A v=1 log (preparation probe) is rejected unless --sites-only is given;
then it keeps the preparation rules, ends as ACCEPT-SITES-ONLY and can never
support a native claim.

Validates one instrumented (or historical baseline) game run for the N8 M2
process audit. Offline, stdlib only. Never interprets a missing counter as 0.

Expected worker emission (exact payload after the normal game.log prefix,
one block in DestroyDevice AFTER R5NATIVE end, or after R5AA on R4):
  R5AUDIT begin v=1 mode=hybrid      (or mode=r4, or mode=probe)
  R5AUDIT row <id> <count>           (one per required id, zeros included)
  R5AUDIT end rows=12 dropped=0      (completed R4/hybrid shutdown only)

Required ids (12): on12 device11 deferred quad shader level_vb ui_draw
occq flush unwrap execute12 present. Any other row id is an unclassified
background submission and fails. `R5AUDIT stop <id>` anywhere fails.
A probe-mode log is never accepted as evidence.

Usage (PowerShell 7; write only under D:/N8M2Prep/checks):
  py -3.11 -B D:/N8M2Prep/checks/r5audit_check.py --log <game.log> ^
    --expect hybrid --exit <exit.txt> --route <file.route.csv> [--cdb <cdb.log>]
  py -3.11 -B D:/N8M2Prep/checks/r5audit_check.py --log <game.log> ^
    --expect baseline --exit <exit.txt> --route <file.route.csv> ^
    --expect-world-presents 516 --expect-presents 544

Exit codes: 0 = ACCEPT (or BASELINE-UNINSTRUMENTED-PASS), 1 = REJECT /
baseline fail, 2 = bad caller input.
"""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import reconcile  # noqa: E402

REQUIRED_IDS = (
    "on12", "device11", "deferred", "quad", "shader", "level_vb",
    "ui_draw", "occq", "flush", "unwrap", "execute12", "present",
)
N_ROWS = len(REQUIRED_IDS)
EXPECTED_ROUTE_SHA256 = "674FE2EBDF5113B35372358DAAA754DA9C043E57E3A60640D6929D7128E457A1"
STARTUP_TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                            "..", "startup", "startup.py")

# Optional normal game.log prefix (timestamp, thread id), then exact payload.
PREFIX = r"(?:\[[^\]\r\n]*\]\s*)*"
BEGIN_RE = re.compile(PREFIX + r"R5AUDIT begin v=(1|2) mode=(hybrid|r4|probe|native)(?: exe=([0-9a-z]+))?\s*$")
ROW_RE = re.compile(PREFIX + r"R5AUDIT row ([A-Za-z0-9_]+) (\d+)\s*$")
END_RE = re.compile(
    PREFIX + r"R5AUDIT end rows=(\d+)(?: events=(\d+))? dropped=(\d+)\s*$")
EV_RE = re.compile(
    PREFIX + r"R5AUDIT ev (d3d12|d3d11ctx|d3d11dev) (\S+) "
    r"(startup|loading|menu|game|pause|resize|shutdown) (q\d+|imm|def\d+|diag\d+|other\d+|dev) "
    r"(main|worker) (outside|main|pip) (\S+) (\d+) ([0-9a-f]{8}|-)\s*$")
QUEUE_RE = re.compile(PREFIX + r"R5AUDIT queue q\d+ \S+ \S+\s*$")
STACK_RE = re.compile(PREFIX + r"R5AUDIT stack ([0-9a-f]{8})(?: \S+\+0x[0-9a-f]+)*\s*$")
INJECT_RE = re.compile(PREFIX + r"R5AUDIT injected bg_submit=(-?\d) d3d11_call=(-?\d)"
                       r"(?: query=(-?\d) deferred_list=(-?\d))?\s*$")
EXEC_RE = re.compile(PREFIX + r"R5AUDIT executed (imm|def\d+|diag\d+|other\d+|unknown) (\d+)\s*$")
ACTIVE_WORLD_RE = re.compile(PREFIX + r"R5NATIVE active=renderer_r5_native .*\bworld=(\w+)\b")
# The native level renderer issues no query and records no D3D11 list; only the
# frozen UI reference capture (diag contexts) records one.
QUERY_SLOTS = ("CreateQuery", "CreatePredicate", "CreateCounter", "Begin", "End", "GetData",
               "SetPredication")
HOOKS_RE = re.compile(
    PREFIX + r"R5AUDIT hooks queue=(\d+) device12=(\d+) context=(\d+) device11=(\d+) lost=(\d+)\s*$")
TOTAL_RE = re.compile(PREFIX + r"R5AUDIT total((?: \w+=\d+)+)\s*$")
LATE_RE = re.compile(PREFIX + r"R5AUDIT late count=(\d+)\s*$")

# Engine sites that may submit (SubmitScope tags in the source).
ENGINE_SITES = ("present", "level_upload", "texture_upload", "dlssg_present",
                "dlssg_init", "dlssg_eval", "screen_capture")
TOOLS_IN_PROCESS = ("tool:imgui", "tool:tracy")
# Where a -r5_no_legacy probe (or its 2B negative controls) may stop. Every probe
# log is rejected as acceptance evidence; an id outside this list is also named.
PROBE_STOPS = ("invalid_flags", "core_init", "cancelled",
               "allocator_missing", "stage_pair", "blender_missing", "legacy_buffer",
               "texture_load", "pn_pair", "guard_missing", "render_target",
               "m2c_reload_mismatch", "m2c_level", "m2c_neg_frame_none", "device_reset",
               "stream_unallocated", "m2c_asset_error")
STOP_RE = re.compile(PREFIX + r"R5AUDIT stop ([A-Za-z0-9_]+)\s*$")
NATIVE_END_RE = re.compile(
    PREFIX + r"R5NATIVE end presents=(\d+) retired=(\d+)\s*$")
R4_ACTIVE_RE = re.compile(
    PREFIX + r"R5START active=renderer_r4 d3d11 vendor=[0-9a-fA-F]+ "
    r"device=[0-9a-fA-F]+ size=\d+x\d+ feature=[0-9a-fA-F]+\s*$")
R4_AA_RE = re.compile(PREFIX + r"R5AA taa=(\d+) other=(\d+)\s*$")
LEVELPATH_RE = re.compile(
    PREFIX + r"LEVELPATH disabled=([01]) unwrap=(\d+) compose=(\d+) "
    r"direct=(\d+) blank=(\d+)\s*$")
ACTIVE_HYBRID_RE = re.compile(
    PREFIX + r"R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid "
    r"partial=1 d11on12=1 world=static present=direct\b")
FATAL_RES = [
    re.compile(PREFIX + r"FATAL.*$"),
    re.compile(PREFIX + r"LEVELIVE error.*$"),
    re.compile(PREFIX + r"R5NOLEGACY.*$"),
    re.compile(PREFIX + r"PREP_UNEXPECTED_AV\s*$"),
    re.compile(PREFIX + r"R5YARD\b.*$"),
    # 2B fault markers: a negative control only logs these on R4 and hybrid.
    re.compile(PREFIX + r"(?:! )?M2B (?:error|metadata fault|negative)\b.*$"),
    re.compile(PREFIX + r"(?:! )?MDIGEST error\b.*$"),
    # 2C probe failures and negatives; R4 and hybrid exit 0 even then.
    re.compile(PREFIX + r"(?:! )?M2C (?:error|fault|negative|mismatch)\b.*$"),
    re.compile(PREFIX + r"MCAT verdict=FAIL\b.*$"),
]


def fail(checks, failures, name, detail):
    checks.append({"check": name, "result": "fail", "detail": detail})
    failures.append("%s: %s" % (name, detail))


def ok(checks, name, detail=""):
    checks.append({"check": name, "result": "pass", "detail": detail})


def skip(checks, name, detail=""):
    checks.append({"check": name, "result": "skip", "detail": detail})


def read_text(path):
    with open(path, "rb") as f:
        return f.read().decode("utf-8", errors="replace")


def run_startup(log, exit_code, mode_args, tmpdir):
    """Reuse the repo startup validator without changing its thresholds."""
    out = os.path.join(tmpdir, "startup_reuse.json")
    cmd = [sys.executable, "-B", STARTUP_TOOL, "--mode", mode_args,
           "--log", log, "--exit-code", str(exit_code)]
    if mode_args == "live":
        cmd += ["--require-path", "no-import"]
    cmd += ["--output", out]
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
    except Exception as e:  # noqa: BLE001 - report, do not crash
        return None, "startup tool error: %s" % e
    try:
        with open(out, "r", encoding="utf-8") as f:
            report = json.load(f)
    except Exception as e:  # noqa: BLE001
        return None, "startup output unreadable: %s (rc=%d)" % (e, p.returncode)
    return report, None


def main(argv=None):
    ap = argparse.ArgumentParser(description="R5AUDIT control checker")
    ap.add_argument("--log", required=True)
    ap.add_argument("--expect", required=True,
                    choices=("hybrid", "r4", "native", "baseline"))
    ap.add_argument("--exit", default=None)
    ap.add_argument("--exit-code", type=int, default=None)
    ap.add_argument("--route", default=None)
    ap.add_argument("--expect-route-sha", default=EXPECTED_ROUTE_SHA256)
    ap.add_argument("--cdb", default=None)
    ap.add_argument("--startup-json", default=None)
    ap.add_argument("--expect-world-presents", type=int, default=None)
    ap.add_argument("--expect-presents", type=int, default=None)
    ap.add_argument("--renderer", default=None, choices=("hybrid", "r4"),
                    help="shutdown gate family; omitted infers hybrid from "
                    "--expect hybrid|baseline|native and r4 from --expect r4; "
                    "an explicit value conflicting with --expect rejects")
    ap.add_argument("--output", default=None)
    ap.add_argument("--tmpdir", default=None)
    ap.add_argument("--no-startup", action="store_true")
    ap.add_argument("--require-v2", action="store_true",
                    help="default; kept for existing command lines")
    ap.add_argument("--sites-only", action="store_true",
                    help="preparation logs (v=1) only: check the site rows, not attribution")
    ap.add_argument("--exe", default=None,
                    help="the executable that ran; its SHA-256 must match the begin line")
    ap.add_argument("--diag", action="append", default=[], metavar="PHASE/VIEW[,..]",
                    help="where a diagnostic capture was requested, e.g. game/outside")
    ap.add_argument("--reconcile", default=None,
                    help="CDB log of the same run made with audit_cdb.txt")
    ap.add_argument("--allow-tools", action="append", default=[], metavar="MODULE:SLOT[,..]",
                    help="accept one D3D11 call slot from one tool/driver module, e.g. "
                    "rtsshooks64.dll:ClearRenderTargetView; repeatable; always listed")
    args = ap.parse_args(argv)
    pairs = [n.strip() for v in args.allow_tools for n in v.split(",") if n.strip()]
    bad = [p for p in pairs if ":" not in p or not p.split(":", 1)[1]
           or p.split(":", 1)[1].startswith("ExecuteCommandList")]
    args.allow_tools = {(p.split(":", 1)[0].lower(), p.split(":", 1)[1])
                        for p in pairs if p not in bad}
    args.diag = {n.strip() for v in args.diag for n in v.split(",") if n.strip()}
    external, diagnostic, present_internal = {}, {}, {}

    checks, failures = [], []
    verdict = "REJECT"
    if bad:
        fail(checks, failures, "allow-tools",
             "want module:Slot with a D3D11 slot other than ExecuteCommandList: %s" % ",".join(bad))
    rows = {}
    mode = None

    # ---- renderer inference / conflict ----
    eff_renderer = args.renderer
    if eff_renderer is None:
        eff_renderer = "r4" if args.expect == "r4" else "hybrid"
    elif args.expect in ("hybrid", "r4") and eff_renderer != args.expect:
        fail(checks, failures, "renderer-conflict",
             "explicit --renderer %s conflicts with --expect %s" %
             (eff_renderer, args.expect))

    if not os.path.isfile(args.log):
        print(json.dumps({"verdict": "INPUT-ERROR",
                          "failures": ["log not found: %s" % args.log]}))
        return 2
    text = read_text(args.log)
    lines = text.splitlines()

    # ---- exit code ----
    exit_code = args.exit_code
    if args.exit is not None:
        try:
            exit_code = int(read_text(args.exit).strip())
        except Exception as e:  # noqa: BLE001
            fail(checks, failures, "exit-code",
                 "exit file unreadable: %s" % e)
            exit_code = None
    # Under CDB the process exit code is the debugger's; the engine's own is
    # the "R5EXT exit=" line audit_cdb.txt prints.
    if args.reconcile is not None and os.path.isfile(args.reconcile):
        engine = reconcile.parse_cdb(read_text(args.reconcile))["exit"]
        if engine != [0]:
            fail(checks, failures, "engine-exit", "CDB log R5EXT exit lines=%s want [0]" % engine)
        else:
            ok(checks, "engine-exit", "0 (from the CDB log)")
            if exit_code is None:
                exit_code = 0
    if exit_code is None:
        fail(checks, failures, "exit-code",
             "no exit code (--exit, --exit-code, or --reconcile with an R5EXT exit line)")
    elif exit_code != 0:
        fail(checks, failures, "exit-code",
             "non-zero exit %d" % exit_code)
    else:
        ok(checks, "exit-code", "0")

    # ---- route identity ----
    if args.route is None:
        fail(checks, failures, "route-sha",
             "no --route supplied (route identity required)")
    elif not os.path.isfile(args.route):
        fail(checks, failures, "route-sha",
             "route file not found: %s" % args.route)
    else:
        with open(args.route, "rb") as f:
            sha = hashlib.sha256(f.read()).hexdigest().upper()
        if sha != args.expect_route_sha.upper():
            fail(checks, failures, "route-sha",
                 "mismatch got=%s want=%s" % (sha, args.expect_route_sha.upper()))
        else:
            ok(checks, "route-sha", sha[:16] + "...")

    # ---- collect audit events ----
    begins, ends, stops = [], [], []
    row_hits = []  # (lineno, id, count)
    events, totals_hits, hooks_hits, lates, stack_ids, injected = [], [], [], [], [], []
    versions = []
    executed_lines = []
    matched = set()
    for i, line in enumerate(lines, 1):
        m = BEGIN_RE.match(line)
        if m:
            versions.append(int(m.group(1)))
            begins.append((i, m.group(2)))
            matched.add(i)
            continue
        m = EV_RE.match(line)
        if m:
            events.append((i,) + m.groups())
            matched.add(i)
            continue
        m = TOTAL_RE.match(line)
        if m:
            totals_hits.append((i, {k: int(v) for k, v in
                                    (p.split("=") for p in m.group(1).split())}))
            matched.add(i)
            continue
        m = HOOKS_RE.match(line)
        if m:
            hooks_hits.append((i, [int(g) for g in m.groups()]))
            matched.add(i)
            continue
        m = LATE_RE.match(line)
        if m:
            lates.append((i, int(m.group(1))))
            matched.add(i)
            continue
        m = STACK_RE.match(line)
        if m:
            stack_ids.append(m.group(1))
            matched.add(i)
            continue
        m = EXEC_RE.match(line)
        if m:
            executed_lines.append((i, m.group(1), int(m.group(2))))
            matched.add(i)
            continue
        m = INJECT_RE.match(line)
        if m:
            injected.append((i,) + m.groups())
            matched.add(i)
            continue
        if QUEUE_RE.match(line):
            matched.add(i)
            continue
        m = ROW_RE.match(line)
        if m:
            row_hits.append((i, m.group(1), int(m.group(2))))
            matched.add(i)
            continue
        m = END_RE.match(line)
        if m:
            ends.append((i, int(m.group(1)), int(m.group(3)),
                         None if m.group(2) is None else int(m.group(2))))
            matched.add(i)
            continue
        m = STOP_RE.match(line)
        if m:
            stops.append((i, m.group(1)))
            matched.add(i)
    n_audit = len(begins) + len(row_hits) + len(ends) + len(stops)
    version = versions[0] if len(versions) == 1 else None

    # ---- fail closed on malformed/extra R5AUDIT payloads ----
    malformed = [(i, lines[i - 1].strip()[:160]) for i in range(1, len(lines) + 1)
                 if "R5AUDIT" in lines[i - 1] and i not in matched]
    if malformed:
        fail(checks, failures, "malformed-audit",
             "unclassified R5AUDIT payload at line(s) %s (unknown "
             "verb/id or bad shape alongside valid rows still fails)" %
             ",".join(str(i) for (i, _) in malformed))

    # ---- fatal / probe scan ----
    for i, line in enumerate(lines, 1):
        for rx in FATAL_RES:
            if rx.match(line):
                fail(checks, failures, "fatal-scan",
                     "line %d: %s" % (i, line.strip()[:160]))
                break
        else:
            continue
        break
    else:
        ok(checks, "fatal-scan", "no FATAL/LEVELIVE-error/probe/stop markers")
    if stops:
        fail(checks, failures, "stop-marker",
             "R5AUDIT stop present at line(s) %s" %
             ",".join(str(s[0]) for s in stops))
        unknown = sorted({s[1] for s in stops if s[1] not in PROBE_STOPS})
        if unknown:
            fail(checks, failures, "unknown-stop",
                 "stop id(s) this build cannot produce: %s" % ",".join(unknown))

    # ---- shutdown completeness ----
    mend = None
    if eff_renderer == "r4":
        act = [(i, l) for i, l in enumerate(lines, 1) if R4_ACTIVE_RE.match(l)]
        aa = [(i, m.groups()) for i, l in enumerate(lines, 1)
              for m in [R4_AA_RE.match(l)] if m]
        if len(act) != 1:
            fail(checks, failures, "shutdown",
                 "R4 active lines=%d want 1" % len(act))
        elif len(aa) != 1:
            fail(checks, failures, "shutdown",
                 "R5AA lines=%d want 1" % len(aa))
        else:
            mend = (aa[0][0], int(aa[0][1][0]), int(aa[0][1][0]))
            ok(checks, "shutdown",
               "R4 active + R5AA taa=%s line=%d" % (aa[0][1][0], aa[0][0]))
    else:
        for i, line in enumerate(lines, 1):
            m = NATIVE_END_RE.match(line)
            if m:
                if mend is not None:
                    fail(checks, failures, "shutdown",
                         "duplicate R5NATIVE end at line %d" % i)
                    mend = None
                    break
                mend = (i, int(m.group(1)), int(m.group(2)))
        if mend is None:
            if not any(c["check"] == "shutdown" for c in checks):
                fail(checks, failures, "shutdown", "missing R5NATIVE end")
        elif mend[1] != mend[2] or mend[1] <= 3:
            fail(checks, failures, "shutdown",
                 "presents=%d retired=%d (need equal, >3)" % (mend[1], mend[2]))
        else:
            ok(checks, "shutdown", "presents=%d retired=%d line=%d" %
               (mend[1], mend[2], mend[0]))
    if args.expect_presents is not None and mend is not None:
        if mend[1] != args.expect_presents or mend[2] != args.expect_presents:
            fail(checks, failures, "expect-presents",
                 "got presents=%d retired=%d want %d" %
                 (mend[1], mend[2], args.expect_presents))
        else:
            ok(checks, "expect-presents", str(args.expect_presents))

    # ---- LEVELPATH / world presents (informational + optional gate) ----
    mpath = None
    for i, line in enumerate(lines, 1):
        m = LEVELPATH_RE.match(line)
        if m:
            mpath = tuple([i] + [int(g) for g in m.groups()])
    if mpath is not None:
        ok(checks, "levelpath",
           "disabled=%d unwrap=%d compose=%d direct=%d blank=%d" % mpath[1:])
    if args.expect_world_presents is not None:
        if mpath is None:
            fail(checks, failures, "expect-world-presents",
                 "no LEVELPATH line found")
        elif mpath[4] != args.expect_world_presents:
            fail(checks, failures, "expect-world-presents",
                 "direct=%d want %d (blank/truncated?)" %
                 (mpath[4], args.expect_world_presents))
        else:
            ok(checks, "expect-world-presents", "direct=%d" % mpath[4])

    # ---- CDB cross-check (renderer-aware, anchored real hits only) ----
    if args.cdb is not None:
        if not os.path.isfile(args.cdb):
            fail(checks, failures, "cdb", "cdb file not found")
        else:
            real_11 = real_h = unexpected = 0
            for line in read_text(args.cdb).splitlines():
                if ".echo" in line:
                    continue  # debugger input/echo, not a real hit
                s = line.strip()
                if s == "PREP_11_CREATE":
                    real_11 += 1
                elif s == "PREP_HYBRID_CREATE":
                    real_h += 1
                elif s == "PREP_UNEXPECTED_AV":
                    unexpected += 1
            if unexpected:
                fail(checks, failures, "cdb",
                     "PREP_UNEXPECTED_AV x%d (access violation always fails)" %
                     unexpected)
            elif eff_renderer == "r4":
                if real_11 != 1 or real_h != 0:
                    fail(checks, failures, "cdb",
                         "want exactly one real PREP_11_CREATE and zero "
                         "PREP_HYBRID_CREATE, got 11=%d hybrid=%d" %
                         (real_11, real_h))
                else:
                    ok(checks, "cdb",
                       "exactly one real PREP_11_CREATE, zero "
                       "PREP_HYBRID_CREATE")
            else:
                if real_h != 1 or real_11 != 0:
                    fail(checks, failures, "cdb",
                         "want exactly one real PREP_HYBRID_CREATE and zero "
                         "PREP_11_CREATE, got hybrid=%d 11=%d" %
                         (real_h, real_11))
                else:
                    ok(checks, "cdb",
                       "exactly one real PREP_HYBRID_CREATE, zero "
                       "PREP_11_CREATE")
    else:
        skip(checks, "cdb", "no --cdb supplied")

    # ---- baseline mode: historical logs without audit rows ----
    if args.expect == "baseline":
        if n_audit or malformed:
            fail(checks, failures, "baseline-shape",
                 "%d R5AUDIT lines present; baseline needs zero" %
                 (n_audit + len(malformed)))
        else:
            ok(checks, "baseline-shape", "no R5AUDIT lines (uninstrumented)")
        if not args.no_startup and exit_code == 0:
            tmpdir = args.tmpdir or os.environ.get(
                "TMP", os.environ.get("TEMP", "."))
            rep, err = run_startup(
                args.log, exit_code,
                "live" if eff_renderer == "hybrid" else "r4", tmpdir)
            if err is not None:
                fail(checks, failures, "startup-reuse", err)
            elif rep.get("status") != "pass":
                fail(checks, failures, "startup-reuse",
                     "startup validator status=%s errors=%s" %
                     (rep.get("status"), rep.get("errors")))
            else:
                ok(checks, "startup-reuse",
                   "startup.py status=pass (%s)" % rep.get("mode"))
        else:
            skip(checks, "startup-reuse", "--no-startup or n/a")
        if failures:
            verdict = "BASELINE-FAIL"
        else:
            verdict = "BASELINE-UNINSTRUMENTED-PASS"
        report = {"verdict": verdict, "mode": None, "rows": {},
                  "checks": checks, "failures": failures}
        return emit(args, report, 0 if verdict.startswith("BASELINE-"
                    "UNINSTRUMENTED") else 1)

    # ---- native is never satisfiable from the v1 site census ----
    if args.expect == "native" and version != 2:
        fail(checks, failures, "native-claim",
             "native success can NEVER be established from this partial "
             "census (12 call-attempt sites only)")
        report = {"verdict": "REJECT", "mode": None, "rows": {},
                  "checks": checks, "failures": failures}
        return emit(args, report, 1)

    # ---- audit block shape ----
    if len(begins) != 1:
        fail(checks, failures, "begin",
             "found %d begin lines, need exactly 1" % len(begins))
    else:
        mode = begins[0][1]
        ok(checks, "begin", "line=%d mode=%s" % (begins[0][0], mode))
    if mode == "probe":
        fail(checks, failures, "probe-log",
             "probe log rejected as acceptance evidence")
    if len(ends) != 1:
        fail(checks, failures, "end",
             "found %d end lines, need exactly 1" % len(ends))
    else:
        ok(checks, "end", "line=%d rows=%d dropped=%d" %
           (ends[0][0], ends[0][1], ends[0][2]))
        if ends[0][1] != N_ROWS:
            fail(checks, failures, "end-rows",
                 "rows=%d want %d" % (ends[0][1], N_ROWS))
        if ends[0][2] != 0:
            fail(checks, failures, "end-dropped",
                 "dropped=%d want 0" % ends[0][2])
    if version != 2 and not args.sites_only:
        fail(checks, failures, "schema", "v=2 attribution log required, got %s" % version)
    if args.require_v2 and args.sites_only:
        fail(checks, failures, "schema", "--require-v2 and --sites-only exclude each other")
    if begins and ends and begins[0][0] > ends[0][0]:
        fail(checks, failures, "order", "begin after end")

    seen_order = []
    for (lineno, rid, count) in row_hits:
        if rid not in REQUIRED_IDS:
            fail(checks, failures, "unknown-row",
                 "line %d: unclassified background submission '%s'" %
                 (lineno, rid))
        elif rid in rows:
            fail(checks, failures, "duplicate-row",
                 "line %d: duplicate row '%s'" % (lineno, rid))
        else:
            rows[rid] = count
            seen_order.append((lineno, rid))
    if begins and ends:
        bad = [str(l) for (l, _) in seen_order
               if not (begins[0][0] < l < ends[0][0])]
        if bad:
            fail(checks, failures, "order",
                 "row(s) outside begin/end at line(s) %s" % ",".join(bad))
    missing = [rid for rid in REQUIRED_IDS if rid not in rows]
    if missing:
        # Never fill 0 for a missing counter.
        fail(checks, failures, "missing-row",
             "absent (NOT zero): %s" % ",".join(missing))
    else:
        ok(checks, "row-census", "all %d ids present exactly once" % N_ROWS)

    # ---- mode rules ----
    if mode == "hybrid" and args.expect == "hybrid" and not missing:
        want = [("on12", 1), ("device11", 0), ("unwrap", 0)]
        for rid, val in want:
            if rows[rid] != val:
                fail(checks, failures, "hybrid-rule",
                     "%s=%d want %d" % (rid, rows[rid], val))
        if rows["execute12"] <= 0:
            fail(checks, failures, "hybrid-rule",
                 "execute12=%d want positive" % rows["execute12"])
        # audit present must equal the actual R5NATIVE end presents == retired
        if mend is not None:
            if rows["present"] != mend[1] or mend[1] != mend[2]:
                fail(checks, failures, "hybrid-rule",
                     "present=%d vs R5NATIVE end presents=%d retired=%d" %
                     (rows["present"], mend[1], mend[2]))
        if not any(c["check"] == "hybrid-rule" for c in checks
                   if c["result"] == "fail"):
            ok(checks, "hybrid-rule",
               "on12=1 device11=0 unwrap=0 present=%d=end execute12=%d" %
               (rows["present"], rows["execute12"]))
    elif mode == "r4" and args.expect == "r4" and not missing:
        if rows["device11"] != 1:
            fail(checks, failures, "r4-rule",
                 "device11=%d want 1" % rows["device11"])
        if rows["on12"] != 0:
            fail(checks, failures, "r4-rule",
                 "on12=%d want 0" % rows["on12"])
        # the present counter instruments r5::present only, so ordinary R4
        # legitimately reports present=0 AND execute12=0
        if rows["present"] != 0:
            fail(checks, failures, "r4-rule",
                 "present=%d want 0 (r5::present only)" % rows["present"])
        if rows["execute12"] != 0:
            fail(checks, failures, "r4-rule",
                 "execute12=%d want 0 (no D3D12 execute on R4)" %
                 rows["execute12"])
        if not any(c["check"] == "r4-rule" for c in checks
                   if c["result"] == "fail"):
            ok(checks, "r4-rule", "device11=1 on12=0 present=0 execute12=0")
    elif mode is not None and mode != args.expect and args.expect != "native":
        fail(checks, failures, "mode-mismatch",
             "log mode=%s but --expect %s" % (mode, args.expect))
    # No hardcoded assertions on occq/deferred/query counts: the site rows
    # cannot distinguish "not called" from "not instrumented".

    totals = totals_hits[0][1] if len(totals_hits) == 1 else {}
    if version == 2:
        check_exe(args, checks, failures, lines, begins)
        if args.reconcile is None:
            fail(checks, failures, "reconcile",
                 "%s acceptance needs the CDB log of the same run (--reconcile)" % args.expect)
        check_v2(args, checks, failures, mode, rows, events, totals_hits, totals,
                 hooks_hits, lates, stack_ids, ends, injected, external, diagnostic, present_internal)
        if mode in ("hybrid", "native"):
            check_live_world(checks, failures, lines, events, executed_lines)
        total_exec = sum(n for _, _, n in executed_lines)
        listed = sum(int(e[8]) for e in events if e[2] == "ExecuteCommandList")
        if total_exec != listed:
            fail(checks, failures, "removed-row",
                 "%d ExecuteCommandList calls, %d in the executed-by-owner lines" % (listed, total_exec))
    if args.reconcile is not None:
        if not os.path.isfile(args.reconcile):
            fail(checks, failures, "reconcile", "CDB log not found")
        elif version != 2 or not totals:
            fail(checks, failures, "reconcile", "needs a v=2 log with a total line")
        else:
            ext = reconcile.parse_cdb(read_text(args.reconcile))
            errs = reconcile.compare(ext, totals, rows)
            if mode in ("hybrid", "r4") and not ext["on12_create"] + ext["d3d11_create"]:
                errs.append("no D3D11 device creation breakpoint ever hit")
            if args.expect == "native" or mode == "native":
                # Independent CDB evidence for a native claim: the debugger saw
                # no D3D11 and no D3D11On12 device creation, and the process
                # exited cleanly under it.
                created = ext["on12_create"] + ext["d3d11_create"]
                if created:
                    errs.append("CDB saw %d D3D11/11On12 device creation(s), "
                                "native wants 0" % created)
                if 0 not in ext["exit"]:
                    errs.append("no clean CDB exit record (R5EXT exit=0)")
            if errs:
                fail(checks, failures, "reconcile", "; ".join(errs))
            else:
                ok(checks, "reconcile", "external CDB counts equal in-process totals")

    # ---- optional startup-validator reuse (audit modes; baseline handled above)
    if not args.no_startup and exit_code == 0 and (
            args.expect in ("hybrid", "r4")):
        tmpdir = args.tmpdir or os.environ.get("TMP",
                                               os.environ.get("TEMP", "."))
        rep, err = run_startup(args.log, exit_code,
                               "live" if args.expect == "hybrid" else "r4",
                               tmpdir)
        if err is not None:
            fail(checks, failures, "startup-reuse", err)
        elif rep.get("status") != "pass":
            fail(checks, failures, "startup-reuse",
                 "startup validator status=%s errors=%s" %
                 (rep.get("status"), rep.get("errors")))
        else:
            ok(checks, "startup-reuse",
               "startup.py status=pass (%s)" % rep.get("mode"))
    else:
        skip(checks, "startup-reuse", "--no-startup or n/a")

    if args.startup_json is not None and os.path.isfile(args.startup_json):
        try:
            with open(args.startup_json, "r", encoding="utf-8") as f:
                sj = json.load(f)
            mk = sj.get("markers", {})
            if mend is not None and mk.get("presents") != mend[1]:
                fail(checks, failures, "startup-json",
                     "presents %s != log %d" % (mk.get("presents"), mend[1]))
            else:
                ok(checks, "startup-json", "presents agree")
        except Exception as e:  # noqa: BLE001
            fail(checks, failures, "startup-json", "unreadable: %s" % e)

    verdict = "REJECT" if failures else "ACCEPT" if version == 2 else "ACCEPT-SITES-ONLY"
    report = {"verdict": verdict, "mode": mode, "rows": rows,
              "coverage": "attributed" if version == 2 else "sites-only",
              "external_modules": external, "diagnostic_capture": diagnostic,
              "runtime_swapchain": present_internal.pop("swapchain", 0),
              "present_internal": present_internal,
              "checks": checks, "failures": failures}
    return emit(args, report, 0 if verdict.startswith("ACCEPT") else 1)


def check_live_world(checks, failures, lines, events, executed_lines):
    """Translated queries and command lists in a frame the native renderer draws.

    Every origin counts, tools and drivers included: a query or a list is
    translated work whoever issued it. An executed list is judged by the context
    that recorded it, not by how many lists the capture recorded."""
    worlds = {m.group(1) for m in map(ACTIVE_WORLD_RE.match, lines) if m}
    if len(worlds) != 1:
        fail(checks, failures, "world", "need one R5NATIVE active world=, got %s" % sorted(worlds))
        return
    if worlds != {"static"}:
        ok(checks, "translated-world", "world=%s: the R4 world may use queries and lists" % worlds)
        return
    for (line, family, slot, phase, ctx, thread, view, origin, count, stack) in events:
        if family == "d3d12":
            continue
        where = "line %d: %s %s %s %s %s x%s" % (line, family, slot, phase, ctx, origin, count)
        if slot in QUERY_SLOTS:
            fail(checks, failures, "translated-query", where)
        if slot == "FinishCommandList" and not ctx.startswith("diag"):
            fail(checks, failures, "translated-list", "recorded outside the capture: " + where)
    for line, owner, count in executed_lines:
        if not owner.startswith("diag"):
            fail(checks, failures, "translated-list",
                 "line %d: %d list(s) recorded by %s executed" % (line, count, owner))


def note_external(external, args, kind, name, slot, count):
    """slot None = a D3D12 submission, which no allowance covers."""
    entry = external.setdefault(name, {"kind": kind, "ecl": 0, "slots": {}})
    if slot is None:
        entry["ecl"] += count
        return False
    one = entry["slots"].setdefault(slot, {"count": 0, "allowed": (name, slot) in args.allow_tools})
    one["count"] += count
    return one["allowed"]


def check_exe(args, checks, failures, lines, begins):
    if args.exe is None or not os.path.isfile(args.exe):
        fail(checks, failures, "exe", "--exe must name the executable that ran")
        return
    with open(args.exe, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()[:16]
    m = BEGIN_RE.match(lines[begins[0][0] - 1]) if len(begins) == 1 else None
    if m is None or m.group(3) != digest:
        fail(checks, failures, "exe", "begin line exe=%s, %s is %s" %
             (m.group(3) if m else None, args.exe, digest))
    else:
        ok(checks, "exe", digest)


def check_v2(args, checks, failures, mode, rows, events, totals_hits, totals,
             hooks_hits, lates, stack_ids, ends, injected, external, diagnostic, present):
    before = len(failures)
    if args.expect == "native":
        if mode != "native":
            fail(checks, failures, "native-claim",
                 "log mode=%s is not native; zero imports do not make it so" % mode)
        for rid in ("on12", "device11", "unwrap"):
            if rows.get(rid) != 0:
                fail(checks, failures, "native-claim", "%s=%s want 0" % (rid, rows.get(rid)))
        if totals_hits and totals_hits[0][1].get("ecl_engine", 0) <= 0:
            fail(checks, failures, "native-claim", "no engine submissions")
        if rows.get("present", 0) <= 0:
            fail(checks, failures, "native-claim", "no presents")
        if len(ends) != 1 or ends[0][2] != 0:
            fail(checks, failures, "native-shutdown",
                 "no completed clean shutdown record (end rows=12 dropped=0)")
        elif lates and lates[0][1] != 0:
            fail(checks, failures, "native-shutdown",
                 "%d hooked calls after the block" % lates[0][1])
        else:
            ok(checks, "native-shutdown", "clean shutdown record complete")

    if len(totals_hits) != 1:
        fail(checks, failures, "total", "need exactly one total line, got %d" % len(totals_hits))
    if len(hooks_hits) != 1:
        fail(checks, failures, "hooks", "need exactly one hooks line, got %d" % len(hooks_hits))
    else:
        queue, device12, context, device11, lost = hooks_hits[0][1]
        if lost:
            fail(checks, failures, "hooks", "lost=%d patched slots" % lost)
        if not queue or not device12:
            fail(checks, failures, "hooks", "D3D12 queue/device hooks were never installed")
        if mode in ("hybrid", "r4") and not (context and device11):
            fail(checks, failures, "hooks", "D3D11 hooks were never installed")
    if len(lates) != 1:
        fail(checks, failures, "truncated", "need exactly one late line, got %d" % len(lates))
    elif lates[0][1]:
        fail(checks, failures, "late", "%d hooked calls after the block" % lates[0][1])
    if len(ends) == 1 and ends[0][3] != len(events):
        fail(checks, failures, "removed-row",
             "end says events=%s, log has %d" % (ends[0][3], len(events)))

    sums = {k: 0 for k in ("ecl", "ecl_engine", "ecl_on12", "ecl_untagged", "ecl_foreign",
                           "ecl_tool", "d3d11_imm", "d3d11_def", "d3d11_other", "d3d11_dev",
                           "d3d11_exec", "d3d11_finish", "ecl_replay",
                           "ecl_present", "ecl_driver", "d3d11_diag", "d3d11_tool", "d3d11_driver",
                           "d3d11_present", "d3d11_swapchain")}
    present_submits = 0
    known_stacks = set(stack_ids)
    for (line, family, slot, phase, ctx, thread, view, origin, count, stack) in events:
        count = int(count)
        where = "line %d: %s %s %s %s %s/%s %s x%d" % (
            line, family, slot, phase, ctx, thread, view, origin, count)
        if stack != "-" and stack not in known_stacks:
            fail(checks, failures, "removed-row", "missing stack %s (%s)" % (stack, where))
        if family == "d3d12":
            who, _, lists = origin.partition("/")
            if origin == "replay/debuglayer":
                sums["ecl_replay"] += count
                continue
            sums["ecl"] += count
            if who.startswith("engine:") and who[7:] in ENGINE_SITES and lists == "ours":
                sums["ecl_engine"] += count
                if who == "engine:present":
                    present_submits += count
            elif who == "on12" and lists == "on12":
                sums["ecl_on12"] += count
                if mode == "native" or mode == "r4":
                    fail(checks, failures, "unexpected-submission", where)
            elif who == "present-internal" and lists == "dxgi":
                sums["ecl_present"] += count
            elif who.startswith(("tool:", "driver:")):
                kind, name = who.split(":", 1)
                sums["ecl_" + kind] += count
                note_external(external, args, kind, name, None, count)
                fail(checks, failures, "unattributed-submission", where)
            else:
                key = "ecl_untagged" if who == "untagged" else (
                    "ecl_engine" if who.startswith("engine:") else
                    "ecl_on12" if who == "on12" else "ecl_foreign")
                sums[key] += count
                fail(checks, failures, "unattributed-submission", where)
            continue
        if slot == "ExecuteCommandList":
            sums["d3d11_exec"] += count
        if slot == "FinishCommandList":
            sums["d3d11_finish"] += count
        kind, _, name = origin.partition(":")
        if origin == "present-internal":
            # DXGI's calls on the engine's device inside its Present; counted apart.
            sums["d3d11_present"] += count
            if mode not in ("r4", "hybrid") or args.expect == "native":
                fail(checks, failures, "native-claim" if args.expect == "native" else
                     "unattributed-d3d11", where)
            if family == "d3d11ctx" and ctx != "imm":
                fail(checks, failures, "unattributed-d3d11", "present-internal off the immediate context: " + where)
        elif origin == "runtime-swapchain":
            # DXGI's calls while the engine creates or resizes its swapchain: the
            # R4 device only. Hybrid and native have no D3D11 swapchain.
            sums["d3d11_swapchain"] += count
            if mode != "r4" or args.expect != "r4":
                fail(checks, failures, "native-claim" if args.expect == "native" else
                     "unattributed-d3d11", where)
            if family == "d3d11ctx" and ctx != "imm":
                fail(checks, failures, "unattributed-d3d11",
                     "runtime-swapchain off the immediate context: " + where)
        elif kind in ("tool", "driver") and name.endswith(".dll"):
            # Overlay and driver modules: counted apart, accepted only by name.
            sums["d3d11_" + kind] += count
            if not note_external(external, args, kind, name, slot, count):
                fail(checks, failures, "unattributed-d3d11", where)
        else:
            if family == "d3d11dev":
                sums["d3d11_dev"] += count
            elif ctx == "imm":
                sums["d3d11_imm"] += count
            elif ctx.startswith("def"):
                sums["d3d11_def"] += count
            elif ctx.startswith("diag"):
                sums["d3d11_diag"] += count
                diagnostic[ctx] = diagnostic.get(ctx, 0) + count
                if "%s/%s" % (phase, view) not in args.diag or thread != "main":
                    fail(checks, failures, "diagnostic",
                         "no capture requested there (--diag): " + where)
            else:
                sums["d3d11_other"] += count
                fail(checks, failures, "unattributed-d3d11", "unregistered context: " + where)
            # runtime:dxgi.dll is a DXGI call made outside an engine Present: unattributed.
            attributed = (origin == "engine" or origin in TOOLS_IN_PROCESS
                          or (origin.startswith("runtime:") and origin != "runtime:dxgi.dll")
                          or (origin == "on12" and mode == "hybrid"))
            if not attributed:
                fail(checks, failures, "unattributed-d3d11", where)
        if mode == "native" and origin not in TOOLS_IN_PROCESS:
            fail(checks, failures, "native-claim", "translated D3D11 work: " + where)
    if sums["ecl_replay"] > sums["ecl"]:
        fail(checks, failures, "unattributed-submission",
             "%d debug-layer replays for %d submissions" % (sums["ecl_replay"], sums["ecl"]))
    present.update(ecl=sums["ecl_present"], d3d11=sums["d3d11_present"], swapchain=sums["d3d11_swapchain"])
    # DXGI submits once or twice per present depending on the display state,
    # plus one at startup.
    limit = 2 * rows.get("present", 0) + 1
    if sums["ecl_present"] > limit:
        fail(checks, failures, "present-internal",
             "%d present-internal submissions for %s presents, at most %d" %
             (sums["ecl_present"], rows.get("present"), limit))
    for key, value in sums.items():
        if totals and totals.get(key, 0 if key in ("ecl_replay", "d3d11_present", "d3d11_swapchain") else None) != value:
            fail(checks, failures, "removed-row",
                 "%s: total line says %s, events sum to %d" % (key, totals.get(key), value))
    if mode == "hybrid":
        if sums["ecl_on12"] <= 0:
            fail(checks, failures, "required-row", "hybrid run without any observed 11On12 submission")
        if present_submits != rows.get("execute12"):
            fail(checks, failures, "required-row",
                 "engine:present submissions %d != execute12 row %s" %
                 (present_submits, rows.get("execute12")))
    if mode in ("hybrid", "r4") and not (sums["d3d11_imm"] and sums["d3d11_dev"]):
        fail(checks, failures, "required-row", "no D3D11 context/device events on a D3D11 run")
    if injected:
        ok(checks, "injected", "bg_submit=%s d3d11_call=%s query=%s deferred_list=%s (detection "
           "must come from the rows)" % injected[0][1:])
    if len(failures) == before:
        ok(checks, "attribution", "ecl=%d all attributed, d3d11 imm=%d def=%d dev=%d" %
           (sums["ecl"], sums["d3d11_imm"], sums["d3d11_def"], sums["d3d11_dev"]))


def emit(args, report, rc):
    out = json.dumps(report, indent=2)
    if args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write(out + "\n")
    print(out)
    listed = ",".join(
        "%s(%s)[%s]" % (n, e["kind"], ";".join(
            ["%s=%d%s" % (s, v["count"], "" if v["allowed"] else " REFUSED")
             for s, v in sorted(e["slots"].items())]
            + (["D3D12=%d REFUSED" % e["ecl"]] if e["ecl"] else [])))
        for n, e in sorted(report.get("external_modules", {}).items()))
    shown = report.get("present_internal", {})
    print("%s mode=%s rows=%d failures=%d external=%s diagnostic=%d present_internal=%d+%d runtime_swapchain=%d" %
          (report["verdict"], report.get("mode"), len(report.get("rows", {})),
           len(report.get("failures", [])), listed or "none",
           sum(report.get("diagnostic_capture", {}).values()),
           shown.get("ecl", 0), shown.get("d3d11", 0), report.get("runtime_swapchain", 0)))
    return rc


if __name__ == "__main__":
    sys.exit(main())
