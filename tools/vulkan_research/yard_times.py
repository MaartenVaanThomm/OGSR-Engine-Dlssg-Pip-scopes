"""Summarize paired yard host intervals, checking each launch and sample."""
import csv
import hashlib
import json
import math
from pathlib import Path
from statistics import median
import sys


def require(ok, cause):
    if not ok:
        raise ValueError(cause)


def summarize(root):
    pinned = json.loads((root / "yard-d.json").read_text())
    for block in range(5):
        for mode in (("pip", "main") if block % 2 else ("main", "pip")):
            name = f"yard-t1-{block}-{mode}"
            folder = root / name
            info = json.loads((folder / (name + ".json")).read_text())
            log = "\n".join(info["results"])
            require(all(info[k] == pinned[k] for k in ("engine", "dll")), name)
            require(info["flags"] == "-nodlssg -renderer_r5_vk -r5_yard -vk_bench" +
                    (" -vk_no_pip" if mode == "main" else ""), name)
            for marker in ("adapter: NVIDIA GeForce RTX 3090 (queue family 0, validation off)",
                           "1280x720 VK_FORMAT_B8G8R8A8_UNORM VK_PRESENT_MODE_MAILBOX_KHR images=3",
                           "presented 1200 resized 0", "R5VK PASS", "yard exit=0"):
                require(marker in log, marker)
            path = folder / "present.csv"
            digest = hashlib.sha256(path.read_text().replace("\n", "\r\n").encode("ascii")).hexdigest().upper()
            require("present.csv " + digest in info["files"], name)
            rows = list(csv.DictReader(path.open()))
            require([int(r["frame"]) for r in rows] == list(range(600)), name)
            t = sorted(float(r["interval_ms"]) for r in rows)
            require(all(math.isfinite(x) and x > 0 for x in t), name)
            yield dict(block=block, mode=mode, median=median(t), p95=t[569], p99=t[593], maximum=t[-1])


if __name__ == "__main__":
    data = list(summarize(Path(sys.argv[1])))
    for mode in ("main", "pip"):
        print(mode)
        for key in ("median", "p95", "p99", "maximum"):
            v = [x[key] for x in data if x["mode"] == mode]
            print(key, min(v), median(v), max(v))
