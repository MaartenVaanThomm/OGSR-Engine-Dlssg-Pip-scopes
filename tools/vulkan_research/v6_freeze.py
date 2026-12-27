#!/usr/bin/env python3
"""V6 freeze: refuses a release DLL that still has the fault switches (or a test DLL without them), and
prints the hashes and the scorer digest the limits pin. Also lists the draw kinds no view covered.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C

    v6_freeze.py pins --exe xrEngine.exe --release renderer_r5_vk.dll --test renderer_r5_vk_planted.dll
    v6_freeze.py not-covered day.json night.json sun.json pond.json shots.json
Exit: 0 done, 2 refused.
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import score_v5 as s

SWITCH = b"OGSR_VK_V5_FAULT"
SHARED = b"OGSR_VK_V5_FAULT_FROM"  # M02: the shared control and fault switch must be merged
VIEWS = ("day", "night", "sun", "pond", "shots")


def pins(exe, release, test):
    data = {name: path.read_bytes() for name, path in (("exe", exe), ("release", release), ("test", test))}
    if SWITCH in data["release"]:
        raise ValueError(f"{release}: the release DLL holds the fault switches ({SWITCH.decode()})")
    if SHARED not in data["test"]:
        raise ValueError(f"{test}: no {SHARED.decode()}: vulkan-n7-v6-shared-fault is not in this build")
    key = {"exe": "release_exe_sha256", "release": "release_module_sha256", "test": "test_module_sha256"}
    return {**{key[n]: hashlib.sha256(d).hexdigest() for n, d in data.items()}, "scorer_sha256": s.digest()}


def not_covered(reports):
    """Draw kinds that are zero in every one of the five views."""
    got = {r["viewpoint"]: set(r["not_covered"]) for r in reports}
    if len(reports) != len(VIEWS) or set(got) != set(VIEWS):
        raise ValueError(f"want one report of each of {VIEWS}, got {[r['viewpoint'] for r in reports]}")
    return [k for k in s.KINDS if all(k in zero for zero in got.values())]


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="what", required=True)
    one = sub.add_parser("pins")
    for flag in ("--exe", "--release", "--test"):
        one.add_argument(flag, type=Path, required=True)
    sub.add_parser("not-covered").add_argument("reports", nargs="+", type=Path)
    args = p.parse_args(argv)
    try:
        if args.what == "pins":
            out = pins(args.exe, args.release, args.test)
        else:
            out = {"zero_in_all_views": not_covered([json.loads(r.read_text()) for r in args.reports])}
    except (OSError, ValueError, KeyError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    print(json.dumps(out, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
