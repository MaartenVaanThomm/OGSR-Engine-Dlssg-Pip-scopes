"""Recompute the evidence in docs/DX12_RENDERER_ASSESSMENT.md from local bench manifests."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
from statistics import mean, median


def summarize(manifest):
    meta = json.loads(manifest.read_text(encoding="utf-8-sig"))
    print(manifest.stem, "exe", meta["exe_hash"][:16])

    def lines(key):
        # Prefer sibling exports when a whole run has been copied to another machine.
        path = manifest.parent / meta[key].replace("\\", "/").split("/")[-1]
        if not path.is_file():
            path = Path(meta[key])
        data = path.read_bytes()
        print(key, hashlib.sha256(data).hexdigest()[:16])
        return data.decode("utf-8-sig", errors="replace").splitlines()

    rows = [r for r in csv.DictReader(lines("frame_csv")) if r["counted"] == "1"]
    averages = []
    for mode in ("0", "1"):
        times = sorted(float(r["frame_ms"]) for r in rows if r["pip"] == mode)
        averages.append(mean(times))
        p95 = times[(95 * len(times) - 1) // 100]
        print(f"PiP {mode} n={len(times)} mean/median/p95 ms {mean(times):.4f} {median(times):.4f} {p95:.4f}")
    print(f"Mean delta ms {averages[1] - averages[0]:.4f}")

    # Tracy can write unquoted template commas. Read numeric columns from the right.
    for line in lines("tracy_cpu_csv"):
        name = line.partition(",")[0]
        if name in {"pip_scope_pass", "PresentWait", "Present", "CRenderDevice::FrameMove",
                    "DoRender", "DoRender End", "Render process", "WaitSecondThread"}:
            fields = line.rsplit(",", 5)
            print(f"{name} n={fields[-5]} mean ms {int(fields[-4]) / 1e6:.4f}")

    zones = {"pip_render": [], "Render": []}
    for line in lines("tracy_gpu_csv"):
        name = line.partition(",")[0]
        if name in zones:
            start, duration = map(int, line.rsplit(",", 2)[-2:])
            zones[name].append((start, start + duration))
    pip = sorted(zones["pip_render"])
    if any(first[1] > second[0] for first, second in zip(pip, pip[1:])):
        raise ValueError("Overlapping PiP zones")
    nested, outside = [], []
    j = 0
    for start, end in sorted(zones["Render"]):
        while j < len(pip) and pip[j][1] <= start:
            j += 1
        inside = j < len(pip) and pip[j][0] <= start and end <= pip[j][1]
        if not inside and j < len(pip) and pip[j][0] < end:
            raise ValueError("Partial overlap with PiP")
        (nested if inside else outside).append((end - start) / 1e6)
    if len(nested) != len(pip):
        raise ValueError("Unexpected count of nested Render zones")
    print(f"pip_render n={len(pip)} mean ms {mean(b - a for a, b in pip) / 1e6:.4f}")
    print(f"Render nested n={len(nested)}, outside n={len(outside)} mean outside ms {mean(outside):.4f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifests", nargs="+", type=Path)
    for path in parser.parse_args().manifests:
        summarize(path)
