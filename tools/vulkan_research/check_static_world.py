"""Bind N3 fixed-camera indexed submissions to the N1 Cordon inputs. GPT-6.3 Astra (Codex)."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import sys

import numpy as np

from check_world_planes import validate_capture, serialize_capture

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/renderer_research/level_catalog"))
import level_catalog
from check_r4_selection import source_shaders


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def expected(raw):
    """Derive every selected range from the packed files, independently of C++."""
    pins = json.loads((ROOT / "docs/renderer/vulkan/n1-inputs.json").read_text())
    for name in ("level", "level.geom", "level.geomx"):
        require(sha(raw / name) == pins["files"][name]["sha256"], f"wrong source {name}")
    catalog = level_catalog.parse_level_sources(raw)
    level_catalog.check_ranges(catalog)
    shaders = source_shaders(raw)
    rows, families = [], {}
    counts = Counter()
    for v in catalog["visuals"]:
        if v["type"] in (1, 6):
            counts["structural"] += 1
            continue
        r = v["normal"]
        shader, _, textures = shaders[v["shaderId"]].lower().partition("/")
        terrain = shader.startswith("levels\\l01_escape_")
        if (v["type"] != 0 or not r["valid"] or v["normal_wins"]
                or (not terrain and shader not in ("default", "def_shaders\\def_vertex"))):
            counts["unsupported"] += 1
            continue
        vb = catalog["n_vbs"][r["vbId"]]
        if (0, 2, 0, 0, 0, 0) not in vb["elems"]:
            counts["unsupported"] += 1
            continue
        counts["terrain" if terrain else "default"] += 1
        # A non-terrain shader alone does not establish a building. Require a
        # visible roof or wall material, and report this proxy separately.
        base = textures.partition(",")[0]
        wall = any(word in base for word in ("wall", "stena", "brick", "roof", "kirp"))
        families[v["index"] + 1] = "terrain" if terrain else "roof_or_wall" if wall else "other_base"
        rows.append((len(rows), v["index"], v["shaderId"], r["vbId"], r["ibId"], vb["stride"],
                     r["vBase"], r["vCount"], r["iBase"], r["iCount"]))
    require(sum(counts.values()) == len(catalog["visuals"]), "unaccounted visuals")
    buffers = catalog["n_vbs"] + catalog["n_ibs"]
    staged = sum((len(b["raw"]) * (2 if "stride" not in b else 1) + 3) & ~3 for b in buffers)
    meta = dict(visuals=len(catalog["visuals"]), draws=len(rows), **counts,
                vbs=len(catalog["n_vbs"]), ibs=len(catalog["n_ibs"]), bytes=staged,
                triangles=sum(row[-1] // 3 for row in rows),
                geometry=level_catalog.geometry_digest(catalog)[0], materials=catalog["materials_hash"])
    return rows, families, meta


def check_log(text, meta, width, height, *, recorded=None):
    if recorded is None:
        recorded = meta
    events = [
        ("game ready", dict(validation=1)),
        ("level_Load", dict(level="l01_escape")),
        ("world source", dict(geometry=meta["geometry"], materials=meta["materials"], warnings=0)),
        ("world selection", {k: meta[k] for k in ("visuals", "draws", "terrain", "default", "structural", "unsupported")}),
        ("world staged", dict(generation=1, **{k: meta[k] for k in ("vbs", "ibs", "bytes")})),
        ("world recorded", dict(generation=1, extent=f"{width}x{height}", draws=recorded["draws"], triangles=recorded["triangles"])),
        ("world presented", dict(generation=1)),
        ("game deliberate stop", dict(boundary="Render->level_Load")),
        ("world unloaded", dict(generation=1)),
        ("game teardown", dict(validationErrors=0, validationWarnings=0)),
        ("game exit=0", {}),
    ]
    last = -1
    fields = {}
    lines = text.splitlines()
    for key, wanted in events:
        hits = [i for i, line in enumerate(lines) if line.endswith("R5VK " + key) or "R5VK " + key + " " in line]
        require(len(hits) == 1 and hits[0] > last, "missing, repeated or misplaced " + key)
        last = hits[0]
        fields[key] = dict(re.findall(r"(\w+)=([^\s]+)", lines[last]))
        for name, value in wanted.items():
            require(fields[key].get(name) == str(value), f"{key} mismatch in {name}")
    status = fields["game teardown"]
    serial = int(fields["world recorded"]["serial"])
    require(serial == int(fields["world presented"]["serial"]), "world serial mismatch")
    require(int(status["begun"]) == int(status["presented"]) == serial + 1, "presentation count")
    require(int(status["swapchainsCreated"]) == int(status["swapchainsDestroyed"]) > 0, "swapchain leak")
    for marker in ("R5VK requested=renderer_r5_vk mode=game", "validation layer VK_LAYER_KHRONOS_validation",
                   "Game test is successfully loaded from file", "27265 objects are successfully loaded",
                   "R5VK game first UI present"):
        require(marker in text, "absent save or validation marker " + marker)
    require(not re.search(r"forbidden D3D|Selected GPU \[vendor|CHW::DestroyDevice|FATAL ERROR|R5VK game validation error", text),
            "failed game operation or R4")
    for notice in re.findall(r"R5VK game validation warning: (.*)", text):
        require(re.fullmatch(r"Layer name GalaxyOverlayVkLayer(?:_VERBOSE|_DEBUG)? does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*", notice),
                "unexpected validation notice")
    rejected = re.findall(r"! R5VK (.*)", text)
    controls = "R5VK game controls passed=1" in text
    require(len(rejected) == 2 * int(controls) and all(re.fullmatch(r"game rejected invalid or stale texture handle \d+\s*", m)
            for m in rejected), "unexpected diagnostic rejection")
    return dict(serial=serial, presented=int(status["presented"]), validation_errors=0, validation_warnings=0)


def verify(run, rows, families, meta, width, height):
    result = validate_capture(run / "world", width, height, "main")
    require(not result.errors, str(result.errors[:4]))
    require(result.rows == rows, "issued rows differ from independently decoded source order or ranges")
    ids, counts = np.unique(np.frombuffer(result.raw_bytes["id"], dtype="<u4"), return_counts=True)
    pixels = Counter()
    for identity, count in zip(ids, counts, strict=True):
        if identity:
            pixels[families[int(identity)]] += int(count)
    require(pixels["terrain"] and pixels["roof_or_wall"], "missing terrain or building material coverage")
    record = json.loads((run / "run.json").read_bytes())
    require(record["exit"] == 0 and record["restored"] is True and "-vk_world" in record["args"].split(),
            "run failed or installation not restored")
    log = run / "game.log"
    lifecycle = check_log(log.read_text(encoding="utf-8", errors="replace"), meta, width, height)
    report = serialize_capture(result)
    del report["dir"], report["issued"]["path"]
    return dict(tag=run.name, log_sha256=sha(log), lifecycle=lifecycle, pixels=pixels, capture=report)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="N1 Escape raw directory")
    parser.add_argument("run", type=Path, nargs="*")
    parser.add_argument("--width", type=int, default=2560)
    parser.add_argument("--height", type=int, default=1440)
    args = parser.parse_args()
    rows, families, meta = expected(args.raw)
    reports = [verify(r, rows, families, meta, args.width, args.height) for r in args.run]
    print(json.dumps(dict(source=meta, runs=reports), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
