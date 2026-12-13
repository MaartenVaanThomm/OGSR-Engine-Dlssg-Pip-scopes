"""Validate TREEINV instanced-tree batches and R4SORTINV strict-sorted items.

Producers (read, not modified, by this tool):
  TREEINV     FTreeVisual.cpp treeInvEmit, fields in tree_inventory.h
  R4SORTINV   r__dsgraph_render.cpp render_item_sortinv, scopes sorted and
              hud_sorted from r_dsgraph_render_sorted only
  R4PASS      r4_pass_inventory_frame.h blocks give the real frame
              association: begin play=<replay index> dev=<Device.dwFrame>.
              TREEINV/R4SORTINV carry dev as their frame field, so every
              side record must resolve through that map to a play frame.

One log: strict field and invariant checks (see README), per-(frame,ctx)
tree ordinals from 0 across all views, per-(frame,ctx,view,scope) sorted
ordinals from 0 (a fresh traversal run may restart at 0), ST/PM LOD and
slide-window ranges, instance digest presence, finite continuous fields,
and count totals against R4PASS ctxdraws and against the own draws of the
dsgraph_render_sorted / dsgraph_render_hud_sorted scopes.
Two logs: exact order and identity (every non-float field, in recorded
file order within each group, never sorted across contexts) must match;
continuous R4SORTINV fields (sort key, world translation) are compared
separately and only quantified (differing positions, max abs delta), they
do not fail the pair match. Recorded file order per group is CPU Msg call
order; across contexts it is call order, not GPU execution order.

Standard library only; no graphics API is involved.
"""
import argparse
import hashlib
import json
import math
import re
import sys
from pathlib import Path

VIEWS = ("main", "pip", "frame")
SORT_SCOPES = ("sorted", "hud_sorted")
# R4SORTINV scope -> R4PASS scope name opened around the same traversal.
PASS_SCOPE = {"sorted": "dsgraph_render_sorted", "hud_sorted": "dsgraph_render_hud_sorted"}
UINT = re.compile(r"^\d+$")
INT = re.compile(r"^-?\d+$")
HASH8 = re.compile(r"^[0-9a-f]{8}$")
FLOAT = re.compile(r"^[+-]?(\d+(\.\d*)?|\.\d+)([eE][+-]?\d+)?$")
MAX_U32 = 0xFFFFFFFF
MAX_I32_MIN = -0x80000000
MAX_CTX = 32
MAX_DIFFS = 100


def digest(entries):
    data = json.dumps(entries, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    return hashlib.sha256(data).hexdigest()


def uint(token, line_no, what, errors):
    if not UINT.match(token) or int(token) > MAX_U32:
        errors.append(f"line {line_no}: invalid {what} {token!r}")
        return None
    return int(token)


def finite_float(token, line_no, what, errors):
    if not FLOAT.match(token):
        errors.append(f"line {line_no}: invalid {what} {token!r}")
        return None
    value = float(token)
    if not math.isfinite(value):
        errors.append(f"line {line_no}: non-finite {what} {token!r}")
        return None
    return value


def kv_value(token, key, line_no, errors):
    if not token.startswith(key + "="):
        errors.append(f"line {line_no}: expected {key}=... got {token!r}")
        return None
    return token[len(key) + 1:]


def field_uint(token, key, line_no, errors):
    value = kv_value(token, key, line_no, errors)
    return None if value is None else uint(value, line_no, key, errors)


def parse_tree(tokens, line_no, errors):
    # TREEINV tree <view> <frame> <ctx> <ord> <kind> <vb> <ib> <vbase> <ibase>
    #       <shader> <countV> <startI> <pc> <lod> <lodcount> <swoff> <swverts>
    #       <swtris> <inst> <digest> <name...>
    if len(tokens) < 23:
        errors.append(f"line {line_no}: TREEINV tree needs >= 23 tokens, got {len(tokens)}")
        return None
    view = tokens[2]
    if view not in VIEWS:
        errors.append(f"line {line_no}: bad TREEINV view {view!r}")
    frame = uint(tokens[3], line_no, "tree frame", errors)
    ctx = uint(tokens[4], line_no, "tree ctx", errors)
    ordinal = uint(tokens[5], line_no, "tree ordinal", errors)
    kind = tokens[6]
    if kind not in ("st", "pm"):
        errors.append(f"line {line_no}: bad TREEINV kind {kind!r}")
    fields = {}
    for idx, key in [(7, "vb"), (8, "ib"), (9, "vbase"), (10, "ibase"), (11, "shader"),
                     (12, "countV"), (13, "startI"), (14, "pc"), (16, "lodcount"),
                     (17, "swoff"), (18, "swverts"), (19, "swtris"), (20, "inst")]:
        fields[key] = uint(tokens[idx], line_no, f"tree {key}", errors)
    # tokens[15] is lod (signed).
    lod_tok = tokens[15]
    lod = int(lod_tok) if INT.match(lod_tok) else None
    if lod is None or not (MAX_I32_MIN <= lod <= 0x7FFFFFFF):
        errors.append(f"line {line_no}: invalid tree lod {lod_tok!r}")
    dig = tokens[21]
    name = " ".join(tokens[22:])
    if ctx is not None and ctx >= MAX_CTX:
        errors.append(f"line {line_no}: tree ctx {ctx} >= {MAX_CTX}")
    if dig != "unknown" and not HASH8.match(dig):
        errors.append(f"line {line_no}: bad tree digest {dig!r} (want 8 lowercase hex or unknown)")
    if not name:
        errors.append(f"line {line_no}: empty tree name")
    if None in (frame, ctx, ordinal, lod) or None in fields.values() or kind not in ("st", "pm") or view not in VIEWS:
        return None
    rec = {"view": view, "frame": frame, "ctx": ctx, "ord": ordinal, "kind": kind,
           "lod": lod, "digest": dig, "name": name, "line": line_no, **fields}
    # ST / PM selection and range invariants from the producers:
    # ST (FTreeVisual::treeSelection) reports lod -1, lodcount 0, zero window.
    # PM (FTreeVisual_PM::RenderInstanced) draws exactly its selected slide
    # window: countV = num_verts, startI = iBase + offset, pc = num_tris.
    if kind == "st":
        if lod != -1 or fields["lodcount"] != 0 or fields["swoff"] or fields["swverts"] or fields["swtris"]:
            errors.append(f"line {line_no}: st record with lod={lod} lodcount={fields['lodcount']} "
                          f"window={fields['swoff']},{fields['swverts']},{fields['swtris']} (want -1, 0, 0,0,0)")
    else:
        if lod < 0 or fields["lodcount"] == 0 or lod >= fields["lodcount"]:
            errors.append(f"line {line_no}: pm lod {lod} out of range for lodcount={fields['lodcount']}")
        if fields["swverts"] != fields["countV"] or fields["swtris"] != fields["pc"]:
            errors.append(f"line {line_no}: pm window verts/tris {fields['swverts']}/{fields['swtris']} "
                          f"!= countV/pc {fields['countV']}/{fields['pc']}")
        if fields["startI"] < fields["ibase"] or fields["swoff"] != fields["startI"] - fields["ibase"]:
            errors.append(f"line {line_no}: pm swoff {fields['swoff']} != startI-ibase "
                          f"{fields['startI'] - fields['ibase']}")
        if fields["countV"] == 0 or fields["pc"] == 0:
            errors.append(f"line {line_no}: pm window with countV={fields['countV']} pc={fields['pc']}")
    # Digest presence: producer emits "unknown" exactly when the batch is empty.
    if fields["inst"] == 0 and dig != "unknown":
        errors.append(f"line {line_no}: tree digest {dig!r} present for empty batch (inst=0)")
    if fields["inst"] > 0 and dig == "unknown":
        errors.append(f"line {line_no}: tree batch inst={fields['inst']} has unknown digest")
    return rec


def parse_sort(tokens, line_no, errors):
    # R4SORTINV item <scope> <view> <frame> <ctx> <ord> <type> <obj> <key>
    #       <x> <y> <z> <draws> <model...>
    if len(tokens) < 15:
        errors.append(f"line {line_no}: R4SORTINV item needs >= 15 tokens, got {len(tokens)}")
        return None
    scope, view = tokens[2], tokens[3]
    if scope not in SORT_SCOPES:
        errors.append(f"line {line_no}: bad R4SORTINV scope {scope!r}")
    if view not in VIEWS:
        errors.append(f"line {line_no}: bad R4SORTINV view {view!r}")
    frame = uint(tokens[4], line_no, "sort frame", errors)
    ctx = uint(tokens[5], line_no, "sort ctx", errors)
    ordinal = uint(tokens[6], line_no, "sort ordinal", errors)
    type_tok, obj_tok = tokens[7], tokens[8]
    typ = None if type_tok == "unknown" else uint(type_tok, line_no, "sort type", errors)
    obj = None if obj_tok == "unknown" else uint(obj_tok, line_no, "sort obj", errors)
    key = finite_float(tokens[9], line_no, "sort key", errors)
    pos = [finite_float(tokens[10 + i], line_no, f"sort pos{'xyz'[i]}", errors) for i in range(3)]
    draws = uint(tokens[13], line_no, "sort draws", errors)
    model = " ".join(tokens[14:])
    if ctx is not None and ctx >= MAX_CTX:
        errors.append(f"line {line_no}: sort ctx {ctx} >= {MAX_CTX}")
    if not model:
        errors.append(f"line {line_no}: empty sort model")
    if scope not in SORT_SCOPES or view not in VIEWS or None in (frame, ctx, ordinal, key, draws) or None in pos:
        return None
    if type_tok != "unknown" and typ is None:
        return None
    if obj_tok != "unknown" and obj is None:
        return None
    return {"scope": scope, "view": view, "frame": frame, "ctx": ctx, "ord": ordinal,
            "type": type_tok, "obj": obj_tok, "key": key, "x": pos[0], "y": pos[1],
            "z": pos[2], "draws": draws, "model": model, "line": line_no}


def tree_exact(rec):
    return [rec["view"], rec["frame"], rec["ctx"], rec["ord"], rec["kind"], rec["vb"],
            rec["ib"], rec["vbase"], rec["ibase"], rec["shader"], rec["countV"],
            rec["startI"], rec["pc"], rec["lod"], rec["lodcount"], rec["swoff"],
            rec["swverts"], rec["swtris"], rec["inst"], rec["digest"], rec["name"]]


def sort_exact(rec):
    return [rec["scope"], rec["view"], rec["frame"], rec["ctx"], rec["ord"], rec["type"],
            rec["obj"], rec["draws"], rec["model"]]


def sort_continuous(rec):
    return [rec["key"], rec["x"], rec["y"], rec["z"]]


def parse_pass_evt(tokens, line_no, errors):
    # Minimal R4PASS evt subset for association: view, ctx, own draws, name.
    # Full block validation is pass_inventory.py's job; here a malformed
    # evt line still rejects, because counts below depend on it.
    if len(tokens) != 12:
        errors.append(f"line {line_no}: R4PASS evt needs 12 tokens, got {len(tokens)}")
        return None
    view = kv_value(tokens[4], "view", line_no, errors)
    ctx = field_uint(tokens[5], "ctx", line_no, errors)
    draws = field_uint(tokens[9], "draws", line_no, errors)
    if view not in VIEWS or None in (ctx, draws):
        errors.append(f"line {line_no}: malformed R4PASS evt")
        return None
    return {"view": view, "ctx": ctx, "draws": draws, "name": tokens[11], "line": line_no}


def validate_log(frames, trees, sorts, errors, expected_frames, enabled_frames):
    plays = [f["play"] for f in frames]
    devs = [f["dev"] for f in frames]
    if not frames:
        errors.append("no complete R4PASS blocks found (missing frame evidence)")
    if len(set(plays)) != len(plays):
        errors.append(f"duplicate R4PASS play values {plays}")
    if len(set(devs)) != len(devs):
        errors.append(f"duplicate R4PASS dev values {devs}")
    if expected_frames is not None:
        if plays != list(expected_frames):
            errors.append(f"expected frames {list(expected_frames)} in order, got {plays}")
        if enabled_frames is not None and enabled_frames != len(expected_frames):
            errors.append(f"R4PASS enabled frames={enabled_frames} != --frames count {len(expected_frames)}")
    if not trees:
        errors.append("no TREEINV records found (missing tree evidence)")
    if not sorts:
        errors.append("no R4SORTINV records found (missing sorted evidence)")
    by_dev = {f["dev"]: f for f in frames}
    # Tree ordinals: per (frame, ctx) across views, file order must be 0..n-1.
    groups = {}
    for rec in trees:
        groups.setdefault((rec["frame"], rec["ctx"]), []).append(rec)
    for (frame, ctx), recs in sorted(groups.items()):
        for expect, rec in enumerate(recs):
            if rec["ord"] != expect:
                errors.append(f"line {rec['line']}: tree ord {rec['ord']} != {expect} "
                              f"for frame={frame} ctx={ctx}")
    # Tree totals and association per (play, view, ctx).
    play_of = {}
    for rec in trees + sorts:
        fr = by_dev.get(rec["frame"])
        if fr is None:
            errors.append(f"line {rec['line']}: frame dev={rec['frame']} has no R4PASS block")
        else:
            play_of[id(rec)] = fr["play"]
    tree_counts = {}
    for rec in trees:
        fr = by_dev.get(rec["frame"])
        if fr is None:
            continue
        key = (rec["view"], rec["ctx"])
        tree_counts[(fr["play"], key)] = tree_counts.get((fr["play"], key), 0) + 1
        drawn = fr["ctxdraws"].get(key)
        if drawn is None:
            errors.append(f"line {rec['line']}: tree view={rec['view']} ctx={rec['ctx']} "
                          f"not in R4PASS ctxdraws for play={fr['play']}")
    for (play, (view, ctx)), count in sorted(tree_counts.items()):
        fr = next(f for f in frames if f["play"] == play)
        if (view, ctx) not in fr["ctxdraws"]:
            continue
        total = fr["ctxdraws"][(view, ctx)]["total"]
        if count > total:
            errors.append(f"play={play} view={view} ctx={ctx}: {count} tree draws > ctxdraws total {total}")
    # Sorted ordinals: per (frame, ctx, view, scope) runs of 0..n-1 in file
    # order; a new traversal of the same scope legitimately restarts at 0.
    runs = {}
    sort_counts = {}
    sort_draws = {}
    for rec in sorts:
        key = (rec["frame"], rec["ctx"], rec["view"], rec["scope"])
        prev = runs.get(key)
        want = 0 if prev is None else prev + 1
        if rec["ord"] not in (want, 0):
            errors.append(f"line {rec['line']}: sort ord {rec['ord']} != {want} (or restart 0) "
                          f"for frame={rec['frame']} ctx={rec['ctx']} view={rec['view']} scope={rec['scope']}")
        if rec["ord"] == 0 and prev is not None:
            rec["restart"] = True
        runs[key] = rec["ord"]
        fr = by_dev.get(rec["frame"])
        if fr is None:
            continue
        gkey = (fr["play"], rec["view"], rec["ctx"], rec["scope"])
        sort_counts[gkey] = sort_counts.get(gkey, 0) + 1
        sort_draws[gkey] = sort_draws.get(gkey, 0) + rec["draws"]
        if rec["draws"] > 0 and (rec["view"], rec["ctx"]) not in fr["ctxdraws"]:
            errors.append(f"line {rec['line']}: sort draws>0 but view={rec['view']} ctx={rec['ctx']} "
                          f"not in R4PASS ctxdraws for play={fr['play']}")
    # Sorted draw totals against the matching R4PASS scope's own draws.
    for (play, view, ctx, scope), total_draws in sorted(sort_draws.items()):
        fr = next(f for f in frames if f["play"] == play)
        want_name = PASS_SCOPE[scope]
        own = sum(e["draws"] for e in fr["events"]
                  if e["name"] == want_name and e["view"] == view and e["ctx"] == ctx)
        if own == 0 and total_draws == 0 and not any(
                e["name"] == want_name and e["view"] == view and e["ctx"] == ctx for e in fr["events"]):
            errors.append(f"play={play} view={view} ctx={ctx} scope={scope}: sorted items but no "
                          f"{want_name} R4PASS scope for this view/ctx")
        elif total_draws > own:
            errors.append(f"play={play} view={view} ctx={ctx} scope={scope}: R4SORTINV draws {total_draws} "
                          f"> {want_name} own draws {own}")
    return {"tree_counts": tree_counts, "sort_counts": sort_counts, "sort_draws": sort_draws,
            "play_of": play_of, "by_dev": by_dev}


def parse_log(path, expected_frames):
    errors = []
    frames = []
    trees = []
    sorts = []
    enabled_frames = None
    frame = None
    try:
        lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError as exc:
        return {"path": str(path), "valid": False, "errors": [f"cannot read log: {exc}"],
                "frames": [], "trees": trees, "sorts": sorts, "totals": empty_totals(),
                "_frames": frames, "_extra": {}}
    for line_no, raw_line in enumerate(lines, 1):
        hits = [i for i in (raw_line.find("TREEINV"), raw_line.find("R4SORTINV"),
                            raw_line.find("R4PASS")) if i >= 0]
        if not hits:
            continue
        start = min(hits)
        tokens = raw_line[start:].split()
        tag = tokens[0]
        sub = tokens[1] if len(tokens) > 1 else ""
        if tag == "TREEINV":
            if sub != "tree":
                errors.append(f"line {line_no}: unknown TREEINV record {tokens[:2]!r}"); continue
            rec = parse_tree(tokens, line_no, errors)
            if rec is not None:
                trees.append(rec)
            continue
        if tag == "R4SORTINV":
            if sub != "item":
                errors.append(f"line {line_no}: unknown R4SORTINV record {tokens[:2]!r}"); continue
            rec = parse_sort(tokens, line_no, errors)
            if rec is not None:
                sorts.append(rec)
            continue
        # R4PASS subset: begin / evt / ctxdraws / end / enabled / error.
        if sub == "error":
            errors.append(f"line {line_no}: engine reported {raw_line.strip()!r}"); continue
        if sub == "enabled":
            if frame is not None:
                errors.append(f"line {line_no}: R4PASS enabled inside a block")
            n = field_uint(tokens[2], "frames", line_no, errors) if len(tokens) == 3 else None
            if len(tokens) != 3 or n is None or not (1 <= n <= 16):
                errors.append(f"line {line_no}: malformed R4PASS enabled line")
            else:
                enabled_frames = n
            continue
        if sub == "begin":
            if frame is not None:
                errors.append(f"line {line_no}: R4PASS begin inside a block (previous incomplete)"); continue
            if len(tokens) not in (4, 5):
                errors.append(f"line {line_no}: R4PASS begin needs 4 tokens, got {len(tokens)}"); continue
            play = field_uint(tokens[2], "play", line_no, errors)
            dev = field_uint(tokens[3], "dev", line_no, errors)
            if len(tokens) == 5:
                errors.append(f"line {line_no}: R4PASS begin extra token {tokens[4]!r} (incomplete=1 rejected)")
            if play is None or dev is None:
                continue
            frame = {"play": play, "dev": dev, "events": [], "ctxdraws": {}, "line": line_no}
            continue
        if sub == "evt":
            if frame is None:
                errors.append(f"line {line_no}: R4PASS evt outside a block"); continue
            rec = parse_pass_evt(tokens, line_no, errors)
            if rec is not None:
                frame["events"].append(rec)
            continue
        if sub == "ctxdraws":
            if frame is None:
                errors.append(f"line {line_no}: R4PASS ctxdraws outside a block"); continue
            if len(tokens) != 7:
                errors.append(f"line {line_no}: R4PASS ctxdraws needs 7 tokens, got {len(tokens)}"); continue
            view = kv_value(tokens[2], "view", line_no, errors)
            ctx = field_uint(tokens[3], "ctx", line_no, errors)
            total = field_uint(tokens[5], "total", line_no, errors)
            unscoped = field_uint(tokens[6], "unscoped", line_no, errors)
            if view not in VIEWS or None in (ctx, total, unscoped) or ctx >= MAX_CTX or unscoped > total:
                errors.append(f"line {line_no}: malformed R4PASS ctxdraws"); continue
            if (view, ctx) in frame["ctxdraws"]:
                errors.append(f"line {line_no}: duplicate ctxdraws view={view} ctx={ctx}"); continue
            frame["ctxdraws"][(view, ctx)] = {"total": total, "unscoped": unscoped, "line": line_no}
            continue
        if sub == "end":
            if frame is None:
                errors.append(f"line {line_no}: R4PASS end outside a block"); continue
            if len(tokens) != 9:
                errors.append(f"line {line_no}: R4PASS end needs 9 tokens, got {len(tokens)}"); continue
            play = field_uint(tokens[2], "play", line_no, errors)
            play_at_end = field_uint(tokens[3], "play_at_end", line_no, errors)
            dev = field_uint(tokens[4], "dev", line_no, errors)
            events = field_uint(tokens[5], "events", line_no, errors)
            dropped = field_uint(tokens[6], "dropped", line_no, errors)
            open_ = field_uint(tokens[7], "open", line_no, errors)
            bad_ctx = field_uint(tokens[8], "bad_ctx", line_no, errors)
            if None in (play, play_at_end, dev, events, dropped, open_, bad_ctx):
                errors.append(f"line {line_no}: malformed R4PASS end"); frame = None; continue
            if play != frame["play"] or play_at_end != frame["play"] or dev != frame["dev"]:
                errors.append(f"line {line_no}: R4PASS end play/play_at_end/dev {(play, play_at_end, dev)} "
                              f"!= begin {(frame['play'], frame['play'], frame['dev'])}")
            if events != len(frame["events"]):
                errors.append(f"line {line_no}: R4PASS end events={events} != {len(frame['events'])} evt lines")
            if dropped or open_ or bad_ctx:
                errors.append(f"line {line_no}: R4PASS end dropped={dropped} open={open_} bad_ctx={bad_ctx} (rejected)")
            frames.append(frame)
            frame = None
            continue
        errors.append(f"line {line_no}: unknown or misplaced R4PASS record {tokens[:2]!r}")
    if frame is not None:
        errors.append(f"play={frame['play']}: incomplete trailing R4PASS block")
        frames.append(frame)
    extra = validate_log(frames, trees, sorts, errors, expected_frames, enabled_frames)
    summaries, totals = summarize(frames, trees, sorts, extra)
    return {"path": str(path), "valid": not errors, "enabled_frames": enabled_frames,
            "errors": errors, "frames": summaries, "totals": totals,
            "_frames": frames, "_trees": trees, "_sorts": sorts, "_extra": extra}


def empty_totals():
    return {"frames": 0, "trees": 0, "tree_st": 0, "tree_pm": 0, "tree_instances": 0,
            "sort_items": 0, "sort_draws": 0, "sort_restarts": 0}


def group_trees(trees, play_of):
    groups = {}
    for rec in trees:
        play = play_of.get(id(rec))
        if play is None:
            continue
        groups.setdefault((play, rec["ctx"]), []).append(rec)
    return groups


def group_sorts(sorts, play_of):
    groups = {}
    for rec in sorts:
        play = play_of.get(id(rec))
        if play is None:
            continue
        groups.setdefault((play, rec["ctx"], rec["view"], rec["scope"]), []).append(rec)
    return groups


def summarize(frames, trees, sorts, extra):
    play_of = extra["play_of"]
    tree_groups = group_trees(trees, play_of)
    sort_groups = group_sorts(sorts, play_of)
    summaries = []
    for fr in frames:
        play = fr["play"]
        pt = [t for t in trees if play_of.get(id(t)) == play]
        ps = [s for s in sorts if play_of.get(id(s)) == play]
        summaries.append({
            "play": play, "dev": fr["dev"],
            "trees": len(pt),
            "tree_by_view_ctx": {f"{v}@{c}": n for (p, (v, c)), n in extra["tree_counts"].items() if p == play},
            "tree_st": sum(1 for t in pt if t["kind"] == "st"),
            "tree_pm": sum(1 for t in pt if t["kind"] == "pm"),
            "tree_instances": sum(t["inst"] for t in pt),
            "tree_sequences": {f"ctx={c}": digest([tree_exact(t) for t in recs])
                               for (p, c), recs in sorted(tree_groups.items()) if p == play},
            "sort_items": len(ps),
            "sort_draws": sum(s["draws"] for s in ps),
            "sort_by_scope": {scope: {"items": sum(1 for s in ps if s["scope"] == scope),
                                      "draws": sum(s["draws"] for s in ps if s["scope"] == scope)}
                              for scope in SORT_SCOPES},
            "sort_sequences": {f"ctx={c} view={v} scope={s}": digest([sort_exact(r) for r in recs])
                               for (p, c, v, s), recs in sorted(sort_groups.items()) if p == play},
            "sort_restarts": sum(1 for s in ps if s.get("restart")),
        })
    totals = {"frames": len(summaries), "trees": len(trees),
              "tree_st": sum(1 for t in trees if t["kind"] == "st"),
              "tree_pm": sum(1 for t in trees if t["kind"] == "pm"),
              "tree_instances": sum(t["inst"] for t in trees),
              "sort_items": len(sorts), "sort_draws": sum(s["draws"] for s in sorts),
              "sort_restarts": sum(1 for s in sorts if s.get("restart"))}
    return summaries, totals


def public(log):
    return {k: v for k, v in log.items() if not k.startswith("_")}


def new_cont_stats():
    return {"compared": 0, "differing": 0, "max_abs_key": 0.0,
            "max_abs_x": 0.0, "max_abs_y": 0.0, "max_abs_z": 0.0, "sum_abs_key": 0.0}


def fold_continuous(stats, first, second):
    stats["compared"] += 1
    deltas = [abs(a - b) for a, b in zip(sort_continuous(first), sort_continuous(second))]
    if any(d != 0.0 for d in deltas):
        stats["differing"] += 1
    stats["max_abs_key"] = max(stats["max_abs_key"], deltas[0])
    stats["max_abs_x"] = max(stats["max_abs_x"], deltas[1])
    stats["max_abs_y"] = max(stats["max_abs_y"], deltas[2])
    stats["max_abs_z"] = max(stats["max_abs_z"], deltas[3])
    stats["sum_abs_key"] += deltas[0]


def compare_logs(first, second):
    differences = []
    count = [0]

    def add(rec):
        count[0] += 1
        if len(differences) < MAX_DIFFS:
            differences.append(rec)

    plays_a = [f["play"] for f in first["frames"]]
    plays_b = [f["play"] for f in second["frames"]]
    if plays_a != plays_b:
        add({"kind": "frame_set", "first": plays_a, "second": plays_b})
        return {"match": False, "difference_count": count[0], "differences": differences,
                "continuous": {"overall": new_cont_stats(), "by_group": {}}}
    tg_a = group_trees(first["_trees"], first["_extra"]["play_of"])
    tg_b = group_trees(second["_trees"], second["_extra"]["play_of"])
    sg_a = group_sorts(first["_sorts"], first["_extra"]["play_of"])
    sg_b = group_sorts(second["_sorts"], second["_extra"]["play_of"])
    continuous = new_cont_stats()
    by_group = {}
    for key in sorted(set(tg_a) | set(tg_b)):
        play, ctx = key
        ra, rb = tg_a.get(key, []), tg_b.get(key, [])
        ea = [tree_exact(r) for r in ra]
        eb = [tree_exact(r) for r in rb]
        if ea != eb:
            idx = next((i for i in range(min(len(ea), len(eb))) if ea[i] != eb[i]), min(len(ea), len(eb)))
            add({"kind": "tree_sequence", "play": play, "ctx": ctx, "index": idx,
                 "first": ea[idx] if idx < len(ea) else None,
                 "second": eb[idx] if idx < len(eb) else None,
                 "lengths": [len(ea), len(eb)]})
    for key in sorted(set(sg_a) | set(sg_b)):
        play, ctx, view, scope = key
        ra, rb = sg_a.get(key, []), sg_b.get(key, [])
        ea = [sort_exact(r) for r in ra]
        eb = [sort_exact(r) for r in rb]
        if ea != eb:
            idx = next((i for i in range(min(len(ea), len(eb))) if ea[i] != eb[i]), min(len(ea), len(eb)))
            add({"kind": "sort_sequence", "play": play, "ctx": ctx, "view": view, "scope": scope,
                 "index": idx,
                 "first": ea[idx] if idx < len(ea) else None,
                 "second": eb[idx] if idx < len(eb) else None,
                 "lengths": [len(ea), len(eb)]})
        gstats = new_cont_stats()
        for a, b in zip(ra, rb):
            fold_continuous(continuous, a, b)
            fold_continuous(gstats, a, b)
        if gstats["compared"]:
            by_group[f"play={play} ctx={ctx} view={view} scope={scope}"] = gstats
    if continuous["compared"]:
        continuous["mean_abs_key"] = continuous["sum_abs_key"] / continuous["compared"]
    return {"match": count[0] == 0, "difference_count": count[0], "differences": differences,
            "continuous": {"overall": continuous, "by_group": by_group}}


def parse_frames_arg(text):
    if text is None:
        return None
    values = []
    for tok in text.split(","):
        if not UINT.match(tok) or int(tok) > MAX_U32:
            raise ValueError(f"bad --frames entry {tok!r}")
        values.append(int(tok))
    if not values or len(set(values)) != len(values):
        raise ValueError("--frames needs distinct entries")
    return values


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Validate TREEINV/R4SORTINV batches in one or two xray logs against R4PASS.")
    parser.add_argument("logs", nargs="+", help="one log to validate, or two logs to compare")
    parser.add_argument("--frames", help="expected play frames in order, e.g. 80,250,251,800,1775")
    parser.add_argument("--output", help="also write the JSON report to this file")
    args = parser.parse_args(argv)
    if len(args.logs) > 2:
        parser.error("at most two logs")
    try:
        expected = parse_frames_arg(args.frames)
    except ValueError as exc:
        parser.error(str(exc))
    logs = [parse_log(p, expected) for p in args.logs]
    if len(logs) == 1:
        report = {"mode": "single", "valid": logs[0]["valid"], "log": public(logs[0])}
        ok = logs[0]["valid"]
    else:
        cmp = compare_logs(logs[0], logs[1])
        ok = logs[0]["valid"] and logs[1]["valid"] and cmp["match"]
        report = {"mode": "pair", "valid": ok, "match": cmp["match"],
                  "difference_count": cmp["difference_count"], "differences": cmp["differences"],
                  "continuous": cmp["continuous"],
                  "first": public(logs[0]), "second": public(logs[1])}
    text = json.dumps(report, indent=2, ensure_ascii=True)
    if args.output:
        Path(args.output).write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
