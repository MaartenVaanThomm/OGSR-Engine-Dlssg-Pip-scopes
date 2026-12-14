"""Verify N4.3 foliage Cordon pairs (R4 vs Vulkan), strict main view.

Mistral Large 4 (mistral-large-4-0), December 2026. CPU only. Extends the
N4.2 surface pair (check_surface_cordon.py) with the foliage receipt stream.
Per-sample fresh tree pixel counters and multi_instance_batches reporting
fix by Mistral Large 4 (mistral-large-4-0).
N5 optional parameterization by Gemini 4 Hydrogen Medium.
N6 rigid capture support (check_samples rigid=) by MiMo-V2.6-Pro
(Xiaomi, T3 Code); N6.3 hands capture support (check_samples hands=) by
MiMo-V2.6-Pro (Xiaomi, T3 Code); N4.3 foliage authorship unchanged.
reuses read_run / agreement / route from check_live_cordon.py, the capture
primitives and bind checks from check_surface_cordon.py (with foliage=True),
and the verified tree receipt model from check_tree_receipts.py plus
level_live.parse_trees_binary / trees_digest.

Checks, fail closed with no silent threshold:

- Both run folders parse through check_live_cordon.read_run (1901 ordered
  CORDONLIVE frames, route validation, clocks, packed draw receipts), the
  zero-tolerance route pair agrees, and agreement() holds on all 1901
  CORDONLIVE records and the ten SAMPLES.
- Each game.log carries exactly one LEVELTREE <dev> main <batches>
  <instances> <hash16> <zeroTriangles> marker per physical line per play in
  device order (log prefixes allowed, but a prefix may not itself contain
  LEVELTREE and no suffix is tolerated; numeric tokens are canonical
  bounded ASCII uint32 with no leading zeros and ASCII digits only, 16
  lowercase hex FNV digits). Malformed, extra, duplicate or reordered rows,
  unequal streams or a dev mismatch reject. No LEVELTREEISSUE record may
  appear in either fixture.
- Every one of the 1901 LEVELTREE rows — sampled or not, on both streams —
  satisfies batches <= draws, instances >= batches, zero batches iff zero
  instances, merged (instances - batches) <= skipped, zeroTriangles <= empty,
  and, for an empty batch list, the digest equals the FNV offset basis.
- Dense LEVELMAT bind rows match level_texture.build_surface_model(...,
  foliage=True) on both sides and are identical across the pair.
- Ten sampled captures (world/f<i>) per side carry main.issued, main.id.raw,
  main.depth.raw, main.color.raw and main.trees. Receipts, the raw
  main.issued bytes (not only the parsed rows) and all other raw bytes must
  be byte-exact across the pair; bound ids, depth rules, alpha and the
  diagnostic magenta rules are enforced exactly as N4.2.
- Static (non-tree) draw rows bind to the N42 packed ranges; the whole view
  (original full ordinals) is validated by check_tree_receipts.check_receipt
  against tree_model(raw, catalog), with the catalog parsed exactly once and
  reused via ranges_from_catalog. Draws, progressive counts (type 2 + 11),
  the recomputed full draw digest, and batches/instances/receipt digest
  against the corresponding LEVELTREE row are all checked.
- Aggregate visible terrain/base/cutout pixel counts by material kind and by
  tree type (ST/PM), at least one multi-instance batch, and the same PM
  source instance (mesh + exact 16-word payload bits, not ordinal alone) at
  two different nonempty windows across two distinct samples.

Usage:

    python -B check_foliage_cordon.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER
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

from check_static_world import ROOT, level_catalog, require, sha
from check_live_cordon import (
    ROUTE,
    SAMPLES,
    agreement,
    read_run,
    route,
)
from check_surface_cordon import (
    RIGID_ID_FLAG,
    check_binds,
    check_color,
    color_delta,
    load_capture,
    ranges_from_catalog,
    require_visible_coverage,
)

import check_tree_receipts as tree_receipts

sys.path.insert(0, str(ROOT / "tools/renderer_research/level_live"))
from level_live import parse_trees_binary, trees_digest  # noqa: E402

sys.path.insert(0, str(ROOT / "tools/renderer_research/level_texture"))
import level_texture

WIDTH, HEIGHT = 2560, 1440
TREE_TYPES = tree_receipts.TREE_TYPES
TREE_TYPE_ST = tree_receipts.TREE_TYPE_ST
TREE_TYPE_PM = tree_receipts.TREE_TYPE_PM
NO_WINDOW_LOD_BITS = tree_receipts.LOD_NO_WINDOW_BITS
UINT32_MAX = 0xFFFFFFFF
EMPTY_DIGEST = level_catalog.fnv1a64(b"")  # FNV offset basis, empty batch list

# ASCII-only on purpose: \d would also accept fullwidth/Unicode decimal
# digits. fullmatch forbids any suffix; the marker count check forbids a
# prefix containing LEVELTREE.
TREE_RE = re.compile(r"LEVELTREE ([0-9]+) main ([0-9]+) ([0-9]+) ([0-9a-f]{16}) ([0-9]+)")


def _canonical_uint32(token, label, i, field):
    """Canonical bounded ASCII uint32: no leading zeros, within uint32."""
    require(token == "0" or not token.startswith("0"),
            f"{label}: LEVELTREE {field} leading zero at {i}")
    value = int(token)
    require(value <= UINT32_MAX, f"{label}: LEVELTREE {field} not uint32 at {i}")
    return value


def tree_rows(text, label, devs, frame_count=1901):
    """Strictly parse every LEVELTREE row: exactly one marker per physical
    line, one row per play, in device order, view main. Prefixes before the
    single LEVELTREE token are allowed. Rejects LEVELTREEISSUE, malformed,
    extra, duplicate or reordered rows."""
    require("LEVELTREEISSUE" not in text, f"{label}: LEVELTREEISSUE record present")
    rows = []
    for i, line in enumerate(text.splitlines()):
        if "LEVELTREE" not in line:
            continue
        require(line.count("LEVELTREE") == 1,
                f"{label}: multiple LEVELTREE markers on line {i}")
        match = TREE_RE.fullmatch(line[line.index("LEVELTREE"):])
        require(match, f"{label}: malformed LEVELTREE line at {i}")
        dev, batches, instances, digest, zero = match.groups()
        rows.append(dict(dev=_canonical_uint32(dev, label, i, "dev"),
                         batches=_canonical_uint32(batches, label, i, "batches"),
                         instances=_canonical_uint32(instances, label, i, "instances"),
                         digest=digest,
                         zeroTriangles=_canonical_uint32(zero, label, i, "zeroTriangles")))
    require(len(rows) == len(devs) == frame_count, f"{label}: LEVELTREE stream length {len(rows)}")
    for i, (row, dev) in enumerate(zip(rows, devs)):
        require(row["dev"] == dev, f"{label}: LEVELTREE dev/order mismatch at {i}")
    return rows


def check_tree_frame(i, trow, d, label):
    """Per-frame LEVELTREE invariants for one play of one stream: batches <=
    draws, instances >= batches, zero batches iff zero instances, merged
    instances <= skipped, zeroTriangles <= empty, and the FNV offset basis
    digest for an empty batch list."""
    require(trow["batches"] <= d["draws"], f"{label}: play {i}: batches exceed draws")
    require(trow["instances"] >= trow["batches"], f"{label}: play {i}: instances < batches")
    require((trow["batches"] == 0) == (trow["instances"] == 0),
            f"{label}: play {i}: zero batches iff zero instances")
    require(trow["instances"] - trow["batches"] <= d["skipped"],
            f"{label}: play {i}: merged instances exceed skipped")
    require(trow["zeroTriangles"] <= d["empty"], f"{label}: play {i}: zeroTriangles exceed empty")
    if trow["batches"] == 0:
        require(trow["digest"] == EMPTY_DIGEST,
                f"{label}: play {i}: empty batch list digest is not the FNV offset basis")


def check_tree_frames(trees, stream, label, frame_count=1901):
    """Apply check_tree_frame to all plays, including nonsample rows."""
    require(len(trees) == len(stream) == frame_count, f"{label}: tree frame stream length")
    for i, (trow, d) in enumerate(zip(trees, stream)):
        check_tree_frame(i, trow, d, label)


def foliage_ranges(catalog):
    """N42 packed static ranges plus the progressive set extended with the
    PM tree visuals (type 11): progressive counts cover type 2 + type 11.
    Takes the already-parsed catalog so parse_level_sources runs once."""
    valid, progressive = ranges_from_catalog(catalog)
    require(valid, "no eligible 32-byte MT_NORMAL/MT_PROGRESSIVE ranges")
    for v in catalog["visuals"]:
        if v["type"] == TREE_TYPE_PM:
            progressive.add(v["index"])
    return valid, progressive


def check_view_rows(rows, d, valid, progressive, model, trees_data, label):
    """Validate one full issued view: static rows against the N42 packed
    ranges, the whole view against check_tree_receipts.check_receipt, draw
    and progressive counts (type 2 + 11) and the recomputed draw digest."""
    require(len(rows) == d["draws"], f"{label}: issued count")
    types = model["visual_types"]
    for row in rows:
        if types.get(row[1]) not in TREE_TYPES:
            require(row[1:] in valid, f"{label}: not a packed static draw")
    require(sum(row[1] in progressive for row in rows) == d["progressive"] - d["empty"],
            f"{label}: progressive count")
    digest = level_catalog.fnv1a64(b"".join(struct.pack("<10I", *row) for row in rows))
    require(digest == d["issued"], f"{label}: issued digest")
    receipt = tree_receipts.check_receipt(model, rows, trees_data)
    return receipt


def pm_transitions(per_sample):
    """Count PM source instances (mesh compatibility key + exact 16-word
    payload bits) seen at two different nonempty windows across two
    *distinct* samples. Returns (count, example with VB/IB/base spans and
    sample indices)."""
    seen = {}
    for sample, batches in per_sample.items():
        for key, payload, window in batches:
            require(window[1] > 0, "empty PM window")
            seen.setdefault((key, payload), set()).add((sample, window))
    hits = {k: v for k, v in seen.items()
            if len({s for s, _ in v}) >= 2 and len({w for _, w in v}) >= 2}
    example = None
    if hits:
        key = sorted(hits)[0]
        # hits key: (source_group_key, payload). source_group_key is
        # (type, shaderId, vbId, vBase, vCount, ibId, iBase, iCount,
        # windows); report the geometry spans, not the type/shader label,
        # plus the participating sample indices.
        sgk, payload = key
        example = dict(vbId=sgk[2], vBase=sgk[3], vCount=sgk[4],
                       ibId=sgk[5], iBase=sgk[6], iCount=sgk[7],
                       payload_sha256=hashlib.sha256(
                           struct.pack(f"<{len(payload)}I", *payload)).hexdigest(),
                       samples=sorted({s for s, _ in hits[key]}),
                       windows=[list(w) for w in sorted({w for _, w in hits[key]})])
    return len(hits), example


def tree_pixel_counts(visible_ids, pixel_counts, visual_types):
    """Fresh per-sample tree visible pixel counts by tree type (ST/PM).

    Returns a new Counter per call so a later sample never includes an
    earlier sample's coverage; the caller folds it into the aggregate."""
    counts = Counter()
    for v, n in zip(visible_ids, pixel_counts):
        t = visual_types.get(v - 1)
        if t in TREE_TYPES:
            counts["ST" if t == TREE_TYPE_ST else "PM"] += n
    return counts


def check_samples(raw, folders, streams, trees, kind_of_shader, atmosphere=False, samples=SAMPLES,
                  rigid=False, skin=False, hands=False):
    """N4.3 sampled capture checks. With rigid=True (N6 M1, MiMo-V2.6-Pro)
    the captures additionally carry main.rigid (byte-exact across the pair
    like every other receipt) and the id plane may mix high-bit (0x80000000)
    rigid draw ids with the static planes; those pixels carry no static
    material and stay out of the material/tree lookups (the rigid checker
    validates them). With skin=True (N6.2, MiMo-V2.6-Pro) the captures also
    carry main.skin and the id plane may mix skin ids (0xc0000000 | ordinal),
    which stay out of the same lookups and the rigid decode (the skin checker
    validates them). With hands=True (N6.3, MiMo-V2.6-Pro) the captures also
    carry main.hands and the id plane may mix hands ids (0xe0000000 |
    ordinal), which stay out of the same lookups, the rigid decode and the
    skin decode (the hands checker validates them). The defaults keep the
    N4.3/N6.2 behaviour unchanged."""
    catalog = level_catalog.parse_level_sources(raw)
    level_catalog.check_ranges(catalog)
    valid, progressive = foliage_ranges(catalog)
    model = tree_receipts.tree_model(raw, catalog)
    for folder in folders:
        require({f.name for f in (folder / "world").iterdir()} == {f"f{i}" for i in samples},
                f"{folder.name}: capture set")
    samples_out = {}
    visible_all = Counter()
    visible_pixels_all = Counter()
    tree_visible = Counter()
    tree_visible_pixels = Counter()
    per_sample_pm = {}
    multi_instance = 0
    for i in samples:
        caps = []
        for folder, stream in zip(folders, streams):
            run, id_arr, depth_arr = load_capture(folder / "world" / f"f{i}", WIDTH, HEIGHT,
                                                  foliage=True, rigid=rigid, skin=skin,
                                                  hands=hands)
            receipt = check_view_rows(run.rows, stream[i], valid, progressive, model,
                                      run.raw_bytes["trees"], f"play {i}")
            caps.append((run, id_arr, depth_arr, receipt))
        (run_a, id_a, _, rec_a), (run_b, id_b, _, rec_b) = caps
        require(run_a.rows == run_b.rows, f"play {i}: receipts differ across pair")

        # Raw .issued bytes, not only the parsed rows, must agree.
        issued_a = (folders[0] / "world" / f"f{i}" / "main.issued").read_bytes()
        issued_b = (folders[1] / "world" / f"f{i}" / "main.issued").read_bytes()
        require(issued_a == issued_b, f"play {i}: raw main.issued bytes differ across pair")
        for kind in ("id", "depth", "color", "trees") + (("rigid",) if rigid else ()) \
                + (("skin",) if skin else ()) + (("hands",) if hands else ()):
            require(caps[0][0].raw_bytes[kind] == caps[1][0].raw_bytes[kind],
                    f"play {i}: {kind} bytes differ across pair")
        delta = color_delta(run_a.raw_bytes["color"], run_b.raw_bytes["color"])
        require(delta["exact_bytes"], f"play {i}: color pixel changes ({delta['changed_pixels']})")
        metrics = check_color(run_a.raw_bytes["color"], id_a, run_a.rows, kind_of_shader,
                              f"play {i}", atmosphere=atmosphere)
        trow = trees[i]
        require(rec_a["batches"] == trow["batches"] and rec_a["instances"] == trow["instances"]
                and rec_a["digest"] == trow["digest"], f"play {i}: LEVELTREE totals/digest mismatch")
        d = streams[0][i]
        check_tree_frame(i, trow, d, f"play {i}")
        check_tree_frame(i, trow, streams[1][i], f"play {i} vk")
        multi_instance_batches_sample = sum(1 for lod in rec_a["lods"] if lod["instances"] > 1)
        multi_instance += multi_instance_batches_sample
        visual_material = {row[1]: row[2] for row in run_a.rows}
        drawn = Counter(kind_of_shader.get(row[2], -1) for row in run_a.rows)
        visible_ids, pixel_counts = np.unique(id_a[id_a != 0], return_counts=True)
        # With rigid/skin=True high-bit ids are dynamic draw ids without static
        # material; only static pixels take part in these lookups.
        static_pixels = [(int(v), int(n)) for v, n in zip(visible_ids.tolist(), pixel_counts.tolist())
                         if not (rigid or skin) or int(v) < RIGID_ID_FLAG]
        visible = Counter(kind_of_shader.get(visual_material[v - 1], -1)
                          for v, _ in static_pixels)
        visible_pixels = Counter()
        for v, n in static_pixels:
            visible_pixels[kind_of_shader.get(visual_material[v - 1], -1)] += n
        tree_visible.update("ST" if model["visual_types"].get(v - 1) == TREE_TYPE_ST
                            else "PM"
                            for v in visible_ids.tolist()
                            if model["visual_types"].get(v - 1) in TREE_TYPES)
        tree_pixels_sample = tree_pixel_counts(visible_ids.tolist(), pixel_counts.tolist(),
                                               model["visual_types"])
        tree_visible_pixels.update(tree_pixels_sample)
        diagnostic_draws = [{"ordinal": row[0], "visual": row[1], "material": row[2]}
                            for row in run_a.rows
                            if kind_of_shader.get(row[2], -1) == level_texture.KIND_DIAGNOSTIC]
        visible_all.update(visible)
        visible_pixels_all.update(visible_pixels)
        batches = []
        for ordinal, lod_bits, payload in parse_trees_binary(
                run_a.raw_bytes["trees"], len(run_a.rows), "trees", _Sink()):
            if lod_bits == NO_WINDOW_LOD_BITS:
                continue
            row = run_a.rows[ordinal]
            key = tree_receipts.source_group_key(model["trees"][row[1]])
            for off in range(0, len(payload), tree_receipts.INSTANCE_FLOATS):
                batches.append((key, tuple(payload[off:off + tree_receipts.INSTANCE_FLOATS]),
                                (row[8], row[9])))
        per_sample_pm[i] = batches
        samples_out[i] = dict(**metrics, color=delta,
                              drawn_material_kinds=dict(drawn), visible_material_kinds=dict(visible),
                              visible_pixel_kinds=dict(visible_pixels),
                              tree_visible_pixels=dict(tree_pixels_sample),
                              multi_instance_batches=multi_instance_batches_sample,
                              diagnostic_draws=diagnostic_draws, diagnostic_draw_count=len(diagnostic_draws),
                              tree_batches=rec_a["batches"], tree_instances=rec_a["instances"],
                              tree_digest=rec_a["digest"], zero_triangles=trow["zeroTriangles"],
                              sha256={p.name: sha(p) for p in sorted((folders[0] / "world" / f"f{i}").iterdir())})
    require_visible_coverage(visible_all)
    for kind, name in ((level_texture.KIND_BASE, "base"), (level_texture.KIND_CUTOUT, "cutout")):
        require(visible_all.get(kind, 0) > 0, f"no visible {name} draw across samples")

    require(tree_visible.get("ST", 0) > 0, "no visible ST tree across samples")
    require(tree_visible.get("PM", 0) > 0, "no visible PM tree across samples")
    require(tree_visible_pixels.get("ST", 0) > 0, "no visible ST tree pixels across samples")
    require(tree_visible_pixels.get("PM", 0) > 0, "no visible PM tree pixels across samples")
    require(multi_instance > 0, "no multi-instance tree batch across samples")
    transitions, example = pm_transitions(per_sample_pm)
    require(transitions > 0, "no PM source instance at two different windows across two samples")
    return samples_out, dict(pm_transitions=transitions, pm_transition_example=example,
                             visible_pixel_kinds=dict(visible_pixels_all),
                             tree_visible_pixels=dict(tree_visible_pixels),
                             multi_instance_batches=multi_instance)


class _Sink:
    """Duck-typed errors sink for level_live.parse_trees_binary."""

    def __init__(self):
        self.errors = []


def verify(raw, r4, vk, atmosphere=False):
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
    devs = [f["dev"] for f in reference]
    trees_r4 = tree_rows((r4 / "game.log").read_text(errors="replace"), "r4", devs)
    trees_vk = tree_rows((vk / "game.log").read_text(errors="replace"), "vk", devs)
    require(trees_r4 == trees_vk, "LEVELTREE rows differ between R4 and Vulkan")
    # Per-frame invariants on both streams, including nonsample rows.
    check_tree_frames(trees_r4, reference, "r4")
    check_tree_frames(trees_vk, stream, "vk")
    binds_r4, _ = check_binds(raw, (r4 / "game.log").read_text(errors="replace"), "r4", foliage=True)
    binds_vk, kinds_vk = check_binds(raw, (vk / "game.log").read_text(errors="replace"), "vk", foliage=True)
    require(binds_r4 == binds_vk, "LEVELMAT bind rows differ between R4 and Vulkan")
    kind_of_shader = {row["shader"]: row["kind"] for row in binds_vk}
    samples, pm = check_samples(raw, [r4, vk], [reference, stream], trees_vk, kind_of_shader,
                                atmosphere=atmosphere)
    return dict(runs={"r4": summary_r4, "vk": summary_vk},
                play_frames=len(reference), exact_ordered_frames=len(reference),
                bind_rows=len(binds_vk), bind_kinds=kinds_vk,
                leveltree_rows=len(trees_vk), samples=samples, **pm)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    args = parser.parse_args()
    print(json.dumps(verify(args.raw, args.r4, args.vk), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
