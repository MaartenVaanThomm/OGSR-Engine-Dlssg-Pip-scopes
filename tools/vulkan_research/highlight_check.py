"""N7 V6 highlight range check: values above 1.0 in the encoded scene reach the display on both sides.
Offline, on FP16 captures of the `lamp` view (moved from `sun`, lead's ruling of 28 December 2026). H = pixels whose largest channel in R4 `encoded` > 1.0.
Pass (lead's rule): H >= 20000 px pooled, else invalid, where H = pixels whose largest channel in R4
`encoded` > 1.02. At most 2% of H is <= 1.0 in the other side (lost) and at most 2% of the H count is
> 1.02 in the other side where R4 is <= 1.0 (extra); on H at most 2% bad pixels (V5 pixel rule) and bias
within 2/255 at encoded, toned, combined and output. The control clamps the other side's encoded scene
to 1.0 and must FAIL, else the check is invalid.
The runs are those of a `lamp` score report: it must be gate_passed under this limits file, its logs
unchanged. Two commands: `--side repeat` takes the blind (--r4-only) report and checks r4-a against r4-b;
`--side vulkan` takes the full report, checks the repeat and then Vulkan.
usage: highlight_check.py --side repeat|vulkan --report lamp.json [--limits v6_r4_limits.json]
                          [--out highlight.json]
Exit: 0 passed, 1 failed, 2 invalid.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker A. Moved into the repo and
tied to the signed frames by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker C.
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import numpy as np

import score_v5 as s5
import v6_seal

STAGES = ("encoded", "toned", "combined", "output")
MIN_H, MAX_SHARE, MAX_BIAS_255 = 20000, 0.02, 2
HIGH = 1.02  # a margin: one FP16 step over 1.0 is no range crossing


def evaluate(frames, limits, min_h=MIN_H, clamp=False):
    """frames: (ref planes, ref geometry, other planes, other geometry) per frame."""
    h = lost = extra = 0
    bad = dict.fromkeys(STAGES, 0)
    signed = {s: np.zeros(3) for s in STAGES}
    for ref, ref_geometry, other, other_geometry in frames:
        if clamp:
            other = dict(other, encoded=np.minimum(other["encoded"], 1.0))
        r4 = ref["encoded"][..., :3].max(axis=-1)
        theirs = other["encoded"][..., :3].max(axis=-1)
        high = r4 > HIGH
        h += int(high.sum())
        lost += int((high & (theirs <= 1.0)).sum())
        extra += int(((theirs > HIGH) & (r4 <= 1.0)).sum())
        for stage in STAGES:
            diffs = s5.compare(ref[stage], ref_geometry, other[stage], other_geometry, limits)
            bad[stage] += int(diffs["bad"][high].sum())
            signed[stage] += diffs["signed"][high].sum(axis=0, dtype=np.float64)
    report = {"H": h, "lost": lost, "extra": extra, "stages": {}}
    if h < min_h:
        report["status"] = "invalid"
        report["why"] = f"H is {h} px, need {min_h}"
        return report
    failures = []
    if not lost / h <= MAX_SHARE:
        failures.append(f"{lost / h:.4f} of H is <= 1.0 in the other side")
    if not extra / h <= MAX_SHARE:
        failures.append(f"{extra} px above 1.0 in the other side only, {extra / h:.4f} of H")
    for stage in STAGES:
        share, bias = bad[stage] / h, signed[stage] / h * 255
        report["stages"][stage] = {"bad_share": share, "bias_255": bias.tolist()}
        if not share <= MAX_SHARE:
            failures.append(f"{stage}: {share:.4f} bad on H")
        if not np.all(np.abs(bias) <= MAX_BIAS_255):
            failures.append(f"{stage}: bias {np.round(bias, 3).tolist()} /255 on H")
    report["failures"] = failures
    report["status"] = "failed" if failures else "passed"
    return report


def check(frames, limits, min_h=MIN_H):
    report = evaluate(frames, limits, min_h)
    if report["status"] == "invalid":
        return report
    control = evaluate(frames, limits, min_h, clamp=True)
    report["control_clamped"] = control
    if control["status"] != "failed":
        report["status"] = "invalid"
        report["why"] = "the clamped control did not fail"
    return report


def load(r4, other, frame, vulkan):
    records = s5.manifest(r4)
    ref = s5.r4_planes(r4, records, frame, STAGES)
    ref_geometry = s5.plane(r4, records, frame, "gbuffer", "position")[..., 2] != 0
    shape = ref_geometry.shape
    if vulkan:
        planes = s5.vk_planes(other, frame, STAGES, shape)
        geometry = s5.v3.read(other / "m" / f"f{frame}" / "main.position.raw", "<f2", shape + (4,))[..., 2] != 0
    else:
        theirs = s5.manifest(other)
        planes = s5.r4_planes(other, theirs, frame, STAGES)
        geometry = s5.plane(other, theirs, frame, "gbuffer", "position")[..., 2] != 0
    return ref, ref_geometry, planes, geometry


def lamp_runs(report, limits, limits_sha256):
    """The folders of r4-a, r4-b and, if it scored Vulkan, vk, from a validated lamp report. Each run's
    seal is verified before anything of it is read."""
    s5.need(report["viewpoint"] == "lamp" and not report["val"], "the report is not of the lamp view")
    s5.need(report["status"] == "gate_passed", f"the lamp report is {report['status']}")
    s5.need(report["limits_file"]["sha256"] == limits_sha256, "the lamp report is of another limits file")
    out = {}
    for name in ("r4-a", "r4-b") + (("vk",) if report["vulkan_scored"] else ()):
        run = Path(report["runs"][name]["path"])
        s5.need(v6_seal.verify(run, limits) == report["runs"][name]["seal_sha256"],
                f"{name}: seal.json is not the one of the lamp report")
        s5.need(hashlib.sha256((run / "game.log").read_bytes()).hexdigest() == report["runs"][name]["log_sha256"],
                f"{name}: game.log changed since the lamp report")
        out[name] = run
    s5.need(len({r.resolve() for r in out.values()}) == len(out), "one run folder is given twice")
    return out


def main(argv=None):
    s5.drop_output(argv)
    p = argparse.ArgumentParser(allow_abbrev=False)
    p.add_argument("--report", type=Path, required=True)
    p.add_argument("--side", required=True, choices=("repeat", "vulkan"))
    p.add_argument("--limits", type=Path, default=Path(__file__).with_name("v6_r4_limits.json"))
    p.add_argument("--out", type=Path)
    args = p.parse_args(argv)
    try:
        raw = args.limits.read_bytes()
        limits = json.loads(raw)
        sha = hashlib.sha256(raw).hexdigest()
        signed = limits["viewpoints"]["lamp"]["frames"]
        s5.need(limits.get("status") == "approved" and limits.get("approver") and signed,
                "the limits are not approved or sign no lamp frames")
        data = args.report.read_bytes()
        report = json.loads(data)
        runs = lamp_runs(report, limits, sha)
        vulkan = args.side == "vulkan"
        s5.need(report["vulkan_scored"] == vulkan,
                f"--side {args.side} wants the {'full' if vulkan else 'blind (--r4-only)'} lamp report")
        out = {"limits_sha256": sha, "side": args.side, "frames": signed,
               "report_sha256": hashlib.sha256(data).hexdigest(),
               "runs": {n: str(r) for n, r in runs.items()},
               "logs": {n: report["runs"][n]["log_sha256"] for n in runs}}
        for side, name in (("r4_repeat", "r4-b"),) + ((("vk", "vk"),) if vulkan else ()):
            if out.get("status", "passed") != "passed":
                continue  # Vulkan is not read after a failed repeat
            out[side] = check([load(runs["r4-a"], runs[name], f, side == "vk") for f in signed], limits)
            out["status"] = out[side]["status"]
    except (s5.Bad, OSError, ValueError, KeyError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    text = json.dumps(out, indent=1)
    if args.out:
        args.out.write_text(text)
    print(text)
    return {"passed": 0, "failed": 1, "invalid": 2}[out["status"]]


if __name__ == "__main__":
    sys.exit(main())
