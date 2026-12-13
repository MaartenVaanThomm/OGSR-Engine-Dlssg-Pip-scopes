"""Summarize qualified engine series and retain enough data to redo every pairing."""
from pathlib import Path
import argparse
import csv
import json
import statistics
import yard
import r5_pairs
from datetime import datetime

def summarize(root, kind, output):
    report = yard.analyze(root) if kind == "yard" else r5_pairs.analyze(
        root, True, None if kind == "still" else kind)
    rows = []
    for key in report["order"]:
        meta = json.loads((root/key/"run.json").read_text(encoding="utf-8-sig"))
        rows.append(dict(run=key, launch_s=(datetime.fromisoformat(meta["ended"])-datetime.fromisoformat(meta["started"])).total_seconds(),
                         **{k:meta.get(k,"") for k in ("log_sha256","csv_sha256","motion_sha256")},
                         **report["runs"].get(key,{})))
    fields = list(dict.fromkeys(k for row in rows for k in row))
    with output.open("x", encoding="utf-8", newline="") as stream:
        writer=csv.DictWriter(stream, fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(kind, "launch seconds",round(sum(r["launch_s"] for r in rows),2))
    for arm in ("ab","r","s"):
        runs=[r for r in rows if r["run"][0]!="0" and r["run"][1] in arm]
        if runs:
            print(arm, *[round(statistics.median(r[k] for r in runs),4) for k in r5_pairs.METRICS],
                  "p95 range", *[round(f(r["p95_ms"] for r in runs),4) for f in (min,max)])
    for name in ("B-A","R-M","S-M"):
        if name in report["summary"]:
            print(name, *[[round(x,4) for x in report["summary"][name][k].values()] for k in r5_pairs.METRICS])
    print("identity", report["identity"])

if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("root",type=Path)
    cli.add_argument("kind",choices=["yard","still","off","zoom","walk"])
    cli.add_argument("output",type=Path)
    args=cli.parse_args()
    summarize(args.root,args.kind,args.output)
