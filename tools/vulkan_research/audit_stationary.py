"""Reconcile the stationary R4 control with the published ledger. GPT-6.3 Astra (Codex)."""
import argparse
import csv
import hashlib
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/renderer_research/overlap"))
import attachments
import selection


def audit(folder, row):
    log = folder / "game.log"
    bench, = folder.glob("*.bench.csv")
    for path, key in ((log, "log"), (bench, "csv")):
        if hashlib.sha256(path.read_bytes()).hexdigest() != row[key]:
            raise ValueError(f"{path} hash mismatch")
    with log.open(encoding="utf-8") as stream:
        images = attachments.analyze(stream, row["mode"])
    with log.open(encoding="utf-8") as stream:
        model = selection.analyze(stream, row["mode"])
    scopes = model["scopes"]
    calls = sum(s["slots"] for s in scopes)
    fallback = sum(s["fallbacks"] for s in scopes)
    if (len(scopes) != 10 or not model["replay_matches"] or
            images["frame"] != model["frame"] or model["frame"] != int(row["frame"]) or
            (calls, calls - fallback, fallback) != tuple(int(row[k]) for k in ("submitted", "packets", "fallback"))):
        raise ValueError(f"{folder} submission mismatch")
    for image in images["attachments"]:
        key = image["view"] + "_" + image["role"]
        if image["fnv1a64"] != row[key]:
            raise ValueError(f"{folder} {key} mismatch")
    opaque = sum(s["slots"] - s["fallbacks"] for s in scopes if s["kind"] == "opaque")
    print(folder.name, model["frame"], calls, calls - fallback, fallback, opaque, model["shadow_only_candidates"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    with (ROOT / "docs/renderer/evidence/2026-12-12-ordered.csv").open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if sorted(r["run"] for r in rows) != sorted("L64 A64 R64 R192 L192 L319 R319".split()):
        raise ValueError("Unexpected launch set")
    print("run frame calls eligible fallback opaque_eligible shadow_only_leaves")
    for row in rows:
        audit(args.archive / row["run"], row)
