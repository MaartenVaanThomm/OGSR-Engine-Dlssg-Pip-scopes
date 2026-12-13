"""Six balanced, independent pairs for the 400-frame stationary continuity check."""

import argparse
import datetime
import hashlib
import json
import math
import re
import statistics as stats
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scope_inventory
import timing

LIMITS = {"mean_ms": 2, "p95_ms": 5, "p99_ms": 5}
ORDERS = ("AB", "BA") * 3


def interval(values, limit):
    if len(values) != 6 or not all(math.isfinite(x) for x in values):
        raise ValueError("Six finite paired differences required")
    mean = stats.mean(values)
    # Two-sided Student t, 95%, df=5. The unit of observation is a fresh launch pair.
    half = 2.570582 * stats.stdev(values) / math.sqrt(6)
    lo, hi = mean - half, mean + half
    status = "within" if hi <= limit else "regression" if lo > limit else "inconclusive"
    return {
        "delta_pct": mean,
        "ci95_pct": [lo, hi],
        "limit_pct": limit,
        "status": status,
    }


def audit(root, *, scenario=None):
    previous = fingerprint = first = None
    script = scenario or Path(__file__).parent / "scenarios/scope_inventory.imr"
    expected = script.read_text(encoding="ascii")
    control = expected.splitlines()[0].endswith(" control")
    count = 100 if scenario else 400
    seen = set()
    samples = []
    for i, order in enumerate(ORDERS, 1):
        pair = {}
        for mode in order:
            folder = root / str(i) / mode / script.stem
            meta = json.loads((folder / "meta.json").read_text(encoding="utf-8-sig"))
            stamp = datetime.datetime.fromisoformat(meta["start_time"])
            if previous and stamp <= previous:
                raise ValueError("Repeated or out-of-order launch")
            previous = stamp
            if meta["optimization_mode"] != {"A": "Off", "B": "On"}[mode]:
                raise ValueError("Wrong mode")
            profile = (folder / "staged.ltx").read_bytes()
            normalized, switches = re.subn(
                rb"(?m)^(r_3dss_pip_opt_\w+ )"
                + (b"0" if mode == "A" else b"1")
                + rb"(?=\r?$)",
                rb"\g<1>0",
                profile,
            )
            if switches != 7:
                raise ValueError("Expected seven explicit switches")
            result, key = timing.measure(folder, control=control)
            if (folder / "scenario.imr").read_text(encoding="ascii") != expected:
                raise ValueError("Unexpected continuity scenario")
            identity = meta["exe_sha256"], normalized, key
            if fingerprint and identity != fingerprint:
                raise ValueError("Build, settings, save, scenario or inputs changed")
            fingerprint = identity
            fixture = (
                json.loads((folder / "fixture.json").read_text(encoding="utf-8"))
                if scenario
                else scope_inventory.generate(folder)
            )
            if (
                fixture["counted"] != count
                or fixture["aimed_passes"] != (0 if control else count)
                or fixture["still_fov"] is None
            ):
                raise ValueError("Unexpected stationary sample or PiP pass count")
            if first:
                scope_inventory.check_pair(first, folder)
            first = first or folder
            (bench,) = folder.glob("*.bench.csv")
            digest = hashlib.sha256(bench.read_bytes()).digest()
            if digest in seen:
                raise ValueError("Reused benchmark recording")
            seen.add(digest)
            rows = [r for r in timing.rows(bench) if r["counted"] == "1"]
            cpu = [float(r["pip_cpu_ms"]) for r in rows]
            if not all(math.isfinite(v) and v >= 0 for v in cpu):
                raise ValueError("Invalid CPU timings")
            pair[mode] = dict(
                result["groups"]["all counted"],
                pip_cpu_ms=stats.mean(cpu),
                hitches_33ms=sum(float(r["frame_ms"]) > 33.333 for r in rows),
                start=meta["start_time"],
            )
        samples.append(pair)
    gates = {
        k: interval([100 * (s["B"][k] / s["A"][k] - 1) for s in samples], limit)
        for k, limit in LIMITS.items()
    }
    means = {mode: stats.mean(s[mode]["mean_ms"] for s in samples) for mode in "AB"}
    return {
        "exe_sha256": fingerprint[0],
        "samples": samples,
        "gates": gates,
        "mean_ms": means,
        "fps": {mode: 1000 / ms for mode, ms in means.items()},
        "off_sd_ms": stats.stdev(s["A"]["mean_ms"] for s in samples),
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    report = audit(args.root)
    with args.output.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2, allow_nan=False)
    print(report["fps"], report["gates"])
    sys.exit(0 if all(v["status"] == "within" for v in report["gates"].values()) else 2)
