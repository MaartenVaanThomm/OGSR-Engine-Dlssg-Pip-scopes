#!/usr/bin/env python3
"""V6 freeze: refuses a release DLL that still has the fault switches (or a test DLL without them), and
prints the hashes and the scorer digest the limits pin. `blind` checks the six blind reports and the sun
R4 highlight repeat (on lamp), with lamp's self_lit negative control,
and writes the record the full score and the preview need. `check` validates that record (the preview's
gate). `summary` is V6's result.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C
Seal hardening: GPT-6.3 Astra (Codex)

    v6_freeze.py pins --exe xrEngine.exe --release renderer_r5_vk.dll --test renderer_r5_vk_planted.dll
                      --launcher Run-V6.ps1 --launcher Run-V6Val.ps1
    v6_freeze.py blind day.json night.json sun.json shots.json lamp.json val.json --highlight repeat.json
                       --out blind.json
    v6_freeze.py check --blind blind.json
    v6_freeze.py summary day.json night.json sun.json shots.json lamp.json val.json --highlight full.json
                         --blind blind.json
(each of the last three takes --limits, by default v6_r4_limits.json)
Exit: 0 done, 2 refused.
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import score_v5 as s
import v6_seal

SWITCH = b"OGSR_VK_V5_FAULT"
SHARED = b"OGSR_VK_V5_FAULT_FROM"  # M02: the shared control and fault switch must be merged
FAULTS = ("blend_linear", "encode_twice", "no_grass", "weapon_full_depth", "exposure_110", "no_shafts",
          "no_bloom", "no_sprite", "no_water", "no_particles", "menu_resets_exposure")  # planted.h
VIEWS = s.VIEWS
LIMITS = Path(__file__).with_name("v6_r4_limits.json")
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


def six(reports):
    """One report of each view and one of Val, all under one limits file and scorer."""
    main = [r for r in reports if not r["val"]]
    val = [r for r in reports if r["val"]]
    if sorted(r["viewpoint"] for r in main) != sorted(VIEWS) or [r["viewpoint"] for r in val] != ["day"]:
        raise ValueError(f"want one report of each of {VIEWS} and one --val report, got "
                         f"{[(r['viewpoint'], r['val']) for r in reports]}")
    same = {(r["limits_file"]["sha256"], r["scorer_sha256"]) for r in reports}
    if len(same) != 1:
        raise ValueError(f"the reports were scored under {len(same)} limits files or scorers")
    return main, *same.pop()


def key_of(report):
    return f"{report['viewpoint']}{' val' if report['val'] else ''}"


def check_highlight(highlight, reports, limits_sha256, side):
    """The lamp highlight result of that side, made from exactly this lamp report file and its runs."""
    lamp = next(r for r in reports if r["viewpoint"] == "lamp" and not r["val"])
    names = ("r4-a", "r4-b") + (("vk",) if side == "vulkan" else ())
    parts = ("r4_repeat",) + (("vk",) if side == "vulkan" else ())
    if (highlight["side"] != side or highlight["status"] != "passed" or highlight["limits_sha256"] != limits_sha256
            or ("vk" in highlight) != (side == "vulkan")
            or highlight["report_sha256"] != lamp["file_sha256"]
            or highlight["frames"] != sorted(int(f) for f in lamp["frames"])
            or highlight["runs"] != {n: lamp["runs"][n]["path"] for n in names}
            or highlight["logs"] != {n: lamp["runs"][n]["log_sha256"] for n in names}
            or any(highlight[p]["status"] != "passed" or highlight[p]["control_clamped"]["status"] != "failed"
                   for p in parts)):
        raise ValueError(f"the lamp highlight check is not a passed --side {side} of these reports")


def blind(reports, highlight, limits_path=LIMITS):
    """B1: what the full score and the preview require."""
    _, limits_sha256, scorer_sha256 = six(reports)
    for report in reports:
        if report["status"] != "gate_passed" or report["vulkan_scored"] or report["failures"]:
            raise ValueError(f"{report['viewpoint']}{' --val' if report['val'] else ''}: not a passed blind check "
                             f"({report['status']}, vulkan_scored {report['vulkan_scored']})")
    lamp = next(r for r in reports if r["viewpoint"] == "lamp" and not r["val"])
    got = lamp.get("self_lit_control") or {}
    want = {"noemissive": "failed", "r4_b": "passed"}
    if not got or set(got) != set(lamp["frames"]) or any(v != want for v in got.values()):
        raise ValueError(f"lamp: the self_lit negative control is missing or wrong on a scored frame: {got}")
    record = {"limits_sha256": limits_sha256, "scorer_sha256": scorer_sha256,
              "frames": {key_of(r): sorted(int(f) for f in r["frames"]) for r in reports},
              "runs": {key_of(r): r["runs"] for r in reports}}
    s.check_record(record, limits_path, json.loads(limits_path.read_text()))
    check_highlight(highlight, reports, limits_sha256, "repeat")
    return record


def check(blind_file, limits_path=LIMITS):
    data = blind_file.read_bytes()
    record = json.loads(data)
    s.check_record(record, limits_path, json.loads(limits_path.read_text()))
    return record, hashlib.sha256(data).hexdigest()


def summary(reports, highlight, blind_file, limits_path=LIMITS):
    """The result: five full gate_passed reports, the Val verdict and the full lamp highlight check."""
    main, limits_sha256, scorer_sha256 = six(reports)
    record, record_sha256 = check(blind_file, limits_path)
    if (limits_sha256, scorer_sha256) != (record["limits_sha256"], record["scorer_sha256"]):
        raise ValueError("the reports were not scored under the current limits file and scorer")
    limits = json.loads(limits_path.read_text())
    seen = {Path(run["path"]).resolve() for runs in record["runs"].values() for run in runs.values()}
    for report in reports:
        key = key_of(report)
        if report.get("blind_sha256") != record_sha256:
            raise ValueError(f"{key}: not scored with this blind record")
        blind_runs = record["runs"][key]
        runs = report["runs"]
        view = {} if report["val"] else limits["viewpoints"][report["viewpoint"]]
        extra = {"vk-b"} | {f"fault-{n}" for n in view.get("faults", {})}
        if view.get("control"):
            extra.add("control")
        if set(runs) != blind_runs.keys() | extra:
            raise ValueError(f"{key}: expected roles {sorted(blind_runs.keys() | extra)}")
        for name, run in blind_runs.items():
            if any(runs[name].get(k) != run[k] for k in ("path", "log_sha256", "seal_sha256")):
                raise ValueError(f"{key}: {name} is not the run of the blind record")
        if view.get("shared_fault"):
            fault, = view["faults"]
            if runs["control"] != runs[f"fault-{fault}"]:
                raise ValueError(f"{key}: control and shared fault differ")
            extra.remove("control")
        for name in extra:
            run = runs[name]
            folder = Path(run["path"]).resolve()
            if folder in seen:
                raise ValueError(f"{key}: duplicate folder for {name}")
            seen.add(folder)
            if (v6_seal.verify(folder, limits, role="vk", frames=record["frames"][key], name=name)
                    != run["seal_sha256"]
                    or v6_seal.sha(folder / "game.log") != run["log_sha256"]):
                raise ValueError(f"{key}: {name} differs from the full report")
        want = VAL_PASSED if report["val"] else "gate_passed"
        name = f"{report['viewpoint']}{' --val' if report['val'] else ''}"
        if report["status"] != want or not report["vulkan_scored"] or report["failures"]:
            raise ValueError(f"{name}: not a full pass ({report['status']}, vulkan_scored {report['vulkan_scored']})")
        if not report["val"] and report["not_run"]:
            raise ValueError(f"{name}: not run {report['not_run']}")
    check_highlight(highlight, reports, limits_sha256, "vulkan")
    changed = as_shipped(main, limits)
    return {**changed, "result": "passed", "limits_sha256": limits_sha256, "scorer_sha256": scorer_sha256,
            "blind_sha256": record_sha256,
            "still_to_sign": "the lead's look at every scored frame: R4, Vulkan and difference",
            "zero_in_all_views": [k for k in s.KINDS if all(k in r["not_covered"] for r in main)]}


def as_shipped(main, limits):
    """A view with corrected weapon frames states its score against R4 as shipped beside the result. It gates
    nothing; a missing one is an error. (Claude Sonnet 5.6)"""
    out = {}
    for report in main:
        view = limits["viewpoints"][report["viewpoint"]]
        frames = view.get("corrected_weapon_frames")
        if not frames:
            continue
        stages = view.get("stages", limits["stages"])
        got = report.get("r4_as_shipped") or {}
        rows = [got.get("frames", {}).get(str(f), {}).get(stage, {}) for f in frames for stage in stages]
        verdicts = [r.get("verdict") for r in rows] + [got.get("verdict")]
        if (any(v not in s.SHIPPED_VERDICTS for v in verdicts)
                or any(not isinstance(r.get("weapon_bad_ratio"), float) for r in rows)):
            raise ValueError(f"{report['viewpoint']}: the score against R4 as shipped is missing or incomplete")
        out[report["viewpoint"]] = got
    if not out:
        return {}
    return {"criterion": "weapon pixels of the corrected frames are judged against R4 with one corrected line",
            "r4_as_shipped": out}


def load(path):
    data = path.read_bytes()
    return {**json.loads(data), "file_sha256": hashlib.sha256(data).hexdigest()}


def main(argv=None):
    s.drop_output(argv)
    p = argparse.ArgumentParser(description=__doc__, allow_abbrev=False,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="what", required=True)
    one = sub.add_parser("pins")
    for flag in ("--exe", "--release", "--test"):
        one.add_argument(flag, type=Path, required=True)
    one.add_argument("--launcher", type=Path, action="append", default=[])
    three = sub.add_parser("check", allow_abbrev=False)
    three.add_argument("--blind", type=Path, required=True)
    three.add_argument("--limits", type=Path, default=LIMITS)
    for what in ("blind", "summary"):
        two = sub.add_parser(what, allow_abbrev=False)
        two.add_argument("--limits", type=Path, default=LIMITS)
        if what == "summary":
            two.add_argument("--blind", type=Path, required=True)
        two.add_argument("reports", nargs="+", type=Path)
        two.add_argument("--highlight", type=Path, required=True)
        if what == "blind":
            two.add_argument("--out", type=Path, required=True)
    args = p.parse_args(argv)
    try:
        if args.what == "pins":
            out = pins(args.exe, args.release, args.test, args.launcher)
        elif args.what == "check":
            out = {"blind_sha256": check(args.blind, args.limits)[1]}
        else:
            given = [load(r) for r in args.reports], json.loads(args.highlight.read_text())
            if args.what == "blind":
                out = blind(*given, args.limits)
                args.out.write_text(json.dumps(out, indent=1))
            else:
                out = summary(*given, args.blind, args.limits)
    except (s.Bad, OSError, ValueError, KeyError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    print(json.dumps(out, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
