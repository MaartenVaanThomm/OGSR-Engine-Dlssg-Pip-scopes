"""Stage matrix references and inspect proposed circular masks offline."""

import argparse
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scope_matrix as matrix


def jumps(fits):
    """Review large center changes only where adjacent ticks were captured."""
    return {
        t: distance
        for t, fit in fits.items()
        if t - 1 in fits and (distance := math.dist(fits[t - 1][:2], fit[:2])) > 4
    }


def reference(root, plan, name, launch):
    case = plan["cases"][name]
    if (
        case["control"]
        or not case["representative"]
        or not name.startswith("calibration__")
    ):
        raise ValueError("Expected a calibration PiP representative")
    folder = root / name
    script = folder / "video.imr"
    dest = folder / "ref"
    if launch:
        folder.mkdir(exist_ok=True)
        if not script.exists():
            with script.open("x", encoding="ascii") as f:
                f.write(case["video"])
    elif not dest.is_dir():
        raise ValueError("Missing reference")
    if script.read_text(encoding="ascii") != case["video"]:
        raise ValueError("Changed scenario")
    if launch:
        matrix.step(dest, lambda: matrix.launch(plan, script, dest, "A", True))
    elif matrix.hashes(dest) != matrix.read(folder / "ref.sha256.json"):
        raise ValueError("Reference changed")
    return dest / "video"


def rim(image, radius):
    """Track a narrow dark rim against its immediate neighbours."""
    import cv2 as cv
    import numpy as np

    n = radius + 5
    y, x = np.ogrid[-n : n + 1, -n : n + 1]
    d = np.hypot(y, x) - radius
    template = (np.exp(-d * d / 18) / 3 - np.exp(-d * d / 2)).astype("f")
    crop = image[165 - n : 196 + n, 305 - n : 336 + n].astype("f")
    detail = crop - cv.GaussianBlur(crop, (0, 0), 3)
    response = cv.matchTemplate(detail, template, cv.TM_CCOEFF_NORMED)
    _, score, _, (dx, dy) = cv.minMaxLoc(response)
    return 305 + dx, 165 + dy, score


def inspect(source, out, radius, tracking=None, narrow=False):
    import cv2 as cv
    import numpy as np
    import scope_video as video

    meta, fixture, rows = video.telemetry(source)
    if meta["optimization_mode"] != "Off" or fixture["render"] == "control":
        raise ValueError("Expected a PiP baseline")
    frames, info = video.capture(source, meta, rows)
    samples = {}
    for t in frames:
        if rows[t]["seg"]:
            samples.setdefault(rows[t]["seg"], []).append(t)
    if set(samples) != {row["seg"] for row in rows if row["seg"]}:
        raise ValueError("Missing sweep segment")
    selected = [ticks[len(ticks) // 2] for ticks in samples.values()]
    if radius is None:
        scores = {
            r: min(video.track(frames[t], r)[2] for t in selected)
            for r in range(20, 141)
        }
        radius = max(scores, key=scores.get)
    track = rim if narrow else video.track
    fits = {
        t: track(frames[t], tracking or radius)
        for ticks in samples.values()
        for t in ticks
    }
    worst = min(fits, key=lambda t: fits[t][2])
    tiles = []
    for t in [*selected, worst]:
        x, y, score = fits[t]
        crop = cv.cvtColor(frames[t][:, 140:500], cv.COLOR_GRAY2BGR)
        overlay = crop.copy()
        cv.circle(overlay, (x - 140, y), radius, (0, 255, 255), 1)
        cv.putText(
            overlay,
            f"{t} r{radius} {score:.2f}",
            (6, 24),
            cv.FONT_HERSHEY_SIMPLEX,
            0.6,
            (0, 255, 255),
            1,
        )
        tiles.append(np.hstack([crop, overlay]))
    out.mkdir(parents=True, exist_ok=False)
    if not cv.imwrite(str(out / "preview.png"), np.vstack(tiles)):
        raise OSError("Preview write failed")
    result = {
        "source": info["source"],
        "sha256": matrix.sha(source / "video.mp4"),
        "radius": radius,
        "tracking_radius": tracking or radius,
        "narrow": narrow,
        "missing": info["missing"],
        "sample_ticks": selected,
        "worst_tick": worst,
        "fits": fits,
        "below_threshold": [t for t, fit in fits.items() if fit[2] < 0.1],
        "center_jumps_over_4px": jumps(fits),
        "review": "pending",
    }
    matrix.write(out / "fit.json", result)
    print(source, radius, len(fits), fits[worst], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["capture", "inspect"])
    parser.add_argument("root", type=Path)
    parser.add_argument("names", nargs="+")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--radius", type=int, choices=range(20, 141), metavar="PIXELS")
    parser.add_argument(
        "--tracking", type=int, choices=range(20, 141), metavar="PIXELS"
    )
    parser.add_argument("--narrow", action="store_true")
    args = parser.parse_args()
    root = args.root.resolve()
    plan = matrix.read(root / "manifest.json")
    launch = args.command == "capture"
    if not 1 <= len(set(args.names)) == len(args.names) <= 8:
        parser.error("Choose one to eight distinct cases")
    if launch:
        if args.out or args.radius or args.tracking or args.narrow:
            parser.error("Output and radius apply to inspection only")
        if (
            matrix.plan(
                Path(plan["base"]), matrix.HERE.parents[1] / "bin_x64/xrEngine.exe"
            )
            != plan
        ):
            raise ValueError("Inputs or harness changed")
    elif (
        not args.out
        or (args.radius and len(args.names) != 1)
        or ((args.tracking or args.narrow) and not args.radius)
    ):
        parser.error("Supply --out and use --radius for one case only")
    for name in args.names:
        source = reference(root, plan, name, launch)
        if not launch:
            inspect(source, args.out / name, args.radius, args.tracking, args.narrow)
