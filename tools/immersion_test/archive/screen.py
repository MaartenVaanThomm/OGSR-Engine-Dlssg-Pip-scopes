"""Offline screening for verified calibration pairs. OpenAI GPT-6.3 Astra."""

import argparse
import importlib.util
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import masks
from masks import matrix

# Exact calibration pairs only. Tracking radius and scoring radius at 640x360.
FITS = {
    "detector__wpn_ak74": (59, 59),
    "elcan__wpn_m4_elcan": (76, 76),
    "kashtan__wpn_ak74": (61, 61),
    "leupold__wpn_m4_leupold": (76, 76),
    "night__wpn_ak74": (75, 67),
    "pgo7__wpn_rpg7_scope": (60, 60),
    "po4x34__wpn_groza_po4x34": (117, 126),
    "pso2__wpn_ak74": (52, 62),
    "pu__wpn_toz34_full_pu": (73, 73),
    "susat__wpn_m4_susat": (76, 76),
    "susat_night__wpn_m4_susat_night": (77, 77),
}
PAIRS = {"calibration__wpn_addon_scope_" + k: v for k, v in FITS.items()}


def analyzer(tracking, narrow):
    # Keep the original module and sealed harness untouched.
    spec = importlib.util.spec_from_file_location(
        "supplement", matrix.HERE / "scope_video.py"
    )
    video = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(video)
    fit = masks.rim if narrow else video.track
    video.track = lambda image, radius: fit(image, tracking)
    return video


def compare(root, plan, name, out):
    tracking, radius = PAIRS[name]
    narrow = "__wpn_addon_scope_pgo7__" in name
    folder = root / name
    case = plan["cases"][name]
    if not case["representative"] or case["control"] or not matrix.verify(folder, case):
        raise ValueError(f"Expected a complete PiP representative {name}")
    video = analyzer(tracking, narrow)
    out.mkdir(parents=True, exist_ok=True)
    identity = {
        "source": name,
        "seals": {
            k: matrix.sha(folder / (k + ".sha256.json"))
            for k in ("ref", "repeat", "candidate")
        },
        "tools": {
            p.name: matrix.sha(p)
            for p in (Path(__file__), Path(masks.__file__), Path(video.__file__))
        },
        "tracking_radius": tracking,
        "radius": radius,
        "narrow": narrow,
    }
    for key, label in (("aa", "repeat"), ("ab", "candidate")):
        dest = out / key

        def analyze(label=label, dest=dest):
            report = video.analyze(
                folder / "ref/video", folder / label / "video", dest, radius
            )
            stats = matrix.pilot_coverage.summarize(report)
            stats["jumps"] = [masks.jumps(side) for side in report["centers"]]
            stats["low_confidence"] = [
                [t for t, fit in side.items() if fit[2] < 0.1]
                for side in report["centers"]
            ]
            matrix.write(
                dest / "screen.json",
                {"identity": identity, "stats": stats, "human": "pending"},
            )

        matrix.step(dest, analyze)
        if matrix.read(dest / "screen.json")["identity"] != identity:
            raise ValueError("Supplement inputs changed. Choose a fresh output.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("names", nargs="+", choices=PAIRS)
    args = parser.parse_args()
    plan = matrix.read(args.root / "manifest.json")
    for filename, digest in plan["harness"].items():
        if matrix.sha(matrix.HERE / filename) != digest:
            raise ValueError(f"Unexpected harness file {filename}")
    for name in args.names:
        compare(args.root, plan, name, args.out / name)
