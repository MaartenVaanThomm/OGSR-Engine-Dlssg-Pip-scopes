#!/usr/bin/env python3
"""Gates Vulkan V5 against ordinary R4 captures of one viewpoint, stage by stage.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
Seal hardening: GPT-6.3 Astra (Codex)

Criteria: docs/renderer/vulkan/N7_V5_LIMITS.md. Limits: v5_r4_limits.json, or the file given with --limits
(V6): its viewpoint names are accepted, a viewpoint with "placed" needs the placement script, and the
report records the file's path and SHA-256.
Run folders hold hashes.json, game.log and dump/ (R4) or l/ and m/ (Vulkan).

Limits with a "day" viewpoint are V6's and add, per docs/renderer/vulkan/N7_V6_LIMITS.md: pinned
binaries, inputs and scorer; the HUD weapon on every scored frame; the self_lit class; computed fault
sizes; offset and edge tiles in the gates (V5 reports them only). --val is the PM weapon comparison.

The R4 runs are checked first; if the repeat fails, or with --r4-only, no Vulkan colour is read.
Exit: 0 passed, 1 gate failed, 2 bad or refused input, 3 incomplete (a fault run is missing).
"""
import argparse
import filecmp
import hashlib
import itertools
import json
import math
import os
import re
import sys
from pathlib import Path

import numpy as np

import check_run
import score_v3_r4 as v3
import score_v4 as v4
import v4_local_lit as lit
import v6_seal
from score_v3_r4 import Bad, need

LIMITS = Path(__file__).with_name("v5_r4_limits.json")
# stage: (R4 stage, R4 role, module dump)
STAGES = {"encoded": ("pre_tonemap", "scene_color", "main.scene.encoded.raw"),
          "toned": ("pre_aa", "scene_color", "main.display.toned.raw"),
          "combined": ("post_combine2", "display_color", "main.display.combined.raw"),
          "output": ("post_pp", "base_color", "main.display.output.raw"),
          "presented": ("pre_present", "base_color", "main.display.presented.raw")}
BGRA = ("output", "presented")
KINDS = ("forward", "wallmarks", "emissive", "particles", "transparent", "glass", "distortion", "water", "hud")
# Entries of the scope lens, which the module does not draw in N7 (scopes are N8). Both sides log them
# on a line of their own, `<tag> lens play=<n> ...`: R4 for what its nine counts include, the module for
# what it skips. Main view only, one line per scored frame, zeros included.
R4_RUNS = ("r4-a", "r4-b", "sunless", "nograss", "noemissive", check_run.R4_FIXED)
# Cycle 2 (Claude Sonnet 5.6), the owner's decision of 28 December 2026: at these frames of this view the weapon
# pixels (by depth) are compared with r4-fixed. Fixed here: the signed key can switch it on, never widen it.
CORRECTED_VIEW = check_run.R4_FIXED_VIEW
CORRECTED_FRAMES = [995, 1005]
SHIPPED_VERDICTS = ("AS-SHIPPED PASS", "AS-SHIPPED FAIL")
# The guard: how far r4-fixed may be from r4-a outside the weapon (at the other frames of the view: anywhere),
# as the pixel error of compare(), in 1/255. Set from R4 against R4 before any Vulkan picture was involved.
# Constants, not limits keys or arguments; a refusal is never widened.
GUARD_ENCODED = 0.5        # corrected frames; at the other frames the encoded stage must be byte for byte equal
GUARD_LATE = 1 + 0.001     # every later stage: one 8-bit level and a float32 tolerance
LENS = {"hud_lens": "hud", "distort_lens": "distortion"}
PLACED = ("pond", "sun")  # viewpoints that move the actor with a bind_stalker override
ANY_SIZE = ("local_lit", "self_lit", "effects", "fire_effects", "ui")  # gated at any pixel count
MIN_FAULT = 20000  # V6: the floor of a classed fault's size, in changed pixels of its class
# The share of the R4 class a fault must turn bad. no_water changes about 15% of the water pixels (V5), so
# half would fail a genuine fault; fixed before any V6 colour exists and not to be moved after.
FAULT_SHARE = {"effects": 0.5, "water": 0.05}
VAL_MISSING = ["blend_linear", "control"]  # what the PM comparison, and only it, runs without
# What the digest in the signed record covers, beside the limits file.
SCORER = ("score_v5.py", "check_run.py", "check_validation.py", "score_v3_r4.py", "score_v4.py",
          "v4_local_lit.py", "highlight_check.py", "pond/water_geom.py", "census_r4.py", "v6_freeze.py",
          "v6_seal.py")
VIEWS = ("day", "night", "sun", "shots", "lamp")  # V6
MIN_SELF_LIT = 2000  # V6: the least a self_lit minimum may be
# Not measurable from R4 alone: first measured at the blind check after signing.
NOT_IN_CENSUS = ("trees", "local_lit", "water")
# Draw kinds a run may have fewer of than r4-a; everything else is equal. nograss: grass is no counted kind.
FEWER = {"noemissive": {"emissive"}, "no_water": {"water"}, "no_particles": {"particles"}}
FORMATS = {"r16g16b16a16_float": ("<f2", 4), "r8g8b8a8_unorm": ("u1", 4), "d24_unorm_s8_uint": ("<u4", 1),
           "r32_float": ("<f4", 1)}


manifest = v6_seal.manifest


def plane(run, records, frame, stage, role):
    rec = records.get((frame, stage, role))
    need(rec is not None, f"{run}: frame {frame} lacks the {stage}/{role} dump")
    need(rec["format"] in FORMATS, f"{run}: {stage}/{role} has format {rec['format']}")
    dtype, channels = FORMATS[rec["format"]]
    shape = (rec["height"], rec["width"]) + ((channels,) if channels > 1 else ())
    file = run / "dump" / rec["file"]
    own = os.path.join(os.path.realpath(run), "dump", os.path.basename(rec["file"]))
    need(os.path.normcase(os.path.realpath(file)) == os.path.normcase(own),
         f"{run}: the manifest names {rec['file']!r}, outside its own dump folder")
    return v3.read(file, dtype, shape)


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
        if name in BGRA:  # BGRA8_UNORM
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


def extra_bad_tiles(bad, rule):
    """S05: the tiles the grid misses, at half-tile offsets and against the right and bottom edges."""
    size = rule["size"]
    h, w = bad.shape
    total = np.zeros((h + 1, w + 1), np.int64)
    total[1:, 1:] = bad.cumsum(axis=0, dtype=np.int64).cumsum(axis=1)
    ys, xs = (np.array(sorted({*range(0, n - size + 1, size // 2), n - size})) for n in (h, w))
    count = (total[ys + size][:, xs + size] - total[ys][:, xs + size]
             - total[ys + size][:, xs] + total[ys][:, xs])
    over = count > rule["bad_share"] * size * size
    over[np.ix_(ys % size == 0, xs % size == 0)] = False  # the grid's own tiles, counted by bad_tiles
    return int(over.sum())


def water_rows(text, play):
    """Every level.geom water draw logged for one play: (vb, ib, base, vertices, first index, indices).
    All forward rows of the play must be there: as many as its LEVELFORWARD line counts, ordinals 0 on."""
    heads = re.findall(rf"LEVELFORWARD \d+ {play} main (\d+) ", text)
    need(len(heads) == 1, f"play {play} has {len(heads)} LEVELFORWARD lines, want 1")
    rows = [[int(t) for t in m.split()] for m in re.findall(rf"LEVELFORWARDDRAW \d+ {play} main ([\d -]+)", text)]
    need(sorted(v[0] for v in rows) == list(range(int(heads[0]))),
         f"play {play}: LEVELFORWARD counts {heads[0]} draws, the LEVELFORWARDDRAW rows do not match")
    return {(v[4], v[5], v[7], v[8], v[9], v[10]) for v in rows if v[1] == 2}


def water_mask(args, depth, play=None):
    """Pixels where a logged water draw of level.geom passes R4's opaque depth."""
    sys.path.insert(0, str(Path(__file__).with_name("pond")))
    import water_geom as wg

    if play is None:
        need(args.level and args.draw_logs, "the pond viewpoint needs --level and --draw-logs")
    else:  # V6: the primary Vulkan run's own log, nothing else
        need(args.level, "the pond viewpoint needs --level")
        need(not args.draw_logs, "V6 reads the water rows from the vk run's game.log: no --draw-logs")
    want = getattr(args, "level_sha256", None)
    need(want is None or hashlib.sha256(Path(args.level).read_bytes()).hexdigest() == want,
         "--level is not the pinned level.geom")
    level = wg.load_geom(args.level)
    if play is None:  # V5: one draw per visual over every play
        draws = {}
        for path in args.draw_logs:
            draws.update(wg.water_draws(Path(path).read_text(errors="replace")))
        rows = list(draws.values())
        need(rows, "no water draws in --draw-logs")
    else:  # V6: this play's draws, all of them
        rows = sorted(water_rows((args.vk / "game.log").read_text(errors="replace"), play))
        need(rows, f"no water draws in the vk log for play {play}")
    tris = np.concatenate([wg.mesh(level, *v) for v in rows])

    def mask(matrix):
        return wg.raster(wg.project(tris, matrix.reshape(4, 4).astype(np.float64)), depth)[1]
    return mask


def classes_of(args, view, limits, frame, runs, records, shape):
    """Every class from R4 data, the tree IDs and the light rows; no Vulkan colour or depth. With args.vk None (census_r4.py) the classes that need Vulkan metadata
    or a missing R4 variant are left out, and their pixels stay in the classes they would be taken from."""
    a, rec = runs["r4-a"], records["r4-a"]
    depth = r4_depth(a, rec, frame)
    position = plane(a, rec, frame, "gbuffer", "position")
    weapon = depth <= limits["weapon"]["max_depth"]
    geometry = position[..., 2] != 0
    encoded = plane(a, rec, frame, "pre_tonemap", "scene_color")
    sky = ~geometry
    none = np.zeros(shape, bool)
    unlit = trees = grass = none
    if "sunless" in runs:
        sunless = plane(runs["sunless"], records["sunless"], frame, "pre_tonemap", "scene_color")
        with np.errstate(invalid="ignore"):
            unlit = geometry & (np.abs(colour(encoded) - colour(sunless)).max(axis=-1) <= 1.0 / 256)
    if args.vk:
        ids = v3.read(args.vk / "m" / f"f{frame}" / "main.id.raw", "<u4", shape)
        trees = geometry & np.isin(ids, np.array(sorted(v3.tree_ids(args.vk / "m" / f"f{frame}")), dtype=np.uint32))
    if "nograss" in runs:
        grass = geometry & (depth != r4_depth(runs["nograss"], records["nograss"], frame))
    out = {"frame": np.ones(shape, bool), "sky": sky, "weapon": weapon, "grass": grass & ~weapon,
           "trees": trees & ~weapon & ~grass, "unlit": unlit & ~weapon & ~grass & ~trees}
    out["opaque"] = geometry & ~(out["weapon"] | out["grass"] | out["trees"] | out["unlit"])
    wanted = view["min_class_pixels"]
    if "self_lit" in wanted and "noemissive" in runs:  # what R4's two emissive passes change
        off = plane(runs["noemissive"], records["noemissive"], frame, "pre_tonemap", "scene_color")
        there = plane(runs["noemissive"], records["noemissive"], frame, "gbuffer", "position")[..., 2] != 0
        # So a renderer that leaves the emissive term out fails the class at the encoded stage.
        out["self_lit"] = geometry & ~weapon & compare(colour(encoded), geometry, colour(off), there, limits)["bad"]
    if "local_lit" in wanted and args.vk:
        lights = lit.read_lights(args.vk / "l" / f"f{frame}" / "main.lights")
        out["local_lit"] = lit.local_lit(position, plane(a, rec, frame, "gbuffer", "color"), encoded, lights)["mask"]
    if "water" in wanted and args.vk:
        matrix = np.array(rec[(frame, "gbuffer", "depth")]["view_projection"], np.float32)
        out["water"] = water_mask(args, depth, frame if "day" in limits["viewpoints"] else None)(matrix)
    out["effects"] = effects_mask(colour(plane(a, rec, frame, "pre_forward", "scene_color")), colour(encoded), limits)
    if "box" in view:
        x0, y0, x1, y1 = view["box"]
        out["fire_effects"] = np.zeros(shape, bool)
        out["fire_effects"][y0:y1, x0:x1] = out["effects"][y0:y1, x0:x1]
    if "presented" in view.get("stages", limits["stages"]):
        out["ui"] = ui_mask(plane(a, rec, frame, "post_pp", "base_color"),
                            plane(a, rec, frame, "pre_present", "base_color"), limits)
    return out, geometry, weapon


def effects_mask(before, after, limits):
    """Where R4's own scene changes between just before render_forward() and pre_tonemap."""
    everywhere = np.ones(before.shape[:2], bool)
    return compare(before, everywhere, after, everywhere, limits)["bad"]


def ui_mask(post_pp, pre_present, limits):
    """What R4 draws after phase_pp: HUD and UI."""
    everywhere = np.ones(post_pp.shape[:2], bool)
    return compare(colour(post_pp), everywhere, colour(pre_present), everywhere, limits)["bad"]


def check_exit(run, name):
    """The launcher stores the process exit code; a crash or a timeout is not evidence."""
    path = run / "exit.txt"
    need(path.is_file(), f"{name}: no exit.txt")
    got = path.read_text(encoding="utf-8-sig").strip()
    need(got == "0", f"{name}: the game's exit code is {got!r}")


def check_drawn(run, name, frames):
    """A log that admits something was left out is not evidence. Only the scope view, on a frame that
    is not scored, may be left out."""
    for line in (run / "game.log").read_text(encoding="utf-8", errors="replace").splitlines():
        if "NOT DRAWN" in line:
            scope = re.search(r"NOT DRAWN scope play=(\d+)\b", line)
            need(scope and int(scope[1]) not in frames, f"{name}: the log says {line.strip()!r}")


def lens_line(text, name, tag, frame):
    lines = re.findall(rf"{tag} lens play={frame} ([^\r\n]*)", text)
    need(len(lines) == 1, f"{name}: frame {frame} has {len(lines)} '{tag} lens' lines, want 1")
    got = re.fullmatch(" ".join(rf"{k}=(\d+)" for k in LENS), lines[0].rstrip())
    need(got, f"{name}: frame {frame} '{tag} lens' line is not '{' '.join(f'{k}=<n>' for k in LENS)}'")
    return {k: int(v) for k, v in zip(LENS, got.groups())}


def draw_counts(run, name, frames, tag=None):
    """{frame: {kind: draws}}: R4 logs its render lists as R4DUMP, the module as R5VK."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    tag = tag or ("R4DUMP" if name.startswith("r4") else "R5VK")
    out = {}
    for frame in frames:
        lines = re.findall(rf"{tag} drawcounts play={frame} ([^\r\n]*)", text)
        need(len(lines) == 1, f"{name}: frame {frame} has {len(lines)} '{tag} drawcounts' lines, want 1")
        fields = re.findall(r"(\w+)=(\d+)", lines[0])
        got = {k: int(v) for k, v in fields}
        need(len(got) == len(fields), f"{name}: frame {frame} draw counts name a kind twice")
        need(set(KINDS) <= set(got), f"{name}: frame {frame} draw counts lack {sorted(set(KINDS) - set(got))}")
        out[frame] = {**{k: got[k] for k in KINDS}, **lens_line(text, name, tag, frame)}
        for lens, kind in LENS.items():
            need(tag != "R4DUMP" or out[frame][lens] <= got[kind],
                 f"{name}: frame {frame} has more {lens} entries than {kind} entries")
    return out


def r4_empty(view, frames):
    """The second amendment's table: {frame: {"raw": R4's counts, "empty": entries that draw nothing}}.
    A viewpoint without the key needs none; null means it is not measured yet."""
    if "r4_empty_entries" not in view:
        return None
    table = view["r4_empty_entries"]
    need(table is not None, "r4_empty_entries is not filled: the R4 measurement has not been committed")
    need(set(table) == {str(f) for f in frames}, f"r4_empty_entries must list exactly the scored frames {frames}")
    for frame, row in table.items():
        need(set(row) == {"raw", "empty"}, f"r4_empty_entries {frame}: want 'raw' and 'empty'")
        for side, counts in row.items():
            need(set(counts) == set(KINDS), f"r4_empty_entries {frame} {side}: want every one of {KINDS}")
            need(all(type(v) is int and v >= 0 for v in counts.values()),
                 f"r4_empty_entries {frame} {side}: counts must be whole numbers, 0 or more")
        need(all(row["empty"][k] <= row["raw"][k] for k in KINDS),
             f"r4_empty_entries {frame}: more empty entries than entries")
    return {int(frame): row for frame, row in table.items()}


def dll_hash(run, name):
    got = v3.hashes(run).get("dll")
    need(got, f"{name}: hashes.json lacks the module DLL")
    return got.lower()


def check_modules(runs, limits):
    """vk, vk-b and no_grass run the frozen release DLL; the other faults and the control one test DLL."""
    release = limits.get("release_module_sha256", "").lower()
    need(release, "the limits name no release module hash")
    test = {}
    for name, run in runs.items():
        if name in ("vk", "vk-b", "fault-no_grass"):
            need(dll_hash(run, name) == release, f"{name}: the module is not the frozen release DLL")
        elif name == "control" or name.startswith("fault-"):
            test[name] = dll_hash(run, name)
    need(len(set(test.values())) <= 1, f"the test-DLL runs used different modules: {sorted(test)}")
    need(release not in test.values(), f"a test-DLL run used the release DLL: {sorted(test)}")


# These faults remove no pixel class: the fault gate alone judges them.
CLASSLESS_FAULTS = ("blend_linear", "no_shafts")


def check_sizes(view):
    """A size of zero or less gates nothing."""
    sizes = dict(view["min_class_pixels"])
    sizes.update({n: s["min_pixels"] for n, s in view["faults"].items() if s.get("min_pixels") is not None})
    for name, size in sizes.items():
        need(type(size) is int and size > 0, f"limits: the size of {name} is {size!r}, want a whole number above 0")


def fault_size(kind, class_pixels):
    """V6 (M08): the pixels of its class a fault must turn bad."""
    need(kind in FAULT_SHARE, f"limits: no fault size is defined for the class {kind}")
    return max(MIN_FAULT, math.ceil(class_pixels * FAULT_SHARE[kind]))


def shared_fault(view, frames, computed=False):
    """V6: one test-DLL run is the control before fault_from and the planted fault from it on.
    Returns (fault name, its spec, control frames, fault frames)."""
    start = view.get("fault_from")
    need(isinstance(start, int), "shared fault: the limits set no fault_from")
    before = [f for f in frames if f < start]
    after = [f for f in frames if f >= start]
    need(len(set(frames)) == 4 and len(before) == 2 and len(after) == 2,
         f"shared fault: want two frames before {start} and two from it on, the limits have {frames}")
    need(len(view["faults"]) == 1, "shared fault: the viewpoint must have exactly one fault")
    (name, spec), = view["faults"].items()
    if not (name in CLASSLESS_FAULTS and spec.get("class") is None and spec.get("min_pixels") is None):
        if computed:  # V6: the scorer computes the size from the R4 class
            need(spec.get("class") and spec.get("min_pixels") is None,
                 f"shared fault: {name} needs a class and min_pixels null, the scorer computes the size")
        else:
            need(spec.get("class") and spec.get("min_pixels"),
                 f"shared fault: the limits name no class and size for {name}")
    return name, spec, before, after


def check_fault_log(run, name, before, after, counted=None):
    """The module logged for every captured frame whether the fault was on. counted: the fault also logs,
    per frame, how many draws or passes it removed or switched: some with it on, none before."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    for frame, want in [(f, "off") for f in before] + [(f, "on") for f in after]:
        got = [r.rstrip() for r in re.findall(rf"R5VK collect fault play={frame} ([^\r\n]*)", text)]
        need(got == [f"state={want}"], f"{name}: frame {frame} must log the fault as {want} once, the log has {got}")
        if counted:  # every row of the play is counted before its name is read
            rows = re.findall(rf"R5VK collect fault pass play={frame} ([^\r\n]*)", text)
            got = re.fullmatch(rf"name={counted} switched=(\d+)", rows[0].rstrip()) if len(rows) == 1 else None
            need(got and (int(got[1]) > 0) == (want == "on"),
                 f"{name}: frame {frame} must log the {counted} pass once, switched above 0 only with the fault "
                 f"on, the log has {rows}")


def release_exe(limits):
    """Revision 11. None: the limits pin no exe and every run must use r4-a's (V6). Otherwise the frozen exe."""
    if "release_exe_sha256" not in limits:
        return None
    need(limits["release_exe_sha256"], "the limits name no release exe hash")
    return limits["release_exe_sha256"].lower()


def same_dumps(new, old):
    """Revision 11: R4 runs of the older exe count only if the new exe writes the very same bytes."""
    names = [sorted(p.name for p in (run / "dump").iterdir()) for run in (new, old)]
    need(names[0] == names[1], f"older R4 runs: r4-a and r4-b do not hold the same dump files "
                               f"({sorted(set(names[0]) ^ set(names[1]))})")
    differ = [n for n in names[0] if not filecmp.cmp(new / "dump" / n, old / "dump" / n, shallow=False)]
    need(not differ, f"older R4 runs: r4-a is not byte-identical to r4-b in {differ}: make all four R4 runs anew")


def vk_exposure(run, frame):
    return float(v3.read(run / "m" / f"f{frame}" / "main.exposure.raw", "<f4", (1,))[0])


def check_capture_log(run, name, frames):
    """Every scored frame was submitted with no section dropped."""
    text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
    for frame in frames:
        found = re.findall(rf"R5VK collect capture play={frame} [^\r\n]*dropped_sections=(0x[0-9a-f]+)", text)
        need(len(found) == 1 and int(found[0], 16) == 0,
             f"{name}: frame {frame} was not captured with every section (dropped_sections {found})")


def gate_stage(failures, where, diffs, classes, limits, ratios, max_bias, tiles, gate_extra=False):
    out = {name: v4.stats(diffs, mask) for name, mask in classes.items()}
    for name, got in out.items():
        if name == "ui" and not where.endswith("presented"):
            continue
        if got["pixels"] >= limits["min_frame_gate_pixels"] or (name in ANY_SIZE and got["pixels"]):
            v4.gate(failures, f"{where} {name}", got, ratios[name], max_bias)
    if tiles and "frame" in classes:
        out["bad_tiles"] = bad_tiles(diffs["bad"], limits["tiles"])
        if out["bad_tiles"] > limits["tiles"]["max_tiles"]:
            failures.append(f"{where}: {out['bad_tiles']} tiles more than half bad")
        out["extra_bad_tiles"] = extra_bad_tiles(diffs["bad"], limits["tiles"])
        if gate_extra and out["extra_bad_tiles"] > limits["tiles"]["max_tiles"]:
            failures.append(f"{where}: {out['extra_bad_tiles']} offset or edge tiles more than half bad")
    return out


def gate_pooled(failures, side, frames, stages, ratios, max_bias):
    """V4's pooled gate: every class over all frames together, small frames included."""
    out = {}
    for stage in stages:
        parts = {f: {side: entry[side][stage]} for f, entry in frames.items()}
        for name in next(iter(parts.values()))[side]:
            if name in ("bad_tiles", "extra_bad_tiles") or (name == "ui" and stage != "presented"):
                continue
            got = out.setdefault(stage, {})[name] = v4.pooled(parts, side, name)
            if got["pixels"]:
                v4.gate(failures, f"all frames {side} {stage} {name}", got, ratios[name], max_bias)
    return out


def digest():
    """SHA-256 over the scorer's files, line endings normalised; the signed record names it."""
    total = hashlib.sha256()
    for name in SCORER:
        data = (Path(__file__).parent / name).read_bytes().replace(b"\r\n", b"\n")
        total.update(f"{name} {hashlib.sha256(data).hexdigest()}\n".encode())
    return total.hexdigest()


def pin(limits_or_view, key):
    value = limits_or_view.get(key)
    need(value, f"limits: {key} is not pinned")
    return value.lower()


def check_pins(path, runs, limits, view, val):
    """V6: nothing certifies itself. The limits name the binaries, the inputs and the scorer."""
    need(pin(limits, "scorer_sha256") == digest(), "the scorer is not the one the limits pin")
    pin(limits, "release_exe_sha256")
    for key in ("reused_r4_exe_sha256", "validation_off"):
        need(key not in limits, f"limits: V6 allows no {key}")
    keys = {"script": pin(view, "val_script_sha256" if val else "script_sha256"),
            "ltx": pin(view, "ltx_sha256"), "imr": pin(view, "imr_sha256"), "sav": pin(limits, "sav_sha256")}
    seen = {}
    for name, run in runs.items():
        text = hashlib.sha256((run / "game.log").read_bytes()).hexdigest()
        other = seen.setdefault(text, run.resolve())
        need(other == run.resolve(), f"{name}: its game.log is byte for byte another run's")
        check_one_per_role(name, run)
    need(pin(view, "sunless_ltx_sha256") != keys["ltx"], "limits: the sunless ltx pin is the baseline's")
    for name, run in runs.items():
        got = v3.hashes(run)
        for key, want in keys.items():
            if (key, name) == ("ltx", "sunless"):
                want = pin(view, "sunless_ltx_sha256")
            need(got.get(key, "").lower() == want, f"{name}: {key} is not the pinned one")
        if name == "control" or (name.startswith("fault-") and name != "fault-no_grass"):
            need(dll_hash(run, name) == pin(limits, "test_module_sha256"), f"{name}: not the pinned test DLL")
    check_sunless(runs["r4-a"], runs["sunless"])
    for name, run in runs.items():
        if name in R4_RUNS:
            check_r4_command(name, run)
            continue
        command = command_line(run)
        for switch in ("-r4_no_grass", "-r4_no_emissive"):
            need(not has_switch(command, switch), f"{name}: {switch} is on its command line")
        text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
        folders = dict(re.findall(r"Test switch (OGSR_VK_WORLD_CAPTURE|OGSR_VK_OUTPUT)=([^\r\n]*)", text))
        for key, value in folders.items():
            need(inside(value.rstrip(), run), f"{name}: {key} is not inside its own run folder")
        need(same_folder(folders.get("OGSR_VK_WORLD_CAPTURE", "").rstrip(), run / "m"),
             f"{name}: its captures are not written to its own m folder, the one that is read")


def command_line(run):
    return re.search(r"CommandLine: .*", (run / "game.log").read_text(encoding="utf-8", errors="replace"))[0]


def has_switch(command, switch):
    return bool(re.search(rf"(?<=\s){switch}(?=[\s\]])", command))


def inside(path, run):
    """An absolute path below the run folder."""
    want = os.path.normcase(os.path.realpath(run)) + os.sep
    return os.path.isabs(path) and os.path.normcase(os.path.realpath(path)).startswith(want)


def same_folder(path, want):
    return os.path.isabs(path) and os.path.normcase(os.path.realpath(path)) == os.path.normcase(os.path.realpath(want))


def check_r4_command(name, run):
    """The control switch of the role alone, the pose and dump switches, and a dump folder of its own."""
    command = command_line(run)
    for switch, owner in (("-r4_no_grass", "nograss"), ("-r4_no_emissive", "noemissive")):
        has = has_switch(command, switch)
        need(has == (name == owner), f"{name}: {switch} is {'on' if has else 'not on'} its command line")
    for switch in ("-r4_reference_pose", "-r4_attach_dump_frames", "-r4_attach_dump_dir"):
        need(has_switch(command, switch), f"{name}: {switch} is not on its command line")
    folder = re.search(r"(?<=\s)-r4_attach_dump_dir (\S+?)(?=[\s\]])", command)
    need(folder and same_folder(folder[1], run / "dump"),
         f"{name}: its dump folder is not inside its own run folder as dump")


def check_one_per_role(name, run):
    entries = json.loads((run / "hashes.json").read_text(encoding="utf-8-sig"))
    kinds = [entry["Path"].lower().rsplit(".", 1)[-1] for entry in entries]
    need(len(set(kinds)) == len(kinds), f"{name}: hashes.json names one input twice: {sorted(kinds)}")


def check_sunless(a, sunless):
    """The sunless input is another ltx: sun scale above 0 in the baseline, exactly 0 in sunless."""
    need(v3.hashes(a)["ltx"].lower() != v3.hashes(sunless)["ltx"].lower(), "sunless: its ltx is the baseline's")
    one, two = ((run / "run.ltx").read_text(errors="replace").splitlines() for run in (a, sunless))
    differ = [(x, y) for x, y in itertools.zip_longest(one, two, fillvalue="")
              if x != y and not (x.startswith("r2_sun_lumscale ") and y.startswith("r2_sun_lumscale "))]
    need(not differ, f"sunless: run.ltx differs from r4-a in more than r2_sun_lumscale, line by line: "
                     f"{differ[:3]}")
    for name, run, zero in (("r4-a", a, False), ("sunless", sunless, True)):
        got = re.findall(r"^r2_sun_lumscale (\S+)", (run / "run.ltx").read_text(errors="replace"), re.M)
        need(len(got) == 1 and (float(got[0]) == 0 if zero else float(got[0]) > 0),
             f"{name}: r2_sun_lumscale is {got}, want {'0' if zero else 'above 0'}")


# What the view script fixes and logs: the shaft intensity of both weather descriptors and the held weapon.
SHAFTS = 0.15
ITEMS = {False: "wpn_ak74", True: "wpn_val"}  # by --val


def check_vk_rows(runs, roles, frames):
    """B5: presentations are counted once each, and a capture wrote every section it has."""
    for name, run in runs.items():
        if roles[name] != "vk":
            continue
        text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
        seen = set()
        for row in re.findall(r"R5VK world presented([^\r\n]*)", text):
            got = re.fullmatch(r" generation=(\d+) serial=(\d+)", row.rstrip())
            need(got and got.groups() not in seen,
                 f"{name}: presented line{row!r} names no generation and serial, or one already presented")
            seen.add(got.groups())
        for frame in frames:
            row = re.search(rf"R5VK collect capture play={frame} ([^\r\n]*)", text)[1]
            got = dict(re.findall(r"(\w+)=(\w+)", row))
            need(got.get("written") == got.get("sun") and got.get("sun") in ("0", "1") and got.get("lights") == "1",
                 f"{name}: frame {frame} did not write every captured section: {row}")


def check_hud(runs, roles, frames, texture, kind):
    """V6: every run, at every scored frame, drew the view's weapon as `kind` (st or pm) meshes in the
    HUD, and the same parts as r4-a."""
    base = {}
    for name, run in runs.items():
        text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
        tag = "R4DUMP" if roles[name] == "r4" else "R5VK"
        for frame in frames:
            rows = re.findall(rf"{tag} hudparts play={frame}\b([^\r\n]*)", text)
            need(len(rows) == 1, f"{name}: frame {frame} has {len(rows)} '{tag} hudparts' lines, want 1")
            got = re.fullmatch(r" parts=((?:(?:st|pm):[^\s,]+)(?:,(?:st|pm):[^\s,]+)*)", rows[0].rstrip())
            need(got, f"{name}: frame {frame} '{tag} hudparts' line is not 'parts=<st|pm>:<texture>,...'")
            parts = sorted(tuple(p.lower().split(":", 1)) for p in got[1].split(","))
            need(any(k == kind and (t == texture or t.startswith(texture + "_")) for k, t in parts),
                 f"{name}: frame {frame} drew no {kind} HUD part of {texture}")
            need(base.setdefault(frame, parts) == parts, f"{name}: frame {frame} drew other HUD parts than r4-a")


def select(sizes, wanted, fault_kind, must=()):
    """The census rule. sizes: {frame: {class: pixels}}. Returns (four frames or None, smallest ratio)."""
    best, ratio = None, -1.0
    for four in itertools.combinations(sorted(sizes), 4):  # ascending, so the first of equals is earliest
        if not set(must) <= set(four):
            continue
        got = [sum(sizes[f].get(n, 0) for f in four[:2]) / v for n, v in wanted.items()]
        if fault_kind:
            got.append(sum(sizes[f].get(fault_kind, 0) for f in four[2:]) / (2 * MIN_FAULT))
        low = min(got, default=1.0)
        if low > ratio:
            best, ratio = list(four), low
    return (best, ratio) if ratio >= 1 else (None, ratio)


def check_census(path, limits_view, frames, viewpoint):
    """B2: the signed frames are the census choice from the candidates committed before scouting."""
    need(limits_view.get("census_file"), "limits: census_file is not recorded")
    file = path.parent / limits_view["census_file"]
    data = file.read_bytes()
    need(hashlib.sha256(data.replace(b"\r\n", b"\n")).hexdigest() == pin(limits_view, "census_sha256"),
         f"{file.name}: not the recorded census")
    census = json.loads(data)
    needs = {k: v for k, v in limits_view["min_class_pixels"].items() if k not in NOT_IN_CENSUS}
    for key, got, want in (("viewpoint", census["viewpoint"], viewpoint),
                           ("chosen frames", census["chosen"], frames),
                           ("candidates", sorted(int(f) for f in census["candidates"]),
                            sorted(limits_view.get("candidates", []))),
                           ("must plays", sorted(census["must"]), sorted(limits_view.get("must_plays", []))),
                           ("minimums", census["needs"], needs)):
        need(got == want, f"census {key}: it has {got}, the limits {want}")
    need(viewpoint not in ("day", "shots") or census["must"], f"census: {viewpoint} names no must play")
    wanted = {k: v for k, v in needs.items() if v}
    kinds = [f["class"] for f in limits_view["faults"].values() if f.get("class")]
    kind = kinds[0] if kinds and kinds[0] not in NOT_IN_CENSUS else None
    again = select({int(f): c for f, c in census["candidates"].items()}, wanted, kind, census["must"])[0]
    need(again == frames, f"census: its counts give the frames {again}, the limits sign {frames}")
    need(limits_view.get("fault_from") == census["fault_from"] == frames[2],
         "limits: fault_from is not the third census frame")


def check_placement(runs, view, val):
    """B5: the game clock, weather, weapon and shafts logged at placement are the view's."""
    hours, minutes = (int(v) for v in view["time"].split(":"))
    for name, run in runs.items():
        text = (run / "game.log").read_text(errors="replace")
        rows = re.findall(r"N7PLACE at update=100 [^\r\n]*", text)
        got = re.search(r" time=(\d+):(\d+) weather=(\S+)", rows[0]) if len(rows) == 1 else None
        need(got, f"{name}: want one 'N7PLACE at update=100' line with time and weather")
        late = (int(got[1]) * 60 + int(got[2]) - hours * 60 - minutes) % 1440
        need(late <= 2 and got[3] == "default",
             f"{name}: placed at {got[1]}:{got[2]} weather {got[3]}, the view is {view['time']} default")
        item = re.search(r" item=(\S+)", rows[0])
        need(item and item[1] == ITEMS[val], f"{name}: placed holding {item and item[1]}, want {ITEMS[val]}")
        env = re.findall(r"N7ENV update=100 [^\r\n]*?desc=(\d+) [^\r\n]*?shafts=([\d.]+)", text)
        need(sorted(d for d, _ in env) == ["0", "1"] and all(float(v) == SHAFTS for _, v in env),
             f"{name}: want both N7ENV descriptors at update=100 with shafts={SHAFTS}, got {env}")


def check_own_tags(runs, roles, frames):
    """B5: wind and presented lines only under the run's own tag."""
    for name, run in runs.items():
        text = (run / "game.log").read_text(errors="replace")
        own, other = ("R4DUMP", "R5VK collect") if roles[name] == "r4" else ("R5VK collect", "R4DUMP")
        need(f"{other} wind play=" not in text, f"{name}: has '{other} wind' lines")
        need(roles[name] == "vk" or "R5VK world presented" not in text, f"{name}: has Vulkan presentations")
        for frame in frames:
            found = len(re.findall(rf"{own} wind play={frame} ", text))
            need(found == 1, f"{name}: frame {frame} has {found} '{own} wind' lines, want 1")


def corrected_frames(limits, viewpoint):
    """The frames of `viewpoint` whose weapon pixels the limits judge against r4-fixed, or []."""
    got = {n: v["corrected_weapon_frames"] for n, v in limits["viewpoints"].items()
           if "corrected_weapon_frames" in v}
    if not got:
        return []
    need(got == {CORRECTED_VIEW: CORRECTED_FRAMES} and set(CORRECTED_FRAMES) <= set(limits["viewpoints"]
         [CORRECTED_VIEW]["frames"]),
         f"limits: corrected_weapon_frames may only be {CORRECTED_FRAMES} of {CORRECTED_VIEW}, got {got}")
    need("r4_fixed" in limits, "limits: corrected_weapon_frames without the r4_fixed shader pins")
    return CORRECTED_FRAMES if viewpoint == CORRECTED_VIEW else []


def corrected_guard(runs, records, frame, stages, weapon, corrected, limits):
    """r4-fixed is r4-a except for the light on the weapon. The whole frame: the same weapon mask, depth and
    position, and an exposure within the signed R4 repeat rule. Each scored stage, outside the weapon at a
    corrected frame and everywhere at the others: no pixel over the bound. One pixel over refuses."""
    name = check_run.R4_FIXED
    pairs = [(runs[n], records[n]) for n in ("r4-a", name)]
    other = r4_depth(*pairs[1], frame) <= limits["weapon"]["max_depth"]
    need(np.array_equal(weapon, other), f"frame {frame}: the weapon mask of r4-fixed differs from r4-a's in "
                                        f"{int((weapon ^ other).sum())} pixels")
    for role in ("depth", "position"):
        shipped, fixed = (plane(run, rec, frame, "gbuffer", role) for run, rec in pairs)
        need(shipped.shape == fixed.shape and shipped.tobytes() == fixed.tobytes(),
             f"frame {frame}: the gbuffer {role} of r4-fixed is not r4-a's")
    shipped, fixed = (r4_exposure(run, rec, frame) for run, rec in pairs)
    bound = limits["exposure"]["r4_repeat_max_relative"]
    need(abs(fixed / shipped - 1) <= bound,
         f"frame {frame}: the exposure of r4-fixed, {fixed}, is more than {bound} from r4-a's {shipped}")
    outside = ~weapon if corrected else np.ones(weapon.shape, bool)
    everywhere = np.ones(weapon.shape, bool)
    for stage in stages:
        a, b = (plane(run, rec, frame, *STAGES[stage][:2]) for run, rec in pairs)
        need(a.shape == b.shape and a.dtype == b.dtype, f"frame {frame}: r4-fixed's {stage} has another format")
        differ = (np.ascontiguousarray(a).view("u1").reshape(*weapon.shape, -1)
                  != np.ascontiguousarray(b).view("u1").reshape(*weapon.shape, -1)).any(axis=-1) & outside
        if stage == "encoded" and not corrected:
            need(not differ.any(), f"frame {frame} guard: {int(differ.sum())} pixels of encoded are not exact")
            continue
        limit = GUARD_ENCODED if stage == "encoded" else GUARD_LATE
        error = compare(colour(a), everywhere, colour(b), everywhere, limits)["error"]
        over = differ & (error > limit)
        need(not over.any(), f"frame {frame} guard: {int(over.sum())} pixels of {stage} outside the bound "
                             f"{limit}/255, largest {float(error[over].max()) if over.any() else 0:.4f}/255")


def corrected_reference(weapon, shipped, fixed):
    """shipped and fixed: (stage pictures, geometry). Weapon pixels from fixed, every other one from shipped."""
    pictures = {stage: np.where(weapon[..., None], fixed[0][stage], shipped[0][stage]) for stage in shipped[0]}
    return pictures, np.where(weapon, fixed[1], shipped[1])


def shipped_score(diffs, classes, limits, ratios, max_bias, where):
    """One stage against R4 as shipped, with the signed gates of the run. It decides nothing."""
    problems = []
    got = gate_stage(problems, where, diffs, classes, limits, ratios, max_bias, True, True)
    return got, {"weapon_bad_ratio": float(got["weapon"]["bad_ratio"]),
                 "frame_bad_ratio": float(got["frame"]["bad_ratio"]),
                 "verdict": SHIPPED_VERDICTS[bool(problems)], "problems": problems}


def detection(failures, name, moved, per_frame, size, rule, against=""):
    """A fault is found: enough pixels turned bad, mostly that way round, and on each of its frames."""
    worse, better = moved
    if worse < max(rule["min_good_to_bad"], size) or worse < rule["min_good_to_bad_per_bad_to_good"] * better:
        failures.append(f"fault {name} not detected{against}: {worse} good to bad, {better} bad to good")
    if per_frame is not None and min(per_frame, default=0) < rule["min_good_to_bad"]:
        failures.append(f"fault {name} not detected on each of its frames{against}: {per_frame} good to bad, "
                        f"need {rule['min_good_to_bad']}")


def check_record(record, path, limits):
    """The whole blind record, for every reader: all five views and Val, the signed frames, the exact
    runs, today's limits and scorer, and each run's log and seal as they are now."""
    need(record["limits_sha256"] == hashlib.sha256(path.read_bytes()).hexdigest(),
         "--blind: written under another limits file")
    need(record["scorer_sha256"] == digest(), "--blind: written by another scorer")
    keys = {*VIEWS, "day val"}
    need(set(record["runs"]) == keys == set(record["frames"]),
         f"blind record: want {sorted(keys)}, it has {sorted(record['runs'])}")
    folders = {}
    for key, runs in record["runs"].items():
        view = key.split()[0]
        signed = limits["viewpoints"][view]["frames"]
        need(len(signed) == 4 and record["frames"][key] == signed,
             f"blind record {key}: frames {record['frames'][key]}, the limits sign {signed}")
        want = {"r4-a", "r4-b", "sunless", "nograss", "vk"} | ({"noemissive"} if view == "lamp" else set())
        if corrected_frames(limits, view) and key == view:
            want.add(check_run.R4_FIXED)
        need(set(runs) == want, f"blind record {key}: want the runs {sorted(want)}, it has {sorted(runs)}")
        for name, run in runs.items():
            folder = Path(run["path"])
            resolved = folder.resolve()
            need(resolved not in folders, "blind record: one run folder is given twice")
            need(v6_seal.sha(folder / "game.log") == run["log_sha256"],
                 f"blind record {key}: {name} is not the run it was written from (game.log)")
            role = "r4" if name in R4_RUNS else "vk"
            digest_now = v6_seal.verify(folder, limits, role=role, frames=signed, name=name)
            need(digest_now == run["seal_sha256"],
                 f"blind record {key}: {name} is not the run it was written from (seal.json)")
            folders[resolved] = digest_now
    return folders


def check_blind(args, runs, limits):
    """B1: no Vulkan colour is read before the six blind checks and the lamp R4 highlight repeat passed."""
    need(args.blind, "V6 scores Vulkan only with --blind, the record v6_freeze.py blind writes")
    data = args.blind.read_bytes()
    record = json.loads(data)
    verified = check_record(record, args.limits, limits)
    for name, want in record["runs"][f"{args.viewpoint}{' val' if args.val else ''}"].items():
        need(name in runs and runs[name].resolve() == Path(want["path"]).resolve(),
             f"--blind: {name} is not the run the blind check read")
    return hashlib.sha256(data).hexdigest(), verified


def score(args):
    path = args.limits or LIMITS
    limits = json.loads(path.read_text())
    if args.limits:
        args.limits_file = {"path": str(path.resolve()), "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}
    need(limits.get("status") == "approved" and limits.get("approver"), "limits are not approved")
    view = limits["viewpoints"][args.viewpoint]
    v6 = "day" in limits["viewpoints"]
    val = args.val
    if val:  # R4 a and b, vk and vk-b, the day gates: no control, no fault
        need(v6 and args.viewpoint == "day", "--val is the PM comparison of V6's day view")
        need(not args.control and not args.fault, "--val takes no control or fault run")
        need(set(view["faults"]) == set(VAL_MISSING) - {"control"} and view.get("control"),
             f"--val: the day view must lack exactly {VAL_MISSING}")
        view = {**view, "shared_fault": False}
    check_sizes(view)
    if v6:
        need(any("self_lit" in v["min_class_pixels"] for v in limits["viewpoints"].values()),
             "limits: no view gates self_lit")
        need(view["min_class_pixels"].get("self_lit", MIN_SELF_LIT) >= MIN_SELF_LIT,
             f"limits: the self_lit minimum is below {MIN_SELF_LIT}")
        key = "val_r4_empty_entries" if val else "r4_empty_entries"
        need(key in view, f"limits: {key} is missing (null until measured on the final R4 runs)")
        view = {**view, "r4_empty_entries": view[key]}
    stages = view.get("stages", limits["stages"])
    frames = view["frames"]
    need(view.get("before_exposure_settles") or min(frames) >= limits["first_frame"],
         f"frames before {limits['first_frame']}: the exposure has not settled")

    shared = shared_fault(view, frames, v6) if view.get("shared_fault") else None

    empty = r4_empty(view, frames)
    replay_set = "v6" if v6 else "v5"
    runs = {"r4-a": args.r4_a, "r4-b": args.r4_b, "sunless": args.sunless, "nograss": args.nograss, "vk": args.vk}
    if "self_lit" in view["min_class_pixels"]:
        need(args.noemissive, "self_lit needs --noemissive, the R4 run with -r4_no_emissive")
        runs["noemissive"] = args.noemissive
    else:
        need(not args.noemissive, f"--noemissive: {args.viewpoint} does not gate self_lit")
    corrected = corrected_frames(limits, args.viewpoint) if v6 and not val else []
    if corrected:
        need(args.r4_fixed, f"{args.viewpoint} needs --r4-fixed, the R4 run with one corrected line")
        runs[check_run.R4_FIXED] = args.r4_fixed
    else:
        need(not args.r4_fixed, f"--r4-fixed: the limits correct no weapon frame of {args.viewpoint}")
    faults = dict(args.fault or [])
    need(len(faults) == len(args.fault or []), "--fault names one fault twice")
    need(set(faults) <= set(view["faults"]), f"unknown fault for {args.viewpoint}: {set(faults) - set(view['faults'])}")
    if not args.r4_only:
        need(args.vk_b, "--vk-b is required: the Vulkan repeat must be byte-identical")
        runs.update({"vk-b": args.vk_b, **{f"fault-{n}": p for n, p in faults.items()}})
        if args.control:
            need(view.get("control"), f"{args.viewpoint} takes no control run")
            runs["control"] = args.control
        if shared and (args.control or faults):
            need(args.control and shared[0] in faults and faults[shared[0]].resolve() == args.control.resolve(),
                 f"shared fault: --control and --fault {shared[0]}= must name the same run")

    # A repeat read from the same folder proves nothing; only the shared run is control and fault at once.
    seen = {}
    for name, run in runs.items():
        need(not (run / "failed.txt").exists(), f"{name}: the run has failed.txt")
        other = seen.setdefault(run.resolve(), name)
        need(other == name or bool(shared) and {other, name} == {"control", f"fault-{shared[0]}"},
             f"{name}: the same folder as {other}")
    roles = {name: "r4" if name in R4_RUNS else "vk" for name in runs}

    # Before anything else is read from a run.
    seals, verified, blind_sha = {}, {}, None
    if v6:
        if not args.r4_only:
            blind_sha, verified = check_blind(args, runs, limits)
        for name, run in runs.items():
            folder = run.resolve()
            if folder not in verified:
                verified[folder] = v6_seal.verify(run, limits, role=roles[name], frames=frames, name=name)
            seals[name] = verified[folder]
        check_census(path, view, frames, args.viewpoint)
        if "water" in view["min_class_pixels"]:
            args.level_sha256 = pin(view, "level_sha256")

    base = v3.hashes(args.r4_a)
    if view.get("placed", args.viewpoint in PLACED):
        need(base.get("script"), "r4-a: hashes.json lacks the placement script")
    wind = v4.wind(args.r4_a)
    pinned, older = release_exe(limits), limits.get("reused_r4_exe_sha256", "").lower()
    need(pinned is None or base["exe"].lower() == pinned, "r4-a: not the frozen exe")
    reused = set()
    for name, run in runs.items():
        check_exit(run, name)
        try:  # the replay ran to its end, collection never refused, every play frame was presented
            renderer = check_run.check(run, check_run.PLAY_FRAMES[replay_set][args.viewpoint], frames,
                            dry=view.get("dry_weather", False),
                            off_allowed=name in limits.get("validation_off", []),
                            placed=replay_set == "v6",
                            shaders=(limits, args.viewpoint, name) if v6 else None)
        except check_run.Refused as e:
            raise Bad(f"{name}: {e}")
        need(renderer == roles[name], f"{name}: its command line says renderer {renderer}, want {roles[name]}")
        check_drawn(run, name, frames)
        text = (run / "game.log").read_text(encoding="utf-8", errors="replace")
        for frame in frames:
            found = len([p for p, _ in v4.WIND.findall(text) if p == str(frame)])
            need(v6 or found <= 1, f"{name}: frame {frame} has {found} wind lines, want 1")
        got = v3.hashes(run)
        need(got.get("script") == base.get("script"), f"{name}: the placement script differs from r4-a")
        if pinned and older and name in ("r4-b", "sunless", "nograss") and got["exe"].lower() == older != pinned:
            reused.add(name)
        else:
            need(got["exe"] == base["exe"], f"{name}: exe differs from r4-a")
        for key in ("imr", "sav") + (() if name == "sunless" else ("ltx",)):
            need(got[key] == base[key], f"{name}: {key} differs from r4-a")
        other = v4.wind(run)
        for frame in frames:
            need(str(frame) in wind and other.get(str(frame)) == wind[str(frame)],
                 f"{name}: wind of frame {frame} is missing or differs from r4-a")
        if name.startswith(("vk", "fault-")) or name == "control":
            expected = {"OGSR_VK_WORLD_CAPTURE": ".+"}
            if shared and name in ("control", f"fault-{shared[0]}"):
                expected["OGSR_VK_V5_FAULT"] = re.escape(shared[0])
                expected["OGSR_VK_V5_FAULT_FROM"] = str(view["fault_from"])
                check_fault_log(run, name, shared[2], shared[3], shared[0] if v6 else None)
            elif name == "fault-no_grass":
                expected["OGSR_VK_NO_GRASS"] = "1"
            elif name.startswith("fault-"):
                expected["OGSR_VK_V5_FAULT"] = re.escape(name[len("fault-"):])
            v3.check_switches(run, name, expected)
            v3.check_late_bones(run, name, frames)
            check_capture_log(run, name, frames)
        else:
            v3.check_switches(run, name, {})

    tags = {name: "R4DUMP" if roles[name] == "r4" else "R5VK" for name in runs}
    lenses = {name: {f: lens_line((run / "game.log").read_text(errors="replace"), name, tags[name], f)
                     for f in frames} for name, run in runs.items()}
    if v6:
        check_pins(path, runs, limits, view, val)
        check_modules(runs, limits)  # the blind check too: a wrong module picks the tree and light masks
        check_placement(runs, view, val)
        check_vk_rows(runs, roles, frames)
        check_own_tags(runs, roles, frames)
        check_hud(runs, roles, frames, pin(limits, "val_weapon_texture" if val else "weapon_texture"),
                  "pm" if val else "st")

    if reused:  # before any picture is compared
        need("r4-b" in reused, f"{sorted(reused)} use the older exe, so r4-b must be its run too")
        same_dumps(args.r4_a, args.r4_b)

    counts = {"r4-a": draw_counts(args.r4_a, "r4-a", frames), "r4-b": draw_counts(args.r4_b, "r4-b", frames)}
    if not args.r4_only:
        if not v6:
            check_modules(runs, limits)
        counts.update({n: draw_counts(runs[n], n, frames) for n in ("vk", "vk-b")})
    if v6:  # every run; the shared one once, under its fault name
        same = shared and f"fault-{shared[0]}" in runs
        counts = {name: draw_counts(run, name, frames, tags[name]) for name, run in runs.items()
                  if not (same and name == "control")}

    records = {name: manifest(run) for name, run in runs.items() if name in R4_RUNS}
    failures, report_frames, prepared, totals = [], {}, {}, {}
    control_totals, fault_totals = {}, {}  # shared fault: the class sizes of each pair of frames
    lit_control = {}
    shipped = {}  # corrected frames: (pictures, geometry) of r4-a, R4 as shipped
    for frame in frames:
        shape = r4_depth(args.r4_a, records["r4-a"], frame).shape
        matrix = np.array(records["r4-a"][(frame, "gbuffer", "depth")]["view_projection"], np.float32)
        for name in [n for n in records if n != "r4-a"]:
            v3.check_matrix(matrix, np.array(records[name][(frame, "gbuffer", "depth")]["view_projection"],
                                             np.float32), f"{name} frame {frame}")
        v3.check_matrix(matrix, v3.read(args.vk / "l" / f"f{frame}" / "main.vp", "<f4", (16,)), f"Vulkan {frame}")
        classes, geometry, weapon = classes_of(args, view, limits, frame, runs, records, shape)
        for name, mask in classes.items():
            totals[name] = totals.get(name, 0) + int(mask.sum())
            if shared or val or v6:
                part = control_totals if frame in frames[:2] else fault_totals
                part[name] = part.get(name, 0) + int(mask.sum())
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
        if v6 and "self_lit" in view["min_class_pixels"]:
            run, rec = runs["noemissive"], records["noemissive"]
            off = (r4_planes(run, rec, frame, ["encoded"])["encoded"],
                   plane(run, rec, frame, "gbuffer", "position")[..., 2] != 0)
            got = lit_control[str(frame)] = self_lit_control(
                (ref["encoded"], geometry), off, (repeat["encoded"], repeat_geometry), classes, limits)
            if got != {"noemissive": "failed", "r4_b": "passed"}:
                failures.append(f"frame {frame} self_lit negative control: want noemissive failed and r4_b passed, "
                                f"got {got}")
        if corrected:  # every frame of the view is guarded, before any Vulkan colour is read
            corrected_guard(runs, records, frame, stages, weapon, frame in corrected, limits)
        if frame in corrected:
            run, rec = runs[check_run.R4_FIXED], records[check_run.R4_FIXED]
            shipped[frame] = ref, geometry
            ref, geometry = corrected_reference(weapon, shipped[frame], (
                r4_planes(run, rec, frame, stages), plane(run, rec, frame, "gbuffer", "position")[..., 2] != 0))
        prepared[frame] = (ref, classes, geometry, weapon, exposure, shape)
    for name, got in lenses.items():
        for frame in frames:
            if v6 and got[frame] != lenses["r4-a"][frame]:
                failures.append(f"frame {frame} lens entries of {name} differ from r4-a: {got[frame]}")
    if empty:  # the table holds only if these R4 runs have the lists it was measured on
        # A particle can carry a lens shader (both are data), so where a kind has lens entries and empty
        # entries in one frame, one entry could be taken out twice.
        for frame in frames:
            for lens, kind in LENS.items():
                need(not (empty[frame]["empty"][kind] and counts["r4-a"][frame][lens]),
                     f"frame {frame} {kind} has lens entries and empty entries: one could be taken out twice")
        for name in ("r4-a", "r4-b"):
            for frame in frames:
                differ = {k: (counts[name][frame][k], empty[frame]["raw"][k]) for k in KINDS
                          if counts[name][frame][k] != empty[frame]["raw"][k]}
                if differ:
                    failures.append(f"frame {frame} raw R4 counts of {name} differ from the measured table "
                                    f"(this run, table): {differ}")
    for name, got in counts.items():
        for frame in frames:
            a, b = counts["r4-a"][frame], got[frame]
            # R4's counts include the lens and entries that draw nothing, the module's do not: take both
            # out of the R4 side only.
            nothing = empty[frame]["empty"] if empty else dict.fromkeys(KINDS, 0)
            drawn = lambda c, r4: {k: c[k] - (nothing[k] if r4 else 0)
                                   - sum(c[n] for n, kind in LENS.items() if r4 and kind == k) for k in KINDS}
            left, right = drawn(a, True), drawn(b, roles[name] == "r4")
            fault = name.removeprefix("fault-")
            fewer = FEWER.get(fault, set()) if v6 and (name == "noemissive" or shared and frame in shared[3]) else set()
            differ = {k: (left[k], right[k]) for k in KINDS
                      if left[k] != right[k] and not (k in fewer and right[k] < left[k])}
            differ.update({k: (a[k], b[k]) for k in LENS if a[k] != b[k]})
            if differ:
                failures.append(f"frame {frame} draw counts of {name} differ from r4-a (R4, this run): {differ}")
    not_covered = [k for k in KINDS if not any(c[f][k] for c in counts.values() for f in frames)]
    ratios = {n: limits["r4_repeat_max_bad_ratio"] for n in totals}
    over = {"r4_repeat": gate_pooled(failures, "r4_repeat", report_frames, stages, ratios, limits["max_bias_255"])}
    pairs = [(totals, "all frames")]
    if shared:
        pairs = [(control_totals, "the control frames")]
    elif val:  # the PM comparison: the day minimums on F1 F2 and on F3 F4 alike
        pairs = [(control_totals, "F1 and F2"), (fault_totals, "F3 and F4")]
    for name, need_pixels in view["min_class_pixels"].items():
        halves = [(control_totals, "F1 and F2"), (fault_totals, "F3 and F4")]
        for got, where in halves if v6 and name == "self_lit" else pairs:
            if got.get(name, 0) < need_pixels:
                failures.append(f"only {got.get(name, 0)} {name} pixels over {where}, need {need_pixels}")
    sizes = {}
    if shared:
        kind, need_pixels = shared[1]["class"], shared[1]["min_pixels"]
        if kind and v6:  # M08: a share of the R4 class on the fault frames, never below the floor
            need_pixels = sizes[shared[0]] = fault_size(kind, fault_totals.get(kind, 0))
        if kind and v6:  # the class must be large enough that the floor is its share, not more
            need_pixels = math.ceil(MIN_FAULT / FAULT_SHARE[kind])
        if kind and fault_totals.get(kind, 0) < need_pixels:
            failures.append(f"only {fault_totals.get(kind, 0)} {kind} pixels over the fault frames, need {need_pixels}")

    # Runs the criteria allow without the layer: reported as such, never as zero messages.
    foliage = {f"{frame} {side} {stage} {name}": got["bad_ratio"]
               for frame, entry in report_frames.items() for side in ("r4_repeat", "vk") if side in entry
               for stage, stats in entry[side].items() for name in ("trees", "grass")
               if (got := stats.get(name)) and got["bad_ratio"] > 0.02}
    off = sorted(name for name in limits.get("validation_off", []) if name in runs and check_run.validation_off(
        re.search(r"CommandLine: .*", (runs[name] / "game.log").read_text(errors="replace"))[0]))
    report = {"viewpoint": args.viewpoint, "validation_off": off, "limits": limits, "frames": report_frames, "class_pixels": totals,
              "draw_counts": counts, "r4_empty_entries": empty, "older_exe_runs": sorted(reused), "not_covered": not_covered, "over_frames": over, "failures": failures,
              "scorer_sha256": digest(), "foliage_above_2pct": foliage, "fault_sizes": sizes,
              "val": val, "self_lit_control": lit_control, "runs": {name: {"path": str(run.resolve()), "log_sha256": hashlib.sha256(
                  (run / "game.log").read_bytes()).hexdigest(),
                  **({"seal_sha256": seals[name]} if v6 else {})} for name, run in runs.items()}}
    if blind_sha:
        report["blind_sha256"] = blind_sha
    if corrected:
        report["r4_with_one_corrected_line"] = {"frames": corrected, "pixels": "weapon, by depth"}
    if args.r4_only or failures:
        report["vulkan_scored"] = False
        report["status"] = "gate_failed" if failures else "gate_passed"
        return report

    moved = {name: [0, 0] for name in faults}
    per_frame = {name: [] for name in faults}  # good to bad
    if "self_lit" in view["min_class_pixels"]:  # reported beside the class, not the class
        report["vk_accum_alpha_pixels"] = {
            str(f): int((v3.read(args.vk / "m" / f"f{f}" / "main.accum.raw", "<f2",
                                 prepared[f][5] + (4,))[..., 3] != 0).sum()) for f in frames}
    outside = {name: [0, 0] for name in faults}
    control_failed = False
    # The same fault counts against R4 as shipped, where the reference is corrected.
    moved_shipped = {name: [0, 0] for name in faults}
    per_frame_shipped = {name: [] for name in faults}
    as_shipped = {}
    for frame in frames:
        ref, classes, geometry, weapon, exposure, shape = prepared[frame]
        entry = report_frames[str(frame)]
        got = vk_planes(args.vk, frame, stages, shape)
        vk_geometry = v3.read(args.vk / "m" / f"f{frame}" / "main.position.raw", "<f2", shape + (4,))[..., 2] != 0
        depth = v3.read(args.vk / "m" / f"f{frame}" / "main.depth.raw", "<f4", shape)
        drawn = depth <= limits["weapon"]["max_depth"]
        mismatch = int((drawn ^ weapon).sum()) / max(int(weapon.sum()), 1)
        entry["weapon_coverage_mismatch"] = mismatch
        if mismatch > limits["weapon"]["max_coverage_mismatch"]:
            failures.append(f"frame {frame} weapon coverage: {mismatch:.5f} of R4's weapon pixels differ")
        diffs = {}
        entry["vk"] = {}
        for stage in stages:
            diffs[stage] = compare(ref[stage], geometry, got[stage], vk_geometry, limits)
            entry["vk"][stage] = gate_stage(failures, f"frame {frame} Vulkan {stage}", diffs[stage], classes, limits,
                                            limits["max_bad_ratio"], limits["max_bias_255"], True, v6)
        diffs_shipped = diffs
        if corrected:
            plain, plain_geometry = shipped.get(frame, (ref, geometry))
            diffs_shipped, entry["vk_as_shipped"] = {}, {}
            for stage in stages:
                diffs_shipped[stage] = compare(plain[stage], plain_geometry, got[stage], vk_geometry, limits)
                entry["vk_as_shipped"][stage], row = shipped_score(
                    diffs_shipped[stage], classes, limits, limits["max_bad_ratio"], limits["max_bias_255"],
                    f"frame {frame} Vulkan against R4 as shipped {stage}")
                if frame in corrected:
                    as_shipped.setdefault(str(frame), {})[stage] = row
        if "toned" in stages:
            mine = entry["exposure"]["vk"] = vk_exposure(args.vk, frame)
            if not abs(mine / exposure - 1) <= limits["exposure"]["max_relative"]:
                failures.append(f"frame {frame} exposure {mine} against R4 {exposure}")
        differs = v4.differing_files(args.vk, args.vk_b, frame)
        entry["vk_repeat_differs"] = differs
        if differs:
            failures.append(f"frame {frame} Vulkan repeat differs: {', '.join(differs)}")
        for name, run in faults.items():
            if shared and frame not in shared[3]:
                continue
            stage = view["faults"][name]["stage"]
            v3.check_matrix(np.array(records["r4-a"][(frame, "gbuffer", "depth")]["view_projection"], np.float32),
                            v3.read(run / "l" / f"f{frame}" / "main.vp", "<f4", (16,)), f"{name} frame {frame}")
            faulted = vk_planes(run, frame, stages[:stages.index(stage) + 1], shape)
            position = v3.read(run / "m" / f"f{frame}" / "main.position.raw", "<f2", shape + (4,))
            other = compare(ref[stage], geometry, faulted[stage], position[..., 2] != 0, limits)
            worse = ~diffs[stage]["bad"] & other["bad"]
            better = diffs[stage]["bad"] & ~other["bad"]
            kind = view["faults"][name].get("class") if v6 else None
            inside = classes[kind] if kind else np.ones(shape, bool)  # V6: a classed fault counts in its class
            per_frame[name].append(int((worse & inside).sum()))
            if corrected:
                plain, plain_geometry = shipped.get(frame, (ref, geometry))
                other = compare(plain[stage], plain_geometry, faulted[stage], position[..., 2] != 0, limits)
                found = ~diffs_shipped[stage]["bad"] & other["bad"]
                lost = diffs_shipped[stage]["bad"] & ~other["bad"]
                per_frame_shipped[name].append(int((found & inside).sum()))
                moved_shipped[name][0] += int((found & inside).sum())
                moved_shipped[name][1] += int((lost & inside).sum())
            for count, mask in ((moved[name], inside), (outside[name], ~inside)):
                count[0] += int((worse & mask).sum())
                count[1] += int((better & mask).sum())
            # A fault of one stage must leave every earlier stage as it was.
            for earlier in stages[:stages.index(stage)]:
                if v6:
                    file = Path("m") / f"f{frame}" / STAGES[earlier][2]
                    changed = not filecmp.cmp(run / file, args.vk / file, shallow=False)
                else:
                    changed = not np.array_equal(faulted[earlier], got[earlier])
                if changed:
                    failures.append(f"fault {name} frame {frame}: it already changes {earlier}, before {stage}")
        if "control" in runs and (not shared or frame in shared[2]):
            differs = v4.differing_files(args.vk, args.control, frame)
            entry["control_differs"] = differs
            if differs:
                control_failed = True
                failures.append(f"frame {frame} test DLL without a fault differs from vk: {', '.join(differs)}")
    over["vk"] = gate_pooled(failures, "vk", report_frames, stages, limits["max_bad_ratio"], limits["max_bias_255"])
    rule = limits["fault"]
    report["foliage_above_2pct"].update(
        {f"{frame} vk {stage} {name}": got["bad_ratio"] for frame, entry in report_frames.items()
         for stage, stats in entry["vk"].items() for name in ("trees", "grass")
         if (got := stats.get(name)) and got["bad_ratio"] > 0.02})
    report["faults"] = {}
    for name, (worse, better) in moved.items():
        if shared and control_failed:
            report["faults"][name] = {"void": "the control part of the shared run failed"}
            failures.append(f"fault {name} does not count: the control part of its run failed")
            continue
        report["faults"][name] = {"good_to_bad": worse, "bad_to_good": better}
        if v6 and view["faults"][name].get("class"):
            report["faults"][name]["outside_class"] = dict(zip(("good_to_bad", "bad_to_good"), outside[name]))
        if v6:  # each fault frame on its own, on top of the pooled rule
            report["faults"][name]["good_to_bad_per_frame"] = per_frame[name]
        detection(failures, name, moved[name], per_frame[name] if v6 else None, sizes.get(name, 0), rule,
                  " against R4 with one corrected line" if corrected else "")
        if corrected:  # found under both references, on the signed minimums
            report["faults"][name]["against_r4_as_shipped"] = {
                "good_to_bad": moved_shipped[name][0], "bad_to_good": moved_shipped[name][1],
                "good_to_bad_per_frame": per_frame_shipped[name]}
            detection(failures, name, moved_shipped[name], per_frame_shipped[name], sizes.get(name, 0), rule,
                      " against R4 as shipped")
    if corrected:
        # Printed and stored beside the result; it gates nothing and is never a pass of the run.
        pooled_problems = []
        pooled = gate_pooled(pooled_problems, "vk_as_shipped", report_frames, stages, limits["max_bad_ratio"],
                             limits["max_bias_255"])
        need(set(as_shipped) == {str(f) for f in corrected} and all(set(v) == set(stages) for v in as_shipped.values()),
             "the score against R4 as shipped is missing for a corrected frame or stage")
        rows = [r for v in as_shipped.values() for r in v.values()]
        failed = pooled_problems or any(r["verdict"] != SHIPPED_VERDICTS[0] for r in rows)
        report["r4_as_shipped"] = {"gates_the_run": False, "weapon_limit": limits["max_bad_ratio"]["weapon"],
                                   "frames": as_shipped, "pooled": pooled, "pooled_problems": pooled_problems,
                                   "verdict": SHIPPED_VERDICTS[bool(failed)]}
        for frame, by_stage in as_shipped.items():
            for stage, row in by_stage.items():
                print(f"R4 as shipped (not gating), frame {frame} {stage}: weapon bad ratio "
                      f"{row['weapon_bad_ratio']:.3%}, {row['verdict']}", file=sys.stderr)
    missing = sorted(set(view["faults"]) - set(faults))
    report["not_run"] = missing + (["control"] if view.get("control") and not args.control else [])
    report["vulkan_scored"] = True
    passed = "gate_passed"
    if val:
        need(report["not_run"] == VAL_MISSING, f"--val: missing {report['not_run']}, want exactly {VAL_MISSING}")
        passed = "comparison passed, no control or fault run"
    report["status"] = "gate_failed" if failures else "incomplete" if report["not_run"] and not val else passed
    return report


def self_lit_control(a, off, b, classes, limits):
    """The class's negative control, from R4 alone: the no-emissive picture in the Vulkan picture's place
    must fail self_lit, the R4 repeat there must pass. a, off, b: (encoded colour, geometry) of r4-a,
    r4-noemissive, r4-b. A class with no pixels "passes", so it is refused."""
    got = {}
    for name, (picture, geometry) in (("noemissive", off), ("r4_b", b)):
        problems = []
        gate_stage(problems, name, compare(a[0], a[1], picture, geometry, limits), {"self_lit": classes["self_lit"]},
                   limits, limits["max_bad_ratio"], limits["max_bias_255"], False)
        got[name] = "failed" if problems else "passed"
    return got


def fault_argument(text):
    name, _, folder = text.partition("=")
    if not folder:
        raise argparse.ArgumentTypeError("want name=run_folder")
    return name, Path(folder)


def drop_output(argv):
    """A refusal must not leave an earlier report: the --out file goes before any check can return."""
    before = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    before.add_argument("--out", type=Path, action="append", default=[])
    for path in before.parse_known_args(argv)[0].out:
        path.unlink(missing_ok=True)


class Once(argparse.Action):
    def __call__(self, parser, namespace, values, option_string=None):
        if getattr(namespace, self.dest) is not None:
            parser.error(f"{option_string} given twice")
        setattr(namespace, self.dest, values)


def main(argv=None):
    drop_output(argv)
    p = argparse.ArgumentParser(description=__doc__, allow_abbrev=False,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    views = ("stock", "torch", "pond", "fire", "shots", "sun")
    before = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    before.add_argument("--limits", type=Path)
    given = before.parse_known_args(argv)[0].limits
    if given:
        try:
            views = tuple(json.loads(given.read_text())["viewpoints"])
        except (OSError, ValueError, KeyError, TypeError) as error:
            print(f"refused: {given}: {error}", file=sys.stderr)
            return 2
    p.add_argument("--limits", type=Path, help="limits file other than v5_r4_limits.json")
    p.add_argument("--viewpoint", required=True, choices=views)
    for flag in ("--r4-a", "--r4-b", "--sunless", "--nograss", "--vk"):
        p.add_argument(flag, type=Path, required=True)
    p.add_argument("--vk-b", type=Path)
    p.add_argument("--noemissive", type=Path, help="V6, the view that gates self_lit: R4 with -r4_no_emissive")
    p.add_argument("--r4-fixed", type=Path, action=Once,
                   help="V6 shots: R4 with one corrected line in accum_base.ps")
    p.add_argument("--control", type=Path, action=Once, help="test DLL with no fault set: stock, pond, fire, shots, sun")
    p.add_argument("--fault", type=fault_argument, action="append", help="name=run folder")
    p.add_argument("--level", help="level.geom, pond only")
    p.add_argument("--draw-logs", nargs="+", help="game logs with LEVELFORWARDDRAW rows, pond only")
    p.add_argument("--r4-only", action="store_true")
    p.add_argument("--blind", type=Path, help="V6, full score: the record of v6_freeze.py blind")
    p.add_argument("--val", action="store_true", help="V6 day only: the PM weapon comparison")
    p.add_argument("--out", type=Path)
    args = p.parse_args(argv)
    try:
        report = score(args)
        if args.limits:
            report["limits_file"] = args.limits_file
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
