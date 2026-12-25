#!/usr/bin/env python3
"""Gates Vulkan V5 against ordinary R4 captures of one viewpoint, stage by stage.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

Criteria: docs/renderer/vulkan/N7_V5_LIMITS.md. Limits: v5_r4_limits.json.
Run folders hold hashes.json, game.log and dump/ (R4) or l/ and m/ (Vulkan).

The R4 runs are checked first; if the repeat fails, or with --r4-only, no Vulkan colour is read.
Exit: 0 passed, 1 gate failed, 2 bad or refused input, 3 incomplete (a fault run is missing).
"""
import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np

import score_v3_r4 as v3
import score_v4 as v4
import v4_local_lit as lit
from score_v3_r4 import Bad, need

LIMITS = Path(__file__).with_name("v5_r4_limits.json")
# stage: (R4 stage, R4 role, module dump)
STAGES = {"encoded": ("pre_tonemap", "scene_color", "main.scene.encoded.raw"),
          "toned": ("pre_aa", "scene_color", "main.display.toned.raw"),
          "combined": ("post_combine2", "display_color", "main.display.combined.raw"),
          "output": ("post_pp", "base_color", "main.display.output.raw")}
FORMATS = {"r16g16b16a16_float": ("<f2", 4), "r8g8b8a8_unorm": ("u1", 4), "d24_unorm_s8_uint": ("<u4", 1),
           "r32_float": ("<f4", 1)}


def manifest(run):
    records = {}
    for line in (run / "dump" / "manifest.jsonl").read_text().splitlines():
        rec = json.loads(line)
        if rec.get("kind") != "dump" or rec.get("view") != "main":
            continue
        key = (rec["play_frame"], rec["stage"], rec["role"])
        need(key not in records, f"{run}: duplicate dump {key}")
        records[key] = rec
    return records


def plane(run, records, frame, stage, role):
    rec = records.get((frame, stage, role))
    need(rec is not None, f"{run}: frame {frame} lacks the {stage}/{role} dump")
    need(rec["format"] in FORMATS, f"{run}: {stage}/{role} has format {rec['format']}")
    dtype, channels = FORMATS[rec["format"]]
    shape = (rec["height"], rec["width"]) + ((channels,) if channels > 1 else ())
    return v3.read(run / "dump" / rec["file"], dtype, shape)


def colour(raw):
    return raw[..., :3].astype(np.float32) / (255 if raw.dtype == np.uint8 else 1)


def r4_planes(run, records, frame, stages):
    return {name: colour(plane(run, records, frame, *STAGES[name][:2])) for name in stages}


def r4_depth(run, records, frame):
    return (plane(run, records, frame, "gbuffer", "depth") & 0xFFFFFF).astype(np.float32) / 0xFFFFFF


def r4_exposure(run, records, frame):
    return float(plane(run, records, frame, "pre_tonemap", "exposure").reshape(-1)[0])


def vk_planes(run, frame, stages, shape):
    folder, out = run / "m" / f"f{frame}", {}
    for name in stages:
        file = folder / STAGES[name][2]
        if name == "output":  # BGRA8_UNORM
            out[name] = v3.read(file, "u1", shape + (4,))[..., 2::-1].astype(np.float32) / 255
        else:
            out[name] = colour(v3.read(file, "<f2", shape + (4,)))
    return out


def compare(ref, ref_geometry, other, other_geometry, limits):
    """As V4, with the difference relative to the reference above 1 (the encoded scene is HDR)."""
    with np.errstate(invalid="ignore"):
        signed = (other - ref) / np.maximum(np.abs(ref), 1)
    error = np.abs(signed).max(axis=-1) * 255
    error = np.where(np.isfinite(error), error, np.inf)
    one_sided = ref_geometry != other_geometry
    return {"signed": signed, "error": error, "bad": (error > limits["bad_pixel"]["rgb_255"]) | one_sided}


def bad_tiles(bad, rule):
    size = rule["size"]
    h, w = bad.shape[0] // size * size, bad.shape[1] // size * size
    share = bad[:h, :w].reshape(h // size, size, w // size, size).mean(axis=(1, 3))
    return int((share > rule["bad_share"]).sum())


def water_mask(args, depth):
    """Pixels where a logged water draw of level.geom passes R4's opaque depth."""
    sys.path.insert(0, str(Path(__file__).with_name("pond")))
    import water_geom as wg

    need(args.level and args.draw_logs, "the pond viewpoint needs --level and --draw-logs")
    level = wg.load_geom(args.level)
    draws = {}
    for path in args.draw_logs:
        draws.update(wg.water_draws(Path(path).read_text(errors="replace")))
    need(draws, "no water draws in --draw-logs")
    tris = np.concatenate([wg.mesh(level, *v) for v in draws.values()])

    def mask(matrix):
        return wg.raster(wg.project(tris, matrix.reshape(4, 4).astype(np.float64)), depth)[1]
    return mask


def classes_of(args, view, limits, frame, runs, records, shape):
    """Every class from R4 data, the tree IDs and the light rows; no Vulkan colour or depth."""
    a, rec = runs["r4-a"], records["r4-a"]
    depth = r4_depth(a, rec, frame)
    position = plane(a, rec, frame, "gbuffer", "position")
    weapon = depth <= limits["weapon"]["max_depth"]
    geometry = position[..., 2] != 0
    encoded = plane(a, rec, frame, "pre_tonemap", "scene_color")
    sunless = plane(runs["sunless"], records["sunless"], frame, "pre_tonemap", "scene_color")
    sky = ~geometry
    with np.errstate(invalid="ignore"):
        unlit = geometry & (np.abs(colour(encoded) - colour(sunless)).max(axis=-1) <= 1.0 / 256)
    ids = v3.read(args.vk / "m" / f"f{frame}" / "main.id.raw", "<u4", shape)
    trees = geometry & np.isin(ids, np.array(sorted(v3.tree_ids(args.vk / "m" / f"f{frame}")), dtype=np.uint32))
    grass = geometry & (depth != r4_depth(runs["nograss"], records["nograss"], frame))
    out = {"frame": np.ones(shape, bool), "sky": sky, "weapon": weapon, "grass": grass & ~weapon,
           "trees": trees & ~weapon & ~grass, "unlit": unlit & ~weapon & ~grass & ~trees}
    out["opaque"] = geometry & ~(out["weapon"] | out["grass"] | out["trees"] | out["unlit"])
    wanted = view["min_class_pixels"]
    if "local_lit" in wanted:
        lights = lit.read_lights(args.vk / "l" / f"f{frame}" / "main.lights")
        out["local_lit"] = lit.local_lit(position, plane(a, rec, frame, "gbuffer", "color"), encoded, lights)["mask"]
    if "water" in wanted:
        matrix = np.array(rec[(frame, "gbuffer", "depth")]["view_projection"], np.float32)
        out["water"] = water_mask(args, depth)(matrix)
    if "box" in view:
        x0, y0, x1, y1 = view["box"]
        out["fire_box"] = np.zeros(shape, bool)
        out["fire_box"][y0:y1, x0:x1] = True
    if "box" in view:  # frame 490: only the fire patch is judged
        out = {name: out[name] for name in ("local_lit", "fire_box")}
    return out, geometry, weapon


def vk_exposure(run, frame):
    return float(v3.read(run / "m" / f"f{frame}" / "main.exposure.raw", "<f4", (1,))[0])


def check_capture_log(run, name, frames):
    """Every scored frame was submitted with no section dropped."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    for frame in frames:
        found = re.findall(rf"R5VK collect capture play={frame} [^\r\n]*dropped_sections=(0x[0-9a-f]+)", text)
        need(found and all(int(v, 16) == 0 for v in found),
             f"{name}: frame {frame} was not captured with every section (dropped_sections {found})")


def gate_stage(failures, where, diffs, classes, limits, ratios, max_bias, tiles):
    out = {name: v4.stats(diffs, mask) for name, mask in classes.items()}
    for name, got in out.items():
        if got["pixels"] >= limits["min_frame_gate_pixels"] or (name == "local_lit" and got["pixels"]):
            v4.gate(failures, f"{where} {name}", got, ratios[name], max_bias)
    if tiles and "frame" in classes:
        out["bad_tiles"] = bad_tiles(diffs["bad"], limits["tiles"])
        if out["bad_tiles"] > limits["tiles"]["max_tiles"]:
            failures.append(f"{where}: {out['bad_tiles']} tiles more than half bad")
    return out


def score(args):
    limits = json.loads(LIMITS.read_text())
    need(limits.get("status") == "approved" and limits.get("approver"), "limits are not approved")
    view = limits["viewpoints"][args.viewpoint]
    stages = view.get("stages", limits["stages"])
    frames = view["frames"]
    need(view.get("before_exposure_settles") or min(frames) >= limits["first_frame"],
         f"frames before {limits['first_frame']}: the exposure has not settled")

    runs = {"r4-a": args.r4_a, "r4-b": args.r4_b, "sunless": args.sunless, "nograss": args.nograss, "vk": args.vk}
    faults = dict(args.fault or [])
    need(set(faults) <= set(view["faults"]), f"unknown fault for {args.viewpoint}: {set(faults) - set(view['faults'])}")
    if not args.r4_only:
        need(args.vk_b, "--vk-b is required: the Vulkan repeat must be byte-identical")
        runs.update({"vk-b": args.vk_b, **{f"fault-{n}": p for n, p in faults.items()}})

    base = v3.hashes(args.r4_a)
    wind = v4.wind(args.r4_a)
    for name, run in runs.items():
        got = v3.hashes(run)
        for key in ("exe", "imr", "sav") + (() if name == "sunless" else ("ltx",)):
            need(got[key] == base[key], f"{name}: {key} differs from r4-a")
        other = v4.wind(run)
        for frame in frames:
            need(str(frame) in wind and other.get(str(frame)) == wind[str(frame)],
                 f"{name}: wind of frame {frame} is missing or differs from r4-a")
        if name.startswith("vk") or name.startswith("fault-"):
            expected = {"OGSR_VK_WORLD_CAPTURE": ".+"}
            if name == "fault-no_grass":
                expected["OGSR_VK_NO_GRASS"] = "1"
            elif name.startswith("fault-"):
                expected["OGSR_VK_V5_FAULT"] = re.escape(name[len("fault-"):])
            v3.check_switches(run, name, expected)
            v3.check_late_bones(run, name, frames)
            check_capture_log(run, name, frames)
        else:
            v3.check_switches(run, name, {})

    records = {name: manifest(run) for name, run in runs.items() if name in ("r4-a", "r4-b", "sunless", "nograss")}
    failures, report_frames, prepared, totals = [], {}, {}, {}
    for frame in frames:
        shape = r4_depth(args.r4_a, records["r4-a"], frame).shape
        matrix = np.array(records["r4-a"][(frame, "gbuffer", "depth")]["view_projection"], np.float32)
        for name in ("r4-b", "sunless", "nograss"):
            v3.check_matrix(matrix, np.array(records[name][(frame, "gbuffer", "depth")]["view_projection"],
                                             np.float32), f"{name} frame {frame}")
        v3.check_matrix(matrix, v3.read(args.vk / "l" / f"f{frame}" / "main.vp", "<f4", (16,)), f"Vulkan {frame}")
        classes, geometry, weapon = classes_of(args, view, limits, frame, runs, records, shape)
        for name, mask in classes.items():
            totals[name] = totals.get(name, 0) + int(mask.sum())
        ref = r4_planes(args.r4_a, records["r4-a"], frame, stages)
        repeat = r4_planes(args.r4_b, records["r4-b"], frame, stages)
        repeat_geometry = plane(args.r4_b, records["r4-b"], frame, "gbuffer", "position")[..., 2] != 0
        entry = report_frames[str(frame)] = {"r4_repeat": {}}
        for stage in stages:
            diffs = compare(ref[stage], geometry, repeat[stage], repeat_geometry, limits)
            entry["r4_repeat"][stage] = gate_stage(
                failures, f"frame {frame} R4 repeat {stage}", diffs, classes, limits,
                {n: limits["r4_repeat_max_bad_ratio"] for n in classes}, limits["max_bias_255"], False)
        exposure = r4_exposure(args.r4_a, records["r4-a"], frame)
        again = r4_exposure(args.r4_b, records["r4-b"], frame)
        entry["exposure"] = {"r4": exposure, "r4_b": again}
        if not abs(again / exposure - 1) <= limits["exposure"]["r4_repeat_max_relative"]:
            failures.append(f"frame {frame} R4 repeat exposure {again} against {exposure}")
        prepared[frame] = (ref, classes, geometry, weapon, exposure, shape)
    for name, need_pixels in view["min_class_pixels"].items():
        if totals.get(name, 0) < need_pixels:
            failures.append(f"only {totals.get(name, 0)} {name} pixels over all frames, need {need_pixels}")

    report = {"viewpoint": args.viewpoint, "limits": limits, "frames": report_frames, "class_pixels": totals,
              "failures": failures}
    if args.r4_only or failures:
        report["vulkan_scored"] = False
        report["status"] = "gate_failed" if failures else "gate_passed"
        return report

    moved = {name: [0, 0] for name in faults}
    for frame in frames:
        ref, classes, geometry, weapon, exposure, shape = prepared[frame]
        entry = report_frames[str(frame)]
        got = vk_planes(args.vk, frame, stages, shape)
        vk_geometry = v3.read(args.vk / "m" / f"f{frame}" / "main.position.raw", "<f2", shape + (4,))[..., 2] != 0
        depth = v3.read(args.vk / "m" / f"f{frame}" / "main.depth.raw", "<f4", shape)
        drawn = depth <= limits["weapon"]["max_depth"]
        mismatch = int((drawn ^ weapon).sum()) / max(int(weapon.sum()), 1)
        entry["weapon_coverage_mismatch"] = mismatch
        if "box" not in view and mismatch > limits["weapon"]["max_coverage_mismatch"]:
            failures.append(f"frame {frame} weapon coverage: {mismatch:.5f} of R4's weapon pixels differ")
        diffs = {}
        entry["vk"] = {}
        for stage in stages:
            diffs[stage] = compare(ref[stage], geometry, got[stage], vk_geometry, limits)
            entry["vk"][stage] = gate_stage(failures, f"frame {frame} Vulkan {stage}", diffs[stage], classes, limits,
                                            limits["max_bad_ratio"], limits["max_bias_255"], True)
        if "toned" in stages:
            mine = entry["exposure"]["vk"] = vk_exposure(args.vk, frame)
            if not abs(mine / exposure - 1) <= limits["exposure"]["max_relative"]:
                failures.append(f"frame {frame} exposure {mine} against R4 {exposure}")
        differs = v4.differing_files(args.vk, args.vk_b, frame)
        entry["vk_repeat_differs"] = differs
        if differs:
            failures.append(f"frame {frame} Vulkan repeat differs: {', '.join(differs)}")
        for name, run in faults.items():
            stage = view["faults"][name]["stage"]
            v3.check_matrix(np.array(records["r4-a"][(frame, "gbuffer", "depth")]["view_projection"], np.float32),
                            v3.read(run / "l" / f"f{frame}" / "main.vp", "<f4", (16,)), f"{name} frame {frame}")
            faulted = vk_planes(run, frame, stages[:stages.index(stage) + 1], shape)
            position = v3.read(run / "m" / f"f{frame}" / "main.position.raw", "<f2", shape + (4,))
            other = compare(ref[stage], geometry, faulted[stage], position[..., 2] != 0, limits)
            moved[name][0] += int((~diffs[stage]["bad"] & other["bad"]).sum())
            moved[name][1] += int((diffs[stage]["bad"] & ~other["bad"]).sum())
            # A fault of one stage must leave every earlier stage as it was.
            for earlier in stages[:stages.index(stage)]:
                if not np.array_equal(faulted[earlier], got[earlier]):
                    failures.append(f"fault {name} frame {frame}: it already changes {earlier}, before {stage}")
    rule = limits["fault"]
    report["faults"] = {}
    for name, (worse, better) in moved.items():
        report["faults"][name] = {"good_to_bad": worse, "bad_to_good": better}
        if worse < rule["min_good_to_bad"] or worse < rule["min_good_to_bad_per_bad_to_good"] * better:
            failures.append(f"fault {name} not detected: {worse} good to bad, {better} bad to good")
    report["not_run"] = sorted(set(view["faults"]) - set(faults))
    report["vulkan_scored"] = True
    report["status"] = "gate_failed" if failures else "incomplete" if report["not_run"] else "gate_passed"
    return report


def fault_argument(text):
    name, _, folder = text.partition("=")
    if not folder:
        raise argparse.ArgumentTypeError("want name=run_folder")
    return name, Path(folder)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--viewpoint", required=True, choices=("stock", "torch", "pond", "fire"))
    for flag in ("--r4-a", "--r4-b", "--sunless", "--nograss", "--vk"):
        p.add_argument(flag, type=Path, required=True)
    p.add_argument("--vk-b", type=Path)
    p.add_argument("--fault", type=fault_argument, action="append", help="name=run folder")
    p.add_argument("--level", help="level.geom, pond only")
    p.add_argument("--draw-logs", nargs="+", help="game logs with LEVELFORWARDDRAW rows, pond only")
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
