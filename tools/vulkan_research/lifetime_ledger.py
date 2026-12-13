"""Extract and recheck both independent historical terrain stress processes."""
import csv
import hashlib
import json
from pathlib import Path
import sys
import statistics

def check(ok, label):
    if not ok:
        raise ValueError(label)

def extract(root):
    expected = [
        "c35bc355f3c548613e815c4dfb9514f890f860d23665aa0061f7b5b7b2d31932",
        "266fc2954f671c75469cb6dae847573a2f0f32205b9a2581b274908d5e8bcb3c",
        "ff04964259e5ddb2220980a4dd3a2807703b973fb27c83acfeda274861e334ec",
        "7088168d663fc079ff49054ed7e2912f83d417d49c07a12b5e59dfa046148ba3"]
    writer = csv.writer(sys.stdout, lineterminator="\n")
    for run in ("b", "c"):
        d = root / ("stress-" + run)
        inputs = json.loads((d / "inputs.json").read_text())
        check(sorted(x["Hash"].lower() for x in inputs) == sorted(expected), "inputs")
        raw = (d / "log").read_bytes()
        log = raw.decode().splitlines()
        check(log[:3] == ["adapter: NVIDIA GeForce RTX 3090 driver: 2588573696; validation + synchronization validation enabled",
                          "stress_clock qpc_hz=10000000",
                          "stress_gpu adapter=NVIDIA GeForce RTX 3090 (LUID matched to the Vulkan device)"], "device")
        check(log[-2:] == ["PASS: stress 32 exact replays", "PASS: exact opaque replay"], "completion")
        check(not any("validation:" in line for line in log), "validation")
        if run == "b":
            writer.writerow(["run", "log_sha256"] + log[3].split(",")[1:])
        private = []
        for i in range(32):
            start = 4 + 6*i
            for slot, n in enumerate((1005924,1005924,1005620,0,1005924)):
                check(log[start+slot] == f"output {slot} changed {n} differing pixels 0 mismatched bytes 0 on unchanged pixels 0", "readback")
            row = log[start+5].split(",")
            check(len(row)==11 and row[:2]==["stress_csv", str(i+1)] and row[-1]=="0", "row")
            check(all(int(row[j])>0 for j in (2,4,6,7,8)), "missing sample")
            private.append(int(row[6])/2**20)
            writer.writerow([run, hashlib.sha256(raw).hexdigest()] + row[1:])
        print(run, [round(statistics.median(private[j:j+8]),2) for j in range(0,32,8)], file=sys.stderr)

if __name__ == "__main__":
    extract(Path(sys.argv[1]))
