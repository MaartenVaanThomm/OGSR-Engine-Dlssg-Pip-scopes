"""Verify N4.4 atmosphere Cordon pairs (R4 vs Vulkan), sky background.

Mistral Large 4 (mistral-large-4-0), December 2026. CPU only. Runs every N4.3
foliage gate unchanged (via check_foliage_cordon with atmosphere=True) except
that the background is now the sky: id 0, depth 1, opaque alpha 255 on every
pixel; diagnostic magenta is still required on kind 0. All planes (id, depth,
color incl. sky, raw main.issued receipts, main.trees) stay strict byte-exact
across the pair.
N5 optional parameterization by Gemini 4 Hydrogen Medium.

New N4.4 gates, fail closed with no silent threshold:

- Each game.log carries exactly one canonical ordered
  LEVELSKY <dev> main <17 space-separated lowercase hex8 words> and one
  CORDONVP <dev> main <16 space-separated lowercase hex8 words> per each of
  the 1901 CORDONLIVE records, in device frame order, main view only. Log
  prefixes are allowed; extras, malformed rows, duplicates, reordering,
  leading zeros and suffixes reject. Both streams must agree exactly.
- LEVELSKY words must decode through level_live.sky_words_to_f32 and pass
  level_live.sky_env_problems; CORDONVP words are 16 row-major bit words of
  Device.mFullTransform and must be finite.
- Independent grid sky oracle (level_live.sky_pixel_rgba verbatim) at stride
  SKY_GRID_STRIDE over every sky (id 0) pixel on the grid at all ten samples:
  at most 1 RGB code away from the oracle outside cosine > SKY_RIM_COSINE.
  Reports per-sample and aggregate probe counts, rejected rim counts, max
  delta, sky pixel counts and distinct environments; the aggregate probe
  count outside the rim must be nonzero.

Usage:

    python -B check_atmosphere_cordon.py RAW_LEVEL_DIR R4_FOLDER VULKAN_FOLDER
"""


from pathlib import Path
import argparse
import json
import re
import sys

import numpy as np

from check_static_world import ROOT, require
from check_live_cordon import (
    ROUTE,
    SAMPLES,
    agreement,
    read_run,
    route,
)
from check_surface_cordon import check_binds, load_capture
import check_foliage_cordon as foliage
from check_foliage_cordon import check_tree_frames, tree_rows

sys.path.insert(0, str(ROOT / "tools/renderer_research/level_live"))
from level_live import (  # noqa: E402
    SKY_GRID_STRIDE,
    SKY_RIM_COSINE,
    SKY_WORD_COUNT,
    hex_words_to_f32,
    sky_env_problems,
    sky_pixel_rgba,
    sky_words_to_f32,
)

WIDTH, HEIGHT = 2560, 1440
VP_WORD_COUNT = 16
# ASCII-only on purpose: a fullmatch forbids any suffix and the marker count
# check forbids a prefix containing the marker twice.
SKY_RE = re.compile(r"LEVELSKY ([0-9]+) main ((?:[0-9a-f]{8} ){16}[0-9a-f]{8})")
VP_RE = re.compile(r"CORDONVP ([0-9]+) main ((?:[0-9a-f]{8} ){15}[0-9a-f]{8})")


def _marker_rows(text, label, devs, marker, regex, frame_count=1901):
    """Strictly parse one canonical ordered <marker> <dev> main <N lowercase
    hex8 words> row per CORDONLIVE record: exactly one marker per physical
    line, one row per play, in device order, view main. Prefixes before the
    single marker token are allowed. Rejects malformed, extra, duplicate or
    reordered rows and leading-zero devs."""
    rows = []
    for i, line in enumerate(text.splitlines()):
        if marker not in line:
            continue
        require(line.count(marker) == 1, f"{label}: multiple {marker} markers on line {i}")
        match = regex.fullmatch(line[line.index(marker):])
        require(match, f"{label}: malformed {marker} line at {i}")
        dev = foliage._canonical_uint32(match.group(1), label, i, "dev")
        rows.append(dict(dev=dev, words=tuple(match.group(2).split())))
    require(len(rows) == len(devs) == frame_count, f"{label}: {marker} stream length {len(rows)}")
    for i, (row, dev) in enumerate(zip(rows, devs)):
        require(row["dev"] == dev, f"{label}: {marker} dev/order mismatch at {i}")
    return rows


def sky_rows(text, label, devs, frame_count=1901):
    """LEVELSKY <dev> main <17 hex8 words> rows, one per CORDONLIVE record."""
    return _marker_rows(text, label, devs, "LEVELSKY", SKY_RE, frame_count=frame_count)


def vp_rows(text, label, devs, frame_count=1901):
    """CORDONVP <dev> main <16 hex8 words> rows, one per CORDONLIVE record."""
    return _marker_rows(text, label, devs, "CORDONVP", VP_RE, frame_count=frame_count)


def sky_vals(row, label, i):
    """Decode one LEVELSKY row through level_live and require a valid env."""
    require(len(row["words"]) == SKY_WORD_COUNT, f"{label}: LEVELSKY word count at {i}")
    vals = sky_words_to_f32(row["words"])
    require(vals is not None, f"{label}: LEVELSKY malformed words at {i}")
    problems = sky_env_problems(vals)
    require(not problems, f"{label}: LEVELSKY {problems} at {i}")
    return vals


def vp_matrix(row, label, i):
    """Decode one CORDONVP row as 16 row-major finite bit words (Device.mFullTransform)."""
    require(len(row["words"]) == VP_WORD_COUNT, f"{label}: CORDONVP word count at {i}")
    m = hex_words_to_f32(list(row["words"]))
    require(m is not None, f"{label}: CORDONVP malformed words at {i}")
    require(bool(np.all(np.isfinite(m))), f"{label}: CORDONVP nonfinite at {i}")
    return m


def sky_probe(color_bytes, id_arr, vp, vals, label):
    """Independent double-precision grid sky oracle over every sky (id 0)
    pixel on the SKY_GRID_STRIDE grid: at most 1 RGB code from sky_pixel_rgba
    outside cosine > SKY_RIM_COSINE (the rim is excluded from the tolerance
    probe only; the exact pair compare covers the whole frame)."""
    color = np.frombuffer(color_bytes, dtype=np.uint8).reshape(-1, 4)
    fg = id_arr != 0
    checked = rim_excluded = 0
    max_diff = 0
    for py in range(0, HEIGHT, SKY_GRID_STRIDE):
        for px in range(0, WIDTH, SKY_GRID_STRIDE):
            p = py * WIDTH + px
            if fg[p]:
                continue
            er, eg, eb, _ea, cosine = sky_pixel_rgba(vp, vals, px, py, WIDTH, HEIGHT)
            actual = color[p]
            diffs = (abs(int(actual[0]) - er), abs(int(actual[1]) - eg),
                     abs(int(actual[2]) - eb))
            if cosine > SKY_RIM_COSINE:
                rim_excluded += 1
            else:
                checked += 1
                max_diff = max(max_diff, *diffs)
    require(max_diff <= 1, f"{label}: sky oracle max RGB code diff {max_diff} outside rim")
    return dict(checked=checked, rim_excluded=rim_excluded, max_rgb_delta=max_diff,
                sky_pixels=int(np.count_nonzero(~fg)))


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
    devs = [f["dev"] for f in reference]
    # All N4.3 gates, unchanged, with the sky background enabled.
    trees_r4 = tree_rows((r4 / "game.log").read_text(errors="replace"), "r4", devs)
    trees_vk = tree_rows((vk / "game.log").read_text(errors="replace"), "vk", devs)
    require(trees_r4 == trees_vk, "LEVELTREE rows differ between R4 and Vulkan")
    check_tree_frames(trees_r4, reference, "r4")
    check_tree_frames(trees_vk, stream, "vk")
    binds_r4, _ = check_binds(raw, (r4 / "game.log").read_text(errors="replace"), "r4", foliage=True)
    binds_vk, kinds_vk = check_binds(raw, (vk / "game.log").read_text(errors="replace"), "vk", foliage=True)
    require(binds_r4 == binds_vk, "LEVELMAT bind rows differ between R4 and Vulkan")
    kind_of_shader = {row["shader"]: row["kind"] for row in binds_vk}
    # N4.4 marker streams: one ordered LEVELSKY and CORDONVP row per record.
    skies_r4 = sky_rows((r4 / "game.log").read_text(errors="replace"), "r4", devs)
    skies_vk = sky_rows((vk / "game.log").read_text(errors="replace"), "vk", devs)
    require(skies_r4 == skies_vk, "LEVELSKY rows differ between R4 and Vulkan")
    vps_r4 = vp_rows((r4 / "game.log").read_text(errors="replace"), "r4", devs)
    vps_vk = vp_rows((vk / "game.log").read_text(errors="replace"), "vk", devs)
    require(vps_r4 == vps_vk, "CORDONVP rows differ between R4 and Vulkan")
    for i, row in enumerate(vps_r4):
        vp_matrix(row, "r4", i)
    for i, row in enumerate(vps_vk):
        vp_matrix(row, "vk", i)
    for i, row in enumerate(skies_r4):
        sky_vals(row, "r4", i)
    for i, row in enumerate(skies_vk):
        sky_vals(row, "vk", i)
    # N4.3 sample gates with the sky background (byte-exact pair, receipts,
    # trees, diagnostic listing all included).
    samples, pm = foliage.check_samples(raw, [r4, vk], [reference, stream], trees_vk,
                                        kind_of_shader, atmosphere=True)
    # N4.4 grid sky oracle at all ten samples on the R4 side (the pair is
    # already proven byte-exact on every plane).
    sky_samples = {}
    total = dict(checked=0, rim_excluded=0, max_rgb_delta=0, sky_pixels=0)
    environments = set()
    for i in SAMPLES:
        run, id_arr, _ = load_capture(r4 / "world" / f"f{i}", WIDTH, HEIGHT, foliage=True)
        probe = sky_probe(run.raw_bytes["color"], id_arr,
                          vp_matrix(vps_r4[i], "r4", i), sky_vals(skies_r4[i], "r4", i),
                          f"play {i}")
        sky_samples[i] = probe
        environments.add(skies_r4[i]["words"])
        total["checked"] += probe["checked"]
        total["rim_excluded"] += probe["rim_excluded"]
        total["max_rgb_delta"] = max(total["max_rgb_delta"], probe["max_rgb_delta"])
        total["sky_pixels"] += probe["sky_pixels"]
    require(total["checked"] > 0, "no aggregate sky probes outside the rim")
    return dict(runs={"r4": summary_r4, "vk": summary_vk},
                play_frames=len(reference), exact_ordered_frames=len(reference),
                bind_rows=len(binds_vk), bind_kinds=kinds_vk,
                leveltree_rows=len(trees_vk), levelsky_rows=len(skies_vk),
                cordonvp_rows=len(vps_vk),
                sky_oracle=dict(per_sample=sky_samples, total=total,
                                distinct_environments=len(environments)),
                samples=samples, **pm)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world/f*)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world/f*)")
    args = parser.parse_args()
    print(json.dumps(verify(args.raw, args.r4, args.vk), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
