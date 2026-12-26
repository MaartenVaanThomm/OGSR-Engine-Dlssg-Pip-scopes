#!/usr/bin/env python3
"""Gates Vulkan V3 G-buffer captures against R4 attachment dumps, split by pixel class.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

Criteria revision 2 (N7_V3_LIMITS.md): the reference is ordinary R4 with wind (--wind and its
repeat --wind-b). Revision 1 gated Vulkan against still R4, and its final score failed.

Every input is a run folder written by Run-V3R4.ps1 (R4: hashes.json and dump/) or by
Start-VulkanCollect.ps1 (Vulkan: hashes.json, l/f<frame>/main.vp and m/f<frame>/). Limits come
only from v3_r4_limits.json. A frame is refused when the view-projection matrices differ
(elementwise, 1e-6 relative), a plane has another size, or R4 used AA or jitter.

A pixel is bad when geometry is on one side only, or albedo RGB or alpha, view depth, the
octahedral normal, hemi or material differ beyond the limits. Classes, exclusive, in order:
  sky    no geometry on either side (not gated)
  trees  Vulkan object ID belongs to a tree batch
  unlit  R4 pre_aa scene_color does not change with the sun at zero (no direct sun)
  opaque everything else, water and geometry found on one side only included
--r4-only gates still-a against still-b and wind-a against wind-b before any Vulkan colour is
scored; it still reads the Vulkan object IDs for the tree class and checks the logged wind.
Exit: 0 passed, 1 gate failed, 2 bad or refused input.
"""
import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np

LIMITS = Path(__file__).with_name("v3_r4_limits.json")
CLASSES = ("sky", "trees", "unlit", "opaque")
GATED = ("trees", "unlit", "opaque")
CRITERIA = ("coverage", "albedo_rgb", "alpha", "depth", "normal", "hemi", "material")
MATRIX_TOLERANCE = 1e-6
# Grass must be there in the grass run and gone from the still run: depth differs at this frame.
GRASS_FRAME, GRASS_MIN_PIXELS = 250, 20000


class Bad(Exception):
    pass


def need(ok, message):
    if not ok:
        raise Bad(message)


def read(path, dtype, shape):
    data = path.read_bytes()
    size = np.dtype(dtype).itemsize * int(np.prod(shape))
    need(len(data) == size, f"{path}: {len(data)} bytes, expected {size} (resolution differs?)")
    return np.frombuffer(data, dtype=dtype).reshape(shape)


def hashes(run):
    entries = json.loads((run / "hashes.json").read_text(encoding="utf-8-sig"))
    out = {}
    for entry in entries:
        suffix = entry["Path"].lower().rsplit(".", 1)[-1]
        out[suffix] = entry["Hash"]
    need({"exe", "imr", "ltx", "sav"} <= set(out), f"{run}: hashes.json lacks exe, replay, ltx or save")
    return out


def same_inputs(runs, same_ltx):
    """Exe, replay and save equal everywhere; the ltx too between the compared sides."""
    all_hashes = {name: hashes(run) for name, run in runs.items()}
    for name, value in all_hashes.items():
        keys = ["exe", "imr", "sav"] + (["ltx"] if name in same_ltx else [])
        for key in keys:
            need(value[key] == all_hashes["still"][key], f"{name}: {key} differs from the still run")


# What a Vulkan run's launcher sets (Start-VulkanCollect.ps1); an R4 run sets nothing.
VK_SWITCHES = {"OGSR_VK_NO_GRASS": "1", "OGSR_VK_WORLD_CAPTURE": ".+"}


def check_switches(run, name, expected):
    """The run's game.log names exactly the switches `expected` maps to a value pattern."""
    log = run / "game.log"
    need(log.is_file(), f"{name}: no game.log")
    text = log.read_text(encoding="utf-8", errors="replace")
    counts = re.findall(r"Test switches count=(\d+)", text)
    got = dict(re.findall(r"Test switch (OGSR_\w+)=([^\r\n]*)", text))
    need(len(counts) == 1 and int(counts[0]) == len(got),
         f"{name}: the log does not list the test switches; run it with the current exe")
    # OGSR_VK_OUTPUT names a folder, it switches nothing: -level_ui makes the engine want it, and the
    # engine logs it with the test switches. Allowed on a Vulkan run, never on an R4 run.
    if any(k.startswith("OGSR_VK_") for k in expected):
        got.pop("OGSR_VK_OUTPUT", None)
    for key, value in got.items():
        need(key in expected, f"{name}: {key}={value} is set, the control does not call for it")
    for key, pattern in expected.items():
        need(key in got and re.fullmatch(pattern, got[key].rstrip()), f"{name}: {key} is {got.get(key, 'not set')}")


def check_late_bones(run, name, frames):
    """No scored frame recalculated a skeleton after drawing it (lead's rule: such a run is invalid)."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    need("N7LATEBONES armed" in text, f"{name}: no late bone watch in the log; run it with the current exe")
    late = [line for line in re.findall(r"N7LATEBONES play=(-?\d+) ([^\r\n]*)", text) if int(line[0]) in frames]
    need(not late, f"{name}: invalid run, {len(late)} skeletons recalculated after their draw, "
         + "; ".join(f"play={play} {rest}" for play, rest in late[:4]))


def check_wind(runs, frames):
    """The Vulkan run and both R4 wind runs logged the same wind values on every gated frame."""
    logged = {}
    for name in ("wind", "wind-b", "vk"):
        text = (runs[name] / "game.log").read_text(encoding="utf-8", errors="replace")
        need(name == "vk" or "R4 still_wind on" not in text, f"{name}: the wind reference ran with -r4_still_wind")
        logged[name] = dict(re.findall(r"(?:R4DUMP|R5VK collect) wind play=(\d+) v=(\S+)", text))
    for name, got in logged.items():
        for frame in frames:
            want = logged["wind"].get(str(frame))
            need(want and got.get(str(frame)) == want,
                 f"{name}: wind of frame {frame} is missing or differs from the wind run")


def r4_frame(run, frame, scene=False):
    """One main-view frame: planes, size and the recorded view-projection matrix."""
    root = run / "dump"
    wanted = {("gbuffer", "position"): ("<f2", 4), ("gbuffer", "color"): ("u1", 4)}
    if scene:
        wanted[("pre_aa", "scene_color")] = ("<f2", 4)
    found = {}
    for line in (root / "manifest.jsonl").read_text().splitlines():
        rec = json.loads(line)
        key = (rec.get("stage"), rec.get("role"))
        if rec.get("kind") != "dump" or rec.get("play_frame") != frame or rec.get("view") != "main" or key not in wanted:
            continue
        need(key not in found, f"{root}: duplicate {key} for frame {frame}")
        found[key] = rec
    need(set(found) == set(wanted), f"{root}: frame {frame} lacks {sorted(set(wanted) - set(found))}")
    first = found[("gbuffer", "position")]
    out = {"width": first["width"], "height": first["height"]}
    for key, rec in found.items():
        need(rec["taa"]["aa_mode"] == "none" and not rec["taa"]["jitter_valid"], f"{root}: frame {frame} used AA or jitter")
        need((rec["width"], rec["height"]) == (out["width"], out["height"]), f"{root}: plane sizes differ")
        need("view_projection" in rec, f"{root}: no view_projection; dump with the current exe")
        matrix = np.array(rec["view_projection"], dtype=np.float32)
        need(matrix.shape == (16,), f"{root}: bad view_projection")
        out.setdefault("matrix", matrix)
        check_matrix(out["matrix"], matrix, f"{root} frame {frame}")
        dtype, channels = wanted[key]
        out[key[1]] = read(root / rec["file"], dtype, (out["height"], out["width"], channels))
    return out


def check_matrix(a, b, where):
    a, b = a.astype(np.float64), b.astype(np.float64)
    worst = np.abs(a - b) > MATRIX_TOLERANCE * np.maximum(np.abs(a), np.abs(b))
    need(np.isfinite(a).all() and np.isfinite(b).all() and not worst.any(),
         f"{where}: view-projection differs in elements {np.flatnonzero(worst).tolist()}")


def tree_ids(folder):
    """Object-ID values (visual + 1) of the captured frame's tree draws."""
    visual = {}
    for line in (folder / "main.issued").read_text().split("\n"):
        if line:
            words = line.split()
            visual[int(words[0])] = int(words[1])
    path = folder / "main.trees"
    words = np.frombuffer(path.read_bytes(), dtype="<u4") if path.exists() else np.empty(0, "<u4")
    ids, at = set(), 0
    while at < len(words):
        need(at + 3 <= len(words), f"{path}: truncated header")
        ordinal, count = int(words[at]), int(words[at + 2])
        at += 3 + 16 * count
        need(at <= len(words) and ordinal in visual, f"{path}: bad batch {ordinal}")
        ids.add(visual[ordinal] + 1)
    return ids


def vk_frame(run, frame, still):
    folder = run / "m" / f"f{frame}"
    shape = (still["height"], still["width"])
    check_matrix(still["matrix"], read(run / "l" / f"f{frame}" / "main.vp", "<f4", (16,)), f"Vulkan frame {frame}")
    ids = read(folder / "main.id.raw", "<u4", shape)
    return {"position": read(folder / "main.position.raw", "<f2", shape + (4,)),
            "color": read(folder / "main.albedo.raw", "u1", shape + (4,)),
            "trees": np.isin(ids, np.array(sorted(tree_ids(folder)), dtype=np.uint32))}


def normals(position):
    """gbuf_unpack_normal of common_functions.h."""
    f = position[..., :2].astype(np.float32) * 2 - 1
    z = 1 - np.abs(f[..., 0]) - np.abs(f[..., 1])
    t = np.clip(-z, 0, 1)
    xy = f + np.where(f >= 0, -t[..., None], t[..., None])
    n = np.dstack([xy, z])
    return n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-12)


def hemi_material(position):
    """gbuf_unpack_hemi and the material index of gbuf_unpack_mtl, from position.w."""
    bits = position[..., 3].astype(np.float32).view(np.uint32)
    hemi = ((bits >> 13) & 255).astype(np.float32) / np.float32(254.8)
    material = ((bits >> 21) & 15) + (bits >> 31) * 16
    return hemi, material


def finite(gbuffer):
    """Pixels whose packed normal (xy) and view depth (z) are both finite."""
    return np.isfinite(gbuffer["position"][..., :3]).all(axis=-1)


def differences(ref, other, limits):
    bad_limits = limits["bad_pixel"]
    za, zb = ref["position"][..., 2].astype(np.float32), other["position"][..., 2].astype(np.float32)
    both = (za != 0) & (zb != 0)
    colour = np.abs(ref["color"].astype(np.int16) - other["color"].astype(np.int16))
    cos = np.clip((normals(ref["position"]) * normals(other["position"])).sum(axis=-1), -1, 1)
    hemi_a, material_a = hemi_material(ref["position"])
    hemi_b, material_b = hemi_material(other["position"])
    return {
        "coverage": ((za != 0) != (zb != 0)) | ~(finite(ref) & finite(other)),
        "albedo_rgb": both & (colour[..., :3].max(axis=-1) > bad_limits["albedo_codes_255"]),
        "alpha": both & (colour[..., 3] > bad_limits["albedo_codes_255"]),
        "depth": both & (np.abs(za - zb) > bad_limits["depth_relative"] * np.abs(za)),
        "normal": both & (np.degrees(np.arccos(cos)) > bad_limits["normal_degrees"]),
        "hemi": both & (np.abs(hemi_a - hemi_b) > bad_limits["hemi_255"] / 255),
        "material": both & (material_a != material_b),
    }


def classify(still, ref, other, trees, sunless):
    sky = (ref["position"][..., 2] == 0) & (other["position"][..., 2] == 0) & finite(ref) & finite(other)
    a, b = still["scene_color"][..., :3].astype(np.float32), sunless["scene_color"][..., :3].astype(np.float32)
    unlit = (np.abs(a - b).max(axis=-1) <= 1.0 / 256) & (still["position"][..., 2] != 0)  # still run only
    trees = trees & ~sky
    unlit = unlit & ~trees & ~sky
    return {"sky": sky, "trees": trees, "unlit": unlit, "opaque": ~(sky | trees | unlit)}


def measure(still, ref, other, trees, sunless, limits):
    diff = differences(ref, other, limits)
    bad = np.logical_or.reduce([diff[name] for name in CRITERIA])
    out = {}
    for name, mask in classify(still, ref, other, trees, sunless).items():
        n = int(mask.sum())
        out[name] = {"pixels": n, "bad": int(bad[mask].sum()), "bad_ratio": float(bad[mask].mean()) if n else 0.0,
                     **{c: float(diff[c][mask].mean()) if n else 0.0 for c in CRITERIA}}
    return out


def total(frames, comparison, name):
    pixels = sum(f[comparison][name]["pixels"] for f in frames.values())
    bad = sum(f[comparison][name]["bad"] for f in frames.values())
    return pixels, bad / pixels if pixels else 0.0


def score(args):
    limits = json.loads(LIMITS.read_text())
    need(limits.get("status") == "approved" and limits.get("approver"), "limits are not approved")
    runs = {"still": args.still, "still-b": args.still_b, "wind": args.wind, "wind-b": args.wind_b,
            "sunless": args.sunless, "vk": args.vk}
    need(GRASS_FRAME not in args.frames or args.grass_on, f"--grass-on is required with frame {GRASS_FRAME}")
    if args.grass_on:
        runs["grass-on"] = args.grass_on
    same_inputs(runs, {"still", "still-b", "wind", "wind-b", "vk"})
    for name, run in runs.items():
        check_switches(run, name, VK_SWITCHES if name == "vk" else {})
        check_late_bones(run, name, args.frames)
    check_wind(runs, args.frames)
    comparisons = {"r4_repeat": "still-b", "r4_wind": "wind"}
    repeats = ("r4_repeat", "r4_wind_repeat")
    frames, failures, report = {}, [], {"revision": 2, "limits": limits}
    for frame in args.frames:
        still = r4_frame(args.still, frame, scene=True)
        sunless = r4_frame(args.sunless, frame, scene=True)
        vk = vk_frame(args.vk, frame, still)
        sides = {name: r4_frame(runs[run], frame) for name, run in comparisons.items()}
        wind_b = r4_frame(args.wind_b, frame)
        for name, other in list(sides.items()) + [("wind-b", wind_b), ("sunless", sunless)]:
            check_matrix(still["matrix"], other["matrix"], f"{name} frame {frame}")
            need((other["width"], other["height"]) == (still["width"], still["height"]), f"{name}: resolution differs")
        entry = {name: measure(still, still, other, vk["trees"], sunless, limits) for name, other in sides.items()}
        entry["r4_wind_repeat"] = measure(still, sides["r4_wind"], wind_b, vk["trees"], sunless, limits)
        if not args.r4_only:
            entry["vk_still"] = measure(still, still, vk, vk["trees"], sunless, limits)
            entry["vk_wind"] = measure(still, sides["r4_wind"], vk, vk["trees"], sunless, limits)
        if args.grass_on:
            grass = r4_frame(args.grass_on, frame)
            check_matrix(still["matrix"], grass["matrix"], f"grass-on frame {frame}")
            za, zb = still["position"][..., 2].astype(np.float32), grass["position"][..., 2].astype(np.float32)
            entry["grass_pixels"] = int((np.abs(za - zb) > limits["bad_pixel"]["depth_relative"] * np.abs(za)).sum())
        frames[str(frame)] = entry
        if frame == GRASS_FRAME and entry["grass_pixels"] < GRASS_MIN_PIXELS:
            failures.append(f"frame {frame} grass run differs from still on {entry['grass_pixels']} px, need {GRASS_MIN_PIXELS}")
        for name in GATED:
            for repeat, label in zip(repeats, ("still", "wind")):
                ratio = entry[repeat][name]["bad_ratio"]
                if ratio > limits["r4_repeat_max_bad_ratio"]:
                    failures.append(f"frame {frame} R4 {label} repeat {name}: {ratio:.5f}")
            if not args.r4_only:
                ratio = entry["vk_wind"][name]["bad_ratio"]
                if ratio > limits["max_bad_ratio"][name]:
                    failures.append(f"frame {frame} Vulkan {name}: {ratio:.5f}")
    for name, minimum in limits["min_class_pixels"].items():
        pixels = total(frames, "r4_repeat" if args.r4_only else "vk_wind", name)[0]
        if pixels < minimum:
            failures.append(f"only {pixels} {name} pixels over all frames, need {minimum}")
    planted = [("r4", "r4_repeat", "r4_wind")] + ([] if args.r4_only else [("vk", "vk_wind", "vk_still")])
    report["planted"] = {}
    for name, base, fault in planted:
        increase = total(frames, fault, "trees")[1] - total(frames, base, "trees")[1]
        report["planted"][name] = increase
        if increase < limits["planted_min_increase"]:
            failures.append(f"planted fault ({name}): tree pixels only {increase:.5f} worse")
    report.update(status="gate_failed" if failures else "gate_passed", r4_only=args.r4_only,
                  failures=failures, frames=frames)
    return report


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for flag in ("--still", "--still-b", "--wind", "--wind-b", "--sunless", "--vk"):
        p.add_argument(flag, type=Path, required=True)
    p.add_argument("--grass-on", type=Path, help="R4 run with grass")
    p.add_argument("--frames", type=lambda s: [int(x) for x in s.split(",")], required=True)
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
    return 1 if report["failures"] else 0


if __name__ == "__main__":
    sys.exit(main())
