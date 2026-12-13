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

Marker formats are taken from the engine at the base revision:

- ``ogsr_engine/xr_3da/EngineAPI.cpp:70`` -- ``R5START requested=...``
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:224`` -- ``R5START active=...``
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:741`` -- ``R5PRESENT first d3d12``
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:312`` -- ``R5AA taa=.. other=..``
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:326`` -- ``R5INFO severity=.. id=..``
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:329`` -- ``R5DEBUG enabled=..``
- ``ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:330`` -- ``R5END retired=..``

Native mode (``renderer_r5_native``) does not exist in the engine yet; its
``R5NATIVE`` lines are the contract frozen for N1 and are listed in README.md.

Usage:
    python startup.py --mode r4|compat|native --log FILE --exit-code N
                      [--debug] [--output REPORT.json]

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
# like "[13.12.26 13:42:24.918] [13036] R5START requested=renderer_r4".
MARKER_RE = re.compile(
    r"\b(R5START|R5PRESENT|R5END|R5DEBUG|R5AA|R5INFO|R5YARD|R5NATIVE)\b(.*)$"
)

FATAL_RE = re.compile(
    r"(\bFATAL\b|fatal error|Unhandled exception|access violation|stack trace)",
    re.IGNORECASE,
)

# D3D12_MESSAGE_SEVERITY: INFO=0, WARNING=1, ERROR=2, CORRUPTION=3.
# r5_device.cpp counts errors as severity <= ERROR and reports R5INFO for
# severity <= WARNING, so an R5INFO line with severity >= 2 is a diagnostic
# fault, and R5DEBUG errors/warnings are checked as reported.
SEVERITY_FAULT_MIN = 2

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
}

R5AA_RE = re.compile(r"^R5AA taa=([0-9]+) other=([0-9]+)$")
R5INFO_RE = re.compile(r"^R5INFO severity=([0-9]+) id=([0-9]+) (.*)$")
R5PRESENT_RE = re.compile(r"^R5PRESENT first d3d12$")
R5DEBUG_RE = re.compile(r"^R5DEBUG enabled=([01]) errors=([0-9]+) warnings=([0-9]+)$")
R5END_RE = re.compile(r"^R5END retired=([0-9]+)$")

NATIVE_REQUESTED_RE = re.compile(r"^R5NATIVE requested=renderer_r5_native$")
NATIVE_SERVICES_RE = re.compile(r"^R5NATIVE services=load,resources,world,ui,imgui$")
NATIVE_FIRST_RE = re.compile(r"^R5NATIVE first_present=1$")
NATIVE_DEBUG_RE = re.compile(r"^R5NATIVE debug=([01]) errors=([0-9]+) warnings=([0-9]+)$")
NATIVE_END_RE = re.compile(r"^R5NATIVE end presents=([0-9]+) retired=([0-9]+)$")

# Kinds whose second token on an R5NATIVE line is recognised. Anything else
# on an R5NATIVE line is malformed for this validator.
NATIVE_KINDS = ("requested", "active", "services", "first_present", "debug", "end")


class Report:
    def __init__(self, mode: str, log: str, exit_code: int, debug_flag: bool) -> None:
        self.mode = mode
        self.log = log
        self.exit_code = exit_code
        self.debug_flag = debug_flag
        self.errors: list[str] = []
        self.markers: dict = {}
        self.debug_info = None
        self.partial = None

    def fail(self, message: str) -> None:
        self.errors.append(message)

    def to_dict(self) -> dict:
        return {
            "tool": TOOL,
            "mode": self.mode,
            "log": self.log,
            "exit_code": self.exit_code,
            "debug_flag": self.debug_flag,
            "status": "fail" if self.errors else "pass",
            "errors": self.errors,
            "markers": self.markers,
            "debug": self.debug_info,
            # Hybrid native present path over an R4 world: never a native
            # world claim, and validation output must say so.
            "partial": self.partial,
            "native_world_claimed": False,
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
        text = line[match.start():].strip()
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


def order_check(report: Report, named_lines: dict, sequence: list[str]) -> None:
    present = [(name, named_lines[name]) for name in sequence if named_lines.get(name) is not None]
    for (left_name, left_line), (right_name, right_line) in zip(present, present[1:]):
        if left_line > right_line:
            report.fail(
                f"marker order: {left_name} (line {left_line}) must come before "
                f"{right_name} (line {right_line})"
            )


def validate(mode: str, lines: list[str], exit_code: int, debug_flag: bool, log_name: str) -> Report:
    report = Report(mode, log_name, exit_code, debug_flag)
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

    # Forbidden-by-mode kinds (mixed modes). R5AA is shared and allowed in
    # every mode, validated below when present.
    if mode == "r4":
        for kind, label in (
            ("r5present", "R5PRESENT"), ("r5debug", "R5DEBUG"), ("r5end", "R5END"),
            ("r5info", "R5INFO"),
        ):
            if by_kind.get(kind):
                report.fail(f"mixed mode: {label} marker in r4 log (line {by_kind[kind][0][0]})")
        if any(k.startswith("native_") for k in by_kind):
            report.fail("mixed mode: R5NATIVE marker in r4 log")
        if debug_flag:
            report.fail("--debug is not applicable to r4 (no D3D12 debug marker is emitted)")
    elif mode == "compat":
        if any(k.startswith("native_") for k in by_kind):
            report.fail("mixed mode: R5NATIVE marker in compat log")
    elif mode == "native":
        for kind, label in (
            ("requested", "R5START requested"), ("active", "R5START active"),
            ("r5present", "R5PRESENT"), ("r5debug", "R5DEBUG"), ("r5end", "R5END"),
            ("r5info", "R5INFO"),
        ):
            if by_kind.get(kind):
                report.fail(f"mixed mode: {label} marker in native log (line {by_kind[kind][0][0]})")
        report.partial = True

    named: dict[str, int] = {}

    # Requested + active (exact, mode-matched).
    if mode == "native":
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

    act = singleton(report, by_kind, "native_active" if mode == "native" else "active", "active")
    if act is None:
        report.fail(f"missing active marker for mode {mode}")
    else:
        match = ACTIVE_RES[mode].match(act[1])
        if not match:
            report.fail(f"active marker mismatch on line {act[0]} for mode {mode}: {act[1][:200]!r}")
        else:
            named["active"] = act[0]
            report.markers["active"] = act[1]

    # Shared R5AA: never required (R4 emits no present/debug/end markers),
    # but validated exactly when present.
    aa = singleton(report, by_kind, "r5aa", "R5AA")
    if aa is not None:
        match = R5AA_RE.match(aa[1])
        if not match:
            report.fail(f"malformed R5AA marker on line {aa[0]}: {aa[1][:160]}")
        else:
            named["r5aa"] = aa[0]
            report.markers["r5aa"] = {"taa": int(match.group(1)), "other": int(match.group(2))}

    infos = by_kind.get("r5info", [])
    report.markers["r5info_count"] = len(infos)
    for lineno, text in infos:
        match = R5INFO_RE.match(text)
        if not match:
            report.fail(f"malformed R5INFO line {lineno}: {text[:160]}")
        elif int(match.group(1)) >= SEVERITY_FAULT_MIN:
            report.fail(f"diagnostic fault on line {lineno}: R5INFO severity={match.group(1)} id={match.group(2)}")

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

    elif mode == "native":
        unk = by_kind.get("native_unknown", [])
        for lineno, text in unk:
            report.fail(f"unknown R5NATIVE line {lineno}: {text[:160]}")

        svc = singleton(report, by_kind, "native_services", "R5NATIVE services")
        if svc is None:
            report.fail("missing R5NATIVE services=load,resources,world,ui,imgui marker")
        elif not NATIVE_SERVICES_RE.match(svc[1]):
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

        order_check(report, named, ["requested", "active", "services", "first_present", "debug", "end"])

    else:  # r4: requested + active are the whole contract; R5AA optional above.
        order_check(report, named, ["requested", "active", "r5aa"])

    if mode != "native":
        report.partial = False
    return report


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(
        description="Fail-closed validator for R4 / R5-compat / R5-native startup logs."
    )
    parser.add_argument("--mode", required=True, choices=("r4", "compat", "native"))
    parser.add_argument("--log", required=True, help="path to the game log file")
    parser.add_argument("--exit-code", required=True, type=int,
                        help="process exit code of the logged run (must be 0)")
    parser.add_argument("--debug", action="store_true",
                        help="strict debug run: debug layer must be enabled and warnings must be 0")
    parser.add_argument("--output", help="also write the JSON report to this path")
    args = parser.parse_args(argv)

    log_path = Path(args.log)
    try:
        raw = log_path.read_bytes()
    except OSError as exc:
        report = Report(args.mode, str(log_path), args.exit_code, args.debug)
        report.fail(f"cannot read log file: {exc}")
        print(json.dumps(report.to_dict(), indent=2))
        return 2

    lines = raw.decode("utf-8", errors="replace").splitlines()
    report = validate(args.mode, lines, args.exit_code, args.debug, str(log_path))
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
