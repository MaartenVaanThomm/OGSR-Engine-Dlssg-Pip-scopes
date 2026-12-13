#!/usr/bin/env python3
"""Fail-closed validator for real game startup logs (R4 / R5 compat / R5 native).

Author: Muse Ember 1.1

Offline, standard-library only. Reads one game log plus the caller-supplied
process exit code and checks the exact renderer startup markers for the
requested mode. Any missing, duplicated, malformed, out-of-order or
mixed-mode marker, any fatal-error text, any yard marker, or a non-zero
exit code fails validation. The report never claims a native world: the
native mode is a hybrid (D3D11On12 present path, R4 world) and is reported
as ``partial``.

Marker formats are taken from the engine (native implemented in
``cd2ae8b5f``):

- ``ogsr_engine/xr_3da/EngineAPI.cpp:73`` -- ``R5START requested=...``
  (compat/r4); ``EngineAPI.cpp:71`` -- ``R5NATIVE requested=...`` (native)
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:239`` -- ``R5START active=...``
  (compat/r4); ``dx10HW.cpp:234`` -- ``R5NATIVE active=...`` (native)
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:777`` -- ``R5PRESENT first d3d12``
  (compat); ``dx10HW.cpp:775`` -- ``R5NATIVE first_present=1`` (native)
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:327`` -- ``R5AA taa=.. other=..``
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:357`` -- ``R5INFO severity=.. id=..``
  (compat); ``dx10HW.cpp:345`` -- ``R5NINFO severity=.. id=..`` (native)
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:360`` -- ``R5DEBUG enabled=..``
  (compat); ``dx10HW.cpp:348`` -- ``R5NATIVE debug=..`` (native)
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:361`` -- ``R5END retired=..``
  (compat); ``dx10HW.cpp:349`` -- ``R5NATIVE end presents=.. retired=..``
  (native); ``CHW::DestroyDevice`` in ``dx10HW.cpp`` -- ``R5PIPE
  draws=.. verified=.. psos=.. hits=..`` (native, M3, after ``R5MEM``)

Diagnostics belong to exactly one mode: compat logs carry ``R5INFO`` lines,
native logs carry ``R5NINFO`` lines, and the other prefix (or either prefix
in an r4 log) is a mixed-mode failure.

``--require-memory`` (native only, M2) additionally requires exactly one
``R5MEM uploads=<n> verified=<n> tables=<n> epochs=<n>`` line after ``R5AA``
and before ``R5NATIVE end``. Whenever an ``R5MEM`` line is present it is
validated the same way, with or without the flag; M1 logs without the
marker pass unchanged when the flag is absent.

``--require-pipeline`` (native only, M3) requires exactly one
``R5PIPE draws=<n> verified=<n> psos=<n> hits=<n>`` line and implies
``--require-memory``. The ``R5PIPE`` line must come after ``R5MEM`` and
before the ``R5NATIVE debug`` summary and ``R5NATIVE end``, with
``draws == verified == presents == retired > 3`` and ``psos == hits == 1``.
Whenever an ``R5PIPE`` line is present it is validated the same way, with
or without the flag; M1/M2 logs without the marker pass unchanged when
the flag is absent. An ``R5PIPE`` line without a preceding ``R5MEM``
line is rejected, since the emitter always writes ``R5MEM`` first.

``--mode live`` (N3) validates a ``-level_live`` run: the same native
contract with three marker changes -- the active line reads
``world=static present=direct`` (same optional vendor/device/size
syntax), services become ``services=load,resources,ui,imgui`` (no
``world`` service), and the shared ``R5AA`` profile is ``taa=0 other=0``
(static diagnostic geometry, no TAA). ``R5MEM`` and ``R5PIPE`` are
required implicitly (pipeline implies memory, exactly as with the flags
in native). Live additionally requires at least one well-formed actual
``LEVELIVE present <dev> <play> <main_draws> <main_digest> <pip_draws>
<pip_digest> import=0`` receipt line (``dx10HW.cpp:804``/``:811``, N3
contract frozen at ``2a2a394e4``): dev/play/draws are canonical uint32
decimals in range, main/pip digests are 16 lowercase hex digits with the
literal ``-`` only for an absent pip (``pip_draws=0``), no ``LEVELIVE
error`` line, no duplicate ``dev``, each receipt after the active line
and before ``R5NATIVE end``, and no more receipts than the ``R5NATIVE
end`` present count. ``R5NATIVE first_present=1`` may follow the first
live present. ``LEVELIVE view`` lines are counted only; their per-frame
reconciliation belongs to
``tools/renderer_research/level_live/level_live.py``. LEVELIVE markers
in ``r4``/``compat``/``native`` logs are a mixed-mode failure. The live
report keeps ``partial: true`` and ``native_world_claimed: false`` (a
live run never claims full native-world coverage) and records the
receipt count as ``live_present_count``.

``--require-path direct|no-import`` (live only) requires exactly one
``LEVELPATH disabled=<0|1> unwrap=<n> compose=<n> direct=<n> blank=<n>``
shutdown line after ``R5PIPE`` and before ``R5NATIVE end`` (canonical
unsigned 64-bit decimals) whose ``disabled`` flag matches the requested
path mode. Whenever a LEVELPATH line is present it is validated the same
way, with or without the flag; a LEVELPATH line outside a live log is a
mixed-mode failure. ``direct`` must equal the well-formed ``LEVELIVE
present`` receipt count and be positive; ``disabled=0`` (direct)
additionally requires ``blank=0``, ``unwrap == compose`` and
``direct + compose == presents``; ``disabled=1`` (no-import) requires
``unwrap == compose == 0`` and ``direct + blank == presents``.

``--live-control`` (r4 only) permits a genuine ``-level_live_control``
R4 log to carry ``LEVELIVE view`` rows: at least one row, after
``R5START active`` and before ``R5AA``, with no ``LEVELIVE present``,
``LEVELIVE error`` or unknown ``LEVELIVE`` line. Per-view evidence
validation (gapless plays, digest recomputation, VP matrices) belongs to
``tools/renderer_research/level_live/level_live.py``. Without the flag
the strict r4 behaviour is kept: any ``LEVELIVE`` marker fails as
mixed-mode.

``--opaque-control`` (N6) requires ``--mode r4 --live-control``
explicitly and validates the reference-only opaque graph experiment:
exactly one ASCII ``LEVELOPAQUE control=1`` marker between ``R5START
active`` and ``R5AA``, plus ``R5AA taa=0 other=0`` (no late passes).
All other r4 ``--live-control`` gates stay in force: at least one
genuine ``LEVELIVE view`` row, no ``LEVELIVE present``/``error``/unknown
lines, no ``LEVELPATH``, and no native or mixed-mode markers. A
``LEVELOPAQUE`` marker in any other mode, or in an r4 log without
``--opaque-control`` (including a plain ``--live-control`` log), fails
as unrequested or mixed-mode; a missing, duplicate, malformed or
misordered marker fails too. The full-r4 positive-TAA requirement
(``taa > 0``) is unchanged without the flag. The opaque-control report
is labelled separately as ``partial: true`` in the JSON report.

Usage:
    python startup.py --mode r4|compat|native|live --log FILE --exit-code N
                      [--debug] [--require-memory] [--require-pipeline]
                      [--require-path direct|no-import] [--live-control]
                      [--opaque-control] [--output REPORT.json]

Exit codes: 0 = pass, 1 = validation failed, 2 = bad caller input
(missing/unreadable log, argparse error). The JSON report is printed to
stdout and, with ``--output``, also written to that file.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

TOOL = "renderer-startup-validator"

# Marker token at the start of the message part of a log line. Real lines look
# like "[13.12.26 13:42:24.918] [13036] R5START requested=renderer_r4"; raw
# synthetic lines start with the token itself. A token embedded later in the
# message text (for example inside an R5INFO description) is not a marker.
MARKER_RE = re.compile(
    r"^(?:\[[^\]]*\](?: \[[^\]]*\])? )?"
    r"(R5START|R5PRESENT|R5END|R5MEM|R5PIPE|R5DEBUG|R5AA|R5INFO|R5NINFO|R5YARD|R5NATIVE|LEVELIVE|LEVELPATH|LEVELOPAQUE)\b(.*)$"
)

FATAL_RE = re.compile(
    r"(\bFATAL\b|fatal error|Unhandled exception|access violation|stack trace)",
    re.IGNORECASE,
)

# D3D12_MESSAGE_SEVERITY (d3d12sdklayers.h, SDK 10.0.26100.0):
# CORRUPTION=0, ERROR=1, WARNING=2, INFO=3, MESSAGE=4.
# r5_device.cpp debugStatus() emits one diagnostic line per message with
# severity <= WARNING (2) -- R5INFO in compat, R5NINFO in native -- counts
# errors as severity <= ERROR (1) and warnings as severity == WARNING.
# So severity 0/1 on a diagnostic line is always a diagnostic fault (even
# when the summary counts lie), severity 2 is a counted warning, and
# severity >= 3 cannot be emitted by that predicate and is rejected here.
SEVERITY_CORRUPTION = 0
SEVERITY_ERROR = 1
SEVERITY_WARNING = 2
SEVERITY_FAULT_MAX = 1
SEVERITY_EMITTED_MAX = 2

EXPECTED_REQUESTED = {
    "r4": "renderer_r4",
    "compat": "renderer_r5",
    "native": "renderer_r5_native",
}

ACTIVE_RES = {
    "r4": re.compile(
        r"^R5START active=renderer_r4 d3d11 "
        r"vendor=([0-9a-f]{4}) device=([0-9a-f]{4}) "
        r"size=([0-9]+)x([0-9]+) feature=([0-9a-f]+)$"
    ),
    "compat": re.compile(
        r"^R5START active=renderer_r5 d3d12 11on12 "
        r"vendor=([0-9a-f]{4}) device=([0-9a-f]{4}) "
        r"size=([0-9]+)x([0-9]+) feature=([0-9a-f]+)$"
    ),
    "native": re.compile(
        r"^R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid "
        r"partial=1 d11on12=1 world=r4 present=unwrap"
        r"(?: vendor=([0-9a-f]{4}) device=([0-9a-f]{4}) "
        r"size=([0-9]+)x([0-9]+))?$"
    ),
    # N3 live (-level_live): native main colour goes straight to the
    # swapchain over a static identity world; same vendor/device/size
    # syntax as native, which stays optional.
    "live": re.compile(
        r"^R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid "
        r"partial=1 d11on12=1 world=static present=direct"
        r"(?: vendor=([0-9a-f]{4}) device=([0-9a-f]{4}) "
        r"size=([0-9]+)x([0-9]+))?$"
    ),
}

R5AA_RE = re.compile(r"^R5AA taa=([0-9]+) other=([0-9]+)$")
R5INFO_RE = re.compile(r"^R5INFO severity=([0-9]+) id=([0-9]+) (.*)$")
R5NINFO_RE = re.compile(r"^R5NINFO severity=([0-9]+) id=([0-9]+) (.*)$")
R5MEM_RE = re.compile(
    r"^R5MEM uploads=([0-9]+) verified=([0-9]+) tables=([0-9]+) epochs=([0-9]+)$"
)
R5PIPE_RE = re.compile(
    r"^R5PIPE draws=([0-9]+) verified=([0-9]+) psos=([0-9]+) hits=([0-9]+)$"
)
R5PRESENT_RE = re.compile(r"^R5PRESENT first d3d12$")
R5DEBUG_RE = re.compile(r"^R5DEBUG enabled=([01]) errors=([0-9]+) warnings=([0-9]+)$")
R5END_RE = re.compile(r"^R5END retired=([0-9]+)$")

NATIVE_REQUESTED_RE = re.compile(r"^R5NATIVE requested=renderer_r5_native$")
NATIVE_SERVICES_RE = re.compile(r"^R5NATIVE services=load,resources,world,ui,imgui$")
# N3 live: the world service is gone (static identity world, no R4 world).
NATIVE_SERVICES_LIVE_RE = re.compile(r"^R5NATIVE services=load,resources,ui,imgui$")
NATIVE_FIRST_RE = re.compile(r"^R5NATIVE first_present=1$")
NATIVE_DEBUG_RE = re.compile(r"^R5NATIVE debug=([01]) errors=([0-9]+) warnings=([0-9]+)$")
NATIVE_END_RE = re.compile(r"^R5NATIVE end presents=([0-9]+) retired=([0-9]+)$")

# Kinds whose second token on an R5NATIVE line is recognised. Anything else
# on an R5NATIVE line is malformed for this validator.
NATIVE_KINDS = ("requested", "active", "services", "first_present", "debug", "end")

# N3 LEVELIVE receipt lines (dx10HW.cpp PresentSwapChain, contract frozen at
# 2a2a394e4). Numbers are canonical uint32 decimals (no leading zeros, no
# sign); digests are 16 lowercase hex digits, with the literal "-" only for
# an absent pip. main_digest is always emitted as a hash (FNV-1a 64 over the
# issued draws, defined for zero draws too), never "-".
UINT32_MAX = 4294967295
_UINT32_DEC = r"(0|[1-9][0-9]*)"
_DIGEST16 = r"([0-9a-f]{16})"
LEVELIVE_PRESENT_RE = re.compile(
    rf"^LEVELIVE present {_UINT32_DEC} {_UINT32_DEC} {_UINT32_DEC} {_DIGEST16} "
    rf"{_UINT32_DEC} ({_DIGEST16}|-) import=0$"
)
# Second-token kinds recognised on a LEVELIVE line; anything else is unknown.
LEVELIVE_KINDS = ("present", "view", "error")

# N3 LEVELPATH shutdown counters (live only). Numbers are canonical unsigned
# 64-bit decimals: no leading zeros, no sign, 0..2**64-1.
UINT64_MAX = 18446744073709551615
_UINT64_DEC = r"(0|[1-9][0-9]*)"
LEVELPATH_RE = re.compile(
    rf"^LEVELPATH disabled=([01]) unwrap={_UINT64_DEC} compose={_UINT64_DEC} "
    rf"direct={_UINT64_DEC} blank={_UINT64_DEC}$"
)

# N6 reference-only opaque graph experiment: exactly one ASCII
# "LEVELOPAQUE control=1" marker (r4 --live-control --opaque-control only).
LEVELOPAQUE_RE = re.compile(r"^LEVELOPAQUE control=1$")


class Report:
    def __init__(self, mode: str, log: str, exit_code: int, debug_flag: bool,
                 require_memory: bool = False, require_pipeline: bool = False,
                 require_path: str | None = None, live_control: bool = False,
                 opaque_control: bool = False) -> None:
        self.mode = mode
        self.log = log
        self.exit_code = exit_code
        self.debug_flag = debug_flag
        # --require-pipeline implies --require-memory (native only); live
        # requires both implicitly. The effective requirements are what the
        # report records.
        self.require_memory = require_memory or require_pipeline or mode == "live"
        self.require_pipeline = require_pipeline or mode == "live"
        # --require-path carries the requested path mode ("direct" or
        # "no-import") in live mode; --live-control marks an r4 control log.
        self.require_path = require_path
        self.live_control = live_control
        # --opaque-control (N6, r4 --live-control only): reference-only
        # opaque graph experiment marker.
        self.opaque_control = opaque_control
        self.errors: list[str] = []
        self.markers: dict = {}
        self.debug_info = None
        self.partial = None
        # Well-formed LEVELIVE present receipts (live mode only, else None).
        self.live_present_count = None

    def fail(self, message: str) -> None:
        self.errors.append(message)

    def to_dict(self) -> dict:
        return {
            "tool": TOOL,
            "mode": self.mode,
            "log": self.log,
            "exit_code": self.exit_code,
            "debug_flag": self.debug_flag,
            "require_memory": self.require_memory,
            "require_pipeline": self.require_pipeline,
            "require_path": self.require_path,
            "live_control": self.live_control,
            "opaque_control": self.opaque_control,
            "status": "fail" if self.errors else "pass",
            "errors": self.errors,
            "markers": self.markers,
            "debug": self.debug_info,
            # Hybrid native present path over an R4 world (or the N3 live
            # static diagnostic view): never a native world claim, and
            # validation output must say so.
            "partial": self.partial,
            "native_world_claimed": False,
            "live_present_count": self.live_present_count,
            "fail_closed": True,
        }


def collect_markers(lines: list[str]):
    """Split marker lines by kind. Returns (by_kind, yard_lines, fatal_lines)."""
    by_kind: dict[str, list[tuple[int, str]]] = {}
    fatal_lines: list[tuple[int, str]] = []
    for lineno, line in enumerate(lines, start=1):
        if FATAL_RE.search(line):
            fatal_lines.append((lineno, line.strip()))
        match = MARKER_RE.search(line)
        if not match:
            continue
        token, _rest = match.group(1), match.group(2)
        text = line[match.start(1):].strip()
        if token == "R5START":
            if " requested=" in text:
                kind = "requested"
            elif " active=" in text:
                kind = "active"
            else:
                kind = "r5start_unknown"
            by_kind.setdefault(kind, []).append((lineno, text))
        elif token == "R5NATIVE":
            sub = text.split(" ", 2)[1].split("=", 1)[0] if " " in text else ""
            kind = f"native_{sub}" if sub in NATIVE_KINDS else "native_unknown"
            by_kind.setdefault(kind, []).append((lineno, text))
        elif token == "LEVELIVE":
            sub = text.split(" ", 2)[1] if " " in text else ""
            kind = f"levelive_{sub}" if sub in LEVELIVE_KINDS else "levelive_unknown"
            by_kind.setdefault(kind, []).append((lineno, text))
        else:
            by_kind.setdefault(token.lower(), []).append((lineno, text))
    return by_kind, fatal_lines


def singleton(report: Report, by_kind: dict, kind: str, label: str):
    """Return the single (lineno, text) for kind, or None (recording errors)."""
    entries = by_kind.get(kind, [])
    if len(entries) > 1:
        where = ", ".join(str(n) for n, _ in entries)
        report.fail(f"duplicate {label} marker on lines {where}")
        return entries[0]
    return entries[0] if entries else None


def check_debug_counts(report: Report, enabled, errors, warnings, label: str) -> None:
    report.debug_info = {
        "enabled": bool(int(enabled)),
        "errors": int(errors),
        "warnings": int(warnings),
    }
    if int(errors) > 0:
        report.fail(f"{label} errors={errors} (debug errors always fail)")
    if report.debug_flag and int(warnings) > 0:
        report.fail(f"{label} warnings={warnings} with --debug (warnings fail in strict debug runs)")
    if report.debug_flag and int(enabled) == 0:
        report.fail(f"{label} enabled=0 with --debug (debug layer was not active)")


def reconcile_debug_counts(report: Report, label: str, summary_errors: int,
                           summary_warnings: int, actual_errors: int,
                           actual_warnings: int, diag_token: str = "R5INFO") -> None:
    """Summary counts must match the diagnostic lines actually emitted."""
    if int(summary_errors) != int(actual_errors):
        report.fail(
            f"{label} errors={summary_errors} does not match actual {diag_token} "
            f"error/corruption count {actual_errors}"
        )
    if int(summary_warnings) != int(actual_warnings):
        report.fail(
            f"{label} warnings={summary_warnings} does not match actual {diag_token} "
            f"warning count {actual_warnings}"
        )


def order_check(report: Report, named_lines: dict, sequence: list[str]) -> None:
    present = [(name, named_lines[name]) for name in sequence if named_lines.get(name) is not None]
    for (left_name, left_line), (right_name, right_line) in zip(present, present[1:]):
        if left_line > right_line:
            report.fail(
                f"marker order: {left_name} (line {left_line}) must come before "
                f"{right_name} (line {right_line})"
            )


def check_levelive_presents(report: Report, by_kind: dict, named: dict) -> None:
    """Live-mode LEVELIVE checks (N3 contract, frozen at 2a2a394e4).

    Validates the present receipts only: at least one well-formed actual
    receipt, canonical uint32 numbers in range, ``import=0``, digests of
    16 lowercase hex digits (``-`` only for an absent pip), no ``LEVELIVE
    error`` line, no duplicate ``dev``, every receipt after the active
    line and before ``R5NATIVE end``, and no more receipts than the
    ``R5NATIVE end`` present count. Per-frame view reconciliation (view
    rows, receipt digests, VP matrices) belongs to
    tools/renderer_research/level_live/level_live.py and is not attempted
    here.
    """
    for lineno, text in by_kind.get("levelive_unknown", []):
        report.fail(f"unknown LEVELIVE line {lineno}: {text[:160]}")
    for lineno, text in by_kind.get("levelive_error", []):
        report.fail(f"LEVELIVE error on line {lineno}: {text[:160]}")
    report.markers["levelive_view_count"] = len(by_kind.get("levelive_view", []))

    well_formed = 0
    seen_devs: dict[int, int] = {}
    for lineno, text in by_kind.get("levelive_present", []):
        match = LEVELIVE_PRESENT_RE.match(text)
        if not match:
            report.fail(f"malformed LEVELIVE present line {lineno}: {text[:160]}")
            continue
        well_formed += 1
        dev, play, main_draws, pip_draws = (int(match.group(i)) for i in (1, 2, 3, 5))
        pip_digest = match.group(6)
        for field, value in (("dev", dev), ("play", play),
                             ("main_draws", main_draws), ("pip_draws", pip_draws)):
            if value > UINT32_MAX:
                report.fail(
                    f"LEVELIVE present {field}={value} on line {lineno} is out of "
                    f"uint32 range (max {UINT32_MAX})"
                )
        # "-" is emitted only when no pip view existed; a pip view with zero
        # draws still hashes to a real digest (the emitter writes %016llx).
        if pip_digest == "-" and pip_draws != 0:
            report.fail(
                f"LEVELIVE present line {lineno}: pip digest '-' requires "
                f"pip_draws=0, got pip_draws={pip_draws}"
            )
        if "active" in named and lineno <= named["active"]:
            report.fail(
                f"LEVELIVE present on line {lineno} must come after "
                f"R5NATIVE active (line {named['active']})"
            )
        if "end" in named and lineno >= named["end"]:
            report.fail(
                f"LEVELIVE present on line {lineno} must come before "
                f"R5NATIVE end (line {named['end']})"
            )
        if dev in seen_devs:
            report.fail(
                f"duplicate LEVELIVE present dev={dev} on lines "
                f"{seen_devs[dev]}, {lineno}"
            )
        else:
            seen_devs[dev] = lineno

    report.markers["live_presents"] = well_formed
    report.live_present_count = well_formed
    if well_formed < 1:
        report.fail(
            "missing LEVELIVE present line (live mode requires at least one "
            "well-formed LEVELIVE present receipt)"
        )
    end_presents = report.markers.get("presents")
    if end_presents is not None and well_formed > end_presents:
        report.fail(
            f"LEVELIVE present count {well_formed} exceeds R5NATIVE end "
            f"presents={end_presents}"
        )


def check_levelpath(report: Report, by_kind: dict, named: dict) -> None:
    """Live-mode LEVELPATH shutdown line (N3 path counters).

    Exactly one ``LEVELPATH disabled=<0|1> unwrap=<n> compose=<n>
    direct=<n> blank=<n>`` line, after ``R5PIPE`` and before ``R5NATIVE
    end``, with canonical unsigned 64-bit decimals. Whenever the line is
    present it is validated the same way, with or without
    ``--require-path``; the flag additionally makes it mandatory and pins
    ``disabled`` to the requested path mode (direct=0, no-import=1).
    ``direct`` counts the actual live native main copies and must equal
    the well-formed ``LEVELIVE present`` receipt count and be positive;
    ``disabled=0`` (direct) requires ``blank=0``, ``unwrap == compose``
    and ``direct + compose == presents``; ``disabled=1`` (no-import)
    requires ``unwrap == compose == 0`` and ``direct + blank ==
    presents``.
    """
    entries = by_kind.get("levelpath", [])
    if not entries:
        if report.require_path is not None:
            report.fail("missing LEVELPATH line (--require-path requires exactly one LEVELPATH line)")
        return
    if len(entries) > 1:
        where = ", ".join(str(n) for n, _ in entries)
        report.fail(f"duplicate LEVELPATH marker on lines {where}")
    lineno, text = entries[0]
    match = LEVELPATH_RE.match(text)
    if not match:
        report.fail(f"malformed LEVELPATH line {lineno}: {text[:160]}")
        return
    disabled = int(match.group(1))
    unwrap, compose, direct, blank = (int(match.group(i)) for i in range(2, 6))
    report.markers["levelpath"] = {
        "disabled": disabled, "unwrap": unwrap, "compose": compose,
        "direct": direct, "blank": blank,
    }
    for field, value in (("unwrap", unwrap), ("compose", compose),
                         ("direct", direct), ("blank", blank)):
        if value > UINT64_MAX:
            report.fail(
                f"LEVELPATH {field}={value} on line {lineno} is out of uint64 "
                f"range (max {UINT64_MAX})"
            )
    pipe_entries = by_kind.get("r5pipe", [])
    if not pipe_entries:
        report.fail(
            f"LEVELPATH marker on line {lineno} requires an R5PIPE marker before it "
            f"(missing R5PIPE marker)"
        )
    elif lineno <= pipe_entries[0][0]:
        report.fail(f"LEVELPATH marker on line {lineno} must come after R5PIPE (line {pipe_entries[0][0]})")
    if "end" in named and lineno >= named["end"]:
        report.fail(f"LEVELPATH marker on line {lineno} must come before R5NATIVE end (line {named['end']})")
    if direct <= 0:
        report.fail(f"LEVELPATH direct={direct} is not positive")
    if report.live_present_count is not None and direct != report.live_present_count:
        report.fail(
            f"LEVELPATH direct={direct} does not match the LEVELIVE present "
            f"receipt count {report.live_present_count}"
        )
    presents = report.markers.get("presents")
    if disabled == 0:
        if blank != 0:
            report.fail(f"LEVELPATH blank={blank} must be 0 with disabled=0 (direct path)")
        if unwrap != compose:
            report.fail(f"LEVELPATH unwrap={unwrap} != compose={compose} with disabled=0 (direct path)")
        if presents is not None and direct + compose != presents:
            report.fail(
                f"LEVELPATH direct={direct} + compose={compose} != R5NATIVE end "
                f"presents={presents} with disabled=0 (direct path)"
            )
    else:
        if unwrap != 0:
            report.fail(f"LEVELPATH unwrap={unwrap} must be 0 with disabled=1 (no-import path)")
        if compose != 0:
            report.fail(f"LEVELPATH compose={compose} must be 0 with disabled=1 (no-import path)")
        if presents is not None and direct + blank != presents:
            report.fail(
                f"LEVELPATH direct={direct} + blank={blank} != R5NATIVE end "
                f"presents={presents} with disabled=1 (no-import path)"
            )
    if report.require_path == "direct" and disabled != 0:
        report.fail(
            f"--require-path direct requires LEVELPATH disabled=0, got "
            f"disabled={disabled} on line {lineno}"
        )
    if report.require_path == "no-import" and disabled != 1:
        report.fail(
            f"--require-path no-import requires LEVELPATH disabled=1, got "
            f"disabled={disabled} on line {lineno}"
        )


def validate(mode: str, lines: list[str], exit_code: int, debug_flag: bool, log_name: str,
             require_memory: bool = False, require_pipeline: bool = False,
             require_path: str | None = None, live_control: bool = False,
             opaque_control: bool = False) -> Report:
    report = Report(mode, log_name, exit_code, debug_flag, require_memory, require_pipeline,
                    require_path, live_control, opaque_control)
    effective_require_memory = report.require_memory
    by_kind, fatal_lines = collect_markers(lines)

    for lineno, text in fatal_lines:
        report.fail(f"fatal error text on line {lineno}: {text[:160]}")

    if exit_code != 0:
        report.fail(f"process exit code {exit_code} != 0")

    if re.search(r"world=native\b", "\n".join(lines)):
        report.fail("log claims a native world (world=native); the hybrid path uses world=r4")

    yard = by_kind.get("r5yard", [])
    if yard:
        report.fail(f"yard marker present on line(s) {[n for n, _ in yard]}; startup validation forbids R5YARD")

    if by_kind.get("r5start_unknown"):
        for lineno, text in by_kind["r5start_unknown"]:
            report.fail(f"malformed R5START line {lineno}: {text[:160]}")

    # Forbidden-by-mode kinds (mixed modes). R5AA is shared, mandatory in
    # every mode, and validated below. --require-memory/--require-pipeline
    # are flag requirements of native; live requires both implicitly, so the
    # flags are redundant (accepted, no-op) there rather than inapplicable.
    if (require_memory or require_pipeline) and mode not in ("native", "live"):
        if require_pipeline:
            report.fail("--require-pipeline is only applicable to native (no R5PIPE marker is emitted in this mode; --require-pipeline implies --require-memory)")
        else:
            report.fail("--require-memory is only applicable to native (no R5MEM marker is emitted in this mode)")
    if require_path is not None and mode != "live":
        report.fail("--require-path is only applicable to live (the LEVELPATH shutdown line is emitted only in live logs)")
    if live_control and mode != "r4":
        report.fail("--live-control is only applicable to r4 (the -level_live_control control run is an R4 log)")
    if opaque_control and (mode != "r4" or not live_control):
        report.fail("--opaque-control requires --mode r4 --live-control explicitly (N6 reference-only opaque graph experiment)")

    if mode == "r4":
        for kind, label in (
            ("r5present", "R5PRESENT"), ("r5debug", "R5DEBUG"), ("r5end", "R5END"),
            ("r5info", "R5INFO"), ("r5ninfo", "R5NINFO"), ("r5mem", "R5MEM"),
            ("r5pipe", "R5PIPE"), ("levelpath", "LEVELPATH"),
        ):
            if by_kind.get(kind):
                report.fail(f"mixed mode: {label} marker in r4 log (line {by_kind[kind][0][0]})")
        if any(k.startswith("native_") for k in by_kind):
            report.fail("mixed mode: R5NATIVE marker in r4 log")
        if by_kind.get("levelopaque") and not opaque_control:
            first = by_kind["levelopaque"][0][0]
            report.fail(
                f"unrequested LEVELOPAQUE marker in r4 log (line {first}; "
                f"--opaque-control not given)"
            )
        if not live_control:
            if any(k.startswith("levelive_") for k in by_kind):
                first = min(n for k in by_kind if k.startswith("levelive_") for n, _ in by_kind[k])
                report.fail(f"mixed mode: LEVELIVE marker in r4 log (line {first})")
        else:
            # --live-control permits genuine LEVELIVE view rows only (r4
            # -level_live_control logs); every other LEVELIVE kind stays a
            # mixed-mode failure.
            for kind, label in (
                ("levelive_present", "LEVELIVE present"),
                ("levelive_error", "LEVELIVE error"),
                ("levelive_unknown", "unknown LEVELIVE"),
            ):
                for lineno, _text in by_kind.get(kind, []):
                    report.fail(
                        f"mixed mode: {label} marker in r4 control log (line {lineno}; "
                        f"--live-control permits LEVELIVE view rows only)"
                    )
        if debug_flag:
            report.fail("--debug is not applicable to r4 (no D3D12 debug marker is emitted)")
    elif mode == "compat":
        if any(k.startswith("native_") for k in by_kind):
            report.fail("mixed mode: R5NATIVE marker in compat log")
        if any(k.startswith("levelive_") for k in by_kind):
            first = min(n for k in by_kind if k.startswith("levelive_") for n, _ in by_kind[k])
            report.fail(f"mixed mode: LEVELIVE marker in compat log (line {first})")
        for kind, label in (("r5ninfo", "R5NINFO"), ("r5mem", "R5MEM"), ("r5pipe", "R5PIPE"),
                            ("levelpath", "LEVELPATH"), ("levelopaque", "LEVELOPAQUE")):
            if by_kind.get(kind):
                report.fail(f"mixed mode: {label} marker in compat log (line {by_kind[kind][0][0]})")
    elif mode in ("native", "live"):
        for kind, label in (
            ("requested", "R5START requested"), ("active", "R5START active"),
            ("r5present", "R5PRESENT"), ("r5debug", "R5DEBUG"), ("r5end", "R5END"),
            ("r5info", "R5INFO"),
        ):
            if by_kind.get(kind):
                report.fail(f"mixed mode: {label} marker in native log (line {by_kind[kind][0][0]})")
        if any(k.startswith("levelive_") for k in by_kind) and mode != "live":
            first = min(n for k in by_kind if k.startswith("levelive_") for n, _ in by_kind[k])
            report.fail(f"mixed mode: LEVELIVE marker in native log (line {first}; live receipts require --mode live)")
        if by_kind.get("levelpath") and mode != "live":
            report.fail(
                f"mixed mode: LEVELPATH marker in native log (line {by_kind['levelpath'][0][0]}; "
                f"the LEVELPATH shutdown line requires --mode live)"
            )
        if by_kind.get("levelopaque"):
            report.fail(
                f"mixed mode: LEVELOPAQUE marker in {mode} log (line "
                f"{by_kind['levelopaque'][0][0]}; --opaque-control is r4-only)"
            )
        report.partial = True

    named: dict[str, int] = {}

    # Requested + active (exact, mode-matched).
    if mode in ("native", "live"):
        req = singleton(report, by_kind, "native_requested", "R5NATIVE requested")
        if req is None:
            report.fail("missing R5NATIVE requested=renderer_r5_native marker")
        elif not NATIVE_REQUESTED_RE.match(req[1]):
            report.fail(f"malformed native requested marker on line {req[0]}: {req[1][:160]}")
        else:
            named["requested"] = req[0]
            report.markers["requested"] = "renderer_r5_native"
    else:
        req = singleton(report, by_kind, "requested", "R5START requested")
        want = EXPECTED_REQUESTED[mode]
        if req is None:
            report.fail(f"missing R5START requested={want} marker")
        elif req[1] != f"R5START requested={want}":
            report.fail(f"requested marker mismatch on line {req[0]}: expected 'R5START requested={want}', got {req[1][:160]!r}")
        else:
            named["requested"] = req[0]
            report.markers["requested"] = want

    act = singleton(report, by_kind, "native_active" if mode in ("native", "live") else "active", "active")
    if act is None:
        report.fail(f"missing active marker for mode {mode}")
    else:
        match = ACTIVE_RES[mode].match(act[1])
        if not match:
            report.fail(f"active marker mismatch on line {act[0]} for mode {mode}: {act[1][:200]!r}")
        else:
            named["active"] = act[0]
            report.markers["active"] = act[1]

    # Shared R5AA: emitted by CHW::DestroyDevice in every mode, so it is
    # mandatory everywhere (for r4 it is the shutdown marker) and proves a
    # clean shutdown was reached. The validated profile is the TAA profile:
    # taa passes ran and no other AA passes ran.
    aa = singleton(report, by_kind, "r5aa", "R5AA")
    if aa is None:
        report.fail(
            "missing R5AA marker (truncated shutdown; CHW::DestroyDevice "
            "emits R5AA in every mode)"
        )
    else:
        match = R5AA_RE.match(aa[1])
        if not match:
            report.fail(f"malformed R5AA marker on line {aa[0]}: {aa[1][:160]}")
        else:
            named["r5aa"] = aa[0]
            taa, other = int(match.group(1)), int(match.group(2))
            report.markers["r5aa"] = {"taa": taa, "other": other}
            if mode == "live" or opaque_control:
                # N3 live runs static diagnostic geometry: no TAA passes.
                # The N6 opaque-control experiment is reference-only with no
                # late passes either, so taa must be 0 there as well.
                if taa != 0:
                    report.fail(
                        f"R5AA taa={taa} must be 0 with --opaque-control (reference-only "
                        f"opaque graph, no late passes)"
                        if opaque_control else
                        f"R5AA taa={taa} must be 0 in live mode (static "
                        f"diagnostic profile, no TAA)"
                    )
            elif taa <= 0:
                report.fail(f"R5AA taa={taa} is not positive (TAA profile requires taa > 0)")
            if other != 0:
                report.fail(f"R5AA other={other} must be 0 for this TAA profile")

    # Diagnostics belong to one mode: compat emits R5INFO, native emits
    # R5NINFO. Only the mode's own prefix feeds the actual counts below;
    # the other prefix already failed as mixed-mode above.
    if mode in ("native", "live"):
        diag_token, diag_re, diag_kind = "R5NINFO", R5NINFO_RE, "r5ninfo"
    else:
        diag_token, diag_re, diag_kind = "R5INFO", R5INFO_RE, "r5info"
    infos = by_kind.get(diag_kind, [])
    report.markers["r5info_count"] = len(by_kind.get("r5info", []))
    report.markers["r5ninfo_count"] = len(by_kind.get("r5ninfo", []))
    actual_errors = 0
    actual_warnings = 0
    for lineno, text in infos:
        match = diag_re.match(text)
        if not match:
            report.fail(f"malformed {diag_token} line {lineno}: {text[:160]}")
            continue
        severity = int(match.group(1))
        if severity <= SEVERITY_FAULT_MAX:
            actual_errors += 1
            report.fail(
                f"diagnostic fault on line {lineno}: {diag_token} severity={severity} "
                f"(CORRUPTION/ERROR) id={match.group(2)}"
            )
        elif severity == SEVERITY_WARNING:
            actual_warnings += 1
        else:
            report.fail(
                f"unknown {diag_token} severity on line {lineno}: severity={severity} "
                f"id={match.group(2)} ({diag_token} is emitted only for severity <= "
                f"{SEVERITY_EMITTED_MAX}; >= {SEVERITY_EMITTED_MAX + 1} is unknown for this contract)"
            )
    # In r4 both prefixes are mixed-mode, so the tallies above stay 0 here.
    report.markers["r5info_errors"] = actual_errors if mode == "compat" else 0
    report.markers["r5info_warnings"] = actual_warnings if mode == "compat" else 0
    report.markers["r5ninfo_errors"] = actual_errors if mode == "native" else 0
    report.markers["r5ninfo_warnings"] = actual_warnings if mode == "native" else 0
    if debug_flag and actual_warnings > 0:
        report.fail(
            f"{diag_token} warnings={actual_warnings} with --debug "
            f"(warnings fail in strict debug runs, even if the summary lies)"
        )

    if mode == "compat":
        first = singleton(report, by_kind, "r5present", "R5PRESENT first")
        if first is None:
            report.fail("missing R5PRESENT first d3d12 marker (truncated or never presented)")
        elif not R5PRESENT_RE.match(first[1]):
            report.fail(f"malformed R5PRESENT marker on line {first[0]}: {first[1][:160]}")
        else:
            named["first_present"] = first[0]

        dbg = singleton(report, by_kind, "r5debug", "R5DEBUG")
        if dbg is None:
            report.fail("missing R5DEBUG marker (truncated shutdown)")
        else:
            match = R5DEBUG_RE.match(dbg[1])
            if not match:
                report.fail(f"malformed R5DEBUG marker on line {dbg[0]}: {dbg[1][:160]}")
            else:
                named["debug"] = dbg[0]
                check_debug_counts(report, match.group(1), match.group(2), match.group(3), "R5DEBUG")
                reconcile_debug_counts(
                    report, "R5DEBUG", int(match.group(2)), int(match.group(3)),
                    actual_errors, actual_warnings,
                )

        end = singleton(report, by_kind, "r5end", "R5END")
        if end is None:
            report.fail("missing R5END marker (truncated shutdown)")
        else:
            match = R5END_RE.match(end[1])
            if not match:
                report.fail(f"malformed R5END marker on line {end[0]}: {end[1][:160]}")
            else:
                named["end"] = end[0]
                retired = int(match.group(1))
                report.markers["retired"] = retired
                if retired <= 0:
                    report.fail(f"R5END retired={retired} is not positive")

        if infos and dbg is not None and max(n for n, _ in infos) > dbg[0]:
            report.fail("R5INFO diagnostic line appears after R5DEBUG")

        order_check(report, named, ["requested", "active", "first_present", "r5aa", "debug", "end"])

    elif mode in ("native", "live"):
        unk = by_kind.get("native_unknown", [])
        for lineno, text in unk:
            report.fail(f"unknown R5NATIVE line {lineno}: {text[:160]}")

        services_re = NATIVE_SERVICES_LIVE_RE if mode == "live" else NATIVE_SERVICES_RE
        services_csv = "load,resources,ui,imgui" if mode == "live" else "load,resources,world,ui,imgui"
        svc = singleton(report, by_kind, "native_services", "R5NATIVE services")
        if svc is None:
            report.fail(f"missing R5NATIVE services={services_csv} marker")
        elif not services_re.match(svc[1]):
            report.fail(f"services marker mismatch on line {svc[0]}: {svc[1][:200]!r}")
        else:
            named["services"] = svc[0]

        first = singleton(report, by_kind, "native_first_present", "R5NATIVE first_present")
        if first is None:
            report.fail("missing R5NATIVE first_present=1 marker (truncated or never presented)")
        elif not NATIVE_FIRST_RE.match(first[1]):
            report.fail(f"first_present marker mismatch on line {first[0]}: {first[1][:160]!r}")
        else:
            named["first_present"] = first[0]

        dbg = singleton(report, by_kind, "native_debug", "R5NATIVE debug")
        if dbg is None:
            report.fail("missing R5NATIVE debug marker (truncated shutdown)")
        else:
            match = NATIVE_DEBUG_RE.match(dbg[1])
            if not match:
                report.fail(f"malformed R5NATIVE debug marker on line {dbg[0]}: {dbg[1][:160]}")
            else:
                named["debug"] = dbg[0]
                check_debug_counts(report, match.group(1), match.group(2), match.group(3), "R5NATIVE debug")
                reconcile_debug_counts(
                    report, "R5NATIVE debug", int(match.group(2)), int(match.group(3)),
                    actual_errors, actual_warnings, diag_token,
                )
                if infos and max(n for n, _ in infos) > dbg[0]:
                    report.fail("R5NINFO diagnostic line appears after R5NATIVE debug")

        presents = retired = None
        end = singleton(report, by_kind, "native_end", "R5NATIVE end")
        if end is None:
            report.fail("missing R5NATIVE end marker (truncated shutdown)")
        else:
            match = NATIVE_END_RE.match(end[1])
            if not match:
                report.fail(f"malformed R5NATIVE end marker on line {end[0]}: {end[1][:160]}")
            else:
                named["end"] = end[0]
                presents, retired = int(match.group(1)), int(match.group(2))
                report.markers["presents"] = presents
                report.markers["retired"] = retired
                if presents != retired:
                    report.fail(f"R5NATIVE end presents={presents} != retired={retired}")
                if presents <= 3:
                    report.fail(f"R5NATIVE end presents={presents} is not > 3")

        # R5MEM (M2): required with --require-memory, with --require-pipeline,
        # or in live mode (which requires pipeline+memory implicitly), but
        # validated whenever present. Position is pinned by the task contract
        # only relative to R5AA and R5NATIVE end, not to the debug summary.
        mem_entries = by_kind.get("r5mem", [])
        if effective_require_memory and not mem_entries:
            if mode == "live":
                report.fail("missing R5MEM marker (live mode requires exactly one R5MEM line)")
            elif require_pipeline:
                report.fail("missing R5MEM marker (--require-pipeline implies --require-memory; exactly one R5MEM line required)")
            else:
                report.fail("missing R5MEM marker (--require-memory requires exactly one R5MEM line)")
        if mem_entries:
            mem = singleton(report, by_kind, "r5mem", "R5MEM")
            match = R5MEM_RE.match(mem[1]) if mem else None
            if not match:
                report.fail(f"malformed R5MEM marker on line {mem[0]}: {mem[1][:160]}")
            else:
                uploads, verified, tables, epochs = (int(match.group(i)) for i in range(1, 5))
                report.markers["r5mem"] = {
                    "uploads": uploads, "verified": verified, "tables": tables, "epochs": epochs,
                }
                if "r5aa" in named and mem[0] <= named["r5aa"]:
                    report.fail(f"R5MEM marker on line {mem[0]} must come after R5AA (line {named['r5aa']})")
                if "end" in named and mem[0] >= named["end"]:
                    report.fail(f"R5MEM marker on line {mem[0]} must come before R5NATIVE end (line {named['end']})")
                if epochs <= 0:
                    report.fail(f"R5MEM epochs={epochs} is not positive")
                if uploads != 3 * epochs:
                    report.fail(f"R5MEM uploads={uploads} != 3*epochs={3 * epochs}")
                if verified != tables:
                    report.fail(f"R5MEM verified={verified} != tables={tables}")
                if verified <= 3:
                    report.fail(f"R5MEM verified={verified} is not > 3")
                if presents is not None and retired is not None:
                    if not (verified == tables == presents == retired):
                        report.fail(
                            f"R5MEM verified={verified} tables={tables} must equal "
                            f"R5NATIVE end presents={presents} retired={retired}"
                        )

        # R5PIPE (M3): required with --require-pipeline or in live mode
        # (which requires pipeline+memory implicitly), but validated whenever
        # present. Emitter order in CHW::DestroyDevice: R5AA, R5MEM, R5PIPE,
        # (R5NINFO ...), R5NATIVE debug, R5NATIVE end.
        pipe_entries = by_kind.get("r5pipe", [])
        if report.require_pipeline and not pipe_entries:
            if mode == "live":
                report.fail("missing R5PIPE marker (live mode requires exactly one R5PIPE line)")
            else:
                report.fail("missing R5PIPE marker (--require-pipeline requires exactly one R5PIPE line)")
        if pipe_entries:
            pipe = singleton(report, by_kind, "r5pipe", "R5PIPE")
            match = R5PIPE_RE.match(pipe[1]) if pipe else None
            if not match:
                report.fail(f"malformed R5PIPE marker on line {pipe[0]}: {pipe[1][:160]}")
            else:
                draws, pipe_verified, psos, hits = (int(match.group(i)) for i in range(1, 5))
                report.markers["r5pipe"] = {
                    "draws": draws, "verified": pipe_verified, "psos": psos, "hits": hits,
                }
                if not mem_entries:
                    report.fail(f"R5PIPE marker on line {pipe[0]} requires an R5MEM marker before it (missing R5MEM marker)")
                elif pipe[0] <= mem_entries[0][0]:
                    report.fail(f"R5PIPE marker on line {pipe[0]} must come after R5MEM (line {mem_entries[0][0]})")
                if "debug" in named and pipe[0] >= named["debug"]:
                    report.fail(f"R5PIPE marker on line {pipe[0]} must come before R5NATIVE debug (line {named['debug']})")
                if "end" in named and pipe[0] >= named["end"]:
                    report.fail(f"R5PIPE marker on line {pipe[0]} must come before R5NATIVE end (line {named['end']})")
                if draws != pipe_verified:
                    report.fail(f"R5PIPE draws={draws} != verified={pipe_verified}")
                if draws <= 3:
                    report.fail(f"R5PIPE draws={draws} is not > 3")
                if psos != 1:
                    report.fail(f"R5PIPE psos={psos} must be 1")
                if hits != 1:
                    report.fail(f"R5PIPE hits={hits} must be 1")
                if presents is not None and retired is not None:
                    if not (draws == pipe_verified == presents == retired):
                        report.fail(
                            f"R5PIPE draws={draws} verified={pipe_verified} must equal "
                            f"R5NATIVE end presents={presents} retired={retired}"
                        )

        if mode == "live":
            check_levelive_presents(report, by_kind, named)
            check_levelpath(report, by_kind, named)

        order_check(report, named, ["requested", "active", "services", "first_present", "r5aa", "debug", "end"])

    else:  # r4: requested + active + the DestroyDevice R5AA shutdown marker.
        if live_control:
            # Genuine LEVELIVE view rows in a -level_live_control r4 log are
            # counted and positioned here; their per-view evidence
            # validation belongs to level_live.py.
            views = by_kind.get("levelive_view", [])
            report.markers["levelive_view_count"] = len(views)
            if not views:
                report.fail(
                    "missing LEVELIVE view line (--live-control requires at least "
                    "one genuine LEVELIVE view row in the control log)"
                )
            for lineno in (n for n, _ in views):
                if "active" in named and lineno <= named["active"]:
                    report.fail(
                        f"LEVELIVE view on line {lineno} must come after "
                        f"R5START active (line {named['active']})"
                    )
                if "r5aa" in named and lineno >= named["r5aa"]:
                    report.fail(
                        f"LEVELIVE view on line {lineno} must come before "
                        f"R5AA (line {named['r5aa']})"
                    )
        if opaque_control:
            # N6 reference-only opaque graph: exactly one ASCII
            # "LEVELOPAQUE control=1" marker between R5START active and R5AA.
            entries = by_kind.get("levelopaque", [])
            if not entries:
                report.fail(
                    "missing LEVELOPAQUE control=1 marker (--opaque-control requires "
                    "exactly one LEVELOPAQUE control=1 line)"
                )
            else:
                if len(entries) > 1:
                    where = ", ".join(str(n) for n, _ in entries)
                    report.fail(f"duplicate LEVELOPAQUE marker on lines {where}")
                lineno, text = entries[0]
                if not LEVELOPAQUE_RE.match(text):
                    report.fail(f"malformed LEVELOPAQUE marker on line {lineno}: {text[:160]}")
                else:
                    report.markers["levelopaque"] = {"control": 1}
                    if "active" in named and lineno <= named["active"]:
                        report.fail(
                            f"LEVELOPAQUE marker on line {lineno} must come after "
                            f"R5START active (line {named['active']})"
                        )
                    if "r5aa" in named and lineno >= named["r5aa"]:
                        report.fail(
                            f"LEVELOPAQUE marker on line {lineno} must come before "
                            f"R5AA (line {named['r5aa']})"
                        )
        order_check(report, named, ["requested", "active", "r5aa"])

    if mode not in ("native", "live"):
        # The N6 opaque-control run is a separate partial diagnostic
        # (reference-only opaque graph), labelled explicitly in the report.
        report.partial = bool(opaque_control)
    return report


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(
        description="Fail-closed validator for R4 / R5-compat / R5-native / N3-live startup logs."
    )
    parser.add_argument("--mode", required=True, choices=("r4", "compat", "native", "live"))
    parser.add_argument("--log", required=True, help="path to the game log file")
    parser.add_argument("--exit-code", required=True, type=int,
                        help="process exit code of the logged run (must be 0)")
    parser.add_argument("--debug", action="store_true",
                        help="strict debug run: debug layer must be enabled and warnings must be 0")
    parser.add_argument("--require-memory", action="store_true",
                        help="native only (M2; live implies it): require exactly one validated R5MEM marker")
    parser.add_argument("--require-pipeline", action="store_true",
                        help="native only (M3; live implies it): require exactly one validated R5PIPE marker (implies --require-memory)")
    parser.add_argument("--require-path", choices=("direct", "no-import"), default=None,
                        help="live only: require exactly one validated LEVELPATH line whose disabled flag matches this path mode (direct=0, no-import=1)")
    parser.add_argument("--live-control", action="store_true",
                        help="r4 only: permit (and require) genuine LEVELIVE view rows in a -level_live_control R4 log")
    parser.add_argument("--opaque-control", action="store_true",
                        help="requires --mode r4 --live-control (N6): require exactly one LEVELOPAQUE control=1 marker between R5START active and R5AA, plus R5AA taa=0 other=0")
    parser.add_argument("--output", help="also write the JSON report to this path")
    args = parser.parse_args(argv)

    log_path = Path(args.log)
    try:
        raw = log_path.read_bytes()
    except OSError as exc:
        report = Report(args.mode, str(log_path), args.exit_code, args.debug,
                        args.require_memory, args.require_pipeline,
                        args.require_path, args.live_control, args.opaque_control)
        report.fail(f"cannot read log file: {exc}")
        print(json.dumps(report.to_dict(), indent=2))
        return 2

    lines = raw.decode("utf-8", errors="replace").splitlines()
    report = validate(args.mode, lines, args.exit_code, args.debug, str(log_path),
                      args.require_memory, args.require_pipeline,
                      args.require_path, args.live_control, args.opaque_control)
    data = report.to_dict()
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
