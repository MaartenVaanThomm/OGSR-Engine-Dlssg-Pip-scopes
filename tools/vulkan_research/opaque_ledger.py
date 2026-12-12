"""Build the local opaque ledger without publishing attachments or paths."""
import csv
from hashlib import sha256
from pathlib import Path
import re
import sys


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def rows(root):
    for capture in ("cold", "warm"):
        archive = digest(root / (capture + "-a") / "draw.bin")
        cases = ["normal-2", "skip-2", "fma-1", "linear", "motion-1"]
        if capture == "cold":
            cases.append("normal-3")
        for case in cases:
            linear = case == "linear"
            directory = root / (f"sampling-{capture}" if linear else f"vk-{capture}-{case}")
            log = directory / ("linear-vk.log" if linear else "log")
            lines = log.read_text()
            if "validation: " in lines or "synchronization validation enabled" not in lines:
                raise ValueError(f"validation failure {log}")
            for i in range(5):
                prefix = directory / str(i)
                initial, ref, actual = [digest(prefix.with_suffix(ext)) for ext in (".initial", ".ref", ".vk")]
                matches = re.findall(rf"^output {i} changed (\d+) differing pixels (\d+) mismatched bytes (\d+) on unchanged pixels (\d+)$", lines, re.M)
                (counts,) = matches
                if (counts[2] == "0") != (ref == actual) or (counts[0] == "0") != (initial == actual):
                    raise ValueError(f"hash/count conflict {prefix}")
                if case == "skip-2" and actual != initial:
                    raise ValueError(f"skip changed attachment {prefix}")
                if case == "normal-3" and actual != digest(root / "vk-cold-normal-2" / f"{i}.vk"):
                    raise ValueError("unstable cold replay")
                if case == "motion-1":
                    repeat = root / f"motion-{capture}-1" / "rcp-fma"
                    if actual != digest(repeat / f"{i}.vk") or ref != digest(repeat / f"{i}.ref"):
                        raise ValueError("unstable motion replay")
                    if i >= 2 and actual != ref:
                        raise ValueError("motion, RT3 or depth regression")
                    if i != 2 and actual != digest(root / f"vk-{capture}-fma-1" / f"{i}.vk"):
                        raise ValueError("motion probe changed another output")
                if linear:
                    source = digest(directory / "linear.bin")
                else:
                    source = archive
                yield [capture, case, i, *counts, source, digest(log), initial, ref, actual]


if __name__ == "__main__":
    data = list(rows(Path(sys.argv[1])))
    with Path(sys.argv[2]).open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow("capture case output changed_pixels differing_pixels mismatched_bytes differences_on_unchanged_pixels archive_sha256 log_sha256 initial_sha256 reference_sha256 actual_sha256".split())
        writer.writerows(data)
