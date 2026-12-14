"""Verify live N3 Cordon diagnostics. GPT-6.3 Astra (Codex), December 2026.

N5 optional parameterization by Gemini 4 Hydrogen Medium.
N6.2 pin_sector parameterization by MiMo-V2.6-Pro (Xiaomi, T3 Code); the
defaults keep the N3/N5 behaviour unchanged.
"""
from collections import defaultdict
import csv as csv_mod
from pathlib import Path
import argparse
import hashlib
import json
import re
import struct
import sys

import numpy as np

from check_static_world import ROOT, expected, level_catalog, require, sha
from check_world_planes import validate_capture, compare_reference

ROUTE = ROOT / "tools/renderer_research/route"
sys.path.insert(0, str(ROUTE))
import route_validator as route

SAMPLES = (50, 250, 800, 1600, 1760, 1768, 1769, 1770, 1775, 1900)
RECORD = re.compile(
    r"CORDONLIVE play=(\d+) dev=(\d+) sector=(\d+) sectors=(\d+) traversal=([0-9a-f]{16}) "
    r"candidates=(\d+) visible=([0-9a-f]{16}) skipped=(\d+) progressive=(\d+) empty=(\d+) "
    r"lod=([0-9a-f]{16}) draws=(\d+) issued=([0-9a-f]{16}) invalid=0")
FIELDS = "play dev sector sectors traversal candidates visible skipped progressive empty lod draws issued".split()


def records(text, rows, frame_count=1901, sector_fn=None, pin_sector=True):
    """Parse and cross-check the CORDONLIVE record stream against the route
    rows. pin_sector=False (N6.2 actor route, MiMo-V2.6-Pro) drops only the
    expected-sector pin (the actor route has no N5 sector sequence) while the
    record/row sector agreement and every other rule stay; the default keeps
    the N3/N5 behaviour unchanged."""
    if sector_fn is None:
        sector_fn = lambda i: 15 if i < 1769 else 4
    lines = [line[line.index("CORDONLIVE "):] for line in text.splitlines() if "CORDONLIVE " in line]
    require(len(lines) == len(rows) == frame_count, "incomplete live record stream")
    out = []
    for i, (line, row) in enumerate(zip(lines, rows)):
        match = RECORD.fullmatch(line)
        require(match, f"invalid live record at {i}")
        d = {k: v if k in ("traversal", "visible", "lod", "issued") else int(v)
             for k, v in zip(FIELDS, match.groups())}
        require(d["play"] == i == row["play_frame"] and d["dev"] == row["dev_frame"], f"clock at {i}")
        require(d["sector"] == row["sector"] and d["sectors"]
                and (not pin_sector or d["sector"] == sector_fn(i)), f"sector at {i}")
        require(d["candidates"] == d["draws"] + d["skipped"] + d["empty"] and
                0 <= d["empty"] <= d["progressive"] <= d["draws"] + d["empty"] and d["draws"],
                f"disposition at {i}")
        out.append(d)
    return out


def agreement(actual, reference, frame_count=1901):
    require(len(actual) == len(reference) == frame_count, "frame count")
    for a, b in zip(actual, reference):
        require(a == b, f"play {a['play']} differs in {[k for k in FIELDS if a[k] != b[k]]}")


def check_gpu(text, frames, reload, frame_count=1901):
    require("R5VK live entering object creation" in text and "R5VK game exit=0" in text
            and "slots=2 validation=1" in text and "R5VK game validation layer VK_LAYER_KHRONOS_validation" in text,
            "missing live startup, validation or exit")
    staged = re.findall(r"R5VK world staged generation=(\d+) vbs=22 ibs=10 bytes=64034736", text)
    retired = re.findall(r"R5VK world unloaded generation=(\d+)", text)
    require(staged == retired == (["1", "2"] if reload else ["1"]), "world lifetimes")
    require(text.count("R5VK world source geometry=19649977541bcc79 materials=043d0e62b9ce34ea "
                       "graph=8ddb6a37ecbd95ae retained=88171692 warnings=0") == len(staged), "source identity")
    if reload:
        markers = ("CORDONLIVE play=9 ", "R5VK world unloaded generation=1", "R5VK world staged generation=2",
                   "R5VK world staleRejected=1 current=2", "R5VK world reloaded play=10 generation=2",
                   "CORDONLIVE play=10 ", "CORDONLIVE play=1900 ", "R5VK world unloaded generation=2")
        positions = [text.index(m) for m in markers]
        require(positions == sorted(positions), "reload sequence")
    teardown = re.findall(r"R5VK game teardown begun=(\d+) presented=(\d+) .* validationErrors=0 validationWarnings=0", text)
    require(len(teardown) == 1 and teardown[0][0] == teardown[0][1], "present balance or validation")
    recorded = re.findall(r"R5VK world recorded generation=(\d+) extent=2560x1440 draws=(\d+) "
                          r"triangles=(\d+) slot=(\d+) serial=(\d+)", text)
    presented = re.findall(r"R5VK world presented generation=(\d+) serial=(\d+)", text)
    require([(g, s) for g, _, _, _, s in recorded] == presented and
            len(recorded) == text.count("R5VK world recorded ") == text.count("R5VK world presented "),
            "record/present mismatch")
    total = int(teardown[0][0])
    require(len(recorded) > frame_count and [int(r[4]) for r in recorded] == list(range(total-len(recorded), total)),
            "serial gap")
    parts = text.split("CORDONLIVE play=")[1:]
    for i, (d, part) in enumerate(zip(frames, parts)):
        generation = 2 if reload and i >= 10 else 1
        serial = d["dev"] - 1
        pattern = (rf"R5VK world recorded generation={generation} extent=2560x1440 draws={d['draws']} "
                   rf"triangles=[1-9]\d* slot=[01] serial={serial}\n[^\n]*R5VK world presented "
                   rf"generation={generation} serial={serial}\n")
        require(re.search(pattern, part), f"GPU binding at {i}")
    return dict(presents=total, world_presents=len(recorded), generations=len(staged), stale_rejected=reload,
                validation_errors=0, validation_warnings=0)


def read_run(folder, role, frame_count=1901, completed_frames=None, samples=SAMPLES,
             validate_route=True, sector_fn=None, pin_sector=True):
    if completed_frames is None:
        completed_frames = frame_count + 10
    text = (folder / "game.log").read_text(errors="replace")
    require(f"immersion_replay: done frames={completed_frames} " in text and "FATAL ERROR" not in text, "replay failure")
    csv, = folder.glob("*.route.csv")
    if validate_route:
        report, rows = route.validate_run(csv, route.load_profile(ROUTE / "profiles/cordon-vulkan-n0-preview.json"),
                                          route.load_portal(ROUTE / "portals/l01_escape_portal39.json"))
        require(report.ok and not report.warnings, f"route errors {report.errors} {report.warnings}")
    else:
        report = None
        with csv.open(encoding="utf-8", newline="") as handle:
            rows = [
                {"play_frame": int(float(r["play_frame"])),
                 "dev_frame": int(float(r["dev_frame"])),
                 "sector": int(float(r["sector"]))}
                for r in csv_mod.DictReader(handle)
            ]
    frames = records(text, [row for row in rows if row["play_frame"] >= 0],
                     frame_count=frame_count, sector_fn=sector_fn, pin_sector=pin_sector)
    summary = dict(route_sha256=sha(csv), log_sha256=sha(folder / "game.log"),
                   records_sha256=hashlib.sha256(json.dumps(frames, sort_keys=True).encode()).hexdigest())
    if role == "r4":
        refs = re.findall(r"CORDONREF play=(\d+) draws=(\d+) ok=1", text)
        require("R5VK world " not in text and refs == [(str(i), str(frames[i]["draws"])) for i in samples],
                "R4 reference capture")
    else:
        summary.update(check_gpu(text, frames, role == "reload", frame_count=frame_count))
    return frames, report, rows, summary


def catalog_ranges(raw):
    fixed, _, _ = expected(raw)
    valid = {row[1:] for row in fixed}
    catalog = level_catalog.parse_level_sources(raw)
    progressive = set()
    for v in catalog["visuals"]:
        if v["type"] != 2:
            continue
        r = v["normal"]
        vb = catalog["n_vbs"][r["vbId"]]
        if (0, 2, 0, 0, 0, 0) not in vb["elems"]:
            continue
        progressive.add(v["index"])
        for off, tris, verts in v["normal_wins"]:
            if tris:
                valid.add((v["index"], v["shaderId"], r["vbId"], r["ibId"], vb["stride"],
                           r["vBase"], verts, r["iBase"] + off, tris * 3))
    return valid, progressive


def check_rows(rows, d, valid, progressive):
    require(len(rows) == d["draws"], "issued count")
    require(all(row[1:] in valid for row in rows), "not a packed draw/window")
    require(sum(row[1] in progressive for row in rows) == d["progressive"] - d["empty"], "progressive count")
    digest = level_catalog.fnv1a64(b"".join(struct.pack("<10I", *row) for row in rows))
    require(digest == d["issued"], "issued digest")


def check_samples(raw, folders, streams, samples=SAMPLES):
    valid, progressive = catalog_ranges(raw)
    seen, changes, samples_out = {}, defaultdict(set), {}
    for folder in folders:
        require({f.name for f in (folder / "world").iterdir()} == {f"f{i}" for i in samples}, "capture set")
    for i in samples:
        ref = None
        for folder, stream in zip(folders, streams):
            path = folder / "world" / f"f{i}"
            capture = validate_capture(path, 2560, 1440, "main")
            require(not capture.errors, f"play {i} {capture.errors}")
            check_rows(capture.rows, stream[i], valid, progressive)
            if ref is not None:
                diff = compare_reference(capture, ref)
                require(not diff["errors"], f"play {i} {diff['errors']}")
                continue
            ref = capture
            seen[i] = set(map(int, np.unique(np.frombuffer(ref.raw_bytes["id"], dtype="<u4")))) - {0}
            for row in ref.rows:
                if row[1] in progressive:
                    changes[row[1]].add(row[7:])
            samples_out[i] = dict(stream[i], visible_ids=len(seen[i]), changed_pixels_per_plane=[0, 0, 0],
                                  sha256={p.name: sha(p) for p in sorted(path.iterdir())})
    entered = sorted(seen[1775] - seen[1760])
    left = sorted(seen[1760] - seen[1775])
    require(entered and left, "no doorway turnover")
    variable = sorted(k for k, windows in changes.items() if len(windows) > 1)
    require(variable, "no progressive range changes")
    return dict(samples=samples_out, entering_ids=entered, leaving_ids=left,
                changing_progressive_visuals=len(variable), example_visual=variable[0],
                example_ranges=sorted(changes[variable[0]]))


def verify(raw, folders):
    runs = [read_run(p, role) for p, role in zip(folders, ("r4", "vk", "reload", "reload"))]
    require(len(set(p.resolve() for p in folders)) == len(runs) == 4 and
            len({s["log_sha256"] for _, _, _, s in runs}) == 4, "distinct runs required")
    tol = route.load_tolerances(ROUTE / "profiles/cordon-zero.json")
    reference, report, rows, _ = runs[0]
    for _, rep, data, _ in runs[1:]:
        pair = route.Report("pair")
        route.compare_runs(rows, data, tol, pair)
        route.compare_windows(report, rep, tol, pair)
        require(pair.ok and not pair.warnings, f"route drift {pair.errors}")
    streams = [run[0] for run in runs]
    agreement(reference, streams[1])
    agreement(streams[2], streams[3])
    # Deliberately cold occlusion caches in the lifetime control. Report
    # every mismatch against warm R4. Do not mix it into the parity pair.
    for a, b in zip(reference, streams[2]):
        require(all(a[k] == b[k] for k in ("dev", "sector", "sectors", "traversal")), "reload traversal")
    drift = {k: [a["play"] for a, b in zip(reference, streams[2]) if a[k] != b[k]]
             for k in ("visible", "issued", "lod")}
    return dict(runs={p.name: run[3] for p, run in zip(folders, runs)}, windows=report.info["windows"],
                walk_m=report.info["walk_cam_path_m"], play_frames=len(reference), exact_ordered_frames=len(reference),
                reload_repeat_exact_frames=len(streams[2]), cold_vs_warm_different_plays=drift,
                totals={k: sum(d[k] for d in reference) for k in ("candidates", "draws", "skipped", "progressive", "empty")},
                **check_samples(raw, folders, streams))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("raw", "r4", "vk", "reload_a", "reload_b"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(args.raw, [args.r4, args.vk, args.reload_a, args.reload_b]), indent=2, allow_nan=False))
