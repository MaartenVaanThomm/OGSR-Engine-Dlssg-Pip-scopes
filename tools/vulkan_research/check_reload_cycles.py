"""Verify N5 Vulkan 3-cycle level reload run (legacy game + N52Engine2 + UI slots).

Author: Gemini 4 Hydrogen Medium. CPU only.

Verifies one startup, three ordered world generations (1, 2, 3) with clean
disconnect/unload/LEVELTEX-unload boundaries between cycles, pinned fixture
hashes in run.json, exact geometry/graph/material/texture census (403 textures
with verified hashes, 548 LEVELMAT binds each generation), continuous world
recorded/presented serials per cycle separated by UI gaps summing to
uiPresented and teardown presented == world + UI, movement and sector 15 in
three *.route.csv files, balanced UI handles/textures, controls, validation,
and one clean shutdown. Reports a pathless JSON summary.

Usage:

    py -3.11 -B check_reload_cycles.py RUN_DIR
"""

from pathlib import Path
import argparse
import csv
import hashlib
import json
import math
import re

EXPECTED_FIXTURE_HASHES = {
    "n5-cycle1.imr": "E7B9E2296253BA1DBCCEAE1995C4B95359CD218C0745B17E3D4492504C416AF6",
    "n5-cycle2.imr": "86869F300DB3FE6A7AC5920A98E47A29FFA4E27D4C343557642CCB8044C17A72",
    "n5-cycle3.imr": "7FB8CC84110BF0EB43D878FC39BF6BAA1026A5E043CA668DDA7E8C9D98E031E6",
    "n5-load2.ltx": "07B51C6ED520ADC537AE81B6A0BDE491938B7DFDD3DC6F533573A422278139AE",
    "n5-load3.ltx": "64DACBD8CB64082C46B1AF3B9FC4EF34BC460D5083DAE4627F3EAF7794A81782",
}

EXPECTED_GEOMETRY_HASH = "19649977541bcc79"
EXPECTED_MATERIALS_HASH = "043d0e62b9ce34ea"
EXPECTED_GRAPH_HASH = "8ddb6a37ecbd95ae"
EXPECTED_RETAINED_BYTES = 88171692
EXPECTED_TEXTURE_COUNT = 403
EXPECTED_TEXTURE_MIPS = 3782
EXPECTED_TEXTURE_BYTES = 244023348
EXPECTED_SHADER_BINDINGS = 549
EXPECTED_LEVELMAT_COUNT = 548
EXPECTED_VBS = 22
EXPECTED_IBS = 10
EXPECTED_STAGED_BYTES = 64034736
EXPECTED_SELECTION = (16513, 4183, 551, 3632, 5097, 7233)
EXPECTED_SURFACE_ENTRIES = (11416, 671, 7906, 2778, 61, 5097, 0)

CYCLES = (1, 2, 3)

FORBIDDEN_LOG_RE = re.compile(
    r"forbidden D3D|Selected GPU \[vendor|CHW::DestroyDevice|FATAL ERROR|"
    r"R5VK game validation error|R5VK game failed:|R5VK game device teardown reported failure"
)
ALLOWED_WARN_RE = re.compile(
    r"Layer name GalaxyOverlayVkLayer(?:_VERBOSE|_DEBUG)? does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*"
)


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def _counters(prefix, text):
    matches = re.findall(re.escape(prefix) + r"([^\r\n]+)", text)
    require(len(matches) == 1, f"expected exactly 1 line for {prefix!r}, got {len(matches)}")
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", matches[0])}


def _check_run_json(run_dir):
    record = json.loads((run_dir / "run.json").read_bytes())
    require(record.get("exit") == 0 and record.get("restored") is True, "run.json exit or restored")
    inputs = record.get("reloadInputs")
    require(isinstance(inputs, list) and len(inputs) == len(EXPECTED_FIXTURE_HASHES), "reloadInputs count")
    seen = {}
    for entry in inputs:
        name = entry.get("file")
        digest = str(entry.get("sha256", "")).upper()
        require(name in EXPECTED_FIXTURE_HASHES and name not in seen, f"unexpected or duplicate fixture {name}")
        require(digest == EXPECTED_FIXTURE_HASHES[name], f"fixture hash mismatch for {name}")
        seen[name] = digest
    args = str(record.get("args", "")).split()
    require("-vk_controls" in args, "missing -vk_controls in run.json args")
    return record, True


def _check_startup_and_fatal(text):
    require(not FORBIDDEN_LOG_RE.search(text), "fatal, R4, or validation/teardown failure in game.log")
    warnings = re.findall(r"R5VK game validation warning: (.*)", text)
    for warning in warnings:
        require(ALLOWED_WARN_RE.fullmatch(warning) is not None, f"unexpected validation warning: {warning}")

    startup_markers = (
        "R5VK requested=renderer_r5_vk mode=game",
        "R5VK game validation layer VK_LAYER_KHRONOS_validation",
        "R5VK game ready ",
        "R5VK game device ready extent=2560x1440 validation=1",
        "R5VK live start frame=",
        "R5VK game first UI present ",
        "R5VK game first present ",
    )
    pos = 0
    for marker in startup_markers:
        if marker != "R5VK live start frame=":
            require(text.count(marker) == 1, f"expected 1 startup marker {marker!r}")
        idx = text.find(marker, pos)
        require(idx != -1, f"unordered startup marker {marker!r}")
        pos = idx + len(marker)
    require("slots=2 validation=1" in text, "missing slots=2 validation=1")
    return pos, len(warnings)


def _check_controls(text, controls_enabled):
    if not controls_enabled:
        return
    for marker in (
        "R5VK game controls generationReuseRejected=1 queuedOverlapControl=1",
        "R5VK game controls passed=1",
        "R5VK game controls duplicateSlotRejected=1 staleDrawRejected=1 queuedTextureRetained=1",
    ):
        require(marker in text, f"missing control marker {marker!r}")


def _check_generations(text, start_pos):
    require(len(re.findall(r"R5VK live start frame=", text)) == 3, "expected 3 R5VK live start lines")
    pos = start_pos
    for gen in CYCLES:
        markers = []
        if gen > 1:
            markers.append("R5VK live start frame=")
        markers.extend([
            "Game test is successfully loaded from file",
            "R5VK level_Load level=l01_escape bytes=5588481 frame=",
            f"R5VK world staged generation={gen} vbs={EXPECTED_VBS} ibs={EXPECTED_IBS} bytes={EXPECTED_STAGED_BYTES}",
        ])
        if gen > 1:
            markers.append(f"R5VK world staleRejected={gen - 1} current={gen}")
        markers.extend([
            f"R5VK textures begin generation={gen} count={EXPECTED_TEXTURE_COUNT}",
            f"R5VK textures ready generation={gen} count={EXPECTED_TEXTURE_COUNT}",
            f"R5VK surface ready generation={gen} bindings={EXPECTED_SHADER_BINDINGS} vbs={EXPECTED_VBS} textures={EXPECTED_TEXTURE_COUNT}",
            f"R5VK surface begin generation={gen} bindings={EXPECTED_SHADER_BINDINGS} vbs={EXPECTED_VBS}",
            f"R5VK world loaded level=l01_escape generation={gen}",
            "R5VK live entering object creation",
            "- Game configuring : Started",
            "- Game configuring : Finished",
            f"n5-cycle{gen}.imr",
            f"immersion_replay: marker loaded{gen} frame=",
            "immersion_replay: done ",
        ])
        if gen < CYCLES[-1]:
            markers.append("R5VK live disconnect pending_start=1 frame=")
        markers.extend([
            "- Disconnect",
            "~ ObjectResources unload...",
            "~ ObjectResources unload completed!",
            f"R5VK world unloaded generation={gen}",
            f"LEVELTEX unload {EXPECTED_TEXTURE_COUNT}",
            "R5VK level_Unload frame=",
        ])
        for marker in markers:
            idx = text.find(marker, pos)
            require(idx != -1, f"cycle {gen} missing or unordered marker {marker!r}")
            pos = idx + len(marker)

    require(len(re.findall(r"R5VK world loaded level=l01_escape generation=\d+", text)) == 3, "world loaded count")
    require(len(re.findall(r"R5VK world unloaded generation=\d+", text)) == 3, "world unloaded count")
    require(len(re.findall(r"LEVELTEX unload \d+", text)) == 3, "LEVELTEX unload count")
    require(len(re.findall(r"- Disconnect\b", text)) == 3, "disconnect count")
    return pos


def _check_census(text):
    src_re = re.compile(
        r"R5VK world source geometry=([0-9a-f]+) materials=([0-9a-f]+) graph=([0-9a-f]+) retained=(\d+) warnings=(\d+)"
    )
    src_matches = src_re.findall(text)
    require(len(src_matches) == 3, f"expected 3 world source lines, got {len(src_matches)}")
    for geom, mats, graph, retained, warns in src_matches:
        require(
            geom == EXPECTED_GEOMETRY_HASH
            and mats == EXPECTED_MATERIALS_HASH
            and graph == EXPECTED_GRAPH_HASH
            and int(retained) == EXPECTED_RETAINED_BYTES
            and int(warns) == 0,
            "world source hash/retained/warnings mismatch",
        )

    sel_re = re.compile(
        r"R5VK world selection visuals=(\d+) draws=(\d+) terrain=(\d+) default=(\d+) structural=(\d+) unsupported=(\d+)"
    )
    sel_matches = [tuple(int(x) for x in m) for m in sel_re.findall(text)]
    require(len(sel_matches) == 3 and all(m == EXPECTED_SELECTION for m in sel_matches), "world selection mismatch")

    surf_re = re.compile(
        r"R5VK surface generation=(\d+) bindings=(\d+) uv=(\d+) entries=(\d+) terrain=(\d+) base=(\d+) cutout=(\d+) diagnostic=(\d+) structural=(\d+) unsupported=(\d+)"
    )
    surf_matches = [tuple(int(x) for x in m) for m in surf_re.findall(text)]
    require(len(surf_matches) == 3, "surface generation count")
    for gen, m in zip(CYCLES, surf_matches):
        require(m[0] == gen and m[1] == EXPECTED_SHADER_BINDINGS and m[2] == EXPECTED_VBS, "surface header mismatch")
        require(m[3:] == EXPECTED_SURFACE_ENTRIES, "surface census mismatch")

    tex_begin = re.findall(r"LEVELTEX begin native=1 shaders=(\d+) textures=(\d+)", text)
    require(len(tex_begin) == 3 and all((int(s), int(t)) == (EXPECTED_SHADER_BINDINGS, EXPECTED_TEXTURE_COUNT) for s, t in tex_begin), "LEVELTEX begin mismatch")
    tex_ready = re.findall(r"LEVELTEX ready (\d+) (\d+) (\d+)", text)
    require(len(tex_ready) == 3 and all((int(c), int(m), int(b)) == (EXPECTED_TEXTURE_COUNT, EXPECTED_TEXTURE_MIPS, EXPECTED_TEXTURE_BYTES) for c, m, b in tex_ready), "LEVELTEX ready mismatch")

    tex_by_gen = {1: [], 2: [], 3: []}
    mat_by_gen = {1: [], 2: [], 3: []}
    current_gen = 0
    for line in text.splitlines():
        m_gen = re.search(r"R5VK textures begin generation=(\d+)", line)
        if m_gen:
            current_gen = int(m_gen.group(1))
            require(current_gen in CYCLES, f"unexpected generation {current_gen}")
            continue
        m_tex = re.search(r"LEVELTEX image (\d+) (\S+) (\S+) (\d+) (\d+) (\d+) (\d+) ([0-9a-f]+) ([0-9a-f]+)", line)
        if m_tex and current_gen:
            idx, name, fmt, w, h, mips, nbytes, expected_h, actual_h = m_tex.groups()
            require(expected_h == actual_h, f"LEVELTEX hash mismatch gen={current_gen} idx={idx}")
            tex_by_gen[current_gen].append((int(idx), name, fmt, int(w), int(h), int(mips), int(nbytes), expected_h))
            continue
        m_mat = re.search(r"LEVELMAT bind (\d+) (.+)$", line)
        if m_mat and current_gen:
            mat_by_gen[current_gen].append((int(m_mat.group(1)), m_mat.group(2).strip()))

    for gen in CYCLES:
        require(len(tex_by_gen[gen]) == EXPECTED_TEXTURE_COUNT, f"gen {gen} LEVELTEX count")
        require([t[0] for t in tex_by_gen[gen]] == list(range(EXPECTED_TEXTURE_COUNT)), f"gen {gen} LEVELTEX indices")
        require(len(mat_by_gen[gen]) == EXPECTED_LEVELMAT_COUNT, f"gen {gen} LEVELMAT count")
        require([m[0] for m in mat_by_gen[gen]] == list(range(1, EXPECTED_LEVELMAT_COUNT + 1)), f"gen {gen} LEVELMAT indices")
        if gen > 1:
            require(tex_by_gen[gen] == tex_by_gen[1], f"gen {gen} LEVELTEX differs from gen 1")
            require(mat_by_gen[gen] == mat_by_gen[1], f"gen {gen} LEVELMAT differs from gen 1")

    return {
        "geometry": EXPECTED_GEOMETRY_HASH,
        "materials": EXPECTED_MATERIALS_HASH,
        "graph": EXPECTED_GRAPH_HASH,
        "textures": EXPECTED_TEXTURE_COUNT,
        "levelmat": EXPECTED_LEVELMAT_COUNT,
    }


def _check_serials(text, ui_presented, total_presented):
    rec = {1: [], 2: [], 3: []}
    pres = {1: [], 2: [], 3: []}
    for gen_s, _slot_s, ser_s in re.findall(r"R5VK world recorded generation=(\d+) .*? slot=(\d+) serial=(\d+)", text):
        gen = int(gen_s)
        require(gen in rec, f"unexpected recorded generation {gen}")
        rec[gen].append(int(ser_s))
    for gen_s, ser_s in re.findall(r"R5VK world presented generation=(\d+) serial=(\d+)", text):
        gen = int(gen_s)
        require(gen in pres, f"unexpected presented generation {gen}")
        pres[gen].append(int(ser_s))

    cycles_info = {}
    ranges = []
    for gen in CYCLES:
        rg = rec[gen]
        pg = pres[gen]
        require(len(rg) > 0 and rg == pg, f"gen {gen} recorded/presented mismatch")
        lo, hi = rg[0], rg[-1]
        require(rg == list(range(lo, hi + 1)), f"gen {gen} serials not continuous")
        ranges.append((lo, hi))
        cycles_info[f"cycle_{gen}"] = {"count": len(rg), "first_serial": lo, "last_serial": hi}

    gap0 = ranges[0][0]
    gap1 = ranges[1][0] - ranges[0][1] - 1
    gap2 = ranges[2][0] - ranges[1][1] - 1
    gap3 = total_presented - 1 - ranges[2][1]
    require(gap0 > 0 and gap1 > 0 and gap2 > 0 and gap3 >= 0, "invalid UI serial gaps between cycles")
    require(gap0 + gap1 + gap2 + gap3 == ui_presented, "UI serial gaps != uiPresented")
    world_count = sum(len(pres[g]) for g in CYCLES)
    require(world_count == total_presented - ui_presented, "world presents != teardown presented - uiPresented")
    return {"world_presents": world_count, "ui_gaps": [gap0, gap1, gap2, gap3], **cycles_info}


def _check_routes(run_dir):
    csvs = sorted(run_dir.glob("*.route.csv"))
    require(len(csvs) == 3, f"expected 3 *.route.csv files, got {len(csvs)}")
    route_summary = {}
    for gen, csv_path in zip(CYCLES, csvs):
        with csv_path.open(newline="", encoding="utf-8", errors="replace") as handle:
            rows = list(csv.DictReader(handle))
        require(len(rows) > 0, f"empty route csv for cycle {gen}")
        non_flash = [r for r in rows if r.get("flash") != "1"]
        require(len(non_flash) > 1, f"missing non-flash rows for cycle {gen}")
        require(all(r.get("level") == "l01_escape" and r.get("sector") == "15" for r in rows), f"sector/level mismatch cycle {gen}")

        play_frames = [int(float(r["play_frame"])) for r in non_flash]
        require(play_frames == list(range(len(non_flash))), f"non-contiguous play_frame cycle {gen}")
        dev_frames = [int(r["dev_frame"]) for r in rows]
        require(all(b > a for a, b in zip(dev_frames, dev_frames[1:])), f"non-monotonic dev_frame cycle {gen}")

        marker_rows = [r for r in non_flash if r.get("marker") == f"loaded{gen}"]
        require(len(marker_rows) == 1, f"expected 1 loaded{gen} marker")
        require((int(marker_rows[0]["state"]) & 1) == 1, f"loaded{gen} missing actor forward bit")
        fwd_count = sum(1 for r in non_flash if int(r["state"]) & 1)
        require(fwd_count > 0, f"no forward movement rows in cycle {gen}")

        x0, y0, z0 = float(non_flash[0]["actor_x"]), float(non_flash[0]["actor_y"]), float(non_flash[0]["actor_z"])
        x1, y1, z1 = float(non_flash[-1]["actor_x"]), float(non_flash[-1]["actor_y"]), float(non_flash[-1]["actor_z"])
        disp = math.sqrt((x1 - x0) ** 2 + (y1 - y0) ** 2 + (z1 - z0) ** 2)
        require(disp > 1.0, f"cycle {gen} displacement {disp:.3f}m <= 1.0m")
        route_summary[f"cycle_{gen}"] = {
            "rows": len(rows),
            "non_flash": len(non_flash),
            "forward_rows": fwd_count,
            "displacement_m": round(disp, 4),
            "sector": 15,
        }
    return route_summary


def check(run_dir):
    run_dir = Path(run_dir)
    _record, controls_enabled = _check_run_json(run_dir)
    raw = (run_dir / "game.log").read_bytes()
    text = raw.decode(errors="replace")

    pos, warnings_count = _check_startup_and_fatal(text)
    _check_controls(text, controls_enabled)
    pos = _check_generations(text, pos)

    for marker in (
        "R5VK game closing",
        "VKUI teardown ",
        "R5VK game vkwsi: destroyed (swapchains created=1 destroyed=1)",
        "R5VK game UI teardown ",
        "R5VK game teardown ",
        "R5VK game exit=0",
    ):
        require(text.count(marker) == 1, f"expected 1 shutdown marker {marker!r}")
        idx = text.find(marker, pos)
        require(idx != -1, f"unordered shutdown marker {marker!r}")
        pos = idx + len(marker)

    engine = _counters("VKUI teardown ", text)
    ui = _counters("R5VK game UI teardown ", text)
    game = _counters("R5VK game teardown ", text)

    require(game["validationErrors"] == 0 and game["validationWarnings"] == 0 and engine["drawFailures"] == 0, "validation or draw failure")
    require(game["swapchainsCreated"] == game["swapchainsDestroyed"] == 1, "swapchain leak")
    require(game["begun"] == game["presented"] > 1, "game presentation mismatch")
    require(ui["uiFrames"] == ui["uiPresented"] > 1, "UI presentation mismatch")
    require(ui["texturesCreated"] == ui["texturesDestroyed"] == ui["handlesReleased"] >= 3, "UI texture handle imbalance")
    require(ui["liveTextureBytes"] == 0 and ui["handlesAtShutdown"] == 0, "live UI resources at shutdown")
    require(engine["fontTriangles"] == 2 * engine["fontGlyphQuads"] > 0, "font triangles")
    require(engine["texturedTriangles"] > 0 and engine["scissoredBatches"] > 0, "UI coverage")
    require(ui["staleRejected"] == 2 * int(controls_enabled) and ui["earlyReuseRejected"] == int(controls_enabled), "control rejection counters")
    require(ui["controlTextureRetired"] == 1, "controlTextureRetired")
    require(ui["vertices"] == 3 * (int(controls_enabled) + engine["texturedTriangles"] + engine["fontTriangles"]), "submitted vertices")
    require(ui["batches"] == int(controls_enabled) + engine["texturedBatches"] + engine["fontBatches"], "submitted batches")
    require(ui["slotsOutstandingHighWater"] == 2 and ui["fenceProtectedReuses"] == ui["uiFrames"] - 2 > 0, "frame slot rotation")
    require(ui["vertexUploadBytes"] == ui["vertices"] * 20 and ui["slotUploadCapacity"] >= ui["peakFrameUploadBytes"] > 0, "vertex uploads")

    census = _check_census(text)
    serials = _check_serials(text, ui["uiPresented"], game["presented"])
    routes = _check_routes(run_dir)

    return {
        "ok": True,
        "log_sha256": hashlib.sha256(raw).hexdigest(),
        "controls": controls_enabled,
        "allowed_overlay_warnings": warnings_count,
        "census": census,
        "serials": serials,
        "routes": routes,
        "engine": engine,
        "ui": ui,
        "game": game,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    print(json.dumps(check(parser.parse_args().run_dir), indent=2))


if __name__ == "__main__":
    main()
