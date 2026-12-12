"""Audit terrain runs, repeats and skip controls without exporting private inputs."""
import csv
import json
from pathlib import Path
import re
import sys
from opaque_ledger import digest
from lower_terrain import VS

PS = "ff04964259e5ddb2220980a4dd3a2807703b973fb27c83acfeda274861e334ec"
DEVICE = "adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation + synchronization validation enabled"


def rows(root, binary=None):
    pin = json.loads(Path(__file__).with_name("opaque_proof.json").read_text())
    archives = {key: pin[key]["issue"]["archive_sha256"] for key in ("cold", "warm")}
    archives["historical"] = "c35bc355f3c548613e815c4dfb9514f890f860d23665aa0061f7b5b7b2d31932"
    exe = digest(binary or root / "standalone/nativevk/Release/nativevk_opaque.exe")
    if digest(root / "terrain/vs.spv") != VS or digest(root / "terrain/ps.spv") != PS:
        raise ValueError("unrecognized terrain shaders")
    for cap, archive in archives.items():
        folder = "handoff-cd3c4f40f" if cap == "historical" else cap + "-a"
        if digest(root / folder / "draw.bin") != archive:
            raise ValueError(f"unknown archive {cap}")
        baseline = {}
        for case in (["1", "skip"] if cap == "historical" else ["1", "2", "skip"]):
            directory = root / f"vk-{cap}-terrain-{case}"
            inputs = json.loads((directory / "inputs.json").read_text())
            if sorted(x["Hash"].lower() for x in inputs) != sorted([archive, VS, PS, exe]):
                raise ValueError(f"unexpected inputs {directory}")
            log = directory / "log"
            lines = log.read_text()
            skip = case == "skip"
            outcome = "FAIL: pixel comparison failed" if skip else "PASS: exact opaque replay"
            if DEVICE not in lines.splitlines() or outcome not in lines.splitlines() or "validation:" in lines:
                raise ValueError(f"invalid run {directory}")
            for i, stride in enumerate((8, 4, 4, 4, 4)):
                files = [directory / f"{i}.{role}" for role in ("initial", "ref", "vk")]
                if any(p.stat().st_size != 2560 * 1440 * stride for p in files):
                    raise ValueError(f"bad extent {files}")
                before, ref, actual = map(digest, files)
                if case == "1":
                    baseline[i] = before, ref
                if baseline[i] != (before, ref) or actual != (before if skip else ref):
                    raise ValueError(f"hash conflict {files}")
                (counts,) = re.findall(rf"^output {i} changed (\d+) differing pixels (\d+) mismatched bytes (\d+) on unchanged pixels (\d+)$", lines, re.M)
                if ((before == ref) != (i == 3) or (counts[0] == "0") != (before == actual)
                        or any((n == "0") != (actual == ref) for n in counts[1:3])):
                    raise ValueError(f"invalid control or transcript {files}")
                yield [cap, case, i, *counts, before, ref, actual, digest(log), archive, exe]


if __name__ == "__main__":
    data = list(rows(Path(sys.argv[1]), Path(sys.argv[3]) if len(sys.argv) == 4 else None))
    with Path(sys.argv[2]).open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow("capture run output changed_pixels differing_pixels mismatched_bytes differences_on_unchanged_pixels initial_sha256 reference_sha256 actual_sha256 log_sha256 archive_sha256 exe_sha256".split())
        writer.writerows(data)
