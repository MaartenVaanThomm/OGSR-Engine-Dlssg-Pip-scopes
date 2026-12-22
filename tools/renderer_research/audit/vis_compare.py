#!/usr/bin/env python3
"""Compares -r5_vis_digest lines of two runs: R4 against native hybrid, or two
runs of one renderer.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

  py -3 vis_compare.py --r4 <game.log> --hybrid <game.log> [--min-views N] [--items OUT.json]

Views are matched by (replay play index, main|pip). Compared for each:

| List | Rule |
|---|---|
| static, dynamic, lights, particle count | equal, in order |
| sun cascades | equal per cascade label, in emitted order. The order of the lines
  of different cascades is thread completion order (MT sun) and is not compared |
| local light graphs | R4 subset of hybrid as a multiset: R4 builds them on
  worker threads, so their order is scheduling, and it drops lights by occlusion
  query. With --exact: equal, in emitted order (hybrid's harvest is serial) |
| other shadow graphs (rain) | R4 only, not compared |

For R4 against hybrid a view present in one log only is counted, not failed,
unless --expect-views N is given: then any one-sided view fails, and so does any
other number of common views (a truncated run on both sides). Use it for a full
run.

Two logs of one renderer (both or neither with an R5NATIVE active line) must not
have one-sided views. --items compares the -r5_vis_ids lines; any difference
there fails. A DIFFERENT verdict is never waived: for R4 against hybrid the
report also says which differing fields are the known inherited caster gap
(D:/N8M2/C/VIS-D.md) and which are not.

Exit codes: 0 = equal, 1 = difference or too few common views, 2 = bad input.
"""

import argparse
import json
import re
import sys
from collections import Counter

VIEW = re.compile(r"R5VIS view play=(\d+) frame=\d+ view=(main|pip) static=(\S+) dynamic=(\S+) "
                  r"lights=(\S+) particles=(\d+) neg=([01])\s*$")
SHADOW = re.compile(r"R5VIS shadow play=(\d+) view=(main|pip) id=(\S+) n=(\d+) h=([0-9a-f]+)"
                    r"(?: s=(\d+):([0-9a-f]+) d=(\d+):([0-9a-f]+))?\s*$")
ITEM = re.compile(r"R5VIS item play=(\d+) view=(main|pip) graph=(\S+) kind=(static|dynamic) (id=.*?)"
                  # " @ ..." is provenance (context, sector, distance): not identity.
                  r"(?: @ .*)?\s*$")
# Differences already present between R4 and hybrid before 2D (dynamic casters).
KNOWN_R4_HYBRID = ("dynamic", "sun", "local")


def parse(text):
    views, negative = {}, False
    for line in text.splitlines():
        m = VIEW.search(line)
        if m:
            play, name, static, dynamic, lights, particles, neg = m.groups()
            negative = negative or neg == "1"
            # A repeated key (two renders of one view) is kept as a sequence.
            v = views.setdefault((int(play), name), {"static": [], "dynamic": [], "lights": [],
                                                     "particles": [], "sun": {}, "local": []})
            v["static"].append(static)
            v["dynamic"].append(dynamic)
            v["lights"].append(lights)
            v["particles"].append(particles)
            continue
        m = SHADOW.search(line)
        if m:
            play, name, label, n, digest, statics, shash, dynamics, dhash = m.groups()
            key = (int(play), name)
            if key in views:
                entry = (label, n, digest)
                if statics is not None:
                    entry += ("s=%s:%s" % (statics, shash), "d=%s:%s" % (dynamics, dhash))
                if label.startswith("sun"):
                    views[key]["sun"].setdefault(label, []).append(entry)
                elif label.startswith("local@"):
                    views[key]["local"].append(entry)
    return views, negative


def renderer(text):
    return "hybrid" if "R5NATIVE active=" in text else "r4"


def items(text):
    """(play, view, graph) -> multiset of listed visuals (-r5_vis_ids runs)."""
    out = {}
    for line in text.splitlines():
        m = ITEM.search(line)
        if m:
            play, name, graph, kind, rest = m.groups()
            out.setdefault((int(play), name, graph), Counter())[kind + " " + rest] += 1
    return out


def compare_items(r4, hybrid):
    """Per graph, the visuals only one side lists. Local graphs sharing a
    position (the faces of one light) are pooled under their label."""
    report = []
    for key in sorted(set(r4) | set(hybrid)):
        a, b = r4.get(key, Counter()), hybrid.get(key, Counter())
        only_a, only_b = a - b, b - a
        if only_a or only_b:
            report.append({"graph": key, "r4": sum(a.values()), "hybrid": sum(b.values()),
                           "r4_only": sorted(only_a.elements()), "hybrid_only": sorted(only_b.elements())})
    return report


def compare(r4, hybrid, min_views=1, exact=False, same_renderer=False, expect_views=None):
    common = sorted(set(r4) & set(hybrid))
    differences = []
    for key in common:
        a, b = r4[key], hybrid[key]
        for field in ("static", "dynamic", "lights", "particles", "sun"):
            if a[field] != b[field]:
                differences.append({"view": key, "field": field, "r4": a[field], "hybrid": b[field]})
        if exact:
            if a["local"] != b["local"]:
                differences.append({"view": key, "field": "local", "r4": a["local"], "hybrid": b["local"]})
        else:
            missing = Counter(a["local"]) - Counter(b["local"])
            if missing:
                differences.append({"view": key, "field": "local", "r4_only": sorted(missing.elements())})
    errors = []
    one_sided = set(r4) ^ set(hybrid)
    if (exact or same_renderer or expect_views is not None) and one_sided:
        errors.append("%d views present on one side only" % len(one_sided))
    if len(common) < min_views:
        errors.append("only %d common views, need %d" % (len(common), min_views))
    if expect_views is not None and len(common) != expect_views:
        errors.append("%d common views, expected %d" % (len(common), expect_views))
    fields = Counter(d["field"] for d in differences)
    if differences:
        errors.append("differences: " + ", ".join("%s=%d" % kv for kv in sorted(fields.items())))
    report = {"common": len(common), "r4_only": len(set(r4) - set(hybrid)),
              "hybrid_only": len(set(hybrid) - set(r4)), "errors": errors, "differences": differences[:20]}
    if not (exact or same_renderer):
        report["known_inherited"] = {k: n for k, n in sorted(fields.items()) if k in KNOWN_R4_HYBRID}
        report["unexpected"] = {k: n for k, n in sorted(fields.items()) if k not in KNOWN_R4_HYBRID}
    return report


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--r4", required=True)
    ap.add_argument("--hybrid", required=True)
    ap.add_argument("--min-views", type=int, default=1)
    ap.add_argument("--expect-views", type=int, default=None, help="fail on a one-sided view or another number of pairs")
    ap.add_argument("--exact", action="store_true",
                    help="two runs with serial local-light harvest: local graphs equal and in order")
    ap.add_argument("--items", default=None, metavar="OUT.json",
                    help="compare the -r5_vis_ids item lines and write the per-graph difference")
    args = ap.parse_args(argv)
    try:
        texts = []
        for path in (args.r4, args.hybrid):
            with open(path, "rb") as f:
                texts.append(f.read().decode("utf-8", errors="replace"))
    except OSError as e:
        print(e)
        return 2
    logs = [parse(t) for t in texts]
    same = renderer(texts[0]) == renderer(texts[1])
    report = compare(logs[0][0], logs[1][0], args.min_views, args.exact, same, args.expect_views)
    report["negative_run"] = logs[0][1] or logs[1][1]
    if args.items:
        a, b = items(texts[0]), items(texts[1])
        graphs = compare_items(a, b)
        with open(args.items, "w", encoding="utf-8") as f:
            json.dump(graphs, f, indent=1)
        report["item_graphs_differing"] = len(graphs)
        if not a or not b:
            report["errors"].append("--items: no R5VIS item lines on %s side" %
                                    ("either" if not a and not b else "one"))
        elif graphs:
            report["errors"].append("item differences in %d graphs" % len(graphs))
    print(json.dumps(report, indent=2))
    verdict = "DIFFERENT" if report["errors"] else "EQUAL"
    print("%s common=%d r4_only=%d hybrid_only=%d" %
          (verdict, report["common"], report["r4_only"], report["hybrid_only"]))
    return 1 if report["errors"] else 0


if __name__ == "__main__":
    sys.exit(main())
