"""Audit captured lighting and skipped-draw controls. Differences remain failures."""
import json
from pathlib import Path
import sys
import re
from analyze_linked import compare_pair, load, WIDTH, HEIGHT
from opaque_ledger import digest
from verify_proof import require, HERE
from terrain_ledger import DEVICE

def audit(root, cache):
    pin = json.loads((HERE / "light_proof.json").read_text())
    d = root / "lightvk-a" / (cache + "-light")
    files = [d / ("light." + ext) for ext in ("initial", "ref", "vk")]
    pair = compare_pair("ref", load(files[1], WIDTH, HEIGHT), "vk", load(files[2], WIDTH, HEIGHT), load(files[0], WIDTH, HEIGHT))
    pair["images"] = {p.name: digest(p) for p in files}
    pair["logs"] = {}
    for api in ("light11-a", "lightvk-a"):
        for control in ("", "-skip"):
            path = root / api / (cache + "-light" + control)
            log = (path / "log").read_text()
            inputs = [x["Hash"].lower() for x in json.loads((path / "inputs.json").read_text())]
            expected = [pin[cache]["issue"]["archive_sha256"]]
            vk = api == "lightvk-a"
            if vk:
                expected.extend(pin["modules"][s]["sha256"] for s in ("vs","ps"))
            require(inputs[1:] == expected, "inputs")
            require((not vk or DEVICE in log) and "validation:" not in log and
                    "depth: changed pixels 0, mismatched bytes 0" in log, "validation or depth")
            match = re.search(r"(?:light changed |target 0: changed pixels )(\d+),? mismatched bytes (\d+)", log)
            changed, mismatch = map(int, match.groups())
            if control:
                require(not changed and mismatch > 0, "missing skip detection")
            else:
                require(changed == pair["changed"]["vk" if vk else "ref"] and
                        mismatch == (pair["mismatched_bytes"] if vk else 0), "metrics")
            pair["logs"][api + control] = dict(exe=inputs[0], log=digest(path/"log"), changed=changed, mismatch=mismatch)
    return pair

if __name__ == "__main__":
    print(json.dumps({c:audit(Path(sys.argv[1]), c) for c in ("cold","warm")}, indent=2))
