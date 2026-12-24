#!/usr/bin/env python3
"""D3D12 debug-layer message gate for N8 M2 2H.

Author - GLM 5.3 Flash (worker Z, T3 Code) - 22 December 2026.

Parses the per-message diagnostics the engine writes into the game log and
judges one run:

* native shutdown emits ``R5NINFO severity=<0..4> id=<n> <text>`` per stored
  message plus ``R5NATIVE debug=<0|1> errors=<n> warnings=<n>`` (or
  ``R5NATIVE error=diagnostics hr=... errors= warnings= discarded=``);
* hybrid/compat shutdown emits ``R5INFO ...`` plus
  ``R5DEBUG enabled= errors= warnings=``.

Severity map (SDK 10.0.26100.0 D3D12_MESSAGE_SEVERITY): 0 CORRUPTION,
1 ERROR, 2 WARNING, 3 INFO, 4 MESSAGE. Only 0-2 are counted.

Gate (required-run verdict):
* the debug layer must be active and the log must be retained
  (``--retain`` copies it to an evidence directory with a SHA-256 manifest);
* the summary must match the actual per-message counts (a lying summary fails);
* zero CORRUPTION/ERROR messages, always;
* zero WARNING messages (the brief forbids suppression filters: any warning
  fails, and the engine must not suppress or lower severity either);
* zero discarded messages.

Modes:
* default: positive. ``ACCEPT`` (exit 0) only when the gate passes.
* ``--negative --inject <id>``: the negative control. The injected WARNING id
  must appear as severity 2, and the run must violate the gate; exit 0 means
  the negative behaved as expected.

Native claim and teardown:
* a log that says ``mode=native`` needs the native ``R5NATIVE debug=`` summary;
  a hybrid-style ``R5DEBUG`` line does not satisfy it;
* a native summary also needs ``R5NATIVE teardown complete=1 refs=0 errors=0
  warnings=0``: the engine's check of the release itself;
* the debugger log (``--cdb``, by default ``cdb.log`` next to the game log)
  must hold no ``D3D12``/``DXGI`` CORRUPTION, ERROR or WARNING line, which is
  where the runtime reports live objects at process exit.

Usage:
  py -3 tools/renderer_research/audit/debug_layer_check.py --log <game.log> `
      [--cdb <cdb.log>] [--retain <evidence-dir>] [--negative --inject 9001] [--output <report.json>]

Exit codes: 0 = ACCEPT / negative behaved as expected, 1 = REJECT, 2 = bad input.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import sys

PREFIX = r"(?:\[[^\]\r\n]*\]\s*)*"
INFO_RE = re.compile(
    PREFIX + r"(R5NINFO|R5INFO) severity=(\d+) id=(\d+) ?(.*)$")
NATIVE_SUMMARY_RE = re.compile(
    PREFIX + r"R5NATIVE debug=(\d) errors=(\d+) warnings=(\d+)\s*$")
NATIVE_ERROR_RE = re.compile(
    PREFIX + r"R5NATIVE error=diagnostics hr=0x([0-9a-f]+) errors=(\d+) "
             r"warnings=(\d+) discarded=(\d+)\s*$")
COMPAT_SUMMARY_RE = re.compile(
    PREFIX + r"R5DEBUG enabled=(\d) errors=(\d+) warnings=(\d+)\s*$")
NATIVE_CLAIM_RE = re.compile(r"R5NATIVE active=\S+ .*\bmode=native\b")
TEARDOWN_RE = re.compile(
    PREFIX + r"R5NATIVE teardown complete=(\d) refs=(\d+) errors=(\d+) "
             r"warnings=(\d+)\s*$")
TEARDOWN_INFO_RE = re.compile(
    PREFIX + r"R5NINFO teardown severity=(\d+) id=(\d+) ?(.*)$")
# Not anchored: the debuggee's output shares the file with the debugger's.
CDB_RE = re.compile(r"(D3D12|DXGI) (CORRUPTION|ERROR|WARNING): (.*)")
SEVERITY_NAMES = {0: "CORRUPTION", 1: "ERROR", 2: "WARNING", 3: "INFO",
                  4: "MESSAGE"}


def parse_log(path):
    """Returns (groups, summary, problems) where groups is keyed by
    (prefix, severity, id)."""
    groups = {}
    summary = {"kind": None, "enabled": None, "errors": None,
               "warnings": None, "discarded": None, "hr": None,
               "native_claim": False, "teardown": None,
               "summaries": 0, "teardowns": 0, "teardown_messages": []}
    with open(path, "rb") as f:
        text = f.read().decode("utf-8", errors="replace")
    for line in text.splitlines():
        if NATIVE_CLAIM_RE.search(line):
            summary["native_claim"] = True
        m = TEARDOWN_INFO_RE.match(line)
        if m:
            severity, ident, description = m.groups()
            if int(severity) <= 2:
                summary["teardown_messages"].append(
                    [int(severity), int(ident), description[:200]])
            continue
        m = TEARDOWN_RE.match(line)
        if m:
            summary["teardowns"] += 1
            summary["teardown"] = dict(zip(
                ("complete", "refs", "errors", "warnings"), map(int, m.groups())))
            continue
        m = INFO_RE.match(line)
        if m:
            prefix, severity, ident, description = m.groups()
            key = (prefix, int(severity), int(ident))
            g = groups.setdefault(key, {"count": 0, "first": description[:200]})
            g["count"] += 1
            continue
        m = NATIVE_SUMMARY_RE.match(line)
        if m:
            summary["summaries"] += 1
            summary.update(kind="native", enabled=int(m.group(1)),
                           errors=int(m.group(2)), warnings=int(m.group(3)))
            continue
        m = NATIVE_ERROR_RE.match(line)
        if m:
            summary["summaries"] += 1
            summary.update(kind="native", enabled=1, hr=m.group(1),
                           errors=int(m.group(2)), warnings=int(m.group(3)),
                           discarded=int(m.group(4)))
            continue
        m = COMPAT_SUMMARY_RE.match(line)
        if m:
            summary["summaries"] += 1
            summary.update(kind="compat", enabled=int(m.group(1)),
                           errors=int(m.group(2)), warnings=int(m.group(3)))
    return groups, summary, []


def parse_cdb(path):
    """D3D12/DXGI corruption, error and warning lines of the debugger log."""
    with open(path, "rb") as f:
        text = f.read().decode("utf-8", errors="replace")
    return ["%s %s: %s" % m.groups() for m in map(CDB_RE.search, text.splitlines()) if m]


def counts(groups, severities=(0, 1, 2)):
    return sum(g["count"] for (prefix, severity, ident), g in groups.items()
               if severity in severities)


def retain_log(path, directory):
    """Copy the log into the evidence dir; returns (name, sha256, error)."""
    try:
        os.makedirs(directory, exist_ok=True)
    except OSError as e:
        return None, None, "retain dir %s unusable: %s" % (directory, e)
    base = os.path.basename(path)
    name = base[:-4] if base.lower().endswith(".log") else base
    target = os.path.join(directory, "debug-layer", name + ".log")
    try:
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(path, target)
        with open(target, "rb") as f:
            digest = hashlib.sha256(f.read()).hexdigest()
        with open(target + ".sha256", "w", encoding="utf-8") as f:
            f.write("%s  %s\n" % (digest, os.path.basename(target)))
    except OSError as e:
        return None, None, "retain failed: %s" % e
    return os.path.basename(target), digest, None


def judge(args, groups, summary, cdb=None):
    checks = []

    def ok(name, detail):
        checks.append({"check": name, "result": "pass", "detail": detail})

    # "injected" marks a failure that the negative control's own warning
    # explains; any other failure means the run was not otherwise clean.
    def fail(name, detail, injected=False):
        checks.append({"check": name, "result": "fail", "detail": detail,
                       "injected": injected})

    inject_id = args.inject if args.negative else None
    hits = sum(g["count"] for (prefix, severity, ident), g in groups.items()
               if severity == 2 and ident == inject_id)

    if summary["kind"] is None:
        fail("summary", "no R5NATIVE debug= / R5NATIVE error=diagnostics / "
                        "R5DEBUG enabled= line; the debug log was not retained")
    elif not summary["enabled"]:
        fail("summary", "debug layer was not active (enabled=0)")
    else:
        ok("summary", "debug layer active (%s)" % summary["kind"])

    if summary["summaries"] > 1:
        fail("summary", "%d debug summary lines, expected exactly one" %
             summary["summaries"])
    if summary["teardowns"] > 1:
        fail("teardown", "%d teardown lines, expected exactly one" %
             summary["teardowns"])
    if summary["teardown_messages"]:
        severity, ident, description = summary["teardown_messages"][0]
        fail("teardown", "%d teardown messages, first: %s id=%d %s" %
             (len(summary["teardown_messages"]), SEVERITY_NAMES[severity],
              ident, description))

    if summary["native_claim"] and summary["kind"] != "native":
        fail("summary", "the log claims mode=native but has no R5NATIVE "
                        "debug summary")
    if summary["kind"] == "native" or summary["native_claim"]:
        t = summary["teardown"]
        if t is None:
            fail("teardown", "no R5NATIVE teardown line")
        elif t != {"complete": 1, "refs": 0, "errors": 0, "warnings": 0}:
            fail("teardown", "complete=%(complete)d refs=%(refs)d "
                             "errors=%(errors)d warnings=%(warnings)d" % t)
        else:
            ok("teardown", "released with no live object and no message")
    if cdb is None:
        checks.append({"check": "cdb", "result": "not-checked",
                       "detail": "no CDB log: exit-time live objects were not checked"})
    elif cdb:
        mine = "#%s:" % inject_id
        other = [line for line in cdb if inject_id is None or mine not in line]
        fail("cdb", "%d D3D12/DXGI lines, first: %s" %
             (len(cdb), (other or cdb)[0][:200]), injected=not other)

    if summary["kind"] == "native" and summary["hr"] is not None:
        # A stored warning alone makes the engine report its diagnostics as
        # failed, so the negative control always produces this line.
        fail("summary", "diagnostics FAILED hr=0x%s discarded=%s" %
             (summary["hr"], summary["discarded"]),
             injected=hits > 0 and summary["errors"] == 0 and
             summary["warnings"] == hits and not summary["discarded"])
    if summary.get("discarded"):
        fail("discarded", "%d messages lost to the message-count limit" %
             summary["discarded"])

    actual_errors = counts(groups, (0, 1))
    actual_warnings = counts(groups, (2,))
    if summary["kind"] is not None:
        if summary["errors"] != actual_errors:
            fail("summary", "summary errors=%s, log has %d" %
                 (summary["errors"], actual_errors))
        if summary["warnings"] != actual_warnings:
            fail("summary", "summary warnings=%s, log has %d" %
                 (summary["warnings"], actual_warnings))
        if not any(c["check"] == "summary" for c in checks):
            ok("summary", "counts agree: errors=%d warnings=%d" %
               (actual_errors, actual_warnings))

    if actual_errors:
        for (prefix, severity, ident), g in sorted(groups.items()):
            if severity in (0, 1):
                fail("errors", "%s %s id=%d x%d %s" %
                     (prefix, SEVERITY_NAMES.get(severity, severity), ident,
                      g["count"], g["first"]))

    for (prefix, severity, ident), g in sorted(groups.items()):
        if severity == 2:
            fail("warnings", "%s WARNING id=%d x%d %s" %
                 (prefix, ident, g["count"], g["first"]),
                 injected=ident == inject_id)
    if not actual_warnings and not actual_errors:
        ok("warnings", "zero warnings and errors")

    injected = None
    if args.negative:
        if args.inject is None:
            fail("negative", "--negative needs --inject <id>")
        else:
            injected = int(args.inject)
            hits = groups.get(("R5NINFO", 2, injected)) or \
                groups.get(("R5INFO", 2, injected))
            if not hits:
                fail("negative", "injected WARNING id=%d not detected" %
                     injected)
            else:
                ok("negative", "injected WARNING id=%d detected x%d" %
                   (injected, hits["count"]))

    gate_violations = [c for c in checks
                       if c["result"] == "fail" and c["check"] != "negative"]
    if args.negative:
        detected = any(c["check"] == "negative" and c["result"] == "pass"
                       for c in checks)
        if not detected:
            fail("negative", "the injected warning was not detected")
        if not gate_violations:
            fail("negative", "the negative run PASSED the gate; injection "
                             "detection does not work")
        others = [c for c in gate_violations if not c["injected"]]
        if others:
            fail("negative", "%d violations besides the injected warning" %
                 len(others))
        verdict = "NEGATIVE-OK" if (detected and gate_violations and not others) \
            else "NEGATIVE-FAIL"
        rc = 0 if verdict == "NEGATIVE-OK" else 1
    else:
        verdict = "REJECT" if gate_violations else "ACCEPT"
        rc = 1 if gate_violations else 0
    report = {
        "verdict": verdict,
        "groups": [{"prefix": p, "severity": s,
                    "severity_name": SEVERITY_NAMES.get(s, s), "id": i,
                    "count": g["count"], "first": g["first"]}
                   for (p, s, i), g in sorted(groups.items())],
        "summary": summary,
        "checks": checks,
        "failures": ["%s: %s" % (c["check"], c["detail"])
                     for c in gate_violations],
    }
    return report, rc


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--log", required=True, help="game.log of the run")
    ap.add_argument("--cdb", help="debugger log of the run; default: cdb.log "
                                  "next to --log, when there is one")
    ap.add_argument("--retain", help="evidence dir; the log is copied under "
                                     "debug-layer/ with a SHA-256 manifest")
    ap.add_argument("--negative", action="store_true",
                    help="negative control: expect the injected warning and a "
                         "gate violation")
    ap.add_argument("--inject", type=int,
                    help="the injected WARNING message id")
    ap.add_argument("--output", help="write the JSON report here")
    args = ap.parse_args(argv)
    if not os.path.isfile(args.log):
        print("log not found: %s" % args.log)
        return 2
    groups, summary, _ = parse_log(args.log)
    cdb_path = args.cdb
    if cdb_path is None:
        sibling = os.path.join(os.path.dirname(os.path.abspath(args.log)), "cdb.log")
        cdb_path = sibling if os.path.isfile(sibling) else None
    elif not os.path.isfile(cdb_path):
        print("cdb log not found: %s" % cdb_path)
        return 2
    report, rc = judge(args, groups, summary,
                       parse_cdb(cdb_path) if cdb_path else None)
    report["cdb"] = cdb_path
    report["cdb_checked"] = cdb_path is not None
    if args.retain:
        name, digest, err = retain_log(args.log, args.retain)
        report["retained"] = ({"file": name, "sha256": digest} if not err
                              else {"error": err})
        if err:
            report["failures"].append("retain: " + err)
            if report["verdict"] in ("ACCEPT", "NEGATIVE-OK"):
                report["verdict"] = "REJECT" if not args.negative else \
                    "NEGATIVE-FAIL"
                rc = 1
    out = json.dumps(report, indent=2)
    if args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write(out + "\n")
    print(out)
    print("%s%s groups=%d errors=%d warnings=%d failures=%d" %
          (report["verdict"],
           "" if cdb_path else " (no CDB log: exit-time live objects not checked)", len(report["groups"]),
           counts(groups, (0, 1)), counts(groups, (2,)),
           len(report["failures"])))
    return rc


if __name__ == "__main__":
    sys.exit(main())
