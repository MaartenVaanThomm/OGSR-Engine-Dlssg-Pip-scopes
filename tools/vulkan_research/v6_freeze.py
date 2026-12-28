#!/usr/bin/env python3
"""V6 freeze: refuses a release DLL that still has the fault switches (or a test DLL without them), and
prints the hashes and the scorer digest the limits pin. `blind` checks the seven blind reports and the sun
R4 highlight repeat, with lamp's self_lit negative control,
and writes the record the full score and the preview need. `summary` is V6's result.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C

    v6_freeze.py pins --exe xrEngine.exe --release renderer_r5_vk.dll --test renderer_r5_vk_planted.dll
                      --launcher Run-V6.ps1 --launcher Run-V6Val.ps1
    v6_freeze.py blind day.json night.json sun.json pond.json shots.json lamp.json val.json --highlight repeat.json
                       --out blind.json
    v6_freeze.py summary day.json night.json sun.json pond.json shots.json lamp.json val.json --highlight full.json
Exit: 0 done, 2 refused.
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import score_v5 as s

SWITCH = b"OGSR_VK_V5_FAULT"
SHARED = b"OGSR_VK_V5_FAULT_FROM"  # M02: the shared control and fault switch must be merged
FAULTS = ("blend_linear", "encode_twice", "no_grass", "weapon_full_depth", "exposure_110", "no_shafts",
          "no_bloom", "no_sprite", "no_water", "no_particles", "menu_resets_exposure")  # planted.h
VIEWS = ("day", "night", "sun", "pond", "shots", "lamp")
VAL_PASSED = "comparison passed, no control or fault run"


def pins(exe, release, test, launchers=()):
    data = {name: path.read_bytes() for name, path in (("exe", exe), ("release", release), ("test", test))}
    held = [n for n in (SWITCH.decode(), *FAULTS) if n.encode() in data["release"]]
    if held:
        raise ValueError(f"{release}: the release DLL holds the fault switches or names {held}")
    if SHARED not in data["test"]:
        raise ValueError(f"{test}: no {SHARED.decode()}: vulkan-n7-v6-shared-fault is not in this build")
    signed = json.loads(Path(__file__).with_name("v6_r4_limits.json").read_text())["viewpoints"]
    lost = sorted({n for v in signed.values() for n in v["faults"] if n.encode() not in data["test"]})
    if lost:
        raise ValueError(f"{test}: the test DLL lacks the signed faults {lost}")
    key = {"exe": "release_exe_sha256", "release": "release_module_sha256", "test": "test_module_sha256"}
    return {**{key[n]: hashlib.sha256(d).hexdigest() for n, d in data.items()}, "scorer_sha256": s.digest(),
            "launcher_sha256": {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in launchers}}


def seven(reports):
    """One report of each view and one of Val, all under one limits file and scorer."""
    main = [r for r in reports if not r["val"]]
    val = [r for r in reports if r["val"]]
    if sorted(r["viewpoint"] for r in main) != sorted(VIEWS) or len(val) != 1:
        raise ValueError(f"want one report of each of {VIEWS} and one --val report, got "
                         f"{[(r['viewpoint'], r['val']) for r in reports]}")
    same = {(r["limits_file"]["sha256"], r["scorer_sha256"]) for r in reports}
    if len(same) != 1:
        raise ValueError(f"the reports were scored under {len(same)} limits files or scorers")
    return main, *same.pop()


def check_highlight(highlight, reports, limits_sha256, side):
    """The sun highlight result of that side, on the runs of the sun report."""
    sun = next(r for r in reports if r["viewpoint"] == "sun" and not r["val"])
    if (highlight["side"] != side or highlight["status"] != "passed" or highlight["limits_sha256"] != limits_sha256
            or ("vk" in highlight) != (side == "vulkan")
            or any(sun["runs"][n]["path"] != path for n, path in highlight["runs"].items())):
        raise ValueError(f"the sun highlight check is not a passed --side {side} of these reports")


def blind(reports, highlight):
    """B1: what the full score and the preview require."""
    _, limits_sha256, scorer_sha256 = seven(reports)
    for report in reports:
        if report["status"] != "gate_passed" or report["vulkan_scored"] or report["failures"]:
            raise ValueError(f"{report['viewpoint']}{' --val' if report['val'] else ''}: not a passed blind check "
                             f"({report['status']}, vulkan_scored {report['vulkan_scored']})")
    lamp = next(r for r in reports if r["viewpoint"] == "lamp" and not r["val"])
    got = lamp.get("self_lit_control") or {}
    want = {"noemissive": "failed", "r4_b": "passed"}
    if not got or set(got) != set(lamp["frames"]) or any(v != want for v in got.values()):
        raise ValueError(f"lamp: the self_lit negative control is missing or wrong on a scored frame: {got}")
    check_highlight(highlight, reports, limits_sha256, "repeat")
    return {"limits_sha256": limits_sha256, "scorer_sha256": scorer_sha256,
            "runs": {f"{r['viewpoint']}{' val' if r['val'] else ''}": r["runs"] for r in reports}}


def summary(reports, highlight):
    """The result: six full gate_passed reports, the Val verdict and the full sun highlight check."""
    main, limits_sha256, scorer_sha256 = seven(reports)
    for report in reports:
        want = VAL_PASSED if report["val"] else "gate_passed"
        name = f"{report['viewpoint']}{' --val' if report['val'] else ''}"
        if report["status"] != want or not report["vulkan_scored"] or report["failures"]:
            raise ValueError(f"{name}: not a full pass ({report['status']}, vulkan_scored {report['vulkan_scored']})")
        if not report["val"] and report["not_run"]:
            raise ValueError(f"{name}: not run {report['not_run']}")
    check_highlight(highlight, reports, limits_sha256, "vulkan")
    return {"result": "passed", "limits_sha256": limits_sha256, "scorer_sha256": scorer_sha256,
            "zero_in_all_views": [k for k in s.KINDS if all(k in r["not_covered"] for r in main)]}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="what", required=True)
    one = sub.add_parser("pins")
    for flag in ("--exe", "--release", "--test"):
        one.add_argument(flag, type=Path, required=True)
    one.add_argument("--launcher", type=Path, action="append", default=[])
    for what in ("blind", "summary"):
        two = sub.add_parser(what)
        two.add_argument("reports", nargs="+", type=Path)
        two.add_argument("--highlight", type=Path, required=True)
        if what == "blind":
            two.add_argument("--out", type=Path, required=True)
    args = p.parse_args(argv)
    try:
        if args.what == "pins":
            out = pins(args.exe, args.release, args.test, args.launcher)
        else:
            if args.what == "blind":
                args.out.unlink(missing_ok=True)
            out = {"blind": blind, "summary": summary}[args.what](
                [json.loads(r.read_text()) for r in args.reports], json.loads(args.highlight.read_text()))
            if args.what == "blind":
                args.out.write_text(json.dumps(out, indent=1))
    except (OSError, ValueError, KeyError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    print(json.dumps(out, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
