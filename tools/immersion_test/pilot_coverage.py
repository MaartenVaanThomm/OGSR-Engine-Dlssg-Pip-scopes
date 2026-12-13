"""Report reference-repeat coverage without concealing skipped or flagged ticks."""

import argparse
import json
from collections import Counter
from pathlib import Path


def summarize(report):
    ticks = set(range(report["ticks"]))
    matched = set(report["matched"])
    invalid = {int(k): reason for k, reason in report["invalid"].items()}
    flagged = {int(k): reasons for k, reasons in report["events"].items()}
    if (
        matched.intersection(invalid)
        or matched.union(invalid) != ticks
        or len(matched) != len(report["matched"])
        or not flagged.keys() <= ticks
    ):
        raise ValueError("Inconsistent coverage")
    segments = {}
    for tick, segment in zip(range(report["ticks"]), report["segments"], strict=True):
        name = segment or "uncounted"
        stats = segments.setdefault(name, Counter())
        stats["ticks"] += 1
        stats[invalid.get(tick, "matched")] += 1
        stats["flagged"] += int(tick in flagged)
    transitions = sorted(set().union(*report["transitions"]))
    windows = {t for edge in transitions for t in range(edge - 2, edge + 3)} & ticks
    peaks = {}
    for row in report["metrics"].values():
        for key, (mean, peak, _) in row.items():
            prev = peaks.get(key, (0, 0))
            peaks[key] = [max(mean, prev[0]), max(peak, prev[1])]
    return {
        "segments": segments,
        "excluded": Counter(invalid.values()),
        "flags": Counter(reason for row in flagged.values() for reason in row),
        "max_mean_and_patch": peaks,
        "max_position_delta": max(report["position_delta"]),
        "unmatched_transition_window": sorted(windows - matched),
        "missing_per_recording": [len(c["missing"]) for c in report["capture"]],
        "longest_video_gap_ms": max(c["longest_gap_ms"] for c in report["capture"]),
        "status": "review" if flagged else "incomplete" if invalid else "screened",
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="+", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    output = {}
    for folder in args.folders:
        report = json.loads((folder / "report.json").read_text(encoding="utf-8"))
        output[str(folder.resolve())] = summarize(report)
    with args.out.open("x", encoding="utf-8") as stream:
        json.dump(output, stream, allow_nan=False, indent=2)
