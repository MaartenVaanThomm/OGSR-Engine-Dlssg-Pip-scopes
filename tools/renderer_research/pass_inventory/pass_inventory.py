"""Validate R4PASS pass-order and R4LAYOUT layout blocks in xray logs.

One log: every selected frame must be a complete R4PASS block followed by a
complete R4LAYOUT block, with continuous seq/ordinals, laminar per-context
scope nesting, own/inclusive draw counts reconciled against the ctxdraws
lines, and per-view layout totals reconciled against those same totals.
Two logs: the validated ordered event sequence per context (name, view,
depth, own draws, inclusive draws, in recorded order, never sorted) and the
ctxdraws totals must match, and the layout declarations must match as
content with per-view counts. Layout first-seen order is not compared
because it depends on thread recording order.

seq is CPU recording order of scope boundaries. Deferred-context scopes are
recorded into a command list that executes later, so equality here is about
recorded CPU order per context, not GPU execution order. Standard library
only; no graphics API is involved.
"""
import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

VIEWS = ("main", "pip", "frame")
ELEM_TYPES = {"unk", "f1", "f2", "f3", "f4", "c4u8", "u4", "s2", "s4",
              "u4n", "s2n", "s4n", "us2n", "us4n", "udec3", "dec3n", "h2", "h4"}
ELEM_USAGES = {"unk", "pos", "bw", "bi", "nrm", "psz", "tex", "tan", "bin",
               "tess", "post", "col", "fog", "dep", "smp"}
UINT = re.compile(r"^\d+$")
HASH8 = re.compile(r"^[0-9a-f]{8}$")
ELEM = re.compile(r"^s(\d+)\.(\d+)\.([a-z0-9]+)\.([a-z]+)(\d+)\.([vi])\.(\d+)$")
MAX_U32 = 0xFFFFFFFF
MAX_CTX = 32
MAX_LAYOUTS = 64
MAX_STREAMS = 8
MAX_ELEMS = 32
MAX_DIFFS = 100


def digest(entries):
    data = json.dumps(entries, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    return hashlib.sha256(data).hexdigest()


def uint(token, line_no, what, errors):
    if not UINT.match(token) or int(token) > MAX_U32:
        errors.append(f"line {line_no}: invalid {what} {token!r}")
        return None
    return int(token)


def kv_value(token, key, line_no, errors):
    if not token.startswith(key + "="):
        errors.append(f"line {line_no}: expected {key}=... got {token!r}")
        return None
    return token[len(key) + 1:]


def field_uint(token, key, line_no, errors):
    value = kv_value(token, key, line_no, errors)
    return None if value is None else uint(value, line_no, key, errors)


def parse_evt(tokens, line_no, errors):
    # R4PASS evt <n> seq=<b>-<e|open> view=.. ctx=.. kind=.. thr=.. depth=..
    #        draws=.. incl=.. <name>
    if len(tokens) != 12:
        errors.append(f"line {line_no}: R4PASS evt needs 12 tokens, got {len(tokens)}")
        return None
    serial = uint(tokens[2], line_no, "evt ordinal", errors)
    raw = kv_value(tokens[3], "seq", line_no, errors)
    view = kv_value(tokens[4], "view", line_no, errors)
    ctx = field_uint(tokens[5], "ctx", line_no, errors)
    kind = kv_value(tokens[6], "kind", line_no, errors)
    thr = field_uint(tokens[7], "thr", line_no, errors)
    depth = field_uint(tokens[8], "depth", line_no, errors)
    draws = field_uint(tokens[9], "draws", line_no, errors)
    incl = field_uint(tokens[10], "incl", line_no, errors)
    name = tokens[11]
    if "=" in name:
        errors.append(f"line {line_no}: evt name {name!r} looks like a field")
    if view not in VIEWS:
        errors.append(f"line {line_no}: bad view {view!r}")
    if kind not in ("imm", "def"):
        errors.append(f"line {line_no}: bad kind {kind!r}")
    if ctx is not None and ctx >= MAX_CTX:
        errors.append(f"line {line_no}: ctx {ctx} >= {MAX_CTX}")
    if thr is not None and thr < 1:
        errors.append(f"line {line_no}: thr must be >= 1, got {thr}")
    begin = end = None
    is_open = False
    if raw is not None:
        parts = raw.split("-")
        if len(parts) != 2:
            errors.append(f"line {line_no}: bad seq {raw!r}")
        else:
            begin = uint(parts[0], line_no, "seq begin", errors)
            if parts[1] == "open":
                is_open = True
            else:
                end = uint(parts[1], line_no, "seq end", errors)
            if begin is not None and begin < 1:
                errors.append(f"line {line_no}: seq begin must be >= 1")
            if end is not None and begin is not None and end <= begin:
                errors.append(f"line {line_no}: seq end {end} <= begin {begin}")
    if None in (serial, ctx, thr, depth, draws, incl) or view not in VIEWS or kind not in ("imm", "def"):
        return None
    if begin is None or (end is None and not is_open):
        return None
    return {"serial": serial, "begin": begin, "end": end, "open": is_open,
            "view": view, "ctx": ctx, "kind": kind, "thr": thr, "depth": depth,
            "draws": draws, "incl": incl, "name": name, "line": line_no}


def parse_layout(tokens, line_no, errors):
    # R4LAYOUT layout <ord> hash=.. nelem=.. nstream=.. sok=.. bad=..
    #           main=.. pip=.. frame=.. total=.. strides=.. elems=..
    if len(tokens) != 14:
        errors.append(f"line {line_no}: R4LAYOUT layout needs 14 tokens, got {len(tokens)}")
        return None
    ordinal = uint(tokens[2], line_no, "layout ordinal", errors)
    hash_tok = kv_value(tokens[3], "hash", line_no, errors)
    nelem = field_uint(tokens[4], "nelem", line_no, errors)
    nstream = field_uint(tokens[5], "nstream", line_no, errors)
    sok = field_uint(tokens[6], "sok", line_no, errors)
    bad = field_uint(tokens[7], "bad", line_no, errors)
    counts = {}
    for idx, view in enumerate(VIEWS):
        counts[view] = field_uint(tokens[8 + idx], view, line_no, errors)
    total = field_uint(tokens[11], "total", line_no, errors)
    strides_raw = kv_value(tokens[12], "strides", line_no, errors)
    elems_raw = kv_value(tokens[13], "elems", line_no, errors)
    if hash_tok is not None and not HASH8.match(hash_tok):
        errors.append(f"line {line_no}: bad layout hash {hash_tok!r} (want 8 lowercase hex)")
    if sok not in (0, 1):
        errors.append(f"line {line_no}: sok must be 0 or 1, got {sok!r}")
    if None not in (nelem, nstream, total) and nelem > MAX_ELEMS:
        errors.append(f"line {line_no}: nelem {nelem} > {MAX_ELEMS}")
    if None not in (nstream,) and nstream > MAX_STREAMS:
        errors.append(f"line {line_no}: nstream {nstream} > {MAX_STREAMS}")
    if None not in counts.values() and total is not None and total != sum(counts.values()):
        errors.append(f"line {line_no}: layout total {total} != main+pip+frame {sum(counts.values())}")
    strides = None
    if sok == 0:
        if strides_raw != "?":
            errors.append(f"line {line_no}: sok=0 needs strides=?, got {strides_raw!r}")
        strides = "?"
    elif sok == 1 and strides_raw is not None:
        parts = strides_raw.split(",")
        values = [uint(p, line_no, "stride", errors) for p in parts]
        if None not in values and nstream is not None and len(values) != nstream:
            errors.append(f"line {line_no}: {len(values)} strides for nstream={nstream}")
        if None in values or any(v == 0 for v in values if v is not None):
            errors.append(f"line {line_no}: strides must be positive, got {strides_raw!r}")
        strides = strides_raw
    elems = []
    if elems_raw is not None:
        if elems_raw == "-":
            elems = []
        else:
            elems = elems_raw.split(",")
        if nelem is not None and len(elems) != nelem:
            errors.append(f"line {line_no}: nelem={nelem} but {len(elems)} elem tokens")
        for tok in elems:
            m = ELEM.match(tok)
            if not m:
                errors.append(f"line {line_no}: malformed elem {tok!r}"); continue
            stream, _off, typ, usage, _idx, _cls, _step = m.groups()
            if typ not in ELEM_TYPES:
                errors.append(f"line {line_no}: unknown elem type {typ!r} in {tok!r}")
            if usage not in ELEM_USAGES:
                errors.append(f"line {line_no}: unknown elem usage {usage!r} in {tok!r}")
            if sok == 1 and nstream is not None and int(stream) >= nstream:
                errors.append(f"line {line_no}: elem stream {stream} >= nstream {nstream} in {tok!r}")
            if int(stream) >= MAX_STREAMS:
                errors.append(f"line {line_no}: elem stream {stream} >= {MAX_STREAMS} in {tok!r}")
    if None in (ordinal, nelem, nstream, sok, bad, total) or None in counts.values() or strides_raw is None or elems_raw is None:
        return None
    return {"ordinal": ordinal, "hash": hash_tok, "nelem": nelem, "nstream": nstream,
            "sok": sok, "bad": bad, "counts": counts, "total": total,
            "strides": strides, "elems": elems, "line": line_no}


def layout_key(rec):
    return ",".join(rec["elems"]) + "|strides=" + str(rec["strides"]) + f"|sok={rec['sok']}"


def check_begin(tokens, tag, line_no, errors):
    if len(tokens) not in (4, 5):
        errors.append(f"line {line_no}: {tag} begin needs 4 tokens, got {len(tokens)}"); return None
    play = field_uint(tokens[2], "play", line_no, errors)
    dev = field_uint(tokens[3], "dev", line_no, errors)
    if len(tokens) == 5:
        if tokens[4] != "incomplete=1":
            errors.append(f"line {line_no}: {tag} begin extra token {tokens[4]!r}")
        else:
            errors.append(f"line {line_no}: {tag} begin marked incomplete=1")
    return (play, dev)


def validate_frame(frame, errors):
    play = frame["play"]
    where = f"play={play}"
    evts = frame["events"]
    for expect, ev in enumerate(evts):
        if ev["serial"] != expect:
            errors.append(f"{where} line {ev['line']}: evt ordinal {ev['serial']} != {expect}")
    seqs = []
    for ev in evts:
        seqs.append(ev["begin"])
        if not ev["open"]:
            seqs.append(ev["end"])
    if sorted(seqs) != list(range(1, len(seqs) + 1)):
        errors.append(f"{where}: seq values are not the continuous range 1..{len(seqs)}")
    kinds = {}
    for ev in evts:
        if kinds.setdefault(ev["ctx"], ev["kind"]) != ev["kind"]:
            errors.append(f"{where} line {ev['line']}: ctx {ev['ctx']} kind {ev['kind']!r} conflicts with {kinds[ev['ctx']]!r}")
    # Laminar nesting per context; interleaving between contexts is allowed.
    children = {id(ev): [] for ev in evts}
    for ctx in sorted({ev["ctx"] for ev in evts}):
        stack = []
        for ev in sorted((e for e in evts if e["ctx"] == ctx), key=lambda e: (e["begin"], -(e["end"] or 0))):
            while stack and not stack[-1]["open"] and stack[-1]["end"] < ev["begin"]:
                stack.pop()
            if stack:
                top = stack[-1]
                if top["open"] or top["end"] < ev["end"]:
                    errors.append(f"{where} line {ev['line']}: ctx {ctx} scope {ev['name']!r} partially overlaps {top['name']!r}")
                children[id(top)].append(ev)
            if ev["depth"] != len(stack):
                errors.append(f"{where} line {ev['line']}: depth {ev['depth']} != nesting depth {len(stack)} for {ev['name']!r}")
            stack.append(ev)
        if stack:
            # Remaining scopes close with no later event on this ctx: their
            # ends must strictly decrease from outermost to innermost.
            if any(e["open"] for e in stack):
                errors.append(f"{where}: ctx {ctx} has unclosed scopes {[e['name'] for e in stack]}")
            else:
                ends = [e["end"] for e in stack]
                if ends != sorted(ends, reverse=True):
                    errors.append(f"{where}: ctx {ctx} trailing scopes are not nested: {[e['name'] for e in stack]}")
    def incl_calc(ev, seen):
        if id(ev) in seen:
            errors.append(f"{where}: cycle in scope nesting at {ev['name']!r}"); return 0
        seen = seen | {id(ev)}
        return ev["draws"] + sum(incl_calc(c, seen) for c in children[id(ev)])
    for ev in evts:
        calc = incl_calc(ev, set())
        if calc != ev["incl"]:
            errors.append(f"{where} line {ev['line']}: incl {ev['incl']} != own+descendants {calc} for {ev['name']!r}")
    end = frame["pass_end"]
    if end:
        if end["events"] != len(evts):
            errors.append(f"{where}: end events={end['events']} != {len(evts)} evt lines")
        if end["dropped"] != 0:
            errors.append(f"{where}: dropped={end['dropped']} (dropped scopes are rejected)")
        if end["bad_ctx"] != 0:
            errors.append(f"{where}: bad_ctx={end['bad_ctx']} (rejected)")
        if end["open"] != sum(1 for e in evts if e["open"]):
            errors.append(f"{where}: end open={end['open']} != open evt count {sum(1 for e in evts if e['open'])}")
        if end["open"] != 0:
            errors.append(f"{where}: {end['open']} scopes still open at frame end (incomplete)")
        if end["play_at_end"] != play:
            errors.append(f"{where}: play_at_end={end['play_at_end']} != play={play}")
        if end["dev"] != frame["dev"]:
            errors.append(f"{where}: end dev={end['dev']} != begin dev={frame['dev']}")
    # ctxdraws reconciliation: scoped own draws per (view,ctx) == total-unscoped.
    scoped = {}
    for ev in evts:
        key = (ev["view"], ev["ctx"])
        scoped[key] = scoped.get(key, 0) + ev["draws"]
    drawn = frame["ctxdraws"]
    for key in sorted(set(scoped) | set(drawn)):
        rec = drawn.get(key)
        want = scoped.get(key, 0)
        if rec is None:
            if want:
                errors.append(f"{where}: no ctxdraws line for view={key[0]} ctx={key[1]} with {want} scoped draws")
        elif rec["total"] - rec["unscoped"] != want:
            errors.append(f"{where}: ctxdraws view={key[0]} ctx={key[1]} total-unscoped={rec['total'] - rec['unscoped']} != scoped own draws {want}")
    # Layout reconciliation per view against ctxdraws totals.
    view_totals = {v: 0 for v in VIEWS}
    for (view, _ctx), rec in drawn.items():
        view_totals[view] += rec["total"]
    lay_totals = {v: frame["layout_unknown"][v] for v in VIEWS}
    for rec in frame["layouts"]:
        for v in VIEWS:
            lay_totals[v] += rec["counts"][v]
    for v in VIEWS:
        if lay_totals[v] != view_totals[v]:
            errors.append(f"{where}: layout+unknown {v} draws {lay_totals[v]} != ctxdraws {v} total {view_totals[v]}")


def parse_log(path, expected_frames):
    errors = []
    frames = []
    frame = None
    phase = "idle"  # idle -> pass -> layout -> idle
    enabled_frames = None
    try:
        lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError as exc:
        return {"path": str(path), "valid": False, "errors": [f"cannot read log: {exc}"],
                "frames": [], "totals": empty_totals()}
    for line_no, raw_line in enumerate(lines, 1):
        idx_pass = raw_line.find("R4PASS")
        idx_lay = raw_line.find("R4LAYOUT")
        starts = [i for i in (idx_pass, idx_lay) if i >= 0]
        if not starts:
            continue
        tokens = raw_line[min(starts):].split()
        tag, sub = tokens[0], tokens[1] if len(tokens) > 1 else ""
        if tag == "R4PASS" and sub == "error":
            errors.append(f"line {line_no}: engine reported {raw_line.strip()!r}"); continue
        if tag == "R4PASS" and sub == "enabled":
            if phase != "idle":
                errors.append(f"line {line_no}: R4PASS enabled inside a block")
            n = field_uint(tokens[2], "frames", line_no, errors) if len(tokens) == 3 else None
            if len(tokens) != 3 or n is None or not (1 <= n <= 16):
                errors.append(f"line {line_no}: malformed R4PASS enabled line")
            else:
                enabled_frames = n
            continue
        if tag == "R4PASS" and sub == "begin":
            if phase != "idle":
                errors.append(f"line {line_no}: R4PASS begin inside a block (previous block incomplete)"); continue
            got = check_begin(tokens, "R4PASS", line_no, errors)
            if got is None or None in got:
                continue
            frame = {"play": got[0], "dev": got[1], "events": [], "ctxdraws": {},
                     "pass_end": None, "layouts": [], "layout_unknown": {v: 0 for v in VIEWS},
                     "layout_seen_unknown": False, "complete": False}
            phase = "pass"
            continue
        if tag == "R4PASS" and sub == "evt":
            if phase != "pass" or frame is None:
                errors.append(f"line {line_no}: R4PASS evt outside a pass block"); continue
            if frame["ctxdraws"] or frame["pass_end"] is not None:
                errors.append(f"line {line_no}: R4PASS evt after ctxdraws/end")
            rec = parse_evt(tokens, line_no, errors)
            if rec is not None:
                frame["events"].append(rec)
            continue
        if tag == "R4PASS" and sub == "ctxdraws":
            if phase != "pass" or frame is None:
                errors.append(f"line {line_no}: R4PASS ctxdraws outside a pass block"); continue
            if len(tokens) != 7:
                errors.append(f"line {line_no}: R4PASS ctxdraws needs 7 tokens, got {len(tokens)}"); continue
            view = kv_value(tokens[2], "view", line_no, errors)
            ctx = field_uint(tokens[3], "ctx", line_no, errors)
            kind = kv_value(tokens[4], "kind", line_no, errors)
            total = field_uint(tokens[5], "total", line_no, errors)
            unscoped = field_uint(tokens[6], "unscoped", line_no, errors)
            if view not in VIEWS or kind not in ("imm", "def") or None in (ctx, total, unscoped):
                errors.append(f"line {line_no}: malformed R4PASS ctxdraws"); continue
            if ctx >= MAX_CTX or total == 0 or unscoped > total:
                errors.append(f"line {line_no}: bad ctxdraws ctx={ctx} total={total} unscoped={unscoped}"); continue
            key = (view, ctx)
            if key in frame["ctxdraws"]:
                errors.append(f"line {line_no}: duplicate ctxdraws for view={view} ctx={ctx}"); continue
            frame["ctxdraws"][key] = {"kind": kind, "total": total, "unscoped": unscoped, "line": line_no}
            continue
        if tag == "R4PASS" and sub == "end":
            if phase != "pass" or frame is None:
                errors.append(f"line {line_no}: R4PASS end outside a pass block"); continue
            if len(tokens) != 9:
                errors.append(f"line {line_no}: R4PASS end needs 9 tokens, got {len(tokens)}"); continue
            rec = {"play": field_uint(tokens[2], "play", line_no, errors),
                   "play_at_end": field_uint(tokens[3], "play_at_end", line_no, errors),
                   "dev": field_uint(tokens[4], "dev", line_no, errors),
                   "events": field_uint(tokens[5], "events", line_no, errors),
                   "dropped": field_uint(tokens[6], "dropped", line_no, errors),
                   "open": field_uint(tokens[7], "open", line_no, errors),
                   "bad_ctx": field_uint(tokens[8], "bad_ctx", line_no, errors),
                   "line": line_no}
            if rec["play"] != frame["play"]:
                errors.append(f"line {line_no}: R4PASS end play={rec['play']} != begin play={frame['play']}")
            if None in rec.values():
                errors.append(f"line {line_no}: malformed R4PASS end"); continue
            frame["pass_end"] = rec
            phase = "layout_begin"
            continue
        if tag == "R4LAYOUT" and sub == "begin":
            if phase != "layout_begin" or frame is None:
                errors.append(f"line {line_no}: R4LAYOUT begin not right after R4PASS end"); continue
            got = check_begin(tokens, "R4LAYOUT", line_no, errors)
            if got is None or None in got:
                continue
            if got != (frame["play"], frame["dev"]):
                errors.append(f"line {line_no}: R4LAYOUT begin play/dev {got} != R4PASS {(frame['play'], frame['dev'])}")
            phase = "layout"
            continue
        if tag == "R4LAYOUT" and sub == "layout":
            if phase != "layout" or frame is None:
                errors.append(f"line {line_no}: R4LAYOUT layout outside a layout block"); continue
            if frame["layout_seen_unknown"]:
                errors.append(f"line {line_no}: R4LAYOUT layout after unknown line")
            rec = parse_layout(tokens, line_no, errors)
            if rec is not None:
                frame["layouts"].append(rec)
            continue
        if tag == "R4LAYOUT" and sub == "unknown":
            if phase != "layout" or frame is None:
                errors.append(f"line {line_no}: R4LAYOUT unknown outside a layout block"); continue
            if len(tokens) != 6:
                errors.append(f"line {line_no}: R4LAYOUT unknown needs 6 tokens, got {len(tokens)}"); continue
            vals = {}
            for idx, view in enumerate(VIEWS):
                vals[view] = field_uint(tokens[2 + idx], view, line_no, errors)
            total = field_uint(tokens[5], "total", line_no, errors)
            if None in vals.values() or total is None:
                errors.append(f"line {line_no}: malformed R4LAYOUT unknown"); continue
            if total != sum(vals.values()):
                errors.append(f"line {line_no}: R4LAYOUT unknown total {total} != sum {sum(vals.values())}")
            if frame["layout_seen_unknown"]:
                errors.append(f"line {line_no}: duplicate R4LAYOUT unknown line")
            frame["layout_unknown"] = vals
            frame["layout_seen_unknown"] = True
            continue
        if tag == "R4LAYOUT" and sub == "end":
            if phase != "layout" or frame is None:
                errors.append(f"line {line_no}: R4LAYOUT end outside a layout block"); continue
            if len(tokens) != 6:
                errors.append(f"line {line_no}: R4LAYOUT end needs 6 tokens, got {len(tokens)}"); continue
            play = field_uint(tokens[2], "play", line_no, errors)
            dev = field_uint(tokens[3], "dev", line_no, errors)
            nlay = field_uint(tokens[4], "layouts", line_no, errors)
            bad_ctx = field_uint(tokens[5], "bad_ctx", line_no, errors)
            if None in (play, dev, nlay, bad_ctx):
                errors.append(f"line {line_no}: malformed R4LAYOUT end"); continue
            if (play, dev) != (frame["play"], frame["dev"]):
                errors.append(f"line {line_no}: R4LAYOUT end play/dev {(play, dev)} != {(frame['play'], frame['dev'])}")
            if nlay != len(frame["layouts"]):
                errors.append(f"line {line_no}: R4LAYOUT end layouts={nlay} != {len(frame['layouts'])} layout lines")
            if bad_ctx != 0:
                errors.append(f"line {line_no}: R4LAYOUT bad_ctx={bad_ctx} (rejected)")
            if not frame["layout_seen_unknown"]:
                errors.append(f"line {line_no}: R4LAYOUT block has no unknown line")
            if len(frame["layouts"]) > MAX_LAYOUTS:
                errors.append(f"line {line_no}: {len(frame['layouts'])} layouts > {MAX_LAYOUTS}")
            for expect, rec in enumerate(frame["layouts"], 1):
                if rec["ordinal"] != expect:
                    errors.append(f"play={play} line {rec['line']}: layout ordinal {rec['ordinal']} != {expect}")
            seen_keys = {}
            for rec in frame["layouts"]:
                key = layout_key(rec)
                if key in seen_keys:
                    errors.append(f"play={play} line {rec['line']}: duplicate layout content (first at line {seen_keys[key]})")
                seen_keys[key] = rec["line"]
            frame["complete"] = True
            frames.append(frame)
            frame = None
            phase = "idle"
            continue
        errors.append(f"line {line_no}: unknown or misplaced record {tokens[:2]!r}")
    if frame is not None and not frame["complete"]:
        errors.append(f"play={frame['play']}: incomplete trailing block (no complete R4PASS+R4LAYOUT)")
        frames.append(frame)
    return finish_log(path, frames, errors, expected_frames, enabled_frames)


def empty_totals():
    return {"frames": 0, "events": 0, "named_scopes": 0, "named_scope_names": [],
            "backend_draws": 0, "unscoped_draws": 0, "declarations": 0}


def event_sequence(frame, ctx):
    # Recorded order within the context: sorted by begin seq, which is the
    # printed order filtered to this context. Never sorted by name or draws.
    evts = sorted((e for e in frame["events"] if e["ctx"] == ctx), key=lambda e: e["begin"])
    return [[e["name"], e["view"], e["depth"], e["draws"], e["incl"]] for e in evts]


def summarize_frame(frame):
    by_view = {v: 0 for v in VIEWS}
    unscoped_by_view = {v: 0 for v in VIEWS}
    for (view, _ctx), rec in frame["ctxdraws"].items():
        by_view[view] += rec["total"]
        unscoped_by_view[view] += rec["unscoped"]
    contexts = {}
    ctx_ids = sorted({e["ctx"] for e in frame["events"]} | {c for (_v, c) in frame["ctxdraws"]})
    for ctx in ctx_ids:
        kinds = {e["kind"] for e in frame["events"] if e["ctx"] == ctx}
        kinds |= {r["kind"] for (_v, c), r in frame["ctxdraws"].items() if c == ctx}
        total = sum(r["total"] for (_v, c), r in frame["ctxdraws"].items() if c == ctx)
        unscoped = sum(r["unscoped"] for (_v, c), r in frame["ctxdraws"].items() if c == ctx)
        seq = event_sequence(frame, ctx)
        contexts[str(ctx)] = {"kind": sorted(kinds)[-1] if kinds else None, "events": len(seq),
                              "total": total, "unscoped": unscoped, "digest": digest(seq),
                              "sequence": seq}
    layout_entries = []
    for rec in frame["layouts"]:
        layout_entries.append({"key": layout_key(rec), "hash": rec["hash"], "bad": rec["bad"],
                               "nelem": rec["nelem"], "nstream": rec["nstream"], "sok": rec["sok"],
                               "counts": dict(rec["counts"]), "total": rec["total"]})
    # Content-sorted digest: first-seen order across threads is not significant.
    layout_entries_sorted = sorted(layout_entries, key=lambda r: r["key"])
    return {"play": frame["play"], "dev": frame["dev"], "complete": frame["complete"],
            "events": len(frame["events"]),
            "named_scopes": sorted({e["name"] for e in frame["events"]}),
            "draws_by_view": by_view, "unscoped_by_view": unscoped_by_view,
            "backend_draws": sum(by_view.values()), "unscoped_draws": sum(unscoped_by_view.values()),
            "contexts": contexts,
            "ctxdraws": {f"{v}@{c}": {"kind": r["kind"], "total": r["total"], "unscoped": r["unscoped"]}
                         for (v, c), r in sorted(frame["ctxdraws"].items())},
            "layouts": len(frame["layouts"]), "layout_unknown": dict(frame["layout_unknown"]),
            "layout_unknown_total": sum(frame["layout_unknown"].values()),
            "layout_digest": digest(layout_entries_sorted),
            "layout_entries": layout_entries_sorted}


def finish_log(path, frames, errors, expected_frames, enabled_frames):
    plays = [f["play"] for f in frames]
    if not frames:
        errors.append("no complete R4PASS/R4LAYOUT blocks found")
    if len(set(plays)) != len(plays):
        errors.append(f"duplicate frame play values {plays}")
    if expected_frames is not None:
        if plays != list(expected_frames):
            errors.append(f"expected frames {list(expected_frames)} in order, got {plays}")
        if enabled_frames is not None and enabled_frames != len(expected_frames):
            errors.append(f"R4PASS enabled frames={enabled_frames} != --frames count {len(expected_frames)}")
    for frame in frames:
        if frame["complete"]:
            validate_frame(frame, errors)
    summaries = [summarize_frame(f) for f in frames]
    names = sorted({n for s in summaries for n in s["named_scopes"]})
    declarations = {e["key"] for s in summaries for e in s["layout_entries"]}
    totals = {"frames": len(summaries), "events": sum(s["events"] for s in summaries),
              "named_scopes": len(names), "named_scope_names": names,
              "backend_draws": sum(s["backend_draws"] for s in summaries),
              "unscoped_draws": sum(s["unscoped_draws"] for s in summaries),
              "declarations": len(declarations)}
    return {"path": str(path), "valid": not errors, "complete_blocks": sum(1 for f in frames if f["complete"]),
            "enabled_frames": enabled_frames, "errors": errors, "frames": summaries, "totals": totals,
            "_raw_frames": frames}


def public(log):
    return {k: v for k, v in log.items() if not k.startswith("_")}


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
        return {"match": False, "difference_count": count[0], "differences": differences}
    for fa, fb in zip(first["frames"], second["frames"]):
        play = fa["play"]
        for ctx in sorted(set(fa["contexts"]) | set(fb["contexts"]), key=int):
            ca, cb = fa["contexts"].get(ctx), fb["contexts"].get(ctx)
            if ca is None or cb is None:
                add({"kind": "context_missing", "play": play, "ctx": int(ctx),
                     "first": None if ca is None else ca["events"],
                     "second": None if cb is None else cb["events"]}); continue
            if ca["kind"] != cb["kind"]:
                add({"kind": "context_kind", "play": play, "ctx": int(ctx), "first": ca["kind"], "second": cb["kind"]})
            sa, sb = ca["sequence"], cb["sequence"]
            if sa != sb:
                idx = next((i for i in range(min(len(sa), len(sb))) if sa[i] != sb[i]), min(len(sa), len(sb)))
                add({"kind": "event_sequence", "play": play, "ctx": int(ctx), "index": idx,
                     "first": sa[idx] if idx < len(sa) else None,
                     "second": sb[idx] if idx < len(sb) else None,
                     "lengths": [len(sa), len(sb)]})
        for key in sorted(set(fa["ctxdraws"]) | set(fb["ctxdraws"])):
            if fa["ctxdraws"].get(key) != fb["ctxdraws"].get(key):
                add({"kind": "ctxdraws", "play": play, "view_ctx": key,
                     "first": fa["ctxdraws"].get(key), "second": fb["ctxdraws"].get(key)})
        if fa["layout_unknown"] != fb["layout_unknown"]:
            add({"kind": "layout_unknown", "play": play,
                 "first": fa["layout_unknown"], "second": fb["layout_unknown"]})
        la = {e["key"]: e for e in fa["layout_entries"]}
        lb = {e["key"]: e for e in fb["layout_entries"]}
        for key in sorted(set(la) | set(lb)):
            if la.get(key) != lb.get(key):
                add({"kind": "layout", "play": play, "layout": key,
                     "first": la.get(key), "second": lb.get(key)})
    return {"match": count[0] == 0, "difference_count": count[0], "differences": differences}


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
    parser = argparse.ArgumentParser(description="Validate R4PASS/R4LAYOUT blocks in one or two xray logs.")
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
                  "first": public(logs[0]), "second": public(logs[1])}
    text = json.dumps(report, indent=2, ensure_ascii=True)
    if args.output:
        Path(args.output).write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
