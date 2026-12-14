#!/usr/bin/env python3
"""Verify N4.4 diagnostic material gap receipts for the Cordon live pair (R4 vs Vulkan).

Author: glm-5.3-flash, December 2026. Sample-view integration fix (foliage
ranges + per-side tree receipt via check_view_rows): mistral-large-4-0.
CPU only. Python 3.11. Reuses, unmodified, the frozen N3/N4 helpers:

- check_live_cordon.read_run / agreement / SAMPLES: 1901 ordered
  CORDONLIVE frames per run, route validation, packed draw receipts;
- check_surface_cordon.check_binds(..., foliage=True): N4.3 surface bind
  contract including the flora/def_objects_lod Base mappings;
- check_foliage_cordon.foliage_ranges / check_view_rows: N4.4 foliage view
  contract — N42 packed static ranges extended with the PM tree visuals,
  draw/progressive counts, issued digest and the whole-view tree receipt;
- check_tree_receipts.tree_model: source tree model built once per run from
  the raw level bytes and the already-parsed catalog;
- level_texture.parse_shader_entries and level_catalog.parse_level_sources:
  every kind 0 (Diagnostic) shader id, family name and source visual id is
  derived independently from the raw level sources (level, level.geom,
  level.geomx, pinned shaders.ltx), parsed once for the whole verification.

Engine contract (N4.4): for each of the 1901 CORDONLIVE frames, in play order,
the game log carries zero or more

    CORDONGAP <dev> main <ordinal> <visual> <material>

rows with strictly increasing ordinals, followed by exactly one

    CORDONGAPS <dev> main <count>

summary. Every numeric field is a space-separated canonical ASCII decimal
uint32 (no leading zeros, signs, suffixes or other bases); an engine log
timestamp/thread prefix is tolerated before the marker; duplicate markers and
corrupt rows fail closed.

Checks (all fail closed, no silent threshold):
- Both run folders parse through read_run and the CORDONLIVE streams agree
  exactly via agreement().
- Dense LEVELMAT bind rows match the independent surface model on both sides
  (foliage=True) and are identical between R4 and Vulkan; the bound kinds
  equal the raw Diagnostic model kinds.
- Each gap group matches its play: dev equals the CORDONLIVE dev frame, the
  summary count equals the row count, ordinals strictly increase and stay
  below the frame draw count, (visual, material) equals the packed visual
  shader id from the raw catalog, the material is Diagnostic (kind 0), and no
  visual repeats within a play.
- The full gap stream is identical across R4 and Vulkan, and the
  [first_play, last_play, ordinal] spans (inclusive; adjacent plays merge only
  at the same ordinal) losslessly reconstruct every affected draw.
- At each of the ten sampled plays the exact filtered diagnostic list equals
  the actual main.issued rows on BOTH sides; each side's view is first bound
  to its CORDONLIVE frame by check_view_rows over the foliage ranges and the
  tree receipt checked against that side's actual main.trees.

The strict-JSON report lists every diagnostic material id (including unused
ones) with family, source visual ids and affected draw count, the compact
lossless visual->span mapping, totals, per-run digests and one aggregate
digest. It contains no private paths.

Usage:
    python -B check_material_gaps.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER
"""

from collections import Counter, defaultdict
from pathlib import Path
import argparse
import hashlib
import json
import re
import sys

from check_static_world import ROOT, level_catalog, require, sha
from check_world_planes import ParsedCapture, parse_issued
from check_live_cordon import SAMPLES, agreement, read_run
from check_surface_cordon import check_binds
from check_foliage_cordon import check_view_rows, foliage_ranges
import check_tree_receipts as tree_receipts

sys.path.insert(0, str(ROOT / "tools/renderer_research/level_texture"))
import level_texture

GAP_RE = re.compile("^" + level_texture.LOG_PREFIX + r"CORDONGAP ([0-9]+) main ([0-9]+) ([0-9]+) ([0-9]+)$")
GAPS_RE = re.compile("^" + level_texture.LOG_PREFIX + r"CORDONGAPS ([0-9]+) main ([0-9]+)$")


def parse_u32(token, what, label):
    """Canonical ASCII decimal uint32: digits only, no leading zero, no suffix."""
    require(token.isascii() and token.isdigit(), f"{label}: {what} must be ASCII digits: {token!r}")
    require(len(token) <= 1 or token[0] != "0", f"{label}: {what} must not carry a leading zero: {token!r}")
    value = int(token)
    require(value <= 0xFFFFFFFF, f"{label}: {what} beyond uint32: {token!r}")
    return value


def parse_gap_stream(text, frames, label):
    """Parse the CORDONGAP/CORDONGAPS stream: one summary-closed group per play,
    rows before summary, one dev per group, groups in strict play order."""
    groups = []
    current = None
    for i, line in enumerate(text.splitlines()):
        if "CORDONGAP" not in line:
            continue
        summary = GAPS_RE.match(line)
        if summary is not None:
            dev = parse_u32(summary.group(1), "CORDONGAPS dev", label)
            count = parse_u32(summary.group(2), "CORDONGAPS count", label)
            require(not groups or groups[-1]["dev"] < dev,
                    f"{label}: CORDONGAPS dev {dev} out of play order at line {i}")
            if current is None:
                current = {"dev": dev, "rows": []}
            require(dev == current["dev"],
                    f"{label}: CORDONGAPS dev {dev} disagrees with group dev {current['dev']} at line {i}")
            require(count == len(current["rows"]),
                    f"{label}: CORDONGAPS count {count} != {len(current['rows'])} CORDONGAP rows at line {i}")
            groups.append(current)
            current = None
            continue
        row = GAP_RE.match(line)
        require(row is not None, f"{label}: corrupt CORDONGAP line {i}: {line.strip()[:100]!r}")
        dev = parse_u32(row.group(1), "CORDONGAP dev", label)
        ordinal = parse_u32(row.group(2), "CORDONGAP ordinal", label)
        visual = parse_u32(row.group(3), "CORDONGAP visual", label)
        material = parse_u32(row.group(4), "CORDONGAP material", label)
        if current is None:
            current = {"dev": dev, "rows": []}
        require(dev == current["dev"],
                f"{label}: CORDONGAP dev {dev} disagrees with group dev {current['dev']} at line {i}")
        current["rows"].append((ordinal, visual, material))
    require(current is None, f"{label}: truncated CORDONGAP group (CORDONGAPS missing)")
    require(len(groups) == len(frames), f"{label}: {len(groups)} CORDONGAPS groups != {len(frames)} plays")
    return groups


def check_gaps(groups, frames, shader_of_visual, diagnostic_ids, label):
    """Per-play verification: dev, ordinal order/bounds vs draws, packed visual
    shader id, Diagnostic membership, no repeated visual per play."""
    require(len(groups) == len(frames), f"{label}: gap group count != play count")
    total = 0
    for play, (group, frame) in enumerate(zip(groups, frames)):
        require(group["dev"] == frame["dev"],
                f"{label}: play {play} gap dev {group['dev']} != CORDONLIVE dev {frame['dev']}")
        rows = group["rows"]
        previous = -1
        seen = set()
        for ordinal, visual, material in rows:
            require(previous < ordinal < frame["draws"],
                    f"{label}: play {play} ordinal {ordinal} out of order or beyond draws {frame['draws']}")
            require(visual in shader_of_visual, f"{label}: play {play} visual {visual} not in raw catalog")
            require(shader_of_visual[visual] == material,
                    f"{label}: play {play} visual {visual} packed shader id "
                    f"{shader_of_visual[visual]} != row material {material}")
            require(material in diagnostic_ids,
                    f"{label}: play {play} material {material} is not Diagnostic (kind 0)")
            require(visual not in seen, f"{label}: play {play} repeated visual {visual}")
            seen.add(visual)
            previous = ordinal
        total += len(rows)
    return total


def build_spans(groups):
    """visual id -> inclusive [first_play, last_play, ordinal] spans; adjacent
    plays merge only while the ordinal stays the same."""
    spans = {}
    for play, group in enumerate(groups):
        for ordinal, visual, _material in group["rows"]:
            runs = spans.setdefault(visual, [])
            if runs and runs[-1][1] == play - 1 and runs[-1][2] == ordinal:
                runs[-1][1] = play
            else:
                runs.append([play, play, ordinal])
    return {visual: runs for visual, runs in sorted(spans.items())}


def expand_spans(spans):
    """Reconstruct every (visual, play, ordinal) draw from the span mapping,
    rejecting overlapping or disordered spans."""
    draws = set()
    for visual, runs in spans.items():
        end = -1
        for first, last, ordinal in runs:
            require(first <= last and first > end, f"visual {visual}: span overlap or disorder")
            for play in range(first, last + 1):
                draws.add((visual, play, ordinal))
            end = last
    return draws


def observed_draws(groups):
    return {(visual, play, ordinal)
            for play, group in enumerate(groups)
            for ordinal, visual, _material in group["rows"]}


def verify_lossless(groups):
    require(expand_spans(build_spans(groups)) == observed_draws(groups),
            "lossless span reconstruction failed")


def diagnostic_model(raw, catalog=None):
    """Independent raw-side model: kind 0 shader ids, families, source visual
    ids, packed visual->shader map and a pathless source identity block. The
    level sources are parsed only when no already-parsed catalog is given."""
    try:
        shader_count, entries = level_texture.parse_shader_entries(raw)
        if catalog is None:
            catalog = level_catalog.parse_level_sources(raw)
            level_catalog.check_ranges(catalog)
        surface = level_texture.build_surface_model(
            shader_count, entries,
            level_texture.parse_shaders_ltx(raw / "shaders.ltx"), foliage=True)
    except (level_texture.TextureError, level_catalog.CatalogError) as exc:
        require(False, f"raw Diagnostic model: {exc}")
    kinds = {bind["shader"]: bind["kind"] for bind in surface["binds"]}
    diagnostic_ids = sorted(s for s, k in kinds.items() if k == level_texture.KIND_DIAGNOSTIC)
    visuals_by_shader = defaultdict(list)
    for v in catalog["visuals"]:
        visuals_by_shader[v["shaderId"]].append(v["index"])
    materials = [{"id": s, "family": entries[s][0],
                  "visuals": sorted(set(visuals_by_shader.get(s, [])))}
                 for s in diagnostic_ids]
    g_hash, n_normal, n_alternate, n_windows, zero_tri = level_catalog.geometry_digest(catalog)
    return {"shader_count": shader_count,
            "kinds": kinds,
            "diagnostic_ids": diagnostic_ids,
            "shader_of_visual": {v["index"]: v["shaderId"] for v in catalog["visuals"]},
            "materials": materials,
            "source": {"shaders": shader_count, "visuals": len(catalog["visuals"]),
                       "materials_hash": catalog["materials_hash"], "geometry": g_hash,
                       "normal": n_normal, "alternate": n_alternate, "windows": n_windows,
                       "zero_tri_windows": zero_tri}}


def sample_issued(folder, play, label):
    """Parse main.issued and load that side's actual main.trees receipt bytes."""
    run = ParsedCapture(label="main", dir_path=str(folder), width=0, height=0)
    parse_issued(folder / "main.issued", run)
    require(not run.errors, f"{label}: play {play} main.issued rejected: {run.errors[:4]}")
    trees_path = folder / "main.trees"
    require(trees_path.is_file(), f"{label}: play {play} main.trees missing")
    return run, trees_path.read_bytes()


def diagnostic_filter(rows, kind_of_shader):
    return [(row[0], row[1], row[2]) for row in rows
            if kind_of_shader.get(row[2]) == level_texture.KIND_DIAGNOSTIC]


def check_sample_play(folders, play, group_rows, frame, kind_of_shader, valid, progressive, model):
    """Exact filtered-list vs actual main.issued comparison at one sampled play
    on both sides. Each view is bound to the shared CORDONLIVE frame by
    check_view_rows: foliage static ranges, draw/progressive counts, issued
    digest and the tree receipt against that side's actual main.trees."""
    side_info = {}
    filtered = None
    for label, folder in sorted(folders.items()):
        path = folder / "world" / f"f{play}"
        run, trees_data = sample_issued(path, play, label)
        check_view_rows(run.rows, frame, valid, progressive, model, trees_data,
                        f"{label}: play {play}")
        mine = diagnostic_filter(run.rows, kind_of_shader)
        require(mine == group_rows[label],
                f"{label}: play {play} CORDONGAP rows differ from the diagnostic main.issued rows")
        if filtered is None:
            filtered = mine
        else:
            require(filtered == mine, f"play {play}: diagnostic main.issued rows differ between sides")
        side_info[label] = {"issued_rows": len(run.rows),
                            "issued_sha256": sha(path / "main.issued"),
                            "capture_sha256": {p.name: sha(p) for p in sorted(path.iterdir())}}
    return {"gap_rows": len(filtered), "rows": [list(row) for row in filtered], **side_info}


def canonical_bytes(payload):
    return json.dumps(payload, sort_keys=True, separators=(",", ":"), allow_nan=False).encode("utf-8")


def stream_digest(groups):
    digest = hashlib.sha256()
    for play, group in enumerate(groups):
        digest.update(canonical_bytes({"play": play, "dev": group["dev"],
                                       "rows": [list(row) for row in group["rows"]]}))
    return digest.hexdigest()


def assemble_report(model, groups, samples, runs, bind_rows, bind_kinds):
    """Pathless report: all diagnostic materials (unused included), the lossless
    span mapping, totals and run digests."""
    affected = Counter()
    frames_with_gaps = 0
    for group in groups:
        if group["rows"]:
            frames_with_gaps += 1
        for _ordinal, _visual, material in group["rows"]:
            affected[material] += 1
    spans = build_spans(groups)
    materials = [dict(entry, affected_draws=affected.get(entry["id"], 0))
                 for entry in model["materials"]]
    unused = [entry["id"] for entry in materials if entry["affected_draws"] == 0]
    totals = {"play_frames": len(groups),
              "affected_draws": sum(entry["affected_draws"] for entry in materials),
              "frames_with_gaps": frames_with_gaps,
              "affected_visuals": len(spans),
              "spans": sum(len(runs) for runs in spans.values()),
              "diagnostic_materials": len(materials),
              "diagnostic_materials_used": len(materials) - len(unused),
              "bind_rows": bind_rows,
              "bind_kinds": {str(kind): count for kind, count in sorted(bind_kinds.items())}}
    return {"source": model["source"],
            "diagnostic_materials": materials,
            "unused_diagnostic_materials": unused,
            "spans": {str(visual): runs for visual, runs in spans.items()},
            "samples": samples,
            "totals": totals,
            "runs": runs}


def finalize_report(report):
    report["aggregate_sha256"] = hashlib.sha256(canonical_bytes(report)).hexdigest()
    return report


def verify(raw, r4, vk):
    require(len({p.resolve() for p in (r4, vk)}) == 2, "two distinct run folders required")
    reference, _report_r4, _rows_r4, summary_r4 = read_run(r4, "r4")
    stream, _report_vk, _rows_vk, summary_vk = read_run(vk, "vk")
    require(summary_r4["log_sha256"] != summary_vk["log_sha256"], "distinct runs required")
    agreement(reference, stream)
    text = {"r4": (r4 / "game.log").read_text(errors="replace"),
            "vk": (vk / "game.log").read_text(errors="replace")}
    binds, bind_kinds = {}, {}
    for label in ("r4", "vk"):
        binds[label], bind_kinds[label] = check_binds(raw, text[label], label, foliage=True)
    require(binds["r4"] == binds["vk"], "LEVELMAT bind rows differ between R4 and Vulkan")
    catalog = level_catalog.parse_level_sources(raw)
    level_catalog.check_ranges(catalog)
    model = diagnostic_model(raw, catalog)
    require(model["kinds"] == {row["shader"]: row["kind"] for row in binds["vk"]},
            "bound LEVELMAT kinds disagree with the raw Diagnostic model")
    frames = {"r4": reference, "vk": stream}
    groups = {label: parse_gap_stream(text[label], frames[label], label) for label in ("r4", "vk")}
    for label in ("r4", "vk"):
        check_gaps(groups[label], frames[label], model["shader_of_visual"],
                   frozenset(model["diagnostic_ids"]), label)
    require(groups["r4"] == groups["vk"], "CORDONGAP sequences differ between R4 and Vulkan")
    verify_lossless(groups["r4"])
    valid, progressive = foliage_ranges(catalog)
    tree_model = tree_receipts.tree_model(raw, catalog)
    samples = {}
    for play in SAMPLES:
        samples[play] = check_sample_play({"r4": r4, "vk": vk}, play,
                                          {label: groups[label][play]["rows"] for label in ("r4", "vk")},
                                          reference[play], model["kinds"], valid, progressive, tree_model)
    report = assemble_report(model, groups["r4"], samples,
                             {"r4": summary_r4, "vk": summary_vk,
                              "stream_sha256": {label: stream_digest(groups[label])
                                                for label in ("r4", "vk")}},
                             len(binds["vk"]), bind_kinds["vk"])
    return finalize_report(report)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    args = parser.parse_args()
    print(json.dumps(verify(args.raw, args.r4, args.vk), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
