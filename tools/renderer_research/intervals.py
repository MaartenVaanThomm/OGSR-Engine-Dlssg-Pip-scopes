"""Partition PiP GPU timestamps by boundaries in the December 2026 Tracy exports."""
import argparse
import csv
import json
from pathlib import Path
from statistics import mean, median


def summarize(path):
    meta = json.loads(path.read_text(encoding="utf-8-sig"))

    def read(key):
        raw = meta[key]
        local = path.parent / raw.replace("\\", "/").split("/")[-1]
        return (local if local.exists() else Path(raw)).read_text(
            encoding="utf-8-sig", errors="replace"
        ).splitlines()

    frames = [r for r in csv.DictReader(read("frame_csv")) if r["counted"] == "1"]
    off, on = ([float(r["frame_ms"]) for r in frames if r["pip"] == p] for p in ("0", "1"))
    ranges = []
    for mode in ("0", "1"):
        segments = {}
        for row in frames:
            if row["pip"] == mode:
                segments.setdefault((row["seg"], row["attempt"]), []).append(float(row["frame_ms"]))
        averages = list(map(mean, segments.values()))
        if len(averages) != 3:
            raise ValueError(f"{path}: expected three counted segments for mode {mode}")
        ranges.append(max(averages) - min(averages))
    cpu = [s.rsplit(",", 5) for s in read("tracy_cpu_csv") if s.startswith("pip_rr_sun,")]
    if len(cpu) != 1:
        raise ValueError(f"{path}: expected one aggregate pip_rr_sun row")

    names = ("pip_render", "pip_rr_gpu_gbuffer", "pip_rr_gpu_lights", "pip_rr_gpu_combine")
    zones = {n: [] for n in names}
    for line in read("tracy_gpu_csv"):
        name = line.partition(",")[0]
        if name in zones:
            start, duration = map(int, line.rsplit(",", 2)[1:])
            zones[name].append((start, start + duration))
    for events in zones.values():
        events.sort()
    outer = zones["pip_render"]
    if not outer or any(a[1] > b[0] for a, b in zip(outer, outer[1:])):
        raise ValueError(f"{path}: missing or overlapping PiP timestamps")
    spans = []
    for (a, h), (b, c), (d, e), (f, g) in zip(*zones.values(), strict=True):
        edges = [a, b, c, d, e, f, g, h]
        if edges != sorted(edges):
            raise ValueError(f"{path}: out-of-order or uncontained zones at {a}")
        spans.append([(y - x) / 1e6 for x, y in zip(edges, edges[1:])])
    print(path.stem, meta["exe_hash"][:16], meta.get("ablation_cvar") or "control")
    print(f"counted mean off {mean(off):.4f} on {mean(on):.4f} delta {mean(on)-mean(off):.4f} ms")
    print(f"segment range max {max(ranges):.4f} ms")
    print(f"CPU sun n={cpu[0][-5]} mean {int(cpu[0][-4])/1e6:.4f} ms")
    print(f"GPU n={len(spans)} ms  before  gbuffer  gap1  lights  gap2  combine  after  total")
    for stat in (mean, median):
        values = [stat(col) for col in zip(*spans)] + [stat(map(sum, spans))]
        print(stat.__name__, *(f"{v:.6f}" for v in values))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifests", nargs="+", type=Path)
    for manifest in parser.parse_args().manifests:
        summarize(manifest)
