"""N7 V6 highlight range check: values above 1.0 in the encoded scene reach the display on both sides.
Offline, on FP16 captures of the `sun` view. H = pixels whose largest channel in R4 `encoded` > 1.0.
Pass (lead's rule): H >= 20000 px pooled, else invalid; at most 2% of H is <= 1.0 in the other side and
at most 2% of the H count is > 1.0 in the other side only; on H at most 2% bad pixels (V5 pixel rule)
and bias within 2/255 at encoded, toned, combined and output. The control clamps the other side's
encoded scene to 1.0 and must FAIL, else the check is invalid.
The frames are the signed `sun` frames of the limits file, which must be approved; all of them count.
usage: highlight_check.py --r4 <run> (--vk <run> | --r4-b <run>) [--limits v6_r4_limits.json] [--out report.json]
Exit: 0 passed, 1 failed, 2 invalid.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker A. Moved into the repo and
tied to the signed frames by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker C.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np

import score_v5 as s5

STAGES = ("encoded", "toned", "combined", "output")
MIN_H, MAX_SHARE, MAX_BIAS_255 = 20000, 0.02, 2


def evaluate(frames, limits, min_h=MIN_H, clamp=False):
    """frames: (ref planes, ref geometry, other planes, other geometry) per frame."""
    h = lost = extra = 0
    bad = dict.fromkeys(STAGES, 0)
    signed = {s: np.zeros(3) for s in STAGES}
    for ref, ref_geometry, other, other_geometry in frames:
        if clamp:
            other = dict(other, encoded=np.minimum(other["encoded"], 1.0))
        high = ref["encoded"][..., :3].max(axis=-1) > 1.0
        theirs = other["encoded"][..., :3].max(axis=-1) > 1.0
        h += int(high.sum())
        lost += int((high & ~theirs).sum())
        extra += int((theirs & ~high).sum())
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


def main(argv=None):
    p = argparse.ArgumentParser()
    p.add_argument("--r4", type=Path, required=True)
    side = p.add_mutually_exclusive_group(required=True)
    side.add_argument("--vk", type=Path)
    side.add_argument("--r4-b", type=Path)
    p.add_argument("--limits", type=Path, default=Path(__file__).with_name("v6_r4_limits.json"))
    p.add_argument("--out", type=Path)
    args = p.parse_args(argv)
    limits = json.loads(args.limits.read_text())
    signed = limits["viewpoints"]["sun"]["frames"]
    if limits.get("status") != "approved" or not limits.get("approver") or not signed:
        print("refused: the limits are not approved or sign no sun frames", file=sys.stderr)
        return 2
    frames = [load(args.r4, args.vk or args.r4_b, f, bool(args.vk)) for f in signed]
    report = check(frames, limits)
    report["frames"] = signed
    text = json.dumps(report, indent=1)
    if args.out:
        args.out.write_text(text)
    print(text)
    return {"passed": 0, "failed": 1, "invalid": 2}[report["status"]]


if __name__ == "__main__":
    sys.exit(main())
