"""Verify N4.2 unlit static Cordon surface pairs (R4 vs Vulkan).

Mistral Large 4 (mistral-large-4-0), December 2026. CPU only. Reuses the
N3 live helpers from check_live_cordon.py (read_run / agreement / route /
packed draws) and the capture primitives from check_world_planes.py.
N6 rigid capture support (load_capture rigid=) and N6.2 skin capture
support (load_capture skin=) by MiMo-V2.6-Pro (Xiaomi, T3 Code); N6.3
hands capture support (load_capture hands=) by MiMo-V2.6-Pro (Xiaomi,
T3 Code). N4.2 surface authorship unchanged.

Checks, fail closed with no silent threshold:
- Both run folders parse through check_live_cordon.read_run (1901 ordered
  CORDONLIVE frames, route validation, clocks, packed draw receipts) and
  agree exactly via agreement().
- Dense LEVELMAT bind rows in both game.log files match the independent
  surface model from the raw level (level_texture.py contract): exact
  shader order, kinds, six canonical image ids, alphaRef; terrain scale
  must be exactly 144 on both sides, nonterrain exactly 1; invalid image
  ids, wrong scale, missing terrain/base coverage all reject.
- Ten sampled captures (world/f<i>) per side with the same file set
  main.issued, main.id.raw, main.depth.raw, main.color.raw. Receipts, id
  and depth must be byte-exact across the pair; any pixel change rejects.
  main.color.raw is now RGBA8 rendered color: alpha 255 on foreground,
  transparent black clear on background, diagnostic kind=0 magenta.
  Color delta metrics (changed pixels, max/mean absolute channel delta)
  and the exact comparison are reported per sample, plus drawn and visible
  material-kind counts and all diagnostic material draws per sample.

Usage:
    python -B check_surface_cordon.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER
"""

from collections import Counter
from pathlib import Path
import argparse
import hashlib
import json
import re
import struct
import sys

import numpy as np

# Sibling checkers resolve from this file's own directory (sys.path[0] when run
# as a script) or from PYTHONPATH; never from the caller's cwd.

from check_static_world import ROOT, level_catalog, require, sha
from check_world_planes import (
    DEPTH_CLEAR,
    ParsedCapture,
    lstat_regular_file,
    parse_issued,
    scan_capture_dir,
)
from check_live_cordon import (
    ROUTE,
    SAMPLES,
    agreement,
    check_rows,
    read_run,
    route,
)

sys.path.insert(0, str(ROOT / "tools/renderer_research/level_texture"))
import level_texture

WIDTH, HEIGHT = 2560, 1440
TERRAIN_SCALE = 144.0
MAGENTA = (255, 0, 255, 255)  # RGBA8 diagnostic kind=0
CAPTURE_FILES = ("main.issued", "main.id.raw", "main.color.raw", "main.depth.raw")
# N6 M1 rigid ids: the high bit marks a rigid draw id whose low 31 bits are a
# draw ordinal into main.rigid (ogsr_engine/Include/level_rigid.h), never a
# static visual id. Size-before-read cap for main.rigid receipts.
RIGID_ID_FLAG = 0x80000000
RIGID_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate rigid dump
# N6 M2 skin ids: 0xc0000000 | ordinal (level_skin.h), a namespace above the
# rigid flag. Size-before-read cap for main.skin receipts.
SKIN_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate skin dump
# N6.3 hands ids: 0xe0000000 | ordinal (level_hands.h), a namespace above the
# skin flag. Size-before-read cap for main.hands receipts (the same frozen
# level_skin::receipt grammar, so the same cap).
HANDS_MAX_BYTES = 1 << 28  # 256 MiB, far above any legitimate hands dump
BIND_RE = re.compile(
    r"(\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\S+) (\S+)")


def bind_rows(text, label):
    """Extract and strictly parse every LEVELMAT bind row from a game log."""
    rows = []
    for i, line in enumerate(text.splitlines()):
        if "LEVELMAT" not in line:
            continue
        require("LEVELMAT bind " in line, f"{label}: stray LEVELMAT line at {i}")
        match = BIND_RE.fullmatch(line[line.index("LEVELMAT bind ") + len("LEVELMAT bind "):])
        require(match, f"{label}: malformed LEVELMAT bind at {i}")
        shader, kind, base, mask, r, g, b, a, scale, alpha = match.groups()
        require(all(int(x) >= 0 for x in (shader, kind, base, mask, r, g, b, a)),
                f"{label}: negative LEVELMAT field at {i}")
        rows.append(dict(shader=int(shader), kind=int(kind), base=int(base), mask=int(mask),
                         r=int(r), g=int(g), b=int(b), a=int(a), scale=scale, alphaRef=alpha))
    return rows


def check_binds(raw, text, label, foliage=False):
    """Validate dense LEVELMAT bind rows against the independent surface model.

    Terrain scale must be exactly 144 (%.9g) on this side; nonterrain
    exactly 1; slots must be canonical dense image ids; terrain and base
    kinds must both be covered. With foliage=True the surface model also
    resolves the flora/def_objects_lod families as Base (N4.3 contract B);
    the default keeps the strict N4.2 behaviour unchanged.
    """
    shader_count, entries = level_texture.parse_shader_entries(raw)
    ltx = raw / "shaders.ltx"
    require(ltx.is_file(), f"{label}: missing pinned shaders.ltx in {raw}")
    model = level_texture.build_surface_model(
        shader_count, entries, level_texture.parse_shaders_ltx(ltx), foliage=foliage)
    names = model["names"]
    rows = bind_rows(text, label)
    require(len(rows) == len(model["binds"]),
            f"{label}: LEVELMAT bind count {len(rows)} != {len(model['binds'])}")
    terrain_scale_by_base, kinds = {}, Counter()
    for row, exp in zip(rows, model["binds"]):
        sid = row["shader"]
        require(sid == exp["shader"], f"{label}: bind order at {sid} != {exp['shader']}")
        require(row["kind"] == exp["kind"], f"{label}: bind {sid} kind mismatch")
        for key in ("base", "mask", "r", "g", "b", "a"):
            require(0 <= row[key] < len(names),
                    f"{label}: bind {sid} {key} image id {row[key]} out of range")
            require(row[key] == exp[key], f"{label}: bind {sid} {key} slot mismatch")
        require(re.fullmatch(r"-?[0-9]+(\.[0-9]+)?([eE][-+]?[0-9]+)?", row["scale"]),
                f"{label}: bind {sid} malformed scale {row['scale']!r}")
        if exp["scale"] is not None:
            require(row["scale"] == level_texture.format_g9(1.0),
                    f"{label}: bind {sid} nonterrain scale must be exactly 1")
        else:
            require(row["scale"] == level_texture.format_g9(TERRAIN_SCALE),
                    f"{label}: bind {sid} terrain scale must be exactly 144, got {row['scale']!r}")
            prev = terrain_scale_by_base.setdefault(exp["base"], row["scale"])
            require(prev == row["scale"],
                    f"{label}: bind {sid} terrain scale disagrees for base {exp['base']}")
        require(row["alphaRef"] == level_texture.format_g9(exp["alphaRef"]),
                f"{label}: bind {sid} alphaRef mismatch")
        kinds[row["kind"]] += 1
    require(kinds.get(level_texture.KIND_TERRAIN, 0) > 0, f"{label}: missing terrain bind coverage")
    require(kinds.get(level_texture.KIND_BASE, 0) > 0, f"{label}: missing base bind coverage")
    return rows, dict(kinds)


CORDON_DECL_PREFIX = (
    (0, 2, 0, 0, 0, 0),    # FLOAT3 position at byte 0
    (0, 4, 3, 0, 0, 12),   # normal at byte 12
    (0, 4, 6, 0, 0, 16),   # tangent at byte 16
    (0, 4, 7, 0, 0, 20),   # binormal at byte 20
)
CORDON_DECL_TAILS = (
    ((0, 6, 5, 0, 0, 24), (0, 6, 5, 1, 0, 28)),   # SHORT2 texcoords at 24/28
    ((0, 4, 10, 0, 0, 24), (0, 6, 5, 0, 0, 28)),  # D3DCOLOR + SHORT2 at 24/28
)
CORDON_DECLS = tuple(CORDON_DECL_PREFIX + tail for tail in CORDON_DECL_TAILS)


def canonical_decl(vb):
    """Exact 32-byte static Cordon surface decl: the shared FLOAT3 position,
    normal, tangent and binormal prefix followed by exactly one of the two
    full ordered tails. Anything else rejects."""
    return vb["stride"] == 32 and tuple(vb["elems"]) in CORDON_DECLS


def ranges_from_catalog(catalog):
    """Eligible packed draw/window ranges for expanded MT_NORMAL (0) and
    MT_PROGRESSIVE (2) visuals. MT_NORMAL contributes its full range; type 2
    contributes only nonempty windows, never the full range."""
    valid, progressive = set(), set()
    for v in catalog["visuals"]:
        if v["type"] not in (0, 2):
            continue
        r = v["normal"]
        if not r["valid"]:
            continue
        vb = catalog["n_vbs"][r["vbId"]]
        if not canonical_decl(vb):
            continue
        head = (v["index"], v["shaderId"], r["vbId"], r["ibId"], vb["stride"])
        if v["type"] == 0:
            valid.add(head + (r["vBase"], r["vCount"], r["iBase"], r["iCount"]))
        else:
            progressive.add(v["index"])
            for off, tris, verts in v["normal_wins"]:
                if tris:
                    valid.add(head + (r["vBase"], verts, r["iBase"] + off, tris * 3))
    return valid, progressive


def surface_ranges(raw):
    """Eligible packed draw/window ranges for expanded MT_NORMAL (0) and
    MT_PROGRESSIVE (2) visuals, all on canonical 32-byte decl buffers."""
    catalog = level_catalog.parse_level_sources(raw)
    level_catalog.check_ranges(catalog)
    valid, progressive = ranges_from_catalog(catalog)
    require(valid, "no eligible 32-byte MT_NORMAL/MT_PROGRESSIVE ranges")
    return valid, progressive


def require_visible_coverage(visible_all):
    """At least one visible base AND terrain draw across all samples."""
    require(visible_all.get(level_texture.KIND_BASE, 0) > 0,
            "no visible base draw across samples")
    require(visible_all.get(level_texture.KIND_TERRAIN, 0) > 0,
            "no visible terrain draw across samples")


def load_capture(path, width, height, foliage=False, rigid=False, skin=False,
                 hands=False):
    """Validate one N4.2 sample capture: same file set, strict issued rows,
    bound ids, depth rules, and RGBA8 rendered color rules. With foliage=True
    the capture must also carry the exact main.trees receipt bytes. With
    rigid=True (N6 M1 extension, MiMo-V2.6-Pro) the capture must also carry
    the exact main.rigid receipt bytes behind a size-before-read cap, and
    high-bit (0x80000000) foreground ids are rigid draw ids validated by the
    rigid checker against the frame's rigid draws and excluded from the static
    receipt lookup; without rigid they fail as unbound ids. With skin=True
    (N6.2 extension, MiMo-V2.6-Pro) the capture must also carry the exact
    main.skin receipt bytes behind a size-before-read cap; skin ids
    (0xc0000000 | ordinal) sit above the rigid flag and are likewise excluded
    from the static receipt lookup and the rigid decode (the skin checker
    validates them). With hands=True (N6.3 extension, MiMo-V2.6-Pro) the
    capture must also carry the exact main.hands receipt bytes behind a
    size-before-read cap; hands ids (0xe0000000 | ordinal) sit above the skin
    flag and are likewise excluded from the static receipt lookup, the rigid
    decode and the skin decode (the hands checker validates them; the older
    gates are otherwise unchanged). The defaults keep the strict
    N4.2/N4.3/N6.2 behaviour unchanged."""
    extras = {name for name, on in (("main.trees", foliage), ("main.rigid", rigid),
                                    ("main.skin", skin),
                                    ("main.hands", hands)) if on}
    files = set(CAPTURE_FILES) | extras
    run = ParsedCapture(label="main", dir_path=str(path), width=width, height=height)
    found = scan_capture_dir(path, run)
    require(found is not None, f"{path}: invalid capture dir")
    # The N4.2 scanner only knows the surface file set; known companion
    # receipts are validated by the file-set check below instead.
    run.errors = [
        e for e in run.errors
        if not (e.startswith("extra_dump_files:")
                and set(e[len("extra_dump_files:"):].split(",")) <= extras)
    ]
    require(found == files, f"{path}: capture file set {sorted(found)}")
    parse_issued(path / "main.issued", run)
    require(not run.errors, f"{path}: issued {run.errors[:4]}")
    expected_bytes = width * height * 4
    raw_bytes = {}
    for kind in ("id", "color", "depth"):
        st, err = lstat_regular_file(path / f"main.{kind}.raw")
        require(err is None and st is not None and st.st_size == expected_bytes,
                f"{path}: main.{kind}.raw missing or wrong size")
        raw_bytes[kind] = (path / f"main.{kind}.raw").read_bytes()
    if foliage:
        trees = path / "main.trees"
        st, err = lstat_regular_file(trees)
        require(err is None and st is not None, f"{path}: main.trees missing")
        raw_bytes["trees"] = trees.read_bytes()
    if rigid:
        rigid_receipt = path / "main.rigid"
        st, err = lstat_regular_file(rigid_receipt)
        require(err is None and st is not None, f"{path}: main.rigid missing")
        require(st.st_size <= RIGID_MAX_BYTES, f"{path}: main.rigid exceeds size cap")
        raw_bytes["rigid"] = rigid_receipt.read_bytes()
    if skin:
        skin_receipt = path / "main.skin"
        st, err = lstat_regular_file(skin_receipt)
        require(err is None and st is not None, f"{path}: main.skin missing")
        require(st.st_size <= SKIN_MAX_BYTES, f"{path}: main.skin exceeds size cap")
        raw_bytes["skin"] = skin_receipt.read_bytes()
    if hands:
        hands_receipt = path / "main.hands"
        st, err = lstat_regular_file(hands_receipt)
        require(err is None and st is not None, f"{path}: main.hands missing")
        require(st.st_size <= HANDS_MAX_BYTES, f"{path}: main.hands exceeds size cap")
        raw_bytes["hands"] = hands_receipt.read_bytes()
    run.raw_bytes = raw_bytes
    id_arr = np.frombuffer(raw_bytes["id"], dtype="<u4")
    fg = id_arr != 0
    require(np.count_nonzero(fg) > 0, f"{path}: empty foreground")
    bound = {row[1] + 1 for row in run.rows}
    fg_ids = np.unique(id_arr[fg])
    if rigid or skin or hands:
        # High-bit ids are rigid (0x80000000), skin (0xc0000000) or hands
        # (0xe0000000) draw ids; they resolve against main.rigid/main.skin/
        # main.hands in the dynamic checkers and never against the static
        # issued rows.
        fg_ids = fg_ids[fg_ids < RIGID_ID_FLAG]
    require(set(fg_ids.tolist()) <= bound, f"{path}: unbound id pixels")
    depth_arr = np.frombuffer(raw_bytes["depth"], dtype="<f4")
    require(np.all(np.isfinite(depth_arr)), f"{path}: nonfinite depth")
    require(np.all((depth_arr >= 0.0) & (depth_arr <= 1.0)), f"{path}: depth out of range")
    require(np.all(depth_arr[~fg] == DEPTH_CLEAR), f"{path}: background depth not 1")
    require(np.all(depth_arr[fg] != DEPTH_CLEAR), f"{path}: foreground depth is 1")
    return run, id_arr, depth_arr


def check_color(color_bytes, id_arr, rows, kind_of_shader, label, atmosphere=False):
    """RGBA8 rendered color: alpha 255 on fg, transparent black on bg,
    diagnostic kind=0 pixels exactly magenta. Returns delta-ready metrics.
    With atmosphere=True the sky is drawn as background: id 0 pixels keep
    depth 1 but must be opaque (alpha exactly 255) instead of transparent
    black; the default keeps the strict N4.2 behaviour unchanged."""
    color = np.frombuffer(color_bytes, dtype=np.uint8).reshape(-1, 4)
    fg = id_arr != 0
    bad_alpha = int(np.count_nonzero(color[fg, 3] != 255))
    require(bad_alpha == 0, f"{label}: foreground alpha != 255 on {bad_alpha} pixels")
    if atmosphere:
        bg_bad = int(np.count_nonzero(color[~fg, 3] != 255))
        require(bg_bad == 0, f"{label}: sky background alpha != 255 on {bg_bad} pixels")
    else:
        bg_bad = int(np.count_nonzero(np.any(color[~fg] != 0, axis=1)))
        require(bg_bad == 0, f"{label}: background not transparent black on {bg_bad} pixels")
    diag_vis = {row[1] + 1 for row in rows if kind_of_shader.get(row[2], -1) == level_texture.KIND_DIAGNOSTIC}
    diag_mask = fg & np.isin(id_arr, list(diag_vis)) if diag_vis else np.zeros(fg.shape, bool)
    if np.any(diag_mask):
        bad = int(np.count_nonzero(np.any(color[diag_mask] != np.array(MAGENTA, np.uint8), axis=1)))
        require(bad == 0, f"{label}: diagnostic pixels not magenta on {bad} pixels")
    return dict(foreground_pixels=int(np.count_nonzero(fg)),
                diagnostic_pixels=int(np.count_nonzero(diag_mask)))


def color_delta(a, b):
    """Exact comparison plus delta metrics for two RGBA8 color planes."""
    ca = np.frombuffer(a, dtype=np.uint8).reshape(-1, 4)
    cb = np.frombuffer(b, dtype=np.uint8).reshape(-1, 4)
    diff = np.abs(ca.astype(np.int16) - cb.astype(np.int16))
    changed = int(np.count_nonzero(np.any(diff != 0, axis=1)))
    return dict(total_pixels=int(ca.shape[0]), changed_pixels=changed,
                exact_bytes=a == b,
                max_channel_delta=int(diff.max()) if diff.size else 0,
                mean_channel_delta=float(diff.mean()) if diff.size else 0.0)


def check_samples(raw, folders, streams, kind_of_shader, atmosphere=False):
    valid, progressive = surface_ranges(raw)
    for folder in folders:
        require({f.name for f in (folder / "world").iterdir()} == {f"f{i}" for i in SAMPLES},
                f"{folder.name}: capture set")
    samples = {}
    visible_all = Counter()
    for i in SAMPLES:
        caps = []
        for folder, stream in zip(folders, streams):
            run, id_arr, depth_arr = load_capture(folder / "world" / f"f{i}", WIDTH, HEIGHT)
            check_rows(run.rows, stream[i], valid, progressive)
            caps.append((run, id_arr, depth_arr))
        (run_a, id_a, _), (run_b, id_b, _) = caps
        require(run_a.rows == run_b.rows, f"play {i}: receipts differ across pair")
        require(id_a.tobytes() == id_b.tobytes(), f"play {i}: id pixel changes")
        require(caps[0][2].tobytes() == caps[1][2].tobytes(), f"play {i}: depth pixel changes")
        delta = color_delta(run_a.raw_bytes["color"], run_b.raw_bytes["color"])
        require(delta["exact_bytes"], f"play {i}: color pixel changes ({delta['changed_pixels']})")
        metrics = check_color(run_a.raw_bytes["color"], id_a, run_a.rows, kind_of_shader,
                              f"play {i}", atmosphere=atmosphere)
        visual_material = {row[1]: row[2] for row in run_a.rows}
        drawn = Counter(kind_of_shader.get(row[2], -1) for row in run_a.rows)
        visible = Counter(kind_of_shader.get(visual_material[int(v) - 1], -1)
                          for v in np.unique(id_a[id_a != 0]))
        diagnostic_draws = [{"ordinal": row[0], "visual": row[1], "material": row[2]}
                           for row in run_a.rows
                           if kind_of_shader.get(row[2], -1) == level_texture.KIND_DIAGNOSTIC]
        visible_all.update(visible)
        samples[i] = dict(**metrics, color=delta,
                          drawn_material_kinds=dict(drawn), visible_material_kinds=dict(visible),
                          diagnostic_draws=diagnostic_draws, diagnostic_draw_count=len(diagnostic_draws),
                          sha256={p.name: sha(p) for p in sorted((folders[0] / "world" / f"f{i}").iterdir())})
    require_visible_coverage(visible_all)
    return samples


def verify(raw, r4, vk):
    require(len({p.resolve() for p in (r4, vk)}) == 2, "two distinct run folders required")
    (reference, report_r4, rows_r4, summary_r4) = read_run(r4, "r4")
    (stream, report_vk, rows_vk, summary_vk) = read_run(vk, "vk")
    require(summary_r4["log_sha256"] != summary_vk["log_sha256"], "distinct runs required")
    tol = route.load_tolerances(ROUTE / "profiles/cordon-zero.json")
    pair = route.Report("pair")
    route.compare_runs(rows_r4, rows_vk, tol, pair)
    route.compare_windows(report_r4, report_vk, tol, pair)
    require(pair.ok and not pair.warnings, f"route drift {pair.errors}")
    agreement(reference, stream)
    binds_r4, kinds_r4 = check_binds(raw, (r4 / "game.log").read_text(errors="replace"), "r4")
    binds_vk, kinds_vk = check_binds(raw, (vk / "game.log").read_text(errors="replace"), "vk")
    require(binds_r4 == binds_vk, "LEVELMAT bind rows differ between R4 and Vulkan")
    kind_of_shader = {row["shader"]: row["kind"] for row in binds_vk}
    return dict(runs={"r4": summary_r4, "vk": summary_vk},
                play_frames=len(reference), exact_ordered_frames=len(reference),
                bind_rows=len(binds_vk), bind_kinds=kinds_vk, terrain_scale=level_texture.format_g9(TERRAIN_SCALE),
                samples=check_samples(raw, [r4, vk], [reference, stream], kind_of_shader))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    args = parser.parse_args()
    print(json.dumps(verify(args.raw, args.r4, args.vk), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
