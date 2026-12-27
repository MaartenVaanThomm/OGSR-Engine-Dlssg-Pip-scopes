"""Require that the validation layer ran and reported nothing, per Vulkan run of V5.

Neither check_run.py nor score_v5.py reads the validation counts, so this is checked apart.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C.

    check_validation.py [--out validation.json] RUN ...

RUN is a run folder (its game.log is read) or a log file. A run passes only if:
  1. its command line has -vk_validation;
  2. the log has the "validation layer VK_LAYER_KHRONOS_validation" line and
     "device ready ... validation=1";
  3. the log has exactly one "R5VK game teardown" line, with validationErrors=0 validationWarnings=0.
Any other validation warning or error line fails too, also with 0/0 counts. The three GalaxyOverlay layer name warnings
before the device is ready are loader noise and are neither listed nor failed.
A planted refusal run stops before its teardown: check_log(text, teardown=False) holds it to all but rule 3.
Exit: 0 every run passes, 1 a run fails, 2 nothing to check.
"""
import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

LAYER = "R5VK game validation layer VK_LAYER_KHRONOS_validation "
READY = re.compile(r"R5VK game device ready .*\bvalidation=1\b")
TEARDOWN = "R5VK game teardown "
MESSAGE = re.compile(r"\bvalidation (warning|error):", re.IGNORECASE)
NOISE = re.compile(r"R5VK game validation warning: Layer name GalaxyOverlayVkLayer(_VERBOSE|_DEBUG)? "
                   r"does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*$")


def check_log(text, teardown=True):
    """(failures, other validation lines, teardown counts or None) of one game.log."""
    lines = text.splitlines()
    failures, others = [], []
    commands = [line for line in lines if "CommandLine:" in line]
    if not any(re.search(r"(?<=\s)-vk_validation(?=[\s\]])", line) for line in commands):
        failures.append("-vk_validation is not on the command line")
    if not any(LAYER in line for line in lines):
        failures.append("no VK_LAYER_KHRONOS_validation layer line")
    if not any(READY.search(line) for line in lines):
        failures.append("no 'device ready ... validation=1' line")

    ready = False
    for line in lines:
        ready = ready or "R5VK game device ready " in line
        if MESSAGE.search(line) and (ready or not NOISE.search(line)):
            others.append(line.strip())

    if others:
        failures.append(f"{len(others)} validation message(s), first: {others[0]}")

    counts = None
    if not teardown:
        return failures, others, counts
    teardown = [line for line in lines if TEARDOWN in line]
    if len(teardown) != 1:
        failures.append(f"want one teardown line, got {len(teardown)}")
    else:
        found = [re.search(rf"\b{name}=(\d+)\b", teardown[0]) for name in ("validationErrors", "validationWarnings")]
        if not all(found):
            failures.append("the teardown line has no validation counts")
        else:
            counts = {"errors": int(found[0][1]), "warnings": int(found[1][1])}
            if any(counts.values()):
                failures.append(f"validationErrors={counts['errors']} validationWarnings={counts['warnings']}")
    return failures, others, counts


def check_run(given):
    path = given / "game.log" if given.is_dir() else given
    result = {"run": str(given), "log": str(path), "sha256": None}
    try:
        data = path.read_bytes()
    except OSError as error:
        return result | {"pass": False, "failures": [f"cannot read the log: {error}"]}
    failures, others, counts = check_log(data.decode("utf-8", errors="replace"))
    return result | {"sha256": hashlib.sha256(data).hexdigest(), "pass": not failures, "failures": failures,
                     "teardown": counts, "other_messages": others}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path)
    parser.add_argument("runs", nargs="*", type=Path)
    args = parser.parse_args(argv)
    if not args.runs:
        print("refused: no run given", file=sys.stderr)
        return 2
    runs = [check_run(run) for run in args.runs]
    passed = all(run["pass"] for run in runs)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps({"pass": passed, "runs": runs}, indent=1) + "\n", encoding="utf-8")
    for run in runs:
        print("PASS" if run["pass"] else "FAIL", run["run"], "; ".join(run["failures"]))
        for line in run.get("other_messages", []):
            print("  other:", line)
    print(f"{sum(run['pass'] for run in runs)}/{len(runs)} runs pass")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
