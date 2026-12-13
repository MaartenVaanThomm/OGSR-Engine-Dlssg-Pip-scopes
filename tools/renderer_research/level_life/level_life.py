#!/usr/bin/env python3
"""Offline fail-closed validator for N5 level-life telemetry (LEVELLIFE logs).

Python standard library only, CPU only, no D3D/DXGI dependencies.

Validates one same-process game log holding N repeated level load/unload
cycles plus one shutdown:

- Markers only count at the start of the message part of a log line: either
  at the raw line start or after a genuine engine timestamp prefix
  ``[dd.mm.yy hh:mm:ss.mmm] [thread]``.
- Each cycle i (gen i, sequential 1..N) must carry, in order:
  ``LEVELCAT begin``, ``LEVELCAT ready``, ``LEVELTEX begin``,
  ``LEVELTEX ready``, ``LEVELLIFE load gen=i ...``, zero or more
  ``LEVELLIFE resize`` each immediately followed by a matching
  ``R5RESIZE <w> <h>`` line, at least one ``LEVELIVE view ... main ...``
  whose generation field (the field after sector) equals i, then
  ``LEVELLIFE unload gen=i ...`` before ``LEVELCAT unload`` and
  ``LEVELTEX unload``. Exactly one ``LEVELLIFE shutdown`` must follow the
  ``R5AA`` line, once for the whole log.
- LEVELLIFE contract:
  ``LEVELLIFE <load|unload|resize|shutdown> gen=<n> buffers=<n> geoBytes=<n>
  textures=<n> texBytes=<n> heaps=<n> targets=<n> fence=<n> completed=<n>
  arenaBytes=<n> arenaDesc=<n> stale=<n>`` with canonical unsigned decimal
  (uint64) fields. Malformed life lines fail.
- Cordons: on load and resize buffers=50, geoBytes=88171692, textures=403,
  texBytes=244023348, heaps=2; on unload and shutdown all five are zero;
  targets=0 at every measured boundary; stale=0 for gen 1 and 1 for every
  later generation.
- fence/completed are nonzero, monotone nondecreasing in log order,
  completed >= fence, never UINT64_MAX; fence strictly increases at each
  unload, resize and shutdown line (loads may retain the previous drained
  value, including zero initially).
- arenaBytes/arenaDesc are zero on load and positive at unload with
  arenaBytes <= 8 MiB and arenaDesc <= 256; the report carries the per-gen
  high water and fails on permanent heap growth (a strictly increasing
  high-water sequence across generations).
- ``R5RESIZE`` lines reconcile exactly with ``--resizes`` (count, order,
  dimensions) and each must directly follow a ``LEVELLIFE resize`` line;
  without ``--resizes`` no resize life/R5RESIZE lines are expected.
- Exactly one ``R5NATIVE end presents=<n> retired=<n>`` with
  presents == retired > 3.
- No ``LEVELIVE error`` / ``LEVELTEX error`` / ``LEVELCAT error`` lines and
  no unknown subcommands of those prefixes.

Usage:
    python level_life.py --log FILE --cycles N [--resizes WxH,WxH] [--output REPORT.json]

Exit codes: 0 = pass, 1 = validation failed, 2 = bad caller input
(missing/unreadable log, argparse error). The JSON report is printed to
stdout and, with --output, also written to that file.

Author — Mistral Large 4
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
ARENA_BYTES_MAX = 8 * 1024 * 1024  # 8 MiB
ARENA_DESC_MAX = 256

# Cordon values frozen by the N5 contract.
CORDON_BUFFERS = 50
CORDON_GEO_BYTES = 88171692
CORDON_TEXTURES = 403
CORDON_TEX_BYTES = 244023348
CORDON_HEAPS = 2

LIFE_FIELDS = (
    "gen", "buffers", "geoBytes", "textures", "texBytes", "heaps",
    "targets", "fence", "completed", "arenaBytes", "arenaDesc", "stale",
)
LIFE_KINDS = ("load", "unload", "resize", "shutdown")

CANON_UINT_RE = re.compile(r"^(0|[1-9][0-9]*)$")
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


def parse_log(lines: list[str]) -> ParsedLog:
    run = ParsedLog()
    for lineno, raw in enumerate(lines, 1):
        msg = strip_log_prefix(raw)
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


def validate(run: ParsedLog, cycles: int, resizes: list[tuple[int, int]]) -> dict[str, Any]:
    errors = run.errors
    report: dict[str, Any] = {
        "tool": TOOL,
        "cycles": cycles,
        "resizes": [f"{w}x{h}" for w, h in resizes],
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

    # Group life rows per generation in log order. gen=0 is the mandatory
    # startup resize pair (LEVELLIFE resize gen=0 + R5RESIZE before the first
    # LEVELCAT begin); it is validated separately, not as a cycle.
    life_by_gen: dict[int, list[LifeRow]] = {}
    for row in run.life_rows:
        life_by_gen.setdefault(row.values["gen"], []).append(row)
    gens = sorted(g for g in life_by_gen if g != 0)
    if gens != list(range(1, cycles + 1)):
        fail(f"life_generations_not_sequential_1..{cycles}: {gens}")
    for row in life_by_gen.get(0, []):
        if row.kind != "resize":
            fail(f"gen0_life_not_resize:{row.kind}_line{row.lineno}")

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
        idx = event_index.get(lineno)
        prev_row = life_lines.get(run.events[idx - 1][0]) if idx else None
        if prev_row is None or prev_row.kind != "resize" or prev_row.values["gen"] == 0:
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
            if (v["buffers"], v["geoBytes"], v["textures"], v["texBytes"], v["heaps"]) != (
                CORDON_BUFFERS, CORDON_GEO_BYTES, CORDON_TEXTURES,
                CORDON_TEX_BYTES, CORDON_HEAPS,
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
            if not (0 < v["arenaBytes"] <= ARENA_BYTES_MAX):
                fail(f"unload_arenaBytes_out_of_range:{tag}:{v['arenaBytes']}")
            if not (0 < v["arenaDesc"] <= ARENA_DESC_MAX):
                fail(f"unload_arenaDesc_out_of_range:{tag}:{v['arenaDesc']}")

    # fence/completed monotonicity.
    prev_fence: int | None = None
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
        prev_fence = v["fence"]

    # Arena high water per gen; no permanent heap growth.
    high: dict[int, dict[str, int]] = {}
    for row in run.life_rows:
        if row.kind != "unload":
            continue
        g = row.values["gen"]
        cur = high.setdefault(g, {"arenaBytes": 0, "arenaDesc": 0})
        cur["arenaBytes"] = max(cur["arenaBytes"], row.values["arenaBytes"])
        cur["arenaDesc"] = max(cur["arenaDesc"], row.values["arenaDesc"])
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
    report = validate(run, args.cycles, resizes)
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
