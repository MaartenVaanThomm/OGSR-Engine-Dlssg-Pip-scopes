#!/usr/bin/env python3
"""V6 run seal: what a run folder held when its run was accepted.

The launcher writes seal.json after check_run.py accepts a run: path, size and SHA-256 of every file in
the folder, the launcher and helper scripts, the arguments, the exe and module and the start time. The
scorer, census_r4.py and highlight_check.py verify it before they read a run. It guards against our own
stale, partial or mixed evidence, not against forgery.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C
Seal hardening: GPT-6.3 Astra (Codex)

    v6_seal.py write RUN --launcher Run-V6.ps1 [--helper FILE]... [--started TIME]
    v6_seal.py write RUN --after-the-fact          (scouting runs made before seals: census only)
    v6_seal.py verify RUN [--launcher FILE]
Exit: 0 done, 2 refused.
"""
import argparse
import hashlib
import json
import os
import re
import sys
from pathlib import Path

import check_run
from score_v3_r4 import Bad, need

NAME = "seal.json"
AFTER = "after the fact"


def sha(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def manifest(run):
    records, names = {}, set()
    for line in (run / "dump" / "manifest.jsonl").read_text().splitlines():
        rec = json.loads(line)
        if rec.get("kind") != "dump" or rec.get("view") != "main":
            continue
        key = (rec["play_frame"], rec["stage"], rec["role"])
        need(key not in records, f"{run}: duplicate dump {key}")
        name = rec["file"]
        need(isinstance(name, str) and name not in ("", ".", "..") and name == name.rstrip(" .")
             and not any(c in name for c in ("/", "\\", ":")),
             f"{run}: {name!r} is not a bare name, potentially outside its own dump folder")
        normalized = os.path.normcase(name).casefold()
        need(normalized not in names, f"{run}: two dumps name the file {name}")
        names.add(normalized)
        records[key] = rec
    return records


R4 = {
    "gbuffer": ("position", "color", "depth", "velocity"),
    "pre_forward": ("scene_color",),
    "pre_tonemap": ("scene_color", "exposure"),
    "pre_aa": ("scene_color", "taa_history_in", "velocity", "depth"),
    "post_combine2": ("display_color",),
    "post_pp": ("base_color",),
    "pre_present": ("base_color",),
}
VK = {
    "m": ("accum.raw", "albedo.raw", "color.raw", "depth.raw", "display.combined.raw", "display.output.raw",
          "display.presented.raw", "display.toned.raw", "exposure.raw", "hands", "id.raw", "issued",
          "position.raw", "rigid", "scene.encoded.raw", "scene.raw", "skin", "sky.raw", "trees", "weather.raw"),
    "l": ("lights", "vp"),  # optional shadow diagnostics: main.sun{0,1,2}.{issued,models,trees}
}
# Three previously pruned sun census sources only. Their exact inventories are still checked.
PRUNED_CENSUS = {
    "ee7798ab6f2173aacc7cc050a8c515db1abefc6899834238ad860baad132fd2c",
    "4cef4e594296679044d47cfee528c99a7b01b89f8ba4b1e3e66081aaef340bf6",
    "d4284be266df9d57d7968285b1ccb75007f765ef4e9cf7a432ef9293b5297333",
}


def complete(run, files, role=None, frames=None):
    args = (run / "args.txt").read_text(encoding="utf-8-sig")
    captures = re.findall(r"(?:^|\s)-(r4_attach_dump|level_live)_frames\s+(\S+)", args)
    need(len(captures) == 1, f"{run}: expected one capture frame list")
    flag, values = captures[0]
    renderer = "vk" if flag == "level_live" else "r4"
    plays = [int(f) for f in values.split(",")]
    need(role is None or renderer == role, f"{run}: expected {role} capture")
    need(frames is None or plays == frames, f"{run}: expected frames {frames}, got {plays}")
    # stdout.txt, stderr.txt and window.txt are optional launcher diagnostics.
    required = {"game.log", "hashes.json", "args.txt", "exit.txt", "run.ltx"}
    if renderer == "r4":
        records = manifest(run)
        for frame in plays:
            for stage, roles in R4.items():
                for kind in roles:
                    key = frame, stage, kind
                    need(key in records, f"{run}: missing dump {key}")
                    required.add("dump/" + records[key]["file"])
    else:
        required.update(f"{folder}/f{f}/main.{name}" for f in plays
                        for folder, names in VK.items() for name in names)
    missing = sorted(required - files.keys())
    need(not missing, f"{run}: missing required files {missing[:5]}")


def scan_error(error):
    raise error


def inventory(run):
    """{relative path: {size, sha256}} of every file but the seal. A link would name another folder's file."""
    out = {}
    for folder, folders, files in os.walk(run, onerror=scan_error):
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
    complete(run, seal["files"])
    (run / NAME).write_text(json.dumps(seal, indent=1))


HELPER = "V6R4Fixed.ps1"  # swaps the corrected shader in and out; its hash is pinned with the launchers'


def verify(run, limits=None, after_the_fact=False, launcher=None, role=None, frames=None, name=None):
    """The seal's SHA-256. after_the_fact: the census alone accepts such a seal. limits: the run's launcher
    must be the pinned one. launcher: it must be this file as it is now (reuse of a run). name: the run's
    role; under limits with r4_fixed, only "r4-fixed" may hold the corrected shader and blobs."""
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
        if limits is not None and "r4_fixed" in limits:
            want = limits.get("launcher_sha256", {}).get(HELPER, "")
            need(want and seal["helpers"].get(HELPER) == want.lower(), f"{run}: not run with the pinned {HELPER}")
            try:
                check_run.check_shaders(run, limits["r4_fixed"], name)
            except check_run.Refused as error:
                raise Bad(f"{run}: {error}")
        if launcher:
            need(seal["launcher"]["sha256"] == sha(launcher), f"{run}: not run by today's {launcher.name}")
    now = inventory(run)
    differ = sorted(k for k in set(now) | set(seal["files"]) if now.get(k) != seal["files"].get(k))
    need(not differ, f"{run}: not as sealed: {differ[:5]} ({len(differ)} files)")
    digest = sha(path)
    if seal["sealed"] != AFTER or digest not in PRUNED_CENSUS:
        complete(run, now, role, frames)
    return digest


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
