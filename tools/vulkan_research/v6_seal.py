#!/usr/bin/env python3
"""V6 run seal: what a run folder held when its run was accepted.

The launcher writes seal.json after check_run.py accepts a run: path, size and SHA-256 of every file in
the folder, the launcher and helper scripts, the arguments, the exe and module and the start time. The
scorer, census_r4.py and highlight_check.py verify it before they read a run. It guards against our own
stale, partial or mixed evidence, not against forgery.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C

    v6_seal.py write RUN --launcher Run-V6.ps1 [--helper FILE]... [--started TIME]
    v6_seal.py write RUN --after-the-fact          (scouting runs made before seals: census only)
    v6_seal.py verify RUN [--launcher FILE]
Exit: 0 done, 2 refused.
"""
import argparse
import hashlib
import json
import os
import sys
from pathlib import Path

from score_v3_r4 import Bad, need

NAME = "seal.json"
AFTER = "after the fact"


def sha(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def inventory(run):
    """{relative path: {size, sha256}} of every file but the seal. A link would name another folder's file."""
    out = {}
    for folder, folders, files in os.walk(run):
        for name in folders + files:
            path = os.path.join(folder, name)
            need(not os.path.islink(path) and not os.path.isjunction(path), f"{path}: a link in a run folder")
        for name in files:
            path = Path(folder) / name
            key = path.relative_to(run).as_posix()
            if key != NAME:
                out[key] = {"size": path.stat().st_size, "sha256": sha(path)}
    return out


def write(run, launcher=None, helpers=(), started=None):
    """Without a launcher the seal is one made after the fact."""
    need(run.is_dir(), f"{run}: no run folder")
    need(not (run / NAME).exists(), f"{run}: already sealed")
    need(not (run / "failed.txt").exists(), f"{run}: a failed run is not sealed")
    hashes = json.loads((run / "hashes.json").read_text(encoding="utf-8-sig"))
    binary = {e["Path"].replace("/", "\\").rsplit("\\", 1)[-1].lower(): e["Hash"].lower() for e in hashes}
    seal = {"sealed": "at collection" if launcher else AFTER,
            "launcher": {"name": launcher.name, "sha256": sha(launcher)} if launcher else None,
            "helpers": {p.name: sha(p) for p in helpers},
            "arguments": (run / "args.txt").read_text(encoding="utf-8-sig").strip(),
            "exe": binary.get("xrengine.exe"), "module": binary.get("renderer_r5_vk.dll"),
            "started": started, "files": inventory(run)}
    (run / NAME).write_text(json.dumps(seal, indent=1))


def verify(run, limits=None, after_the_fact=False, launcher=None):
    """The seal's SHA-256. after_the_fact: the census alone accepts such a seal. limits: the run's launcher
    must be the pinned one. launcher: it must be this file as it is now (reuse of a run)."""
    path = run / NAME
    need(path.is_file(), f"{run}: no {NAME}")
    seal = json.loads(path.read_text())
    if seal["sealed"] == AFTER:
        need(after_the_fact, f"{run}: sealed after the fact, accepted for the census only")
    else:
        need(seal["sealed"] == "at collection", f"{run}: {NAME} says {seal['sealed']!r}")
        if limits is not None:
            got = seal["launcher"]
            want = limits.get("launcher_sha256", {}).get(got["name"], "")
            need(got["sha256"] == want.lower(), f"{run}: not run by the pinned {got['name']}")
        if launcher:
            need(seal["launcher"]["sha256"] == sha(launcher), f"{run}: not run by today's {launcher.name}")
    now = inventory(run)
    differ = sorted(k for k in set(now) | set(seal["files"]) if now.get(k) != seal["files"].get(k))
    need(not differ, f"{run}: not as sealed: {differ[:5]} ({len(differ)} files)")
    return sha(path)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, allow_abbrev=False,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=("write", "verify"))
    p.add_argument("run", type=Path)
    p.add_argument("--launcher", type=Path)
    p.add_argument("--helper", type=Path, action="append", default=[])
    p.add_argument("--started")
    p.add_argument("--after-the-fact", action="store_true")
    args = p.parse_args(argv)
    try:
        if args.what == "write":
            need(bool(args.launcher) != args.after_the_fact, "give --launcher or --after-the-fact, one of them")
            write(args.run, args.launcher, args.helper, args.started)
        else:
            verify(args.run, launcher=args.launcher)
    except (Bad, OSError, ValueError, KeyError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
