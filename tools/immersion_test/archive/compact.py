"""Build verified offline review copies. Source recordings are never modified."""

import argparse
import hashlib
import json
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scope_matrix as matrix


def traces(root, name, out):
    plan = matrix.read(root / "manifest.json")
    folder = root / name
    if not matrix.verify(folder, plan["cases"][name]):
        raise ValueError("Incomplete case")
    files = [
        root / "manifest.json",
        *(
            p
            for p in folder.rglob("*")
            if p.is_file() and p.suffix.lower() not in {".mp4", ".png", ".avi"}
        ),
    ]
    expected = {f.relative_to(root).as_posix(): matrix.sha(f) for f in files}
    with zipfile.ZipFile(
        out, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=6
    ) as archive:
        for f in files:
            archive.write(f, f.relative_to(root).as_posix())
    with zipfile.ZipFile(out) as archive:
        actual = {
            n: hashlib.sha256(archive.read(n)).hexdigest() for n in archive.namelist()
        }
    if expected != actual:
        raise ValueError("Trace archive verification failed")
    return {
        "files": len(files),
        "source_bytes": sum(p.stat().st_size for p in files),
        "archive_bytes": out.stat().st_size,
        "sha256": matrix.sha(out),
    }


def timeline(path):
    import scope_video

    cv = scope_video.cv
    cap = cv.VideoCapture(str(path), cv.CAP_FFMPEG)
    try:
        if not cap.isOpened():
            raise ValueError(f"Cannot open {path}")
        frames = []
        while True:
            ok, frame = cap.read()
            if not ok:
                break
            frames.append(
                (
                    round(cap.get(cv.CAP_PROP_POS_MSEC) * 1000),
                    scope_video.decode_id(frame),
                )
            )
        if (
            not frames
            or len(frames) != cap.get(cv.CAP_PROP_FRAME_COUNT)
            or not any(tag is not None for _, tag in frames)
        ):
            raise ValueError("Incomplete or untagged recording")
        return (
            cap.get(cv.CAP_PROP_FRAME_WIDTH),
            cap.get(cv.CAP_PROP_FRAME_HEIGHT),
        ), frames
    finally:
        cap.release()


def proxy(src, out):
    if out.exists() or out.suffix.lower() != ".mp4":
        raise ValueError("Choose a fresh .mp4 path")
    original = matrix.sha(src)
    cmd = [
        "ffmpeg",
        "-v",
        "error",
        "-nostdin",
        "-n",
        "-hwaccel",
        "none",
        "-i",
        str(src),
        "-map",
        "0:v:0",
        "-c:v",
        "libx264",
        "-preset",
        "veryfast",
        "-crf",
        "23",
        "-threads",
        "8",
        "-fps_mode",
        "passthrough",
        "-enc_time_base",
        "demux",
        "-movflags",
        "+faststart",
        str(out),
    ]
    subprocess.run(cmd, check=True)
    size, frames = timeline(src)
    if (size, frames) != timeline(out) or matrix.sha(src) != original:
        raise ValueError(
            "Source changed or review copy lost dimensions, frames, timestamps or tags"
        )
    return {
        "purpose": "Lossy review copy only. Do not score or replace reference pixels.",
        "command": cmd,
        "size": size,
        "frames": len(frames),
        "tagged_frames": sum(t is not None for _, t in frames),
        "distinct_ticks": len({t for _, t in frames if t is not None}),
        "source_bytes": src.stat().st_size,
        "source_sha256": original,
        "archive_bytes": out.stat().st_size,
        "sha256": matrix.sha(out),
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    video = commands.add_parser("proxy")
    video.add_argument("src", type=Path)
    video.add_argument("out", type=Path)
    text = commands.add_parser("traces")
    text.add_argument("root", type=Path)
    text.add_argument("name")
    text.add_argument("out", type=Path)
    args = parser.parse_args()
    receipt = args.out.with_suffix(args.out.suffix + ".json")
    if receipt.exists():
        parser.error("Receipt already exists")
    result = (
        proxy(args.src, args.out)
        if args.action == "proxy"
        else traces(args.root, args.name, args.out)
    )
    with receipt.open("x", encoding="utf-8") as f:
        json.dump(result, f, indent=2)
    print(result)
