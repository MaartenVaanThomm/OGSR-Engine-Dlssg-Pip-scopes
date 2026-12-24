#!/usr/bin/env python3
"""Offline fail-closed validator for N5 level-life telemetry (LEVELLIFE logs).

Python standard library only, CPU only, no D3D/DXGI dependencies.

Validates one same-process game log holding N repeated level load/unload
cycles plus one shutdown:

- Markers only count at the start of the message part of a log line: either
  at the raw line start or after a genuine engine timestamp prefix
  ``[dd.mm.yy hh:mm:ss.mmm] [thread]``.
- Known noise subcommands are accepted and ignored: ``LEVELCAT buffer``,
  ``LEVELTEX image``, ``LEVELIVE present``. Any other unknown subcommand of
  those prefixes fails.
- The lifecycle events must form one strict, non-overlapping sequence:
  the startup pair, then per cycle i (gen i, sequential 1..N, in order)
  ``LEVELCAT begin``, ``LEVELCAT ready``, ``LEVELTEX begin``,
  ``LEVELTEX ready``, ``LEVELLIFE load gen=i ...``, zero or more
  ``LEVELIVE view`` / ``LEVELLIFE resize`` + ``R5RESIZE`` pairs, then
  ``LEVELLIFE unload gen=i ...``, ``LEVELCAT unload``, ``LEVELTEX unload``;
  finally ``R5AA``, one ``LEVELLIFE shutdown``, ``R5NATIVE end``. Every
  ``LEVELIVE view`` must sit inside a loaded interval, and every
  ``LEVELLIFE resize`` (including gen=0) must be immediately followed by an
  ``R5RESIZE`` line while every ``R5RESIZE`` must follow a ``LEVELLIFE
  resize`` or an identical ``R5RESIZE`` (window mode emits two identical
  ``R5RESIZE`` lines per vid_restart). The startup pair is exactly one
  ``LEVELLIFE resize gen=0`` + ``R5RESIZE 2560 1440``.
- The single ``LEVELLIFE shutdown`` follows ``R5AA`` and precedes
  ``R5NATIVE end``, carries the final generation, and repeats the final
  unload's arena high-water values.
- LEVELLIFE contract:
  ``LEVELLIFE <load|unload|resize|shutdown> gen=<n> buffers=<n> geoBytes=<n>
  textures=<n> texBytes=<n> heaps=<n> targets=<n> fence=<n> completed=<n>
  arenaBytes=<n> arenaDesc=<n> stale=<n>`` with canonical unsigned decimal
  (uint64) fields. Malformed life lines fail.
- Cordons: on load and resize buffers=50, geoBytes=88171692, textures=403,
  texBytes=244023348, heaps=2; on unload and shutdown all five are zero;
  targets=0 at every measured boundary; stale=0 for gen 1 and 1 for every
  later generation. With --gloss the active load/resize cordon is instead
  textures=704, texBytes=551347240 (403 + 301 catalogued -level_deferred
  static gloss textures, 244023348 + 307323892 bytes); with ``--detail``
  the active load/resize cordon is instead textures=792,
  texBytes=601506576; every other rule, including zero counts on
  unload/shutdown, is unchanged.
- fence/completed are nonzero, never decrease in log order,
  completed >= fence, never UINT64_MAX; fence strictly increases at each
  unload, resize and shutdown line (loads may retain the previous drained
  value, including zero initially).
- arenaBytes/arenaDesc are zero on load, bounded by 8 MiB / 256 on every row
  of a loaded era (16 MiB / 256 with --local only), and positive at unload;
  the report carries the per-gen high water and fails on permanent heap
  growth (a strictly increasing high-water sequence across generations).
- With --local the log must also carry at least one well-formed
  ``LEVELLOCAL dev play main|pip n cookieHash`` line (decimal dev/play,
  n=0..80, lowercase hex16 cookie hash, timestamp prefix tolerated like
  LEVELLIFE); ``LEVELLOCALVOL`` / ``LEVELLOCALMAT`` lines are different
  metrics and do not count as evidence.
- --cycles is hard-bounded (no range(cycles) allocation for absurd callers).
- ``R5RESIZE`` lines reconcile exactly with ``--resizes`` (count, order,
  dimensions) and each must directly follow a ``LEVELLIFE resize`` line;
  without ``--resizes`` no resize life/R5RESIZE lines are expected.
- Exactly one ``R5NATIVE end presents=<n> retired=<n>`` with
  presents == retired > 3.
- No ``LEVELIVE error`` / ``LEVELTEX error`` / ``LEVELCAT error`` lines and
  no unknown subcommands of those prefixes.

Usage:
    python level_life.py --log FILE --cycles N [--resizes WxH,WxH] [--gloss | --detail | --parallax | --wind | --local | --ogsr | --ogsr-local] [--output REPORT.json]

Exit codes: 0 = pass, 1 = validation failed, 2 = bad caller input
(missing/unreadable log, argparse error). The JSON report is printed to
stdout and, with --output, also written to that file.

Author — Mistral Large 4; Muse Ember 1.0 (T3 Code)
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

TOOL = "renderer-level-life-validator"

UINT64_MAX = 0xFFFFFFFFFFFFFFFF
ARENA_BYTES_MAX = 8 * 1024 * 1024  # 8 MiB (default, gloss, detail, parallax, wind)
ARENA_BYTES_MAX_LOCAL = 16 * 1024 * 1024  # 16 MiB (--local only)
ARENA_DESC_MAX = 256
# Hard caller bound so an absurd --cycles cannot make the validator allocate
# or spin; a real same-process run is a handful of cycles.
MAX_CYCLES = 1_000_000
STARTUP_RESIZE = (2560, 1440)

# Cordon values frozen by the N5 contract.
CORDON_BUFFERS = 50
CORDON_GEO_BYTES = 88171692
CORDON_TEXTURES = 403
CORDON_TEX_BYTES = 244023348
CORDON_HEAPS = 2
# N7 M1 -level_deferred static gloss catalog additions, applied only with
# --gloss: 301 extra textures, 307323892 extra bytes on active load/resize.
GLOSS_ADDED_TEXTURES = 301
GLOSS_ADDED_TEX_BYTES = 307323892
GLOSS_TEXTURES = CORDON_TEXTURES + GLOSS_ADDED_TEXTURES  # 704
GLOSS_TEX_BYTES = CORDON_TEX_BYTES + GLOSS_ADDED_TEX_BYTES  # 551347240
# Detail catalog additions, applied only with --detail: 792 textures and
# 601506576 bytes on active load/resize.
DETAIL_TEXTURES = 792
DETAIL_TEX_BYTES = 601506576
# Parallax catalog additions, applied only with --parallax: 1035 textures and
# 821343872 bytes on active load/resize (detail 792 + 243, 601506576 + 219837296).
PARALLAX_ADDED_TEXTURES = 243
PARALLAX_ADDED_TEX_BYTES = 219837296
PARALLAX_TEXTURES = DETAIL_TEXTURES + PARALLAX_ADDED_TEXTURES  # 1035
PARALLAX_TEX_BYTES = DETAIL_TEX_BYTES + PARALLAX_ADDED_TEX_BYTES  # 821343872
# Wind catalog additions, applied only with --wind: 1036 textures and
# 821693396 bytes on active load/resize (parallax 1035 + 1, 821343872 + 349524).
WIND_ADDED_TEXTURES = 1
WIND_ADDED_TEX_BYTES = 349524
WIND_TEXTURES = PARALLAX_TEXTURES + WIND_ADDED_TEXTURES  # 1036
WIND_TEX_BYTES = PARALLAX_TEX_BYTES + WIND_ADDED_TEX_BYTES  # 821693396
# Local profile (--local): exactly the wind texture/byte inventory
# (1036 textures, 821693396 bytes); only the arena bound and the
# LEVELLOCAL evidence requirement differ.
LOCAL_TEXTURES = WIND_TEXTURES
LOCAL_TEX_BYTES = WIND_TEX_BYTES

LIFE_FIELDS = (
    "gen", "buffers", "geoBytes", "textures", "texBytes", "heaps",
    "targets", "fence", "completed", "arenaBytes", "arenaDesc", "stale",
)
LIFE_KINDS = ("load", "unload", "resize", "shutdown")

# Non-capturing inner group: callers splice pattern[1:-1] into larger regexes
# and rely on their own capture indices (a capturing group here would shadow
# the following field, e.g. R5NATIVE retired reading back presents).
CANON_UINT_RE = re.compile(r"^(?:0|[1-9][0-9]*)$")
# Genuine engine timestamp prefix: [13.12.26 20:17:39.116] [5088]
LOG_PREFIX_RE = re.compile(
    r"^(?:\[\d{2}\.\d{2}\.\d{2,4}\s+\d{2}:\d{2}:\d{2}\.\d{3}\]\s+\[[^\]]+\]\s+)?(.*)$"
)
_U64 = r"0|[1-9][0-9]*"
LEVELLIFE_RE = re.compile(
    r"^LEVELLIFE (" + "|".join(LIFE_KINDS) + r")"
    + r"".join(rf" {name}=({_U64})" for name in LIFE_FIELDS)
    + r"$"
)
LEVELIVE_VIEW_RE = re.compile(
    r"^LEVELIVE view (\S+) (\S+) (main|pip) (\S+) (" + CANON_UINT_RE.pattern[1:-1] + r")"
)
R5RESIZE_RE = re.compile(r"^R5RESIZE (0|[1-9][0-9]*) (0|[1-9][0-9]*)$")
R5NATIVE_END_RE = re.compile(
    r"^R5NATIVE end presents=(" + CANON_UINT_RE.pattern[1:-1] + r")"
    r" retired=(" + CANON_UINT_RE.pattern[1:-1] + r")$"
)
# LEVELLOCAL dev play main|pip n cookieHash16 [cookie2Hash16 maskLow16 [maskHigh16]]
# (6, 8 or 9 fields): decimal dev/play, n=0..80 (80 = level_local::kMaxVolumes,
# checked in parse_log), lowercase hex16 words. The high mask word (bits 64-79)
# is only logged when nonzero.
LEVELLOCAL_RE = re.compile(
    r"^LEVELLOCAL (" + CANON_UINT_RE.pattern[1:-1] + r")"
    r" (" + CANON_UINT_RE.pattern[1:-1] + r") (main|pip)"
    r" (" + CANON_UINT_RE.pattern[1:-1] + r") ([0-9a-f]{16})"
    r"(?: [0-9a-f]{16} [0-9a-f]{16}(?: (?!0{16}$)[0-9a-f]{16})?)?$"
)


def strip_log_prefix(line: str) -> str:
    line = line.rstrip("\r\n")
    m = LOG_PREFIX_RE.match(line)
    return m.group(1) if m else line


def parse_uint64(tok: str) -> int | None:
    """Canonical decimal uint64: no sign, no leading zeros, <= 2^64-1."""
    if not CANON_UINT_RE.match(tok):
        return None
    v = int(tok)
    return v if v <= UINT64_MAX else None


@dataclass
class LifeRow:
    kind: str
    values: dict[str, int]
    lineno: int


@dataclass
class ParsedLog:
    errors: list[str] = field(default_factory=list)
    life_rows: list[LifeRow] = field(default_factory=list)
    events: list[tuple[int, str, Any]] = field(default_factory=list)  # (lineno, kind, payload)
    view_gens: list[tuple[int, int, str]] = field(default_factory=list)  # (lineno, gen, view)
    resizes: list[tuple[int, int, int]] = field(default_factory=list)  # (lineno, w, h)
    r5aa_lines: list[int] = field(default_factory=list)
    native_end: tuple[int, int, int] | None = None  # (lineno, presents, retired)
    local_evidence: list[tuple[int, str, int]] = field(default_factory=list)  # (lineno, view, n)
    msgs: dict[int, str] = field(default_factory=dict)  # lineno -> stripped message


def parse_log(lines: list[str]) -> ParsedLog:
    run = ParsedLog()
    for lineno, raw in enumerate(lines, 1):
        msg = strip_log_prefix(raw)
        run.msgs[lineno] = msg
        if msg.startswith("LEVELLOCALVOL") or msg.startswith("LEVELLOCALMAT"):
            # Distinct local-light metrics, not LEVELLOCAL evidence.
            continue
        if msg.startswith("LEVELLOCAL"):
            m = LEVELLOCAL_RE.match(msg)
            if not m or int(m.group(4)) > 80:
                run.errors.append(f"malformed_levellocal_line_{lineno}:{msg[:160]}")
                continue
            run.local_evidence.append((lineno, m.group(3), int(m.group(4))))
            continue
        if msg.startswith("LEVELLIFE"):
            m = LEVELLIFE_RE.match(msg)
            if not m:
                run.errors.append(f"malformed_levellife_line_{lineno}:{msg[:160]}")
                continue
            values = {name: int(g) for name, g in zip(LIFE_FIELDS, m.groups()[1:])}
            row = LifeRow(m.group(1), values, lineno)
            run.life_rows.append(row)
            run.events.append((lineno, "life", row))
            continue
        if msg.startswith("LEVELIVE"):
            parts = msg.split()
            if len(parts) >= 2 and parts[1] == "error":
                run.errors.append(f"levelive_error_line_{lineno}:{msg[:160]}")
                continue
            if len(parts) >= 2 and parts[1] == "view":
                m = LEVELIVE_VIEW_RE.match(msg)
                if not m:
                    run.errors.append(f"malformed_levelive_view_line_{lineno}:{msg[:160]}")
                    continue
                gen = parse_uint64(m.group(5))
                if gen is None:
                    run.errors.append(f"malformed_levelive_view_gen_line_{lineno}")
                    continue
                run.view_gens.append((lineno, gen, m.group(3)))
                run.events.append((lineno, "view", (gen, m.group(3))))
                continue
            if len(parts) >= 2 and parts[1] == "present":
                # Per-frame present telemetry; known noise, not a lifecycle marker.
                continue
            run.errors.append(f"unknown_levelive_line_{lineno}:{msg[:160]}")
            continue
        if msg.startswith("LEVELTEX") or msg.startswith("LEVELCAT"):
            parts = msg.split()
            if len(parts) >= 2 and parts[1] == "error":
                run.errors.append(f"{parts[0].lower()}_error_line_{lineno}:{msg[:160]}")
                continue
            sub = parts[1] if len(parts) > 1 else ""
            if parts[0] == "LEVELCAT" and sub in ("begin", "ready", "unload"):
                run.events.append((lineno, f"cat_{sub}", None))
                continue
            if parts[0] == "LEVELTEX" and sub in ("begin", "ready", "unload"):
                run.events.append((lineno, f"tex_{sub}", None))
                continue
            if parts[0] == "LEVELCAT" and sub == "buffer":
                # Per-buffer catalog telemetry; known noise, not a lifecycle marker.
                continue
            if parts[0] == "LEVELTEX" and sub == "image":
                # Per-image texture telemetry; known noise, not a lifecycle marker.
                continue
            run.errors.append(f"unknown_{parts[0].lower()}_line_{lineno}:{msg[:160]}")
            continue
        if msg.startswith("R5RESIZE"):
            m = R5RESIZE_RE.match(msg)
            if not m:
                run.errors.append(f"malformed_r5resize_line_{lineno}:{msg[:160]}")
                continue
            run.resizes.append((lineno, int(m.group(1)), int(m.group(2))))
            run.events.append((lineno, "r5resize", (int(m.group(1)), int(m.group(2)))))
            continue
        if msg.startswith("R5AA"):
            run.r5aa_lines.append(lineno)
            run.events.append((lineno, "r5aa", None))
            continue
        if msg.startswith("R5NATIVE"):
            m = R5NATIVE_END_RE.match(msg)
            if m:
                run.native_end = (lineno, int(m.group(1)), int(m.group(2)))
                run.events.append((lineno, "native_end", run.native_end))
            continue
    return run


def check_lifecycle_sequence(
    run: ParsedLog, gens: list[int], errors: list[str]
) -> None:
    """Strict in-order, non-overlapping lifecycle sequence over run.events:

    startup pair (life resize gen=0 then R5RESIZE), then per gen g:
    cat_begin, cat_ready, tex_begin, tex_ready, life load gen=g, any number of
    (view gen=g | life resize gen=g + R5RESIZE), life unload gen=g, cat_unload,
    tex_unload; finally r5aa, life shutdown, native_end. Any deviation (wrong
    order, overlapping gens, view outside a loaded interval, orphan marker)
    fails. Stops at the first structural mismatch to avoid error spam.
    """
    ev = run.events
    i = 0

    def bad(msg: str) -> bool:
        errors.append(msg)
        return True

    def peek():
        return ev[i] if i < len(ev) else None

    def take():
        nonlocal i
        e = ev[i]
        i += 1
        return e

    # Startup pair first: LEVELLIFE resize gen=0 immediately followed by R5RESIZE.
    e = peek()
    if e is None or e[1] != "life" or e[2].kind != "resize" or e[2].values["gen"] != 0:
        if bad("sequence: log must open with the LEVELLIFE resize gen=0 startup pair"):
            return
    take()
    e = peek()
    if e is None or e[1] != "r5resize":
        if bad("sequence: startup LEVELLIFE resize gen=0 must be immediately followed by R5RESIZE"):
            return
    take()

    for g in gens:
        for want in ("cat_begin", "cat_ready", "tex_begin", "tex_ready"):
            e = peek()
            if e is None or e[1] != want:
                if bad(f"sequence gen_{g}: expected {want}, got {e[1] if e else 'end of log'} (line {e[0] if e else '-'})"):
                    return
            take()
        e = peek()
        if e is None or e[1] != "life" or e[2].kind != "load" or e[2].values["gen"] != g:
            if bad(f"sequence gen_{g}: expected LEVELLIFE load gen={g}, got {e[1] if e else 'end of log'} (line {e[0] if e else '-'})"):
                return
        take()
        # Loaded era: views and resize+R5RESIZE pairs until the unload.
        while True:
            e = peek()
            if e is None:
                if bad(f"sequence gen_{g}: loaded era never closes (missing LEVELLIFE unload)"):
                    return
            if e[1] == "view":
                if e[2][0] != g:
                    if bad(f"sequence gen_{g}: view generation {e[2][0]} at line {e[0]} != {g}"):
                        return
                take()
                continue
            if e[1] == "life" and e[2].kind == "resize":
                if e[2].values["gen"] != g:
                    if bad(f"sequence gen_{g}: resize generation {e[2].values['gen']} at line {e[0]} != {g}"):
                        return
                take()
                e2 = peek()
                if e2 is None or e2[1] != "r5resize":
                    if bad(f"sequence gen_{g}: LEVELLIFE resize at line {e[0]} must be immediately followed by R5RESIZE"):
                        return
                # Window mode emits two identical R5RESIZE lines per
                # vid_restart; consume the whole run.
                while peek() is not None and peek()[1] == "r5resize":
                    take()
                continue
            break
        e = peek()
        if e is None or e[1] != "life" or e[2].kind != "unload" or e[2].values["gen"] != g:
            if bad(f"sequence gen_{g}: expected LEVELLIFE unload gen={g}, got {e[1] if e else 'end of log'} (line {e[0] if e else '-'})"):
                return
        take()
        for want in ("cat_unload", "tex_unload"):
            e = peek()
            if e is None or e[1] != want:
                if bad(f"sequence gen_{g}: expected {want} after LEVELLIFE unload, got {e[1] if e else 'end of log'} (line {e[0] if e else '-'})"):
                    return
            take()

    e = peek()
    if e is None or e[1] != "r5aa":
        if bad(f"sequence: expected R5AA after the last cycle, got {e[1] if e else 'end of log'} (line {e[0] if e else '-'})"):
            return
    take()
    e = peek()
    if e is None or e[1] != "life" or e[2].kind != "shutdown":
        if bad(f"sequence: expected LEVELLIFE shutdown after R5AA, got {e[1] if e else 'end of log'} (line {e[0] if e else '-'})"):
            return
    take()
    e = peek()
    if e is None or e[1] != "native_end":
        if bad(f"sequence: expected R5NATIVE end after LEVELLIFE shutdown, got {e[1] if e else 'end of log'} (line {e[0] if e else '-'})"):
            return
    take()
    if i != len(ev):
        n, k = ev[i][0], ev[i][1]
        bad(f"sequence: unexpected extra lifecycle event {k} at line {n} after R5NATIVE end")


def validate(run: ParsedLog, cycles: int, resizes: list[tuple[int, int]],
             gloss: bool = False, detail: bool = False, parallax: bool = False, wind: bool = False,
             local: bool = False, ogsr_local: bool = False, ogsr: bool = False) -> dict[str, Any]:
    profile = next(name for name, enabled in (
        ("ogsr-local", ogsr_local), ("ogsr", ogsr), ("local", local),
        ("wind", wind), ("parallax", parallax), ("detail", detail),
        ("gloss", gloss), ("default", True)) if enabled)
    local = local or ogsr_local
    errors = run.errors
    report: dict[str, Any] = {
        "tool": TOOL,
        "cycles": cycles,
        "resizes": [f"{w}x{h}" for w, h in resizes],
        "gloss": gloss,
        "detail": detail,
        "parallax": parallax,
        "wind": wind,
        "local": local,
        "profile": profile,
        "status": "pass",
        "errors": errors,
        "cycles_detail": [],
        "high_water": {},
        "fail_closed": True,
    }

    def fail(msg: str) -> None:
        errors.append(msg)

    if cycles < 1:
        fail(f"cycles={cycles} must be >= 1")
    if cycles > MAX_CYCLES:
        fail(f"cycles={cycles} exceeds the hard bound {MAX_CYCLES}")
    arena_max = ARENA_BYTES_MAX_LOCAL if local else ARENA_BYTES_MAX
    if local and not run.local_evidence:
        fail("missing_local_evidence: --local requires at least one well-formed "
             "LEVELLOCAL dev play main|pip n cookieHash line")

    # Group life rows per generation in log order. gen=0 is the mandatory
    # startup resize pair (LEVELLIFE resize gen=0 + R5RESIZE before the first
    # LEVELCAT begin); it is validated separately, not as a cycle.
    life_by_gen: dict[int, list[LifeRow]] = {}
    for row in run.life_rows:
        life_by_gen.setdefault(row.values["gen"], []).append(row)
    gens = sorted(g for g in life_by_gen if g != 0)
    # Allocation-free 1..cycles check: no range(cycles) list for absurd callers.
    if len(gens) != cycles or any(g != i + 1 for i, g in enumerate(gens)):
        fail(f"life_generations_not_sequential_1..{cycles}: {gens[:20]}...")
    for row in life_by_gen.get(0, []):
        if row.kind != "resize":
            fail(f"gen0_life_not_resize:{row.kind}_line{row.lineno}")

    # Strict lifecycle ordering / non-overlap / pairing / view placement.
    if len(gens) == cycles:
        check_lifecycle_sequence(run, gens, errors)

    # Every LEVELIVE view must sit inside a loaded interval (load..unload).
    spans = []
    for g in gens:
        rows = life_by_gen.get(g, [])
        lr = next((r for r in rows if r.kind == "load"), None)
        ur = next((r for r in rows if r.kind == "unload"), None)
        if lr is not None and ur is not None:
            spans.append((lr.lineno, ur.lineno))
    for n, gv, _v in run.view_gens:
        if not any(lo < n < hi for lo, hi in spans):
            fail(f"view_outside_loaded_interval: line {n} gen {gv}")

    # Raw-line pairing: every LEVELLIFE resize must be immediately followed by
    # an R5RESIZE line, and every R5RESIZE line must directly follow either a
    # LEVELLIFE resize or an identical R5RESIZE (window mode emits two
    # identical R5RESIZE lines per vid_restart). No orphan or extra pairs.
    for row in run.life_rows:
        if row.kind != "resize":
            continue
        nxt = run.msgs.get(row.lineno + 1, "")
        if not nxt.startswith("R5RESIZE"):
            fail(f"orphan_life_resize: line {row.lineno} gen={row.values['gen']} not followed by R5RESIZE")
    for lineno, w, h in run.resizes:
        prv = run.msgs.get(lineno - 1, "")
        if prv.startswith("LEVELLIFE resize"):
            continue
        m = R5RESIZE_RE.match(prv)
        if m and int(m.group(1)) == w and int(m.group(2)) == h:
            continue
        fail(f"orphan_r5resize: line {lineno} {w}x{h} does not follow a LEVELLIFE resize or identical R5RESIZE")

    # Per-generation structure: one load, optional resizes, one unload.
    shutdown_rows = [r for r in run.life_rows if r.kind == "shutdown"]
    if len(shutdown_rows) != 1:
        fail(f"expected exactly one LEVELLIFE shutdown, got {len(shutdown_rows)}")
    for g in gens:
        rows = [r for r in life_by_gen[g] if r.kind != "shutdown"]
        kinds = [r.kind for r in rows]
        if kinds.count("load") != 1 or kinds.count("unload") != 1:
            fail(f"gen_{g}: expected exactly one load and one unload, got {kinds}")
            continue
        if kinds[0] != "load" or kinds[-1] != "unload":
            fail(f"gen_{g}: load must open and unload must close the cycle, got {kinds}")
        if any(k not in ("load", "resize", "unload") for k in kinds):
            fail(f"gen_{g}: unexpected life kinds {kinds}")
    # LEVELLIFE load..unload must wrap the LEVELCAT/LEVELTEX markers of the
    # cycle, and the unload life line must precede the unload markers. The
    # begin/ready markers precede the load life line (engine order), so the
    # cat/tex sequences are chunked sequentially: cycle i owns chunk i.
    life_lines = {r.lineno: r for r in run.life_rows}
    for prefix, label in (("cat_", "LEVELCAT"), ("tex_", "LEVELTEX")):
        seq = [(n, k) for n, k, _ in run.events if k.startswith(prefix)]
        if len(seq) != 3 * len(gens):
            fail(f"{label} event count {len(seq)} != 3*{len(gens)}")
        for i, g in enumerate(gens):
            chunk = [k[len(prefix):] for _, k in seq[3 * i:3 * i + 3]]
            if chunk != ["begin", "ready", "unload"]:
                fail(f"gen_{g}: expected {label} begin,ready,unload in cycle order, got {chunk}")
    for g in gens:
        rows = life_by_gen.get(g, [])
        load_row = next((r for r in rows if r.kind == "load"), None)
        unload_row = next((r for r in rows if r.kind == "unload"), None)
        if load_row is None or unload_row is None:
            continue
        i = gens.index(g)
        cat_seq = [(n, k) for n, k, _ in run.events if k.startswith("cat_")]
        tex_seq = [(n, k) for n, k, _ in run.events if k.startswith("tex_")]
        unload_marker = min(cat_seq[3 * i + 2][0], tex_seq[3 * i + 2][0]) if len(cat_seq) > 3 * i + 2 and len(tex_seq) > 3 * i + 2 else None
        if unload_marker is not None and unload_row.lineno > unload_marker:
            fail(f"gen_{g}: LEVELLIFE unload (line {unload_row.lineno}) must precede LEVELCAT/LEVELTEX unload (line {unload_marker})")
        # Main views within the load..unload span, generation field matches.
        views = [
            (n, gv, v) for n, gv, v in run.view_gens
            if load_row.lineno < n < unload_row.lineno
        ]
        if not any(v == "main" for _, _, v in views):
            fail(f"gen_{g}: no LEVELIVE main view within the load span")
        for n, gv, v in views:
            if gv != g:
                fail(f"gen_{g}: LEVELIVE view generation {gv} at line {n} != cycle gen {g}")

    # Shutdown follows R5AA, exactly once, after the last unload.
    if shutdown_rows:
        sd = shutdown_rows[0]
        if len(run.r5aa_lines) != 1:
            fail(f"expected exactly one R5AA line, got {len(run.r5aa_lines)}")
        elif sd.lineno < run.r5aa_lines[0]:
            fail(f"LEVELLIFE shutdown (line {sd.lineno}) must follow R5AA (line {run.r5aa_lines[0]})")
        last_unload = max((r.lineno for r in run.life_rows if r.kind == "unload"), default=0)
        if sd.lineno < last_unload:
            fail("LEVELLIFE shutdown must follow the last cycle unload")
        if gens and sd.values["gen"] != gens[-1]:
            fail(f"shutdown_gen_mismatch: shutdown gen={sd.values['gen']} != final gen {gens[-1]}")
        final_unload = next(
            (r for r in reversed(run.life_rows) if r.kind == "unload"), None
        )
        if final_unload is not None:
            if sd.values["arenaBytes"] != final_unload.values["arenaBytes"] or \
               sd.values["arenaDesc"] != final_unload.values["arenaDesc"]:
                fail(
                    f"shutdown_arena_mismatch: shutdown arenaBytes={sd.values['arenaBytes']} "
                    f"arenaDesc={sd.values['arenaDesc']} != final unload gen="
                    f"{final_unload.values['gen']} arenaBytes={final_unload.values['arenaBytes']} "
                    f"arenaDesc={final_unload.values['arenaDesc']}"
                )
        if run.native_end is not None and sd.lineno > run.native_end[0]:
            fail(f"LEVELLIFE shutdown (line {sd.lineno}) must precede R5NATIVE end (line {run.native_end[0]})")
        report["shutdown_gen"] = sd.values["gen"]

    # R5RESIZE reconciliation. Exactly one mandatory startup pair before the
    # first LEVELCAT begin (LEVELLIFE resize gen=0 with all count fields zero
    # and a signalled fence, directly followed by R5RESIZE), plus the
    # --resizes in-level events, each directly following a LEVELLIFE resize.
    event_index = {e[0]: i for i, e in enumerate(run.events)}
    first_cat_begin = next(
        (n for n, k, _ in run.events if k == "cat_begin"), None
    )
    startup_resizes = [
        r for r in run.resizes
        if first_cat_begin is None or r[0] < first_cat_begin
    ]
    in_level_resizes = [
        r for r in run.resizes
        if first_cat_begin is not None and r[0] > first_cat_begin
    ]
    if len(startup_resizes) != 1:
        fail(
            f"expected exactly one startup R5RESIZE before the first LEVELCAT "
            f"begin, got {len(startup_resizes)}"
        )
    else:
        lineno, _w, _h = startup_resizes[0]
        if (_w, _h) != STARTUP_RESIZE:
            fail(f"startup_r5resize_dims: line {lineno}: {_w}x{_h} != {STARTUP_RESIZE[0]}x{STARTUP_RESIZE[1]}")
        idx = event_index.get(lineno)
        prev_row = life_lines.get(run.events[idx - 1][0]) if idx else None
        if prev_row is None or prev_row.kind != "resize" or prev_row.values["gen"] != 0:
            fail(f"startup R5RESIZE line {lineno} must directly follow a LEVELLIFE resize gen=0 line")
        else:
            v = prev_row.values
            zero_fields = ("buffers", "geoBytes", "textures", "texBytes", "heaps",
                           "targets", "arenaBytes", "arenaDesc", "stale")
            if any(v[k] != 0 for k in zero_fields):
                fail(f"startup_resize_gen0_not_zero:line{prev_row.lineno}")
            if v["fence"] == 0:
                fail(f"startup_resize_fence_zero:line{prev_row.lineno}")
            if v["completed"] < v["fence"]:
                fail(f"startup_resize_completed_lt_fence:line{prev_row.lineno}")
    if len(in_level_resizes) != len(resizes):
        fail(
            f"in_level_r5resize_count {len(in_level_resizes)} != --resizes count {len(resizes)}"
        )
    for (lineno, w, h), (ew, eh) in zip(in_level_resizes, resizes):
        if (w, h) != (ew, eh):
            fail(f"r5resize line {lineno}: {w}x{h} != expected {ew}x{eh}")
        # Directly after an in-level LEVELLIFE resize, or after an identical
        # R5RESIZE of the same vid_restart (window mode emits the pair twice).
        prv = run.msgs.get(lineno - 1, "")
        if prv.startswith("LEVELLIFE resize"):
            continue
        m = R5RESIZE_RE.match(prv)
        if m and int(m.group(1)) == w and int(m.group(2)) == h:
            continue
        fail(f"r5resize line {lineno} must directly follow an in-level LEVELLIFE resize line")

    # Cordons and per-kind field rules.
    for row in run.life_rows:
        v = row.values
        tag = f"{row.kind}_gen{v['gen']}_line{row.lineno}"
        if v["targets"] != 0:
            fail(f"targets_not_zero:{tag}:{v['targets']}")
        if v["stale"] not in (0, 1):
            fail(f"stale_not_01:{tag}:{v['stale']}")
        if v["gen"] == 1 and v["stale"] != 0:
            fail(f"gen1_stale_not_zero:{tag}")
        if v["gen"] > 1 and v["stale"] != 1:
            fail(f"later_gen_stale_not_one:{tag}")
        if row.kind in ("load", "resize") and v["gen"] != 0:
            # Explicit profile only: --gloss requires the gloss cordon,
            # --detail the detail cordon, --parallax the parallax cordon,
            # --wind the wind cordon, --local the exact wind inventory,
            # the default the N5 cordon. No auto-detection.
            exp_buffers, exp_geometry = CORDON_BUFFERS, CORDON_GEO_BYTES
            if ogsr or ogsr_local:
                # OGSR-only l01_escape, fixed independently of the GA inventory.
                # GPT-6.3 Astra (Codex), December 2026.
                exp_buffers, exp_geometry = 41, 70026386
                exp_textures, exp_tex_bytes = (666, 318425772) if ogsr_local else (312, 98682496)
            elif local:
                exp_textures, exp_tex_bytes = LOCAL_TEXTURES, LOCAL_TEX_BYTES
            elif wind:
                exp_textures, exp_tex_bytes = WIND_TEXTURES, WIND_TEX_BYTES
            elif parallax:
                exp_textures, exp_tex_bytes = PARALLAX_TEXTURES, PARALLAX_TEX_BYTES
            elif detail:
                exp_textures, exp_tex_bytes = DETAIL_TEXTURES, DETAIL_TEX_BYTES
            elif gloss:
                exp_textures, exp_tex_bytes = GLOSS_TEXTURES, GLOSS_TEX_BYTES
            else:
                exp_textures, exp_tex_bytes = CORDON_TEXTURES, CORDON_TEX_BYTES
            if (v["buffers"], v["geoBytes"], v["textures"], v["texBytes"], v["heaps"]) != (
                exp_buffers, exp_geometry, exp_textures,
                exp_tex_bytes, CORDON_HEAPS,
            ):
                fail(
                    f"cordon_mismatch:{tag}: buffers={v['buffers']} geoBytes={v['geoBytes']} "
                    f"textures={v['textures']} texBytes={v['texBytes']} heaps={v['heaps']}"
                )
        if row.kind in ("unload", "shutdown"):
            if any(v[k] != 0 for k in ("buffers", "geoBytes", "textures", "texBytes", "heaps")):
                fail(
                    f"unload_not_zero:{tag}: buffers={v['buffers']} geoBytes={v['geoBytes']} "
                    f"textures={v['textures']} texBytes={v['texBytes']} heaps={v['heaps']}"
                )
        if row.kind == "load":
            if v["arenaBytes"] != 0 or v["arenaDesc"] != 0:
                fail(f"load_arena_not_zero:{tag}")
        if row.kind == "unload":
            if not (0 < v["arenaBytes"] <= arena_max):
                fail(f"unload_arenaBytes_out_of_range:{tag}:{v['arenaBytes']}")
            if not (0 < v["arenaDesc"] <= ARENA_DESC_MAX):
                fail(f"unload_arenaDesc_out_of_range:{tag}:{v['arenaDesc']}")

    # fence/completed monotonicity: neither ever decreases in log order.
    prev_fence: int | None = None
    prev_completed: int | None = None
    for row in run.life_rows:
        v = row.values
        tag = f"{row.kind}_gen{v['gen']}_line{row.lineno}"
        for name in ("fence", "completed"):
            if v[name] == 0:
                fail(f"{name}_zero:{tag}")
            if v[name] == UINT64_MAX:
                fail(f"{name}_uint64max:{tag}")
        if v["completed"] < v["fence"]:
            fail(f"completed_lt_fence:{tag}:{v['completed']}<{v['fence']}")
        if prev_fence is not None:
            if v["fence"] < prev_fence:
                fail(f"fence_not_monotone:{tag}:{v['fence']}<{prev_fence}")
            if row.kind in ("unload", "resize", "shutdown") and v["fence"] <= prev_fence:
                fail(f"fence_not_strictly_increasing:{tag}:{v['fence']}<={prev_fence}")
        if prev_completed is not None and v["completed"] < prev_completed:
            fail(f"completed_not_monotone:{tag}:{v['completed']}<{prev_completed}")
        prev_fence = v["fence"]
        prev_completed = v["completed"]

    # Arena high water per gen within each loaded era; no permanent heap growth.
    # Bounds hold for every row of the era, and the running high water inside
    # the era never decreases (it is a running max by construction, so check
    # the per-row bounds and record the max).
    high: dict[int, dict[str, int]] = {}
    for row in run.life_rows:
        if row.kind == "shutdown" or row.values["gen"] == 0:
            continue
        v = row.values
        tag = f"{row.kind}_gen{v['gen']}_line{row.lineno}"
        if v["arenaBytes"] > arena_max:
            fail(f"arenaBytes_over_bound:{tag}:{v['arenaBytes']}>{arena_max}")
        if v["arenaDesc"] > ARENA_DESC_MAX:
            fail(f"arenaDesc_over_bound:{tag}:{v['arenaDesc']}>{ARENA_DESC_MAX}")
        g = v["gen"]
        cur = high.setdefault(g, {"arenaBytes": 0, "arenaDesc": 0})
        cur["arenaBytes"] = max(cur["arenaBytes"], v["arenaBytes"])
        cur["arenaDesc"] = max(cur["arenaDesc"], v["arenaDesc"])
    report["high_water"] = {str(g): dict(hw) for g, hw in sorted(high.items())}
    hw_bytes = [high[g]["arenaBytes"] for g in sorted(high)]
    hw_desc = [high[g]["arenaDesc"] for g in sorted(high)]
    if len(hw_bytes) > 1 and all(b > a for a, b in zip(hw_bytes, hw_bytes[1:])):
        fail(f"permanent_arena_bytes_growth:{hw_bytes}")
    if len(hw_desc) > 1 and all(b > a for a, b in zip(hw_desc, hw_desc[1:])):
        fail(f"permanent_arena_desc_growth:{hw_desc}")

    # R5NATIVE end.
    if run.native_end is None:
        fail("missing R5NATIVE end presents= retired= marker")
    else:
        lineno, presents, retired = run.native_end
        if presents != retired:
            fail(f"r5native_end presents={presents} != retired={retired} (line {lineno})")
        if presents <= 3:
            fail(f"r5native_end presents={presents} is not > 3 (line {lineno})")
        report["presents"] = presents
        report["retired"] = retired

    # Per-cycle summary for the report.
    for g in gens:
        rows = life_by_gen.get(g, [])
        report["cycles_detail"].append({
            "gen": g,
            "kinds": [r.kind for r in rows],
            "load_line": next((r.lineno for r in rows if r.kind == "load"), None),
            "unload_line": next((r.lineno for r in rows if r.kind == "unload"), None),
        })

    report["status"] = "fail" if errors else "pass"
    return report


def parse_resizes(spec: str | None) -> list[tuple[int, int]]:
    if not spec:
        return []
    out: list[tuple[int, int]] = []
    for item in spec.split(","):
        m = re.fullmatch(r"(0|[1-9][0-9]*)x(0|[1-9][0-9]*)", item.strip())
        if not m:
            raise ValueError(f"bad --resizes entry: {item!r} (expected WxH decimal)")
        out.append((int(m.group(1)), int(m.group(2))))
    return out


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(
        description="Fail-closed validator for N5 LEVELLIFE level-life logs."
    )
    parser.add_argument("--log", required=True, help="path to the game log file")
    parser.add_argument("--cycles", required=True, type=int,
                        help="number of same-process level cycles N (gens 1..N)")
    parser.add_argument("--resizes", default=None,
                        help="comma-separated WxH decimal list of expected resize events, e.g. 1280x720,2560x1440; without the flag no resizes are expected")
    profile = parser.add_mutually_exclusive_group()
    profile.add_argument("--gloss", action="store_true",
                         help="require the N7 M1 -level_deferred gloss cordon on active load/resize rows (textures=704, texBytes=551347240) instead of the default N5 cordon")
    profile.add_argument("--detail", action="store_true",
                         help="require the detail cordon on active load/resize rows (textures=792, texBytes=601506576) instead of the default N5 cordon")
    profile.add_argument("--parallax", action="store_true",
                         help="require the parallax cordon on active load/resize rows (textures=1035, texBytes=821343872) instead of the default N5 cordon")
    profile.add_argument("--wind", action="store_true",
                         help="require the wind cordon on active load/resize rows (textures=1036, texBytes=821693396) instead of the default N5 cordon")
    profile.add_argument("--ogsr", action="store_true",
                         help="OGSR-only Cordon geometry and texture inventory for N5 atmosphere")
    profile.add_argument("--ogsr-local", action="store_true",
                         help="OGSR-only Cordon geometry and texture inventory with the local-light gates")
    profile.add_argument("--local", action="store_true",
                         help="require the exact wind texture/byte inventory with the 16 MiB arena bound on active load/resize rows (textures=1036, texBytes=821693396) plus at least one well-formed LEVELLOCAL dev play main|pip n cookieHash line instead of the default N5 cordon")
    parser.add_argument("--output", help="also write the JSON report to this path")
    args = parser.parse_args(argv)

    try:
        resizes = parse_resizes(args.resizes)
    except ValueError as exc:
        print(json.dumps({"tool": TOOL, "status": "fail", "errors": [str(exc)],
                          "fail_closed": True}, indent=2))
        return 2

    log_path = Path(args.log)
    try:
        raw = log_path.read_bytes()
    except OSError as exc:
        print(json.dumps({"tool": TOOL, "log": str(log_path), "status": "fail",
                          "errors": [f"cannot read log file: {exc}"],
                          "fail_closed": True}, indent=2))
        return 2

    lines = raw.decode("utf-8", errors="replace").splitlines()
    run = parse_log(lines)
    report = validate(run, args.cycles, resizes, gloss=args.gloss,
                      detail=args.detail, parallax=args.parallax, wind=args.wind,
                      local=args.local, ogsr_local=args.ogsr_local, ogsr=args.ogsr)
    report["log"] = str(log_path)
    data = report
    if args.output:
        try:
            Path(args.output).write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        except OSError as exc:
            data["errors"] = [*data["errors"], f"cannot write --output report: {exc}"]
            data["status"] = "fail"
    print(json.dumps(data, indent=2))
    if data["errors"] and args.output and data["errors"][-1].startswith("cannot write --output"):
        return 2
    return 0 if data["status"] == "pass" else 1


if __name__ == "__main__":
    sys.exit(main())
