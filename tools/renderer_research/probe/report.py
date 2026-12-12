"""Parse saved stdout from the unmodified dxbc_probe; never runs the probe."""
import argparse
import re
import sys
from pathlib import Path

CASES = (
    ("stub_screen_space", "combine_1"),
    ("stub_screen_space", "combine_distort"),
    ("stub_screen_space", "combine_tonemap"),
    ("stub_screen_space", "combine_2_naa"),
    ("deffer_base_flat", "deffer_base_flat"),
    ("deffer_base_bump", "deffer_base_bump"),
    ("deffer_grass", "deffer_grass"),
    ("deffer_model_bump(tess_pn,)_0", "deffer_base_bump(tess_pn,)"),
    ("3dss_base_0", "3dss_base"),
    ("3dss_base_0", "3dss_zwrite"),
    ("3dss_reticle_0", "3dss_reticle"),
)


def parse(output, exit_code):
    if not output.endswith("\n"):
        raise ValueError("truncated output: missing final newline")
    lines = output.splitlines()
    if not lines:
        raise ValueError("empty output")
    reflection = re.fullmatch(r"Reflected (\d+)\. Max end \(exclusive\) b/t/s (\d+)/(\d+)/(\d+)\. Arrays (\d+), other (\d+)", lines[0])
    if not reflection:
        raise ValueError("missing or malformed reflection summary")
    i = 1
    overrides = i < len(lines) and lines[i] == "Two VS overrides active"
    i += overrides
    if i >= len(lines) or lines[i] not in ("Debug layer on", "Debug layer off"):
        raise ValueError("missing debug status")
    debug = lines[i].endswith("on")
    i += 1
    cases = []
    for vs, ps in CASES:
        if i >= len(lines):
            raise ValueError("truncated case list")
        name = f"{vs} + {ps}"
        line = lines[i]
        if line == f"Missing shader for {name}":
            cases.append((name, "SKIP", None))
        elif line.startswith(name + ": ") and re.fullmatch(r"0x[0-9A-Fa-f]{8}", line[len(name) + 2:]):
            hr = int(line[len(name) + 2:], 16)
            cases.append((name, "FAIL" if hr & 0x80000000 else "PASS", hr))
        else:
            raise ValueError(f"missing, reordered or malformed case: {name}")
        i += 1
    summary_index = len(lines) - (2 if debug else 1)
    if summary_index < i:
        raise ValueError("missing final summary")
    diagnostics = lines[i:summary_index]
    if diagnostics and not debug:
        raise ValueError("unexpected output without debug layer")
    # Diagnostic text is opaque, but probe records and fatal/error summaries must not
    # be smuggled into it. Debug messages themselves can contain arbitrary newlines.
    if any(re.match(r"^(Cases |Debug errors |Missing shader for |Reflected |Debug layer |Two VS overrides active)", x) or re.match(r"^.+ \+ .+: 0x[0-9A-Fa-f]{8}$", x) for x in diagnostics):
        raise ValueError("unexpected probe record in diagnostics")
    summary = re.fullmatch(r"Cases (\d+), failed (\d+), skipped (\d+)", lines[summary_index])
    if not summary:
        raise ValueError("missing or malformed final case summary")
    failed = sum(status == "FAIL" for _, status, _ in cases)
    skipped = sum(status == "SKIP" for _, status, _ in cases)
    if tuple(map(int, summary.groups())) != (len(CASES), failed, skipped):
        raise ValueError("case summary disagrees with records")
    errors = None
    if debug:
        m = re.fullmatch(r"Debug errors (\d+)", lines[-1])
        if not m:
            raise ValueError("missing or malformed debug error summary")
        errors = int(m.group(1))
        if errors and not diagnostics:
            raise ValueError("debug errors reported without diagnostics")
    expected_exit = int(bool(failed or skipped or errors))
    if exit_code != expected_exit:
        raise ValueError(f"exit status {exit_code} disagrees with output (expected {expected_exit})")
    return reflection.groups(), overrides, debug, cases, diagnostics, errors


def report(data):
    reflection, overrides, debug, cases, diagnostics, errors = data
    lines = [f"Reflection: {reflection[0]} entries; max exclusive b/t/s {reflection[1]}/{reflection[2]}/{reflection[3]}; arrays {reflection[4]}, other {reflection[5]}",
             f"VS overrides: {'active' if overrides else 'not reported'}; debug layer: {'on' if debug else 'off'}; debug errors: {errors if debug else 'not observed (debug off)'}"]
    for name, status, hr in cases:
        lines.append(f"{status}: {name}" + (f" (0x{hr:08X})" if hr is not None else " (missing stage unspecified)"))
    lines.append(f"Totals: {sum(s == 'PASS' for _, s, _ in cases)} passed, {sum(s == 'FAIL' for _, s, _ in cases)} failed, {sum(s == 'SKIP' for _, s, _ in cases)} skipped")
    if diagnostics:
        lines.append("Debug diagnostics (global; not attributable to individual cases from stdout):")
        lines.extend(diagnostics)
    lines.append("Linkage boundaries for the documented cache experiment: tessellation VS -> HS; 3dss_base VS -> GS. These are historical observations, not diagnoses of this input.")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stdout", type=Path, help="saved probe stdout")
    parser.add_argument("--exit-code", type=int, required=True, help="exit status captured from the same probe run")
    args = parser.parse_args()
    try:
        print(report(parse(args.stdout.read_text(encoding="utf-8-sig"), args.exit_code)))
    except (OSError, UnicodeError, ValueError) as exc:
        print(f"Invalid probe output: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
