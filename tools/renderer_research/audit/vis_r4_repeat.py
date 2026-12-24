#!/usr/bin/env python3
"""R4-repeat mode beside vis_compare.py: one native hybrid run against two or
more R4 runs of the same build and inputs. vis_compare.py keeps the exact gate;
this tool prints its output unchanged and then judges one narrow exception.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.
-r5_native_only acceptance - Claude Sonnet 5.6 (W2) - 23 December 2026.

  py -3 vis_r4_repeat.py --r4 <run dir> <run dir> [...] --hybrid <run dir> [--expect-views 288] [--out J]

Exception (owner decision: R4 disagreeing with itself), all of:

| Bound | Rule |
|---|---|
| Field | main view "dynamic" (ordered count:digest) or "particles" (count) only |
| R4 varies | the R4 runs produced two or more values at that view and field |
| Observed | the hybrid value equals one whole R4 value at the same view and field |

static, lights, sun, local and every pip view keep vis_compare's rules, against
EVERY R4 run, so the choice of R4 runs cannot hide one of them. No numeric
slack. Every raw difference is reported, with the R4 runs that cover it.

A run directory holds game.log, args.txt, hashes.json, exit.txt and one
*.route.csv. Inputs are rejected (no exception applied) unless:

| Input | Rule |
|---|---|
| R4 runs | at least two, different directories, log contents and launches |
| exit.txt | 0 |
| hashes.json | same file names and SHA-256 in every run, including exe, imr, sav, ltx |
| route | same *.route.csv SHA-256 in every run |
| args.txt | matches the log's CommandLine; R4 runs equal except the capture
  directories (frame lists must be equal); hybrid equal to R4 apart from
  -r4, -r4_attach_dump_*, -r5_native, -r5_native_only and -level_* |
| native cutover | -r5_native_only (the D3D12-only candidate) is allowed on the
  R5 run only, never on R4; it must agree with the log: mode=native if and only
  if the flag is present |
| -r5_sfresh | the same in every run, in args and in every face row |
| negative controls | no -r5_somit, -r5_vis_digest_neg, neg=1 or omit row |
| rows | the views are exactly the route's play frames, --expect-views main
  views, each once; every shadow row has its face row with seq 0..n-1; sun
  labels equal across runs; every -r5_vis_ids frame has item rows that match
  its graphs' counts; no R5VIS row that does not parse |

Exit codes: 0 = no difference, or only covered ones; 1 = uncovered difference;
2 = inputs rejected.
"""

import argparse
import csv
import hashlib
import io
import json
import os
import re
import sys
from collections import Counter

import caster_account
import vis_compare

EXCUSABLE = ("dynamic", "particles")
DIRECTORY_FLAGS = ("-r4_attach_dump_dir", "-level_live_dir", "-level_ui_dir")
NEGATIVE_FLAGS = ("-r5_somit", "-r5_vis_digest_neg")


class Rejected(Exception):
    pass


def split_args(text):
    """[(flag, values)] in order."""
    out = []
    for token in text.split():
        if token.startswith("-") or not out:
            out.append((token, []))
        else:
            out[-1][1].append(token)
    return [(flag, tuple(values)) for flag, values in out]


def repeat_key(args):
    return [(f, ("<dir>",) if f in DIRECTORY_FLAGS else v) for f, v in args]


def shared_key(args):
    """What R4 and hybrid must have in common."""
    return [(f, v) for f, v in args
            if not (f in ("-r4", "-r5_native", "-r5_native_only") or f.startswith(("-r4_attach_dump_", "-level_")))]


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read(run, name):
    try:
        with open(os.path.join(run, name), "rb") as f:
            return f.read()
    except OSError:
        raise Rejected("%s: missing or unreadable %s" % (run, name))


def load(run):
    """One run directory; raises Rejected only when it cannot be read at all.
    Problems of a readable run are collected in r["problems"]."""
    log = read(run, "game.log")
    text = log.decode("utf-8", errors="replace")
    r = {"run": run, "path": os.path.realpath(run), "log_sha": sha256(log), "text": text, "problems": []}
    bad = r["problems"].append
    if read(run, "exit.txt").strip() != b"0":
        bad("exit.txt is not 0")
    try:
        entries = json.loads(read(run, "hashes.json").decode("utf-8-sig"))
        entries = entries if isinstance(entries, list) else [entries]
        r["hashes"] = {e["Path"].replace("\\", "/").rsplit("/", 1)[-1].lower(): e["Hash"].lower() for e in entries}
    except (ValueError, KeyError, TypeError, AttributeError):
        r["hashes"] = {}
        bad("hashes.json does not parse")
    for suffix in (".exe", ".imr", ".sav", ".ltx"):
        if not any(name.endswith(suffix) for name in r["hashes"]):
            bad("hashes.json has no %s input" % suffix)
    line = read(run, "args.txt").decode("utf-8-sig", errors="replace").strip()
    r["args"] = split_args(line)
    command = re.search(r"^.*CommandLine: \[.*$", text, re.M)
    if not line or not command or line not in command[0]:
        bad("args.txt does not match the CommandLine of game.log")
    r["launch"] = command[0] if command else ""
    routes = [n for n in os.listdir(run) if n.endswith(".route.csv")]
    r["route_sha"], r["route_plays"] = None, set()
    if len(routes) != 1:
        bad("%d *.route.csv files, need 1" % len(routes))
    else:
        route = read(run, routes[0])
        r["route_sha"] = sha256(route)
        rows = csv.DictReader(io.StringIO(route.decode("utf-8", errors="replace")))
        try:
            r["route_plays"] = {int(row["play_frame"]) for row in rows} - {-1}
        except (KeyError, TypeError, ValueError):
            bad("route csv has no usable play_frame column")
    r["views"] = vis_compare.parse(text)[0]
    r["graphs"] = caster_account.parse(text)
    return r


def flags(r):
    return {f for f, _ in r["args"]}


def check_rows(r, expect_views):
    bad = r["problems"].append
    for flag in NEGATIVE_FLAGS:
        if flag in flags(r):
            bad("negative control: %s" % flag)
    if re.search(r"R5VIS omit |R5VIS experiment \S+ omit=(?!-:)|R5VIS view .* neg=1\s*$", r["text"], re.M):
        bad("negative control: the log has an omit row, omit target or neg=1")
    for kind, pattern in (("view", vis_compare.VIEW), ("shadow", vis_compare.SHADOW),
                          ("face", caster_account.FACE), ("item", caster_account.ITEM)):
        broken = sum(1 for line in r["text"].splitlines()
                     if "R5VIS %s " % kind in line and not pattern.search(line))
        if broken:
            bad("%d R5VIS %s rows do not parse" % (broken, kind))
    views = r["views"]
    main = {play for play, name in views if name == "main"}
    if len(main) != expect_views:
        bad("%d main views, expected %d" % (len(main), expect_views))
    if main != r["route_plays"]:
        bad("main views are not the route's play frames (%d missing, %d extra)"
            % (len(r["route_plays"] - main), len(main - r["route_plays"])))
    twice = [k for k, v in views.items() if len(v["static"]) != 1]
    if twice:
        bad("%d views have more than one view row, first %s" % (len(twice), sorted(twice)[0]))
    want_sfresh = "1" if "-r5_sfresh" in flags(r) else "0"
    for key, graphs in sorted(r["graphs"].items()):
        shadows = graphs[1:]
        seqs = sorted(g.face.get("seq", "") for g in shadows)
        if seqs != sorted(str(i) for i in range(len(shadows))):
            bad("view %s: face rows are missing or repeated" % (key,))
            break
        if any(g.face.get("sfresh") != want_sfresh for g in shadows):
            bad("view %s: a face row's sfresh disagrees with args.txt" % (key,))
            break
    wanted = []
    for flag, values in r["args"]:
        if flag == "-r5_vis_ids" and values:
            wanted += [int(p) for p in values[0].split(",") if p.isdigit()]
    with_items = caster_account.item_plays(r["graphs"])
    for play in wanted:
        if play in r["route_plays"] and (play, "main") not in with_items:
            bad("no item rows for -r5_vis_ids frame %d" % play)
    for key in sorted(with_items):
        for g in r["graphs"][key]:
            for kind in ("static", "dynamic"):
                got = sum(g.listed[kind].values())
                if got != g.count(kind):
                    bad("view %s %s: %d %s item rows for count %d" % (key, g.label, got, kind, g.count(kind)))
                    return


def check_identity(r4, hybrid):
    """Problems that concern several runs together."""
    out = []
    if len(r4) < 2:
        out.append("need at least two R4 runs, got %d" % len(r4))
    for what in ("path", "log_sha", "launch"):
        if len({r[what] for r in r4}) != len(r4):
            out.append("R4 runs are not distinct (same %s)" % what)
            break
    first = r4[0]
    for r in r4:
        if ("-r4" not in flags(r) or flags(r) & {"-r5_native", "-r5_native_only"}
                or "R5NATIVE active=" in r["text"]):
            out.append("%s is not an R4 run" % r["run"])
    if "-r5_native" not in flags(hybrid) or "-r4" in flags(hybrid) or "R5NATIVE active=" not in hybrid["text"]:
        out.append("%s is not a native hybrid run" % hybrid["run"])
    native_log = bool(re.search(r"R5NATIVE active=.*\bmode=native\b", hybrid["text"]))
    if native_log != ("-r5_native_only" in flags(hybrid)):
        out.append("%s: -r5_native_only and the log's R5NATIVE mode disagree" % hybrid["run"])
    for r in r4[1:] + [hybrid]:
        if r["hashes"] != first["hashes"]:
            names = sorted(k for k in set(r["hashes"]) | set(first["hashes"])
                           if r["hashes"].get(k) != first["hashes"].get(k))
            out.append("%s: other build or inputs than %s (%s)" % (r["run"], first["run"], ", ".join(names)))
        if r["route_sha"] != first["route_sha"]:
            out.append("%s: other route SHA-256 than %s" % (r["run"], first["run"]))
        if ("-r5_sfresh" in flags(r)) != ("-r5_sfresh" in flags(first)):
            out.append("%s: -r5_sfresh and normal runs are never pooled" % r["run"])
    for r in r4[1:]:
        if repeat_key(r["args"]) != repeat_key(first["args"]):
            out.append("%s: other flags than %s" % (r["run"], first["run"]))
    if shared_key(hybrid["args"]) != shared_key(first["args"]):
        out.append("%s: other shared flags than %s" % (hybrid["run"], first["run"]))
    labels = [{key: Counter(g.label for g in graphs if g.label.startswith("sun"))
               for key, graphs in r["graphs"].items()} for r in r4 + [hybrid]]
    for r, found in zip(r4[1:] + [hybrid], labels[1:]):
        if found != labels[0]:
            out.append("%s: sun cascade rows differ in number from %s" % (r["run"], first["run"]))
    return out


def differences(r4, hybrid):
    """vis_compare's own rules, view by view (compare() keeps only 20 rows)."""
    out = []
    for i, r in enumerate(r4):
        for key in sorted(set(r["views"]) & set(hybrid["views"])):
            report = vis_compare.compare({key: r["views"][key]}, {key: hybrid["views"][key]})
            for d in report["differences"]:
                out.append(dict(d, run=i))
    return out


def judge(r4, hybrid, raw, apply_exception):
    """One row per (view, field) that differs from any R4 run."""
    rows = {}
    for d in raw:
        rows.setdefault((d["view"], d["field"]), []).append(d)
    out = []
    for (key, field), found in sorted(rows.items()):
        row = {"view": key, "field": field, "differs_from": [r4[d["run"]]["run"] for d in found],
               "covered": False, "covered_by": [], "r4": {}, "hybrid": None}
        if field == "local" and "r4_only" in found[0]:
            row["r4"] = {r4[d["run"]]["run"]: d["r4_only"] for d in found}
        else:
            values = {r["run"]: r["views"][key][field] for r in r4}
            row["r4"], row["hybrid"] = values, hybrid["views"][key][field]
            if apply_exception and key[1] == "main" and field in EXCUSABLE:
                observed = {json.dumps(v) for v in values.values()}
                by = [run for run, v in values.items() if v == row["hybrid"]]
                if len(observed) > 1 and by:
                    row["covered"], row["covered_by"] = True, by
        out.append(row)
    return out


def evaluate(r4_dirs, hybrid_dir, expect_views=288):
    r4 = [load(run) for run in r4_dirs]
    hybrid = load(hybrid_dir)
    rejected = []
    for r in r4 + [hybrid]:
        check_rows(r, expect_views)
        rejected += ["%s: %s" % (r["run"], p) for p in r["problems"]]
    rejected += check_identity(r4, hybrid)
    raw = differences(r4, hybrid)
    rows = judge(r4, hybrid, raw, not rejected)
    variation = Counter()
    for key in set.intersection(*(set(r["views"]) for r in r4)):
        for field in ("static", "dynamic", "lights", "particles", "sun", "local"):
            seen = {json.dumps(sorted(r["views"][key][field].items()) if field == "sun" else
                               sorted(r["views"][key][field])) for r in r4}
            if len(seen) > 1:
                variation[field] += 1
    uncovered = [r for r in rows if not r["covered"]]
    verdict = ("REJECTED" if rejected else "DIFFERENT" if uncovered else
               "EQUAL_WITH_R4_REPEAT" if rows else "EQUAL")
    return {"verdict": verdict, "rejected": rejected, "r4_runs": [r["run"] for r in r4],
            "hybrid_run": hybrid["run"], "expect_views": expect_views,
            "build": next((h for n, h in r4[0]["hashes"].items() if n.endswith(".exe")), None),
            "route_sha": r4[0]["route_sha"], "sfresh": "-r5_sfresh" in flags(r4[0]),
            "r4_self_variation_views": dict(sorted(variation.items())),
            "covered": dict(sorted(Counter(r["field"] for r in rows if r["covered"]).items())),
            "uncovered": dict(sorted(Counter(r["field"] for r in uncovered).items())), "rows": rows}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--r4", nargs="+", required=True, help="R4 run directories, at least two")
    ap.add_argument("--hybrid", required=True, help="native hybrid run directory")
    ap.add_argument("--expect-views", type=int, default=288)
    ap.add_argument("--out", default=None, help="write the report with every raw row as JSON")
    ap.add_argument("--list", type=int, default=10, help="uncovered rows to print")
    args = ap.parse_args(argv)
    for run in args.r4:
        print("== exact gate (vis_compare.py): %s against %s" % (run, args.hybrid))
        sys.stdout.flush()
        vis_compare.main(["--r4", os.path.join(run, "game.log"), "--hybrid",
                          os.path.join(args.hybrid, "game.log"), "--expect-views", str(args.expect_views)])
    try:
        report = evaluate(args.r4, args.hybrid, args.expect_views)
    except (Rejected, OSError) as e:
        print("== R4 repeat\nREJECTED %s" % e)
        return 2
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
    print("== R4 repeat")
    shown = {k: v for k, v in report.items() if k != "rows"}
    print(json.dumps(shown, indent=1))
    for r in [r for r in report["rows"] if r["covered"]]:
        print("covered %s %s hybrid=%s by %s" % (r["view"], r["field"], r["hybrid"], ", ".join(r["covered_by"])))
    for r in [r for r in report["rows"] if not r["covered"]][:args.list]:
        print("uncovered %s %s differs from %s" % (r["view"], r["field"], ", ".join(r["differs_from"])))
    print("%s covered=%d uncovered=%d" % (report["verdict"], sum(report["covered"].values()),
                                          sum(report["uncovered"].values())))
    return {"REJECTED": 2, "DIFFERENT": 1}.get(report["verdict"], 0)


if __name__ == "__main__":
    sys.exit(main())
