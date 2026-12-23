"""Compare the later Off capture against On without altering the primary results."""

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import screen
from screen import matrix


def compare(root, plan, name, out):
    base = root / name
    case = plan["cases"][name]
    if not matrix.verify(base, case):
        raise ValueError(f"Incomplete source {name}")
    tracking, radius = screen.PAIRS.get(name, (case["radius"], case["radius"]))
    if not radius or not case["representative"] or case["control"]:
        raise ValueError("Missing mask")
    identity = {
        "case": name,
        "tracking": tracking,
        "radius": radius,
        "seals": {
            key: matrix.sha(base / (key + ".sha256.json"))
            for key in ("repeat", "candidate")
        },
        "tools": {
            p.name: matrix.sha(p)
            for p in (
                Path(__file__),
                Path(screen.__file__),
                Path(screen.masks.__file__),
            )
        },
    }

    def analyze():
        video = screen.analyzer(tracking, "__wpn_addon_scope_pgo7__" in name)
        report = video.analyze(
            base / "repeat/video", base / "candidate/video", out, radius
        )
        if [x["mode"] for x in report["capture"]] != ["Off", "On"]:
            raise ValueError("Wrong baseline or candidate mode")
        stats = matrix.pilot_coverage.summarize(report)
        stats["jumps"] = [screen.masks.jumps(side) for side in report["centers"]]
        stats["low_confidence"] = [
            [t for t, fit in side.items() if fit[2] < 0.1] for side in report["centers"]
        ]
        matrix.write(
            out / "screen.json",
            {"identity": identity, "stats": stats, "human": "pending"},
        )

    matrix.step(out, analyze)
    data = matrix.read(out / "screen.json")
    if data["identity"] != identity:
        raise ValueError("Inputs changed")
    print(name, data["stats"]["flags"], data["stats"]["excluded"], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("names", nargs="+")
    args = parser.parse_args()
    plan = matrix.read(args.root / "manifest.json")
    if any(matrix.sha(matrix.HERE / k) != v for k, v in plan["harness"].items()):
        raise ValueError("Harness changed")
    args.out.mkdir(exist_ok=True, parents=True)
    for name in args.names:
        compare(args.root, plan, name, args.out / name)
