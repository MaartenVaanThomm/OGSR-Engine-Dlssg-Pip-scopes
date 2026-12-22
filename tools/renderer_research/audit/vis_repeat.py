#!/usr/bin/env python3
"""Which -r5_vis_digest fields one renderer already varies between its own runs.
It reads several logs per renderer and states, per view and field, the values
each produced. A diagnostic only: it excuses nothing in vis_compare.py.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

  py -3 vis_repeat.py --r4 A.log B.log [...] --hybrid C.log D.log [...]

Give logs of one build, one route and one set of renderer options.

| Class | R4 value sets and hybrid value sets |
|---|---|
| same | one value, shared |
| renderer_split | each renderer has one value, and they differ |
| r4_varies | R4 alone produced more than one value |
| hybrid_varies | hybrid alone produced more than one value |
| both_vary | each produced more than one value |

Exit codes: 0 = every field "same", 1 = otherwise, 2 = bad input (fewer than two
logs on a side, or a log lacking a view another has).
"""

import argparse
import json
import sys
from collections import Counter

import vis_compare


def signature(view, field):
    value = view[field]
    if field == "sun":
        return tuple(sorted((label, tuple(rows)) for label, rows in value.items()))
    if field == "local":  # R4 emits them in thread completion order
        return tuple(sorted(value))
    return tuple(value)


def classify(r4_logs, hybrid_logs):
    """Returns (rows, errors); rows cover every (view, field) that is not "same"."""
    errors, rows = [], []
    logs = r4_logs + hybrid_logs
    keys = set().union(*logs) if logs else set()
    for i, log in enumerate(logs):
        if keys - set(log):
            errors.append("log %d lacks %d views" % (i, len(keys - set(log))))
    for key in sorted(set.intersection(*(set(log) for log in logs))):
        for field in ("static", "dynamic", "lights", "particles", "sun", "local"):
            a = {signature(log[key], field) for log in r4_logs}
            b = {signature(log[key], field) for log in hybrid_logs}
            if len(a) == 1 and a == b:
                continue
            name = ("both_vary" if len(a) > 1 and len(b) > 1 else "r4_varies" if len(a) > 1 else
                    "hybrid_varies" if len(b) > 1 else "renderer_split")
            rows.append({"view": key, "field": field, "class": name, "r4_values": len(a),
                         "hybrid_values": len(b), "overlap": bool(a & b)})
    return rows, errors


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--r4", nargs="+", required=True)
    ap.add_argument("--hybrid", nargs="+", required=True)
    args = ap.parse_args(argv)
    if len(args.r4) < 2 or len(args.hybrid) < 2:
        print("need at least two logs per renderer")
        return 2
    try:
        sides = []
        for paths in (args.r4, args.hybrid):
            side = []
            for path in paths:
                with open(path, "rb") as f:
                    side.append(vis_compare.parse(f.read().decode("utf-8", errors="replace"))[0])
            sides.append(side)
    except OSError as e:
        print(e)
        return 2
    if not all(sides[0] + sides[1]):
        print("a log has no R5VIS view lines")
        return 2
    rows, errors = classify(*sides)
    table = Counter("%s %s" % (r["field"], r["class"]) for r in rows)
    print(json.dumps({"errors": errors, "counts": dict(sorted(table.items())),
                      "varying": [r for r in rows if r["class"] != "renderer_split"]}, indent=1))
    if errors:
        return 2
    return 1 if rows else 0


if __name__ == "__main__":
    sys.exit(main())
