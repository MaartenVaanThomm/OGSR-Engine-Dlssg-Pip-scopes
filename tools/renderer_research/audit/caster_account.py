#!/usr/bin/env python3
"""Item-level accounting of -r5_vis_ids lists: every visual one run lists and
the other does not, with the evidence that classifies it. A diagnostic beside
vis_compare.py, not a gate: it waives nothing.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

  py -3 caster_account.py --a <R4 game.log> --b <hybrid game.log> [--out OUT.json] [--list N]

Graphs are paired without inventing a light face (the log has no direction):

| Graph | Pairing |
|---|---|
| view, sun cascade | by label |
| local light | by position label and the digest of its static sublist. Several
  graphs with one key are pooled and marked ambiguous. A single leftover on each
  side of a label is paired "by_position_only"; other leftovers stay unpaired |

Each one-sided visual gets one class (L = the side that lists it, O = the other):

| Class | Evidence |
|---|---|
| unreached_both | O rejected the object, and neither walk reached its sector: leftover sector frustums decided on both sides |
| lister_unreached | L did not reach the sector, O did and rejected it: L listed it from leftover frustums |
| rejecter_unreached | L reached the sector, O did not. UNEXPLAINED |
| reached_both | both reached the sector and O rejected it. UNEXPLAINED |
| hom | O rejected it by the software occlusion test (view graph) |
| out_of_view, max_distance, no_sector | O rejected it by that test |
| visual_level | O lists other visuals of the same object. UNEXPLAINED |
| no_record | O has neither the object nor a reject line. UNEXPLAINED |
| no_visual | O met the object without a visual. UNEXPLAINED |
| multiplicity | O lists the same visual fewer times (O lists it at least once). UNEXPLAINED |
| ambiguous_reject | pooled graphs reject it in ways that give different classes. UNEXPLAINED |
| omitted_<why> | O has an "R5VIS omit ... skipped=1" line for it. UNEXPLAINED (a negative must fail) |
| no_provenance | the lines carry no walk fields. UNEXPLAINED |

"accounted" means only that leftover frustums are shown to have decided the
listing (unreached_both, lister_unreached). It does not mean the difference is
harmless. Everything else, reject reasons included, is counted as unexplained.

Newer logs add "R5VIS face" rows (local graphs are then paired by face id, not
by static set), "R5VIS omit" rows and walk= cur= face= on item lines. cur and
sfresh are tabulated as written; this tool does not interpret them.

"walk_order": objects whose world centre differs between graphs of one frame,
with the graphs that saw each centre: the object moved while the frame's walks
ran, so a walk's result depends on which walk came first.

"moved": the paired walks saw different world centres for the object, so they did
not test the same input. It is an attribute, not an explanation.

Exit codes: 0 = no difference, 1 = differences (explained or not), 2 = input
that cannot be judged (no item lines, a play or view on one side only, item
counts that do not match their graph's counts).
"""

import argparse
import json
import re
import sys
from collections import Counter

VIEW = re.compile(r"R5VIS view play=(\d+) frame=\d+ view=(main|pip) static=(\S+) dynamic=(\S+) "
                  r"lights=(\S+) particles=(\d+) neg=([01])\s*$")
SHADOW = re.compile(r"R5VIS shadow play=(\d+) view=(main|pip) id=(\S+) n=\d+ h=([0-9a-f]+) "
                    r"s=(\d+:[0-9a-f]+) d=(\d+:[0-9a-f]+)\s*$")
ITEM = re.compile(r"R5VIS item play=(\d+) view=(main|pip) graph=(\S+) kind=(static|dynamic|reject) "
                  r"(.*?)(?: @ (.*))?\s*$")
FACE = re.compile(r"R5VIS face play=(\d+) view=(main|pip) id=(\S+) (seq=.*?)\s*$")
OMIT = re.compile(r"R5VIS omit play=(\d+) view=(main|pip) graph=(\S+) (face=.*?)\s*$")
FIELD = re.compile(r"(\w+)=(.*?)(?= \w+=|$)")
ACCOUNTED = ("unreached_both", "lister_unreached")


class Graph:
    def __init__(self, label, statics, dynamics, digest):
        self.label, self.statics, self.dynamics, self.digest = label, statics, dynamics, digest
        self.listed = {"static": Counter(), "dynamic": Counter()}
        self.order = {"static": [], "dynamic": []}
        self.walks = {}   # identity -> walk fields of its first listing
        self.rejects = []  # (fields, walk)
        self.face = {}     # the "R5VIS face" row, when the log has one
        self.omits = []    # "R5VIS omit" rows

    def count(self, kind):
        return int((self.statics if kind == "static" else self.dynamics).split(":")[0])


def fields(text):
    return dict(FIELD.findall(text or ""))


def parse(text):
    """(play, view) -> [Graph], the view graph first."""
    views, current = {}, {}
    for line in text.splitlines():
        if "R5VIS " not in line:
            continue
        m = VIEW.search(line)
        if m:
            key = (int(m[1]), m[2])
            graph = Graph("view", m[3], m[4], m[3] + "/" + m[4])
            views.setdefault(key, []).append(graph)
            current[key + ("view",)] = graph
            continue
        m = SHADOW.search(line)
        if m:
            key = (int(m[1]), m[2])
            if key in views:
                graph = Graph(m[3], m[5], m[6], m[4])
                views[key].append(graph)
                current[key + (m[3],)] = graph
            continue
        m = FACE.search(line)
        if m:
            graph = current.get((int(m[1]), m[2], m[3]))
            if graph is not None:
                graph.face = fields(m[4])
            continue
        m = OMIT.search(line)
        if m:
            graph = current.get((int(m[1]), m[2], m[3]))
            if graph is not None:
                graph.omits.append(fields(m[4]))
            continue
        m = ITEM.search(line)
        if m:
            graph = current.get((int(m[1]), m[2], m[3]))
            if graph is None:
                continue
            kind, identity, walk = m[4], m[5], fields(m[6])
            if kind == "reject":
                graph.rejects.append((fields(identity), walk))
            else:
                graph.listed[kind][identity] += 1
                graph.order[kind].append(identity)
                graph.walks.setdefault(identity, walk)
    return views


def item_plays(views):
    return {key for key, graphs in views.items()
            if any(g.listed["static"] or g.listed["dynamic"] or g.rejects for g in graphs)}


def face_of(graph):
    face = graph.face.get("face", "-")
    return "" if face == "-" else face


def pair(a, b):
    """[(a graphs, b graphs, how)]; unpaired graphs have an empty other side."""
    # Face ids are used only when both sides of the view carry them.
    faces = any(face_of(g) for g in a) and any(face_of(g) for g in b)

    def group(graphs):
        out = {}
        for g in graphs:
            key = ""
            if g.label.startswith("local@"):
                key = "face:" + face_of(g) if faces and face_of(g) else "static:" + g.statics
            out.setdefault((g.label, key), []).append(g)
        return out
    ga, gb = group(a), group(b)
    pairs, left = [], {}
    for key in sorted(set(ga) | set(gb)):
        x, y = ga.get(key, []), gb.get(key, [])
        if x and y:
            n = max(len(x), len(y))
            if len(x) != len(y):
                # Which face has no partner is not knowable: keep the pool.
                pairs.append((x, y, "ambiguous_count"))
            else:
                how = "ambiguous_pool" if n > 1 else "face" if key[1].startswith("face:") else "unique"
                pairs.append((x, y, how))
        else:
            side = left.setdefault((key[0], key[1].startswith("face:")), ([], []))
            side[0].extend(x)
            side[1].extend(y)
    for (label, by_face), (x, y) in sorted(left.items()):
        if len(x) == 1 and len(y) == 1 and not by_face:
            pairs.append((x, y, "by_position_only"))
        else:
            pairs += [([g], [], "unpaired_a") for g in x]
            pairs += [([], [g], "unpaired_b") for g in y]
    return pairs


def walk_order(views):
    """[{view, obj, name, seen: {world centre: graph types}}] for objects that
    have more than one centre within one frame."""
    out = []
    for key in sorted(views):
        seen, names = {}, {}
        for g in views[key]:
            graph = g.label.split("@")[0]
            entries = [(fields(identity), walk) for identity, walk in g.walks.items()] + g.rejects
            for item, walk in entries:
                obj = item.get("obj", "-1")
                if obj != "-1" and "W" in walk:
                    seen.setdefault(obj, {}).setdefault(walk["W"], set()).add(graph)
                    names[obj] = item.get("name", "?")
        for obj, centres in sorted(seen.items()):
            if len(centres) > 1:
                out.append({"view": key, "obj": obj, "name": names[obj],
                            "seen": {w: sorted(v) for w, v in sorted(centres.items())}})
    return out


def centres(graphs, obj):
    """World centres the walks of these graphs saw for one object."""
    out = {walk.get("W") for g in graphs for identity, walk in g.walks.items() if fields(identity).get("obj") == obj}
    out |= {walk.get("W") for g in graphs for reject, walk in g.rejects if reject.get("obj") == obj}
    return out - {None}


def classify(identity, walk, others, listed_elsewhere):
    """Class of one visual listed with `walk` on one side and fewer times (or
    never) in the paired graphs `others`."""
    item = fields(identity)
    obj = item.get("obj", "-1")
    if listed_elsewhere:
        return "multiplicity", None
    for g in others:
        for omit in g.omits:
            if omit.get("skipped") == "1" and omit.get("id") == item.get("id") and omit.get("obj") == obj:
                why = omit.get("why", "?")
                return "omitted_" + why, ("omit:" + why, {})
    if obj == "-1":
        return "no_record", None
    if any(fields(other).get("obj") == obj for g in others for other in g.listed["dynamic"]):
        return "visual_level", None
    rejects = [r for g in others for r in g.rejects if r[0].get("obj") == obj]
    if not rejects:
        return "no_record", None
    found = []
    for reject, theirs in rejects:
        why = reject.get("why", "?")
        if why in ("hom", "out_of_view", "max_distance", "no_sector", "no_visual"):
            name = why
        elif "reached" not in walk or "reached" not in theirs:
            name = "no_provenance"
        else:
            mine, other = walk["reached"] == "1", theirs["reached"] == "1"
            name = {(False, False): "unreached_both", (False, True): "lister_unreached",
                    (True, False): "rejecter_unreached", (True, True): "reached_both"}[(mine, other)]
        found.append((name, (why, theirs)))
    if len({name for name, _ in found}) > 1:
        return "ambiguous_reject", found[0][1]
    return found[0]


def account(a, b):
    """Returns (rows, graph_notes, errors)."""
    errors, rows, notes = [], [], []
    for side, views in (("a", a), ("b", b)):
        shadows = [g for graphs in views.values() for g in graphs if g.label != "view"]
        bare = sum(1 for g in shadows if not g.face)
        if bare and bare < len(shadows):
            errors.append("side %s: %d of %d shadow graphs have no face row" % (side, bare, len(shadows)))
    plays_a, plays_b = item_plays(a), item_plays(b)
    for side, only in (("a", plays_a - plays_b), ("b", plays_b - plays_a)):
        if only:
            errors.append("item lines only on side %s for %s" % (side, sorted(only)))
    if set(a) != set(b):
        errors.append("views on one side only: a %d, b %d" % (len(set(a) - set(b)), len(set(b) - set(a))))
    if not plays_a & plays_b:
        errors.append("no view has item lines on both sides")
    for key in sorted(plays_a & plays_b):
        for side, views in (("a", a), ("b", b)):
            for g in views[key]:
                for kind in ("static", "dynamic"):
                    got = sum(g.listed[kind].values())
                    if got != g.count(kind):
                        errors.append("%s %s %s: %d %s item lines for count %d" %
                                      (side, key, g.label, got, kind, g.count(kind)))
        for x, y, how in pair(a[key], b[key]):
            label = (x or y)[0].label
            graph = "local" if label.startswith("local@") else label
            if how.startswith("unpaired"):
                g = (x or y)[0]
                notes.append({"view": key, "label": label, "note": how, "static": g.statics, "dynamic": g.dynamics})
            elif how in ("unique", "face") and x[0].statics == y[0].statics and x[0].dynamics == y[0].dynamics \
                    and x[0].digest != y[0].digest:
                notes.append({"view": key, "label": label, "note": "digest_differs"})
            for kind in ("static", "dynamic"):
                ca = sum((g.listed[kind] for g in x), Counter())
                cb = sum((g.listed[kind] for g in y), Counter())
                if how in ("unique", "face") and ca == cb and x[0].order[kind] != y[0].order[kind]:
                    notes.append({"view": key, "label": label, "note": "order_differs", "kind": kind})
                for side, mine, theirs, graphs, others in (("a_only", ca, cb, x, y), ("b_only", cb, ca, y, x)):
                    for identity, n in sorted((mine - theirs).items()):
                        walk = next(g.walks[identity] for g in graphs if identity in g.walks)
                        item = fields(identity)
                        if how.startswith("unpaired"):
                            name, proof = "unpaired_graph", None
                        elif kind == "static":
                            name, proof = "static_difference", None
                        else:
                            name, proof = classify(identity, walk, others, theirs[identity] > 0)
                        row = {"view": key, "graph": graph, "label": label, "pairing": how, "side": side,
                               "kind": kind, "class": name, "count": n, "obj": item.get("obj", "-1"),
                               "name": item.get("name", "?"), "shader": item.get("shader", "?"),
                               "id": item.get("id", "?"), "walk": walk, "moved": False}
                        ca_, cb_ = centres(x, row["obj"]), centres(y, row["obj"])
                        row["moved"] = row["obj"] != "-1" and bool(ca_ and cb_) and not ca_ & cb_
                        if proof:
                            row["other_reject"] = {"why": proof[0], "walk": proof[1]}
                        rows.append(row)
    return rows, notes, errors


def summarize(rows, notes):
    table, totals, current = Counter(), Counter(), Counter()
    for r in rows:
        table["play=%d %s %s %s%s" % (r["view"][0], r["graph"], r["side"], r["class"],
                                      " moved" if r["moved"] else "")] += r["count"]
        totals[r["side"] + " " + r["class"]] += r["count"]
        if "cur" in r["walk"]:
            current["%s %s cur=%s" % (r["side"], r["class"], r["walk"]["cur"])] += r["count"]
    listed = [r for r in rows if r["class"] != "unpaired_graph"]
    return {"by_play": dict(sorted(table.items())), "totals": dict(sorted(totals.items())),
            "cur_as_written": dict(sorted(current.items())),
            "accounted": sum(r["count"] for r in listed if r["class"] in ACCOUNTED),
            "unexplained": sum(r["count"] for r in listed if r["class"] not in ACCOUNTED),
            "in_graphs_one_side_lacks": sum(r["count"] for r in rows if r["class"] == "unpaired_graph"),
            "graph_notes": dict(sorted(Counter("%s %s" % (n["label"].split("@")[0], n["note"])
                                               for n in notes).items())),
            "pairing": dict(sorted(Counter(r["pairing"] for r in rows).items()))}


def controls(views):
    """Supplemental-control and negative markers present in one log."""
    out = Counter()
    for graphs in views.values():
        for g in graphs:
            if g.face.get("sfresh", "0") != "0":
                out["faces sfresh=" + g.face["sfresh"]] += 1
            for omit in g.omits:
                out["omit skipped=%s why=%s" % (omit.get("skipped"), omit.get("why"))] += 1
    return dict(sorted(out.items()))


def graph_level(a, b):
    """All common views from the digest lines alone: how many paired graphs have
    another dynamic count or digest, and which graphs have no partner."""
    out = Counter()
    for key in sorted(set(a) & set(b)):
        for x, y, how in pair(a[key], b[key]):
            label = (x or y)[0].label.split("@")[0]
            out[label + " pairs_" + how] += 1
            if how.startswith("unpaired"):
                continue
            na = sum(g.count("dynamic") for g in x)
            nb = sum(g.count("dynamic") for g in y)
            if na > nb:
                out[label + " a_more_dynamic"] += 1
                out[label + " a_extra_visuals"] += na - nb
            elif nb > na:
                out[label + " b_more_dynamic"] += 1
                out[label + " b_extra_visuals"] += nb - na
            if Counter(g.statics for g in x) != Counter(g.statics for g in y):
                out[label + " static_differs"] += 1
            if Counter(g.dynamics for g in x) != Counter(g.dynamics for g in y):
                out[label + " dynamic_digest_differs"] += 1
    return dict(sorted(out.items()))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--a", required=True, help="R4 game.log")
    ap.add_argument("--b", required=True, help="hybrid game.log")
    ap.add_argument("--out", default=None, help="write every row and graph note as JSON")
    ap.add_argument("--list", type=int, default=0, metavar="N", help="print up to N unexplained rows")
    args = ap.parse_args(argv)
    try:
        logs = []
        for path in (args.a, args.b):
            with open(path, "rb") as f:
                logs.append(parse(f.read().decode("utf-8", errors="replace")))
    except OSError as e:
        print(e)
        return 2
    rows, notes, errors = account(*logs)
    summary = summarize(rows, notes)
    report = {"errors": errors, "summary": summary, "graph_level_all_views": graph_level(*logs),
              "controls": {side: controls(v) for side, v in zip("ab", logs)}}
    orders = {side: walk_order(v) for side, v in zip("ab", logs)}
    report["walk_order"] = {side: {"cases": len(o), "first": o[:3]} for side, o in orders.items()}
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump(dict(report, rows=rows, notes=notes, walk_order_all=orders), f, indent=1)
    print(json.dumps(report, indent=1))
    for r in [r for r in rows if r["class"] not in ACCOUNTED + ("unpaired_graph",)][:args.list]:
        print(json.dumps(r))
    different = bool(rows) or any(n["note"] != "unpaired_b" for n in notes)
    different = different or any(v for k, v in report["graph_level_all_views"].items()
                                 if k.endswith(("_more_dynamic", "static_differs", "digest_differs", "pairs_unpaired_a")))
    if errors:
        print("INVALID")
        return 2
    print("DIFFERENT rows=%d unexplained=%d" % (len(rows), summary["unexplained"]) if different else "EQUAL")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
