"""Require real omission and transform controls, including pixel changes. GPT-6.3 Astra (Codex)."""
import argparse
import json
from pathlib import Path

import numpy as np

from check_static_world import check_log, expected, require, sha
from check_world_planes import validate_capture, compare_reference


def run_control(folder, reference, rows, meta, kind):
    record = json.loads((folder / "run.json").read_bytes())
    require(record["exit"] == 0 and record["restored"] and "-vk_controls" in record["args"].split(),
            "control failed or not restored")
    require("-vk_world_" + kind in record["args"].split(), "wrong mode")
    raw = folder / "game.log"
    log = raw.read_text(encoding="utf-8", errors="replace")
    require("R5VK world camera pose=outdoor play=50" in log and "R5VK game controls passed=1" in log,
            "wrong camera or missing controls")
    cap = validate_capture(folder / "world", 2560, 1440, kind)
    require(not cap.errors, str(cap.errors[:5]))
    comparison = compare_reference(cap, reference)
    ref_ids = np.frombuffer(reference.raw_bytes["id"], dtype="<u4")
    test_ids = np.frombuffer(cap.raw_bytes["id"], dtype="<u4")
    omitted = 2700
    count = int(np.count_nonzero(ref_ids == omitted + 1))
    require(count > 0, "chosen omission was invisible")
    if kind == "omit":
        row, = [r for r in rows if r[1] == omitted]
        require(f"R5VK world injected omit visual={omitted} ordinal={row[0]}" in log, "wrong missing draw")
        remaining = [r for r in rows if r[1] != omitted]
        require(cap.rows == [(i, *r[1:]) for i, r in enumerate(remaining)], "unexpected omissions")
        require(not comparison["receipts_exact_match"] and not np.any(test_ids == omitted + 1),
                "omitted visual survived")
        require(np.array_equal(ref_ids != test_ids, ref_ids == omitted + 1), "unrelated identity changes")
        live = dict(meta, draws=len(remaining), triangles=meta["triangles"] - row[-1] // 3)
        check_log(log, meta,
                  2560, 1440, recorded=live)
    else:
        require("R5VK world injected shift clipX=0.125W" in log and comparison["receipts_exact_match"]
                and cap.rows == rows, "shift must change only the transform")
        check_log(log, meta, 2560, 1440)
        # Clip-space +0.125 W moves the image by +160 pixels. Interior pixels
        # must move with it. Edge precision is tested by the unmodified pair.
        original = ref_ids.reshape(1440, 2560)[:, :-160]
        shifted = test_ids.reshape(1440, 2560)[:, 160:]
        require(np.mean(original == shifted) > 0.99, "not the intended horizontal shift")
    for plane in ("id", "depth", "color"):
        require(comparison["images"][plane]["changed_pixels"] > 0, "fault not detected in " + plane)
    return dict(log_sha256=sha(raw), changed=comparison, hashes={k: v["sha256"] for k, v in cap.output_meta.items()},
                receipt_sha256=cap.receipt_meta["sha256"], baseline_omission_pixels=count)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("raw", "reference", "omit", "shift"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    baseline = json.loads((args.reference / "run.json").read_bytes())
    flags = baseline["args"].split()
    require(baseline["exit"] == 0 and baseline["restored"] and baseline["dll"]
            and {"-vk_controls", "-vk_world", "-vk_validation"} <= set(flags)
            and not {"-vk_world_omit", "-vk_world_shift"}.intersection(flags), "invalid reference run")
    for folder, flag in ((args.omit, "-vk_world_omit"), (args.shift, "-vk_world_shift")):
        record = json.loads((folder / "run.json").read_bytes())
        options = record["args"].split()
        require(options.count(flag) == 1, "missing or repeated injection")
        options.remove(flag)
        require(flags == options and record["sha256"] == baseline["sha256"]
                and record["dll"] == baseline["dll"], "control changed the build, inputs or command")
    rows, _, meta = expected(args.raw)
    ref = validate_capture(args.reference / "world", 2560, 1440, "clean")
    require(not ref.errors and ref.rows == rows, "invalid baseline")
    check_log((args.reference / "game.log").read_text(encoding="utf-8", errors="replace"), meta, 2560, 1440)
    reports = {kind: run_control(getattr(args, kind), ref, rows, meta, kind) for kind in ("omit", "shift")}
    print(json.dumps(reports, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
