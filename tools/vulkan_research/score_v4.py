#!/usr/bin/env python3
"""Gates Vulkan V4 lit colour against R4 captures of one viewpoint, by pixel class.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

Every input is a run folder written by Run-V4.ps1: R4 runs hold hashes.json, game.log and dump/;
Vulkan runs hold hashes.json, game.log, l/f<frame>/{main.vp,main.lights} and m/f<frame>/.
Limits: v4_r4_limits.json (N7_V4_LIMITS.md) and, for the G-buffer, v3_r4_limits.json.

The R4 repeat (r4-a against r4-b, live wind; bad ratio and bias) is gated first. If it fails, or with --r4-only, no
Vulkan colour is read. The Vulkan run is still needed for the tree object IDs and light rows.

Classes, exclusive, in order: sky (both sides without geometry, reported only), trees (Vulkan tree
object IDs), unlit (R4 colour does not change with the sun at zero), opaque (everything else,
geometry on one side only included). --local-lit adds the overlapping "local_lit" class.
Nothing is masked out: pixels of sections that are not drawn yet count.

Bad ratios and bias are gated per frame where the class has at least min_frame_gate_pixels in it,
and always over all frames together, small frames included; so are the V3 G-buffer limits. Class sizes and the removed-caster
counts are over all frames. A full score without both --offview and --cutout is incomplete.
Exit: 0 passed, 1 gate failed, 2 bad or refused input, 3 incomplete.
"""
import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np

import score_v3_r4 as v3
import v4_local_lit as lit
import v4_tonemap as tone
from score_v3_r4 import Bad, need

LIMITS = Path(__file__).with_name("v4_r4_limits.json")
GATED = ("opaque", "unlit", "trees")
# The test switches each Vulkan run is launched with; R4 runs have none.
SWITCHES = {"vk": v3.VK_SWITCHES, "vk-b": v3.VK_SWITCHES,
            "vk-offview": {**v3.VK_SWITCHES, "OGSR_VK_DROP_CASTER": r"[0-2]:(offview|visual=\d+)"},
            "vk-cutout": {**v3.VK_SWITCHES, "OGSR_VK_DROP_CASTER": r"[0-2]:(cutout|(visual|tree)=\d+)"}}
CHANNELS = "rgb"
# Lead's rule for the R4-only tone-map check; a property of the port, not one of the V4 limits.
TONEMAP = {"max_255": 1.0, "min_share": 0.999, "plant_scale": 1.1}
WIND = re.compile(r"(?:R4DUMP|R5VK collect) wind play=(\d+) v=(\S+)")


def wind(run):
    log = run / "game.log"
    need(log.is_file(), f"{run}: no game.log")
    return dict(WIND.findall(log.read_text(encoding="utf-8", errors="replace")))


def same_inputs(runs, frames):
    """Exe, replay, save and wind equal everywhere; the ltx too except in the sunless run."""
    base = v3.hashes(runs["r4-a"])
    base_wind = wind(runs["r4-a"])
    for name, run in runs.items():
        got = v3.hashes(run)
        for key in ("exe", "imr", "sav") + (() if name == "sunless" else ("ltx",)):
            need(got[key] == base[key], f"{name}: {key} differs from r4-a")
        other = wind(run)
        for frame in frames:
            need(str(frame) in base_wind and other.get(str(frame)) == base_wind[str(frame)],
                 f"{name}: wind of frame {frame} is missing or differs from r4-a")


def r4_frame(run, frame):
    out = v3.r4_frame(run, frame, scene=True)
    out["rgb"] = out["scene_color"][..., :3].astype(np.float32)
    return out


def vk_colour(run, frame, shape, grade):
    """The module's linear scene plane, encoded as R4's combine_1 encodes, then R4's tone map with R4's exposure."""
    scene = v3.read(run / "m" / f"f{frame}" / "main.scene.raw", "<f2", shape + (4,))[..., :3].astype(np.float32)
    with np.errstate(invalid="ignore"):
        encoded = np.maximum(scene, 0) ** np.float32(1 / 2.2)
    return tone.tonemap(encoded, **grade)


def within(ref, other, rule):
    """Share of pixels whose largest channel difference is within the tone-map tolerance."""
    with np.errstate(invalid="ignore"):
        return float(((np.abs(other - ref) * 255).max(axis=-1) <= rule["max_255"]).mean())


def tonemap_gate(run, frame, post):
    """R4 alone: our tone map of its pre-tonemap plane against its own result, and two planted faults.
    Returns the pre-tonemap plane too: the classes are defined on it."""
    pre, scale = tone.inputs(run, frame, post.shape[:2])
    grade = {"scale": scale, **tone.settings(run, frame)}
    rule = TONEMAP
    got = {"scale": scale, "settings": {k: v for k, v in grade.items() if k != "scale"},
           "match": within(post, tone.tonemap(pre, **grade), rule),
           "planted_exposure": within(post, tone.tonemap(pre, **{**grade, "scale": scale * rule["plant_scale"]}), rule),
           "planted_skipped": within(post, pre, rule)}
    return grade, pre, got


def compare(ref, ref_geometry, other, other_geometry, limits):
    """Per pixel: signed difference other - ref, absolute error in 1/255 and badness."""
    with np.errstate(invalid="ignore"):
        signed = other - ref
    error = np.abs(signed).max(axis=-1) * 255
    error = np.where(np.isfinite(error), error, np.inf)
    one_sided = ref_geometry != other_geometry
    return {"signed": signed, "error": error, "bad": (error > limits["bad_pixel"]["rgb_255"]) | one_sided}


def stats(diff, mask):
    n = int(mask.sum())
    if not n:
        return {"pixels": 0, "bad": 0, "bad_ratio": 0.0}
    signed, error = diff["signed"][mask], diff["error"][mask]
    bad = int(diff["bad"][mask].sum())
    p50, p95, p99 = (float(x) for x in np.percentile(error, (50, 95, 99), method="nearest"))
    out = {"pixels": n, "bad": bad, "bad_ratio": bad / n,
           "error_255": {"p50": p50, "p95": p95, "p99": p99, "max": float(error.max())}, "channels": {}}
    for i, channel in enumerate(CHANNELS):
        values = signed[:, i].astype(np.float64) * 255
        out["channels"][channel] = {"bias_255": float(values.mean()), "mean_abs_255": float(np.abs(values).mean()),
                                    "over_ratio": float((np.abs(values) > 6).mean())}
    return out


def total(frames, comparison, name, key):
    return sum(f[comparison].get(name, {}).get(key, 0) for f in frames.values())


def pooled(frames, comparison, name):
    """Pixels, bad ratio and per-channel bias of one class over all frames together."""
    parts = [f[comparison][name] for f in frames.values() if f[comparison][name]["pixels"]]
    pixels = sum(p["pixels"] for p in parts)
    if not pixels:
        return {"pixels": 0, "bad_ratio": 0.0, "bias_255": {}}
    return {"pixels": pixels, "bad_ratio": sum(p["bad"] for p in parts) / pixels,
            "bias_255": {c: sum(p["channels"][c]["bias_255"] * p["pixels"] for p in parts) / pixels
                         for c in CHANNELS}}


def gate(failures, where, got, max_ratio, max_bias=None):
    if got["bad_ratio"] > max_ratio:
        failures.append(f"{where}: bad {got['bad_ratio']:.5f}")
    if max_bias is not None:
        values = got.get("bias_255") or {c: v["bias_255"] for c, v in got.get("channels", {}).items()}
        for channel, bias in values.items():
            if not abs(bias) <= max_bias:
                failures.append(f"{where}: {channel} bias {bias:.3f}")


def light_kinds(rows):
    return {"rows": int(len(rows)), "point": int((rows["kind"] == lit.POINT).sum()),
            "spot": int((rows["kind"] == lit.SPOT).sum()), "omni_face": int((rows["kind"] == lit.OMNI_FACE).sum()),
            "shadowed": int((rows["shadow"] != 0).sum())}


def files(folder):
    need(folder.is_dir(), f"{folder} is missing")
    return {p.name: p for p in folder.iterdir() if p.is_file()}


def differing_files(a, b, frame):
    """Capture files of the frame that are not byte-identical between two Vulkan runs."""
    left, right = files(a / "m" / f"f{frame}"), files(b / "m" / f"f{frame}")
    for name in ("main.vp", "main.lights"):
        left[name], right[name] = a / "l" / f"f{frame}" / name, b / "l" / f"f{frame}" / name
    return sorted(n for n in set(left) | set(right)
                  if n not in left or n not in right or left[n].read_bytes() != right[n].read_bytes())


def prepare(args, limits, frame):
    """The R4 planes, classes and the R4 repeat of one frame."""
    still = r4_frame(args.r4_a, frame)
    repeat = r4_frame(args.r4_b, frame)
    sunless = r4_frame(args.sunless, frame)
    shape = (still["height"], still["width"])
    for name, other in (("r4-b", repeat), ("sunless", sunless)):
        v3.check_matrix(still["matrix"], other["matrix"], f"{name} frame {frame}")
        need((other["width"], other["height"]) == (still["width"], still["height"]), f"{name}: resolution differs")
    v3.check_matrix(still["matrix"], v3.read(args.vk / "l" / f"f{frame}" / "main.vp", "<f4", (16,)),
                    f"Vulkan frame {frame}")
    vk = v3.vk_frame(args.vk, frame, still)
    # Classes and G-buffer classes come from the planes before the tone map; "rgb", the compared colour, stays
    # the post-tonemap plane. Sunless runs have their own exposure, which must not move pixels between classes.
    grade, pre, check = tonemap_gate(args.r4_a, frame, still["rgb"])
    post_classes = v3.classify(still, still, vk, vk["trees"], sunless)
    post = still["scene_color"]
    still = {**still, "scene_color": pre}
    sunless = {**sunless, "scene_color": tone.inputs(args.sunless, frame, shape)[0]}
    classes = v3.classify(still, still, vk, vk["trees"], sunless)
    geometry = still["position"][..., 2] != 0
    lights = lit.read_lights(args.vk / "l" / f"f{frame}" / "main.lights")
    entry = {"lights": light_kinds(lights["rows"])}
    entry["tonemap"] = check
    entry["class_pixels"] = {"post_tonemap": {n: int(m.sum()) for n, m in post_classes.items()}}
    if args.local_lit:
        got = lit.local_lit(still["position"], still["color"], still["scene_color"], lights)
        classes["local_lit"] = got["mask"]
        classes["local_lit_shadowed"] = got["shadowed"] & got["mask"]
        pixels = int(got["mask"].sum())
        entry["class_pixels"]["post_tonemap"]["local_lit"] = int(lit.local_lit(
            still["position"], still["color"], post, lights)["mask"].sum())
        entry["local_lit_check"] = {"pixels": pixels, "planted_pixels": got["planted_pixels"],
                                    "lights": int(len(lights["rows"]))}
    entry["class_pixels"]["pre_tonemap"] = {
        n: int(m.sum()) for n, m in classes.items() if n != "local_lit_shadowed"}
    repeat_geometry = repeat["position"][..., 2] != 0
    diff = compare(still["rgb"], geometry, repeat["rgb"], repeat_geometry, limits)
    entry["r4_repeat"] = {name: stats(diff, mask) for name, mask in classes.items()}
    return still, vk, sunless, classes, geometry, grade, entry


def score(args):
    limits = json.loads(LIMITS.read_text())
    gbuffer_limits = json.loads(v3.LIMITS.read_text())
    for data in (limits, gbuffer_limits):
        need(data.get("status") == "approved" and data.get("approver"), "limits are not approved")
    need(args.r4_only or args.vk_b, "--vk-b is required: the Vulkan repeat must be byte-identical")
    runs = {"r4-a": args.r4_a, "r4-b": args.r4_b, "sunless": args.sunless, "vk": args.vk}
    casters = {name: run for name, run in (("offview", args.offview), ("cutout", args.cutout)) if run}
    if not args.r4_only:
        runs.update({"vk-b": args.vk_b, **{f"vk-{name}": run for name, run in casters.items()}})
    same_inputs(runs, args.frames)
    for name, run in runs.items():
        v3.check_switches(run, name, SWITCHES.get(name, {}))
        v3.check_late_bones(run, name, args.frames)
    gated = GATED + (("local_lit",) if args.local_lit else ())
    failures, frames, prepared = [], {}, {}
    for frame in args.frames:
        prepared[frame] = prepare(args, limits, frame)
        entry = frames[str(frame)] = prepared[frame][-1]
        for name in gated:
            got = entry["r4_repeat"][name]
            if got["pixels"] >= limits["min_frame_gate_pixels"]:
                gate(failures, f"frame {frame} R4 repeat {name}", got, limits["r4_repeat_max_bad_ratio"],
                     limits["max_bias_255"])
        if args.local_lit:
            check = entry["local_lit_check"]
            if check["pixels"] and check["planted_pixels"] >= check["pixels"]:
                failures.append(f"frame {frame} local lit: removing a light row does not shrink the class")
    checks = [f["tonemap"] for f in frames.values()]
    for frame, check in frames.items():
        if check["tonemap"]["match"] < TONEMAP["min_share"]:
            failures.append(f"frame {frame} tone map: {check['tonemap']['match']:.5f} of pixels within 1/255")
    for plant in ("planted_exposure", "planted_skipped"):
        if all(c[plant] >= TONEMAP["min_share"] for c in checks):
            failures.append(f"tone map check is blind: {plant} passes on every frame")
    report = {"limits": limits, "r4_only": args.r4_only, "frames": frames, "failures": failures,
              "over_frames": {"r4_repeat": {name: pooled(frames, "r4_repeat", name) for name in gated}}}
    for name, got in report["over_frames"]["r4_repeat"].items():
        gate(failures, f"all frames R4 repeat {name}", got, limits["r4_repeat_max_bad_ratio"], limits["max_bias_255"])
    if args.r4_only or failures:
        for name in gated:
            pixels = total(frames, "r4_repeat", name, "pixels")
            if pixels < limits["min_class_pixels"][name]:
                failures.append(f"only {pixels} {name} pixels over all frames, need {limits['min_class_pixels'][name]}")
        report["vulkan_scored"] = False
        report["status"] = "gate_failed" if failures else "gate_passed"
        return report

    moved = {name: [0, 0] for name in casters}  # good to bad, bad to good
    for frame in args.frames:
        still, vk, sunless, classes, geometry, grade, entry = prepared[frame]
        shape = geometry.shape
        vk_geometry = vk["position"][..., 2] != 0
        diff = compare(still["rgb"], geometry, vk_colour(args.vk, frame, shape, grade), vk_geometry, limits)
        entry["vk"] = {name: stats(diff, mask) for name, mask in classes.items()}
        for name in gated:
            got = entry["vk"][name]
            if got["pixels"] >= limits["min_frame_gate_pixels"]:
                gate(failures, f"frame {frame} Vulkan {name}", got, limits["max_bad_ratio"][name],
                     limits["max_bias_255"])
        entry["gbuffer"] = v3.measure(still, still, vk, vk["trees"], sunless, gbuffer_limits)
        for name in v3.GATED:
            got = entry["gbuffer"][name]
            ratio = got["bad_ratio"]
            if got["pixels"] >= limits["min_frame_gate_pixels"] and ratio > gbuffer_limits["max_bad_ratio"][name]:
                failures.append(f"frame {frame} G-buffer {name}: {ratio:.5f}")
        entry["vk_repeat_differs"] = differing_files(args.vk, args.vk_b, frame)
        if entry["vk_repeat_differs"]:
            failures.append(f"frame {frame} Vulkan repeat differs: {', '.join(entry['vk_repeat_differs'])}")
        for name, run in casters.items():
            v3.check_matrix(still["matrix"], v3.read(run / "l" / f"f{frame}" / "main.vp", "<f4", (16,)),
                            f"vk-{name} frame {frame}")
            position = v3.read(run / "m" / f"f{frame}" / "main.position.raw", "<f2", shape + (4,))
            other = compare(still["rgb"], geometry, vk_colour(run, frame, shape, grade), position[..., 2] != 0, limits)
            moved[name][0] += int((~diff["bad"] & other["bad"]).sum())
            moved[name][1] += int((diff["bad"] & ~other["bad"]).sum())
    report["over_frames"]["vk"] = {name: pooled(frames, "vk", name) for name in gated}
    for name, got in report["over_frames"]["vk"].items():
        gate(failures, f"all frames Vulkan {name}", got, limits["max_bad_ratio"][name], limits["max_bias_255"])
    for name in v3.GATED:
        pixels, ratio = v3.total(frames, "gbuffer", name)
        if ratio > gbuffer_limits["max_bad_ratio"][name]:
            failures.append(f"all frames G-buffer {name}: {ratio:.5f}")
    for name in gated:
        pixels = total(frames, "vk", name, "pixels")
        if pixels < limits["min_class_pixels"][name]:
            failures.append(f"only {pixels} {name} pixels over all frames, need {limits['min_class_pixels'][name]}")
    rule = limits["removed_caster"]
    report["removed_caster"] = {}
    for name, (worse, better) in moved.items():
        report["removed_caster"][name] = {"good_to_bad": worse, "bad_to_good": better}
        if worse < rule["min_good_to_bad"] or worse < rule["min_good_to_bad_per_bad_to_good"] * better:
            failures.append(f"removed caster {name}: {worse} good to bad, {better} bad to good")
    report["not_run"] = [f"vk-{name}" for name in ("offview", "cutout") if name not in casters]
    report["vulkan_scored"] = True
    report["status"] = "gate_failed" if failures else "incomplete" if report["not_run"] else "gate_passed"
    return report


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for flag in ("--r4-a", "--r4-b", "--sunless", "--vk"):
        p.add_argument(flag, type=Path, required=True)
    for flag in ("--vk-b", "--offview", "--cutout"):
        p.add_argument(flag, type=Path)
    p.add_argument("--frames", type=lambda s: [int(x) for x in s.split(",")], required=True)
    p.add_argument("--local-lit", action="store_true", help="lamp and torch viewpoints")
    p.add_argument("--r4-only", action="store_true")
    p.add_argument("--out", type=Path)
    args = p.parse_args(argv)
    try:
        report = score(args)
    except (Bad, OSError, ValueError, KeyError, IndexError, TypeError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=1)
    if args.out:
        args.out.write_text(text)
    print(text)
    return 1 if report["failures"] else 3 if report["status"] == "incomplete" else 0


if __name__ == "__main__":
    sys.exit(main())
