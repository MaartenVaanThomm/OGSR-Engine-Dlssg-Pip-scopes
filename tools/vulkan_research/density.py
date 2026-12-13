"""Summarize paired L064 submission pressure. Budget is 2 ms p95 per view pair."""
import csv
import math
import statistics
import sys
from pathlib import Path

def summarize(path, split):
    with path.open() as stream:
        rows = list(csv.DictReader(stream))
    data = {}
    for row in rows:
        key = (int(row["block"]), int(row["copies"]), row["mode"], int(row["sample"]))
        value = float(row["us"])
        if key in data or not math.isfinite(value) or value <= 0:
            raise ValueError(row)
        data[key] = value
    if len(data) != (4480 if split else 5120):
        raise ValueError("incomplete timing series")
    last = {"direct": 0, "counted": 0}
    for copies in (1,2,4,8,16,32,64,128)[:7 if split else 8]:
        for mode in ("direct","counted"):
            p95 = []
            for block in range(5):
                samples = sorted(data[block,copies,mode,i] for i in range(64))
                p95.append(samples[math.ceil(0.95 * len(samples))-1])
            if max(p95) <= 2000:
                last[mode] = copies
            print(copies,mode,statistics.median(p95),min(p95),max(p95),sum(x<=2000 for x in p95))

    print("last all-block pass", last)
    if last != {"direct": 32, "counted": 8 if split else 64}:
        raise ValueError("capacity differs from DENSITY.md")

if __name__ == "__main__":
    summarize(Path(sys.argv[1]), "--subdivide" in sys.argv)
