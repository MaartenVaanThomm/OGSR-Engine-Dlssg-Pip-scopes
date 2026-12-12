"""Audit Render containment in December 2026 Tracy GPU CSV exports."""
import argparse
import bisect
import csv
import math
from pathlib import Path
import sys

HEADER = ["name", "src_file", "Time from start of program", "GPU execution time"]
INNER = {f"{prefix}rr_gpu_{part}" for prefix in ("", "pip_")
         for part in ("gbuffer", "lights", "combine")}
NAMES = INNER | {"Render", "pip_render"}


def audit(path, timings=False):
    events = {name: [] for name in NAMES}
    with open(path, encoding="utf-8-sig", newline="") as stream:
        reader = csv.reader(stream, strict=True)
        if next(reader, None) != HEADER:
            raise ValueError("unexpected CSV header")
        for line, row in enumerate(reader, 2):
            if len(row) != 4:
                raise ValueError(f"line {line}: expected four fields")
            name, _, start, duration = row
            try:
                start, duration = int(start), int(duration)
            except ValueError as exc:
                raise ValueError(f"line {line}: invalid timestamp or duration") from exc
            if start < 0 or duration <= 0:
                raise ValueError(f"line {line}: negative timestamp or nonpositive duration")
            if name in events:
                events[name].append((start, start + duration, line))
    renders = sorted(events["Render"])
    wrappers = sorted(events["pip_render"])
    if not renders:
        raise ValueError("no Render windows")
    for name, intervals in (("Render", renders), ("pip_render", wrappers)):
        for left, right in zip(intervals, intervals[1:]):
            if left[1] > right[0]:
                raise ValueError(f"overlapping {name} intervals at lines {left[2]} and {right[2]}")
    starts = [event[0] for event in renders]
    buckets = [[] for _ in renders]

    def assign(event, name):
        index = bisect.bisect_right(starts, event[0]) - 1
        if index < 0 or event[1] > renders[index][1]:
            raise ValueError(f"orphan or uncontained {name} at line {event[2]}")
        buckets[index].append((name, event))

    for name in INNER:
        for event in events[name]:
            assign(event, name)
    # Wrappers contain Render, not vice versa. Equal edges are valid.
    wrapped = {}
    for wrapper in wrappers:
        index = bisect.bisect_left(starts, wrapper[0])
        if (index >= len(renders) or renders[index][1] > wrapper[1]
                or (index > 0 and renders[index - 1][1] > wrapper[0])):
            raise ValueError(f"orphan pip_render at line {wrapper[2]}")
        if index + 1 < len(renders) and renders[index + 1][0] < wrapper[1]:
            raise ValueError(f"pip_render at line {wrapper[2]} overlaps another Render")
        if index in wrapped:
            raise ValueError(f"duplicate pip_render for Render at line {renders[index][2]}")
        wrapped[index] = wrapper
    first_pip = min(wrapped, default=len(renders))
    main = pip = incomplete = 0
    samples = {"main": [], "PiP": []}
    for index, bucket in enumerate(buckets):
        names = [name for name, _ in bucket]
        if len(set(names)) != len(names):
            raise ValueError(f"duplicate inner zone in Render at line {renders[index][2]}")
        is_pip = index in wrapped
        prefix = "pip_" if is_pip else ""
        required = {prefix + "rr_gpu_" + part for part in ("gbuffer", "lights", "combine")}
        incomplete_set = {"rr_gpu_gbuffer", "rr_gpu_combine"}
        if set(names) == required:
            if is_pip:
                pip += 1
            else:
                main += 1
        elif not is_pip and set(names) == incomplete_set and wrapped and index < first_pip:
            incomplete += 1
        else:
            raise ValueError(f"missing, mixed, or unexpected zones in Render at line {renders[index][2]}: {sorted(names)}")
        ordered = sorted(bucket, key=lambda item: item[1][0])
        expected = [prefix + "rr_gpu_" + part for part in ("gbuffer", "lights", "combine") if prefix + "rr_gpu_" + part in names]
        if [name for name, _ in ordered] != expected or any(a[1][1] > b[1][0] for a, b in zip(ordered, ordered[1:])):
            raise ValueError(f"out-of-order or overlapping zones in Render at line {renders[index][2]}")
        if set(names) == required:
            start, end, _ = renders[index]
            gap = ordered[1][1][0] - ordered[0][1][1]
            samples["PiP" if is_pip else "main"].append((start, end - start, gap))
    counts = (main, pip, incomplete)
    return (counts, samples) if timings else counts


def timing_summary(samples):
    """Summarize (start, Render duration, gap) tuples, in nanoseconds."""
    if not samples:
        return None
    count = len(samples)
    def stats(values):
        values = sorted(values)
        return (sum(values) / count / 1e6,
                *(values[math.ceil(count * p / 100) - 1] / 1e6 for p in (50, 95, 99)))
    slow = sorted(samples, key=lambda sample: (-sample[1], sample[0]))[:(count + 19) // 20]
    return {
        "count": count,
        "render_ms": stats([sample[1] for sample in samples]),
        "gap_ms": stats([sample[2] for sample in samples]),
        "gap_share": sum(sample[2] for sample in samples) / sum(sample[1] for sample in samples),
        "slow_count": len(slow),
        "slow_render_ms": sum(sample[1] for sample in slow) / len(slow) / 1e6,
        "slow_gap_ms": sum(sample[2] for sample in slow) / len(slow) / 1e6,
    }


def print_timings(label, samples):
    summary = timing_summary(samples)
    if summary is None:
        print(f"  {label}: no complete views")
        return
    print(f"  {label}: count={summary['count']}")
    for key, name in (("render_ms", "Render"), ("gap_ms", "G-buffer end to lights start")):
        mean, p50, p95, p99 = summary[key]
        print(f"    {name} ms: mean={mean:.6f}, p50={p50:.6f}, p95={p95:.6f}, p99={p99:.6f}")
    print(f"    gap share of aggregate Render time={summary['gap_share']:.2%}")
    print(f"    slowest {summary['slow_count']} Render views: mean gap={summary['slow_gap_ms']:.6f} ms, "
          f"mean Render={summary['slow_render_ms']:.6f} ms")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--timings", action="store_true", help="report timing distributions for complete views")
    parser.add_argument("csv", nargs="+", type=Path)
    args = parser.parse_args()
    failed = False
    for path in args.csv:
        try:
            result = audit(path, timings=args.timings)
            counts, samples = result if args.timings else (result, None)
            main_count, pip_count, missing = counts
            print(f"{path}: complete main={main_count}, complete PiP={pip_count}, main missing lights before first PiP={missing}")
            if samples is not None:
                for label in ("main", "PiP"):
                    print_timings(label, samples[label])
        except (OSError, UnicodeError, csv.Error, ValueError) as exc:
            failed = True
            print(f"{path}: ERROR: {exc}", file=sys.stderr)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
