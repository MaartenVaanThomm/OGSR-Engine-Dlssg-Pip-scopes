#!/usr/bin/env python3
"""Witness-only HDR-readiness checker for the N7 lighting stage planes.

Author: Flint 1.1 (OpenRouter; T3 Code)

Offline, stdlib-only. It reads one dump directory (--dump) and one frozen
witness specification (--witnesses) and checks, for every witness coordinate
and view, the RGBA16F stage planes ``f<play>/<view>.<stage>.raw`` (stages
``lit``, ``bloom_input``, ``transparent``, ``scene``) plus the RGBA8 display
``f<play>/<view>.color.raw``. Only the witness-selected pixels are read; the
planes are never scanned. Inputs are linear Rec.709/D65 with pre-exposure 1.0.

For each witness ``{"play":..,"view":..,"x":..,"y":..,"channel":..,
"expected":[..4 floats..]}`` the tool checks, per stage in order, that the
stored half bit code of the selected component (channel 0..2, the RGB
channels) equals the bit code of the pinned expected value, that the value is
above 1 at each stage boundary, and that the display selected component is
255. Any violation is a mismatch (exit 1, status "failed").
Usage errors, invalid witness specifications and dump file problems (missing,
symlink, wrong length) exit 2. This tool is witness-only: it claims no
renderer parity. A duplicate witness coordinate/channel is rejected; the key
includes the play, so the same coordinate in two plays is allowed. Every play
must still carry witnesses in both views (main and pip). Each expected value
must be a finite number that stays above 1 after rounding to binary16 (for
example 1.00001 rounds to 1 and is rejected).

Run:
  py -3.11 -B highlights.py --dump DIR --witnesses FILE --output FILE
Exit codes: 0 = valid, 1 = mismatches, 2 = usage/invalid witness specification.
"""
import argparse
import json
import math
import os
import stat
import struct
import sys

STAGES = ("lit", "bloom_input", "transparent", "scene")
VIEWS = ("main", "pip")
STAGE_BPP = 8  # RGBA16F: 4 channels x 2 bytes
COLOR_BPP = 4  # RGBA8
TOP_KEYS = {"size", "witnesses"}
WITNESS_KEYS = {"play", "view", "x", "y", "channel", "expected"}
MAX_CHANNEL = 2  # only the RGB channels 0..2 are luminance-bearing


class InputError(Exception):
    """Bad caller input (CLI arguments or witness specification). Exit code 2."""


def _reject_constant(name):
    raise InputError(f"witness JSON contains the non-finite literal {name}")


def _is_int(value):
    return isinstance(value, int) and not isinstance(value, bool)


def _is_number(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def half_to_float(bits):
    """Decode one IEEE-754 binary16 bit pattern to a Python float (exact)."""
    return struct.unpack("<e", struct.pack("<H", bits))[0]


def float_to_half_bits(value):
    """Bit pattern of value rounded to binary16, or None when out of range."""
    try:
        return struct.unpack("<H", struct.pack("<e", float(value)))[0]
    except (OverflowError, ValueError):
        return None


def parse_spec(data):
    """Validate the frozen witness JSON and return the spec dict."""
    if not isinstance(data, dict) or set(data) != TOP_KEYS:
        raise InputError(
            "witness JSON must be an object with exactly the keys size and witnesses")
    size = data["size"]
    if (not isinstance(size, list) or len(size) != 2
            or not all(_is_int(value) and value > 0 for value in size)):
        raise InputError("size must be a [width, height] pair of positive integers")
    width, height = size
    witnesses = data["witnesses"]
    if not isinstance(witnesses, list) or not witnesses:
        raise InputError("witnesses must be a non-empty list")
    seen = set()
    plays = {}
    for index, witness in enumerate(witnesses):
        if not isinstance(witness, dict) or set(witness) != WITNESS_KEYS:
            raise InputError(
                f"witness {index} must be an object with exactly the keys "
                "play, view, x, y, channel, expected")
        play = witness["play"]
        if not _is_int(play) or play < 0:
            raise InputError(f"witness {index}: play must be a non-negative integer")
        view = witness["view"]
        if view not in VIEWS:
            raise InputError(f"witness {index}: view must be one of {', '.join(VIEWS)}")
        x, y = witness["x"], witness["y"]
        if not _is_int(x) or not _is_int(y):
            raise InputError(f"witness {index}: x and y must be integers")
        if not (0 <= x < width) or not (0 <= y < height):
            raise InputError(
                f"witness {index}: coordinate ({x}, {y}) is out of bounds "
                f"for size [{width}, {height}]")
        channel = witness["channel"]
        if not _is_int(channel) or not 0 <= channel <= MAX_CHANNEL:
            raise InputError(
                f"witness {index}: channel must be an integer in 0..{MAX_CHANNEL}")
        expected = witness["expected"]
        if not isinstance(expected, list) or len(expected) != len(STAGES):
            raise InputError(
                f"witness {index}: expected must be a list of {len(STAGES)} floats, "
                "one pinned value per stage")
        for stage_index, value in enumerate(expected):
            if not _is_number(value):
                raise InputError(
                    f"witness {index}: expected stage {stage_index} must be a number")
            try:
                as_float = float(value)
            except (OverflowError, ValueError):
                raise InputError(
                    f"witness {index}: expected stage {stage_index} is not a finite float")
            if not math.isfinite(as_float):
                raise InputError(
                    f"witness {index}: expected stage {stage_index} must be finite")
            expected_bits = float_to_half_bits(as_float)
            if expected_bits is None:
                raise InputError(
                    f"witness {index}: expected stage {stage_index} is out of "
                    "half range")
            if not half_to_float(expected_bits) > 1.0:
                raise InputError(
                    f"witness {index}: expected stage {stage_index} must stay > 1 "
                    "after half rounding")
        key = (play, view, x, y, channel)
        if key in seen:
            raise InputError(
                f"witness {index}: duplicate coordinate/channel "
                f"{view} ({x}, {y}) channel {channel} in play {play}")
        seen.add(key)
        plays.setdefault(play, set()).add(view)
    for play, views in plays.items():
        if views != set(VIEWS):
            missing = [view for view in VIEWS if view not in views]
            raise InputError(f"play {play} is missing witness view(s) {missing}")
    return {"width": width, "height": height, "witnesses": witnesses}


def load_witnesses(path):
    """Read and parse the frozen witness JSON."""
    try:
        with open(path, "r", encoding="utf-8") as stream:
            text = stream.read()
    except OSError as error:
        raise InputError(f"cannot read witnesses {path}: {error}")
    try:
        data = json.loads(text, parse_constant=_reject_constant)
    except InputError:
        raise
    except ValueError as error:
        raise InputError(f"witness JSON is malformed: {error}")
    return parse_spec(data)


def check_dump_dir(dump_dir):
    try:
        entry = os.lstat(dump_dir)
    except OSError as error:
        raise InputError(f"dump directory {dump_dir}: {error}")
    if stat.S_ISLNK(entry.st_mode):
        raise InputError(f"dump directory {dump_dir} is a symlink")
    if not stat.S_ISDIR(entry.st_mode):
        raise InputError(f"dump path {dump_dir} is not a directory")


def frame_dir(dump_dir, play):
    return os.path.join(dump_dir, "f" + str(play))


def collect_files(spec, dump_dir):
    """Map every required dump file path to (label, expected byte length)."""
    files = {}
    for witness in spec["witnesses"]:
        play = witness["play"]
        frame = frame_dir(dump_dir, play)
        for stage in STAGES:
            name = f"{witness['view']}.{stage}.raw"
            path = os.path.join(frame, name)
            label = f"f{play}/{name}"
            files.setdefault(path, (label, spec["width"] * spec["height"] * STAGE_BPP))
        name = f"{witness['view']}.color.raw"
        path = os.path.join(frame, name)
        label = f"f{play}/{name}"
        files.setdefault(path, (label, spec["width"] * spec["height"] * COLOR_BPP))
    return files


def check_dump_file(path, expected_bytes, label):
    try:
        entry = os.lstat(path)
    except OSError as error:
        raise InputError(f"{label}: {error}")
    if stat.S_ISLNK(entry.st_mode):
        raise InputError(f"{label}: symlink")
    if not stat.S_ISREG(entry.st_mode):
        raise InputError(f"{label}: not a regular file")
    if entry.st_size != expected_bytes:
        raise InputError(
            f"{label}: {entry.st_size} bytes, expected {expected_bytes}")


def read_pixel(path, x, y, width, bpp):
    """Read only the (x, y) pixel of a tightly packed top-down plane."""
    offset = (y * width + x) * bpp
    try:
        with open(path, "rb") as stream:
            stream.seek(offset)
            data = stream.read(bpp)
    except OSError as error:
        raise InputError(f"{path}: {error}")
    if len(data) != bpp:
        raise InputError(f"{path}: short read at offset {offset}")
    return data


def analyze_witness(spec, witness, dump_dir):
    """Check one witness; return (observation, failures)."""
    width = spec["width"]
    play = witness["play"]
    view = witness["view"]
    x, y, channel = witness["x"], witness["y"], witness["channel"]
    target = f"{play}/{view} ({x}, {y})"
    failures = []
    stages_out = []
    for stage_index, stage in enumerate(STAGES):
        name = f"{view}.{stage}.raw"
        path = os.path.join(frame_dir(dump_dir, play), name)
        data = read_pixel(path, x, y, width, STAGE_BPP)
        bits = struct.unpack("<4H", data)[channel]
        actual = half_to_float(bits)
        expected = witness["expected"][stage_index]
        expected_bits = float_to_half_bits(expected)
        bits_match = expected_bits is not None and bits == expected_bits
        finite = math.isfinite(actual)
        above_one = finite and actual > 1.0
        if not finite:
            failures.append({"code": "stage_nonfinite", "target": f"{target}/{stage}",
                              "detail": f"{stage} component {channel} is not finite"})
        elif not bits_match:
            failures.append({"code": "stage_value_mismatch",
                              "target": f"{target}/{stage}",
                              "detail": f"{stage} component {channel}: stored half "
                                        f"{actual!r}, expected {expected!r}"})
        elif not above_one:
            failures.append({"code": "stage_clamp", "target": f"{target}/{stage}",
                              "detail": f"{stage} component {channel} value {actual} "
                                        f"is not > 1"})
        stages_out.append({
            "stage": stage,
            "component": channel,
            "actual": actual if finite else None,
            "expected": expected,
            "bits_match": bits_match,
            "above_one": above_one,
        })
    name = f"{view}.color.raw"
    path = os.path.join(frame_dir(dump_dir, play), name)
    data = read_pixel(path, x, y, width, COLOR_BPP)
    display = list(data)
    display_ok = display[channel] == 255
    if not display_ok:
        failures.append({"code": "display_component_not_255",
                          "target": f"{target}/color",
                          "detail": f"display component {channel} is {display[channel]}, expected 255"})
    observation = {
        "play": play,
        "view": view,
        "x": x,
        "y": y,
        "channel": channel,
        "stages": stages_out,
        "display": {"component": channel, "value": display[channel],
                    "ok": display_ok},
    }
    return observation, failures


def analyze(spec, dump_dir):
    """Analyze one spec against one dump; return the report dict."""
    check_dump_dir(dump_dir)
    files = collect_files(spec, dump_dir)
    for path, (label, expected_bytes) in sorted(files.items()):
        check_dump_file(path, expected_bytes, label)
    failures = []
    observations = []
    for witness in spec["witnesses"]:
        observation, witness_failures = analyze_witness(spec, witness, dump_dir)
        failures.extend(witness_failures)
        observations.append(observation)
    status = "valid" if not failures else "failed"
    return {
        "tool": "level_lighting_highlights",
        "status": status,
        "failures": failures,
        "observations": observations,
        "size": {"width": spec["width"], "height": spec["height"]},
        "witness_count": len(spec["witnesses"]),
        "parity_claimed": False,
        "note": "Witness-only check: no renderer parity is claimed.",
    }


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Witness-only HDR-readiness checker for the N7 lighting "
                    "stage planes and display at the witness coordinates.")
    parser.add_argument("--dump", required=True,
                        help="dump directory with f<play>/<view>.<stage>.raw planes")
    parser.add_argument("--witnesses", required=True,
                        help="frozen witness JSON file")
    parser.add_argument("--output", help="write the JSON report here instead of stdout")
    args = parser.parse_args(argv)
    try:
        if args.output is not None:
            if os.path.realpath(args.output) == os.path.realpath(args.witnesses):
                raise InputError("--output must not alias the witnesses file")
            dump_real = os.path.realpath(args.dump)
            out_real = os.path.realpath(args.output)
            if out_real == dump_real or out_real.startswith(dump_real + os.sep):
                raise InputError("--output must not be inside the dump directory")
        spec = load_witnesses(args.witnesses)
        if args.output is not None and os.path.exists(args.output):
            input_paths = [args.witnesses] + list(collect_files(spec, args.dump))
            for input_path in input_paths:
                if not os.path.exists(input_path):
                    continue
                try:
                    if os.path.samefile(args.output, input_path):
                        raise InputError(
                            f"--output must not alias the input {input_path}")
                except OSError:
                    pass
        report = analyze(spec, args.dump)
    except InputError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if args.output is not None:
        try:
            with open(args.output, "w", encoding="utf-8") as stream:
                stream.write(text)
        except OSError as error:
            print(f"error: cannot write {args.output}: {error}", file=sys.stderr)
            return 1
    else:
        sys.stdout.write(text)
    print(f"status: {report['status']} "
          f"({len(report['failures'])} failures, {len(report['observations'])} observations)",
          file=sys.stderr)
    return 0 if report["status"] == "valid" else 1


if __name__ == "__main__":
    sys.exit(main())
