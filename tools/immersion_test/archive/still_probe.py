"""Compare a specific still tick across the two baselines and candidate, offline."""

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import screen
from screen import matrix


def still(path, info, tick):
    import scope_video as video

    cv = video.cv
    if path.resolve().as_uri() != info["source"]:
        raise ValueError(f"Unexpected source {path}")
    capture = cv.VideoCapture(str(path), cv.CAP_FFMPEG)
    try:
        capture.set(cv.CAP_PROP_POS_MSEC, max(0, info["pts_ms"][str(tick)] - 500))
        for _ in range(180):
            ok, frame = capture.read()
            if not ok:
                break
            if video.decode_id(frame) == tick:
                frame[:8, :256] = 0
                return cv.cvtColor(
                    cv.resize(frame, (640, 360), interpolation=cv.INTER_AREA),
                    cv.COLOR_BGR2GRAY,
                )
        raise ValueError(f"Missing tagged frame {tick} in {path}")
    finally:
        capture.release()


def probe(root, name, tick):
    folder = root / name
    reports = root / "scores" / name
    aa, ab = [matrix.read(reports / k / "report.json") for k in ("aa", "ab")]
    if any(
        tick not in report["matched"] or report["segments"][tick] != "still"
        for report in (aa, ab)
    ):
        raise ValueError(f"Unmatched still for {name}")
    inputs = [aa["capture"][0], aa["capture"][1], ab["capture"][1]]
    if [v["mode"] for v in inputs] != ["Off", "Off", "On"]:
        raise ValueError("Unexpected modes")
    frames = [
        still(folder / key / "video/video.mp4", info, tick)
        for key, info in zip(("ref", "repeat", "candidate"), inputs, strict=True)
    ]
    tracking, radius = screen.PAIRS[name]
    video = screen.analyzer(tracking, "__wpn_addon_scope_pgo7__" in name)
    centers = [video.track(f, radius) for f in frames]
    masks = video.regions(centers[1], radius)
    flags, metrics = video.spatial(frames[1], frames[2], masks)
    return {
        "tick": tick,
        "sources": [i["source"] for i in inputs],
        "mean_luma": [round(float(f.mean()), 2) for f in frames],
        "centers": centers,
        "repeat_candidate_flags": flags,
        "metrics": metrics,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.mkdir(exist_ok=False, parents=True)
    for name in screen.PAIRS:
        if not (args.root / "scores" / name / "ab.sha256.json").exists():
            continue
        result = probe(args.root, name, 250)
        matrix.write(args.out / (name + ".json"), result)
        print(name, result["mean_luma"], result["repeat_candidate_flags"], flush=True)
