#!/usr/bin/env python3
"""Refuses a game run folder that did not do what it was launched to do. A Vulkan replay whose
collection stops still exits 0, so the exit code alone proves nothing.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D

usage: check_run.py (--replay X.imr | --frames N) [--captured 800,1769] [--expect-token T] run...

A run folder holds game.log, and may hold exit.txt and frames.tsv. The renderer is read from the
engine's CommandLine line. All runs: exit.txt, if present, is 0; no line has fatal=1 or result=FAIL;
the replay ran to its end with the expected play frames; frames.tsv, if present, has its camera lines
(and, from diagnostic builds that write them, a noise line) for every play frame.
Vulkan also: "collect validate result=PASS", and one world presentation per play frame.
--captured also needs the record of each of those scored frames (R5VK capture, R4DUMP display).
--expect-token is for a planted refusal: the run must log result=FAIL, every one with that token.
Exit: 0 accepted, 2 refused.
"""
import argparse
import re
import sys
from pathlib import Path

FLASH_FRAMES = 10  # the replay's lead-in; "done frames=" counts it
# Play frames of the replay of each viewpoint, for the scorer. test_check_run.py holds them to the replays.
PLAY_FRAMES = {
    "v5": {"stock": 1901, "torch": 2551, "pond": 1201, "fire": 2551, "shots": 1301, "sun": 1271},
    "v6": {"day": 1201, "night": 1203, "sun": 1271, "pond": 1201, "shots": 1301},
}


class Refused(Exception):
    pass


def need(condition, message):
    if not condition:
        raise Refused(message)


def replay_frames(path):
    """Play frames of a fixed-step replay: its waits and mouse moves in steps, plus the first frame."""
    step, total = None, 0.0
    for line in Path(path).read_text(encoding="utf-8-sig").splitlines():
        words = line.split()
        if not words:
            continue
        if words[0] == "fixed_dt":
            step = float(words[1]) * 1000
        elif words[0] == "wait":
            total += float(words[1])
        elif words[0] == "mouse_smooth":
            total += float(words[3])
    need(step, f"{path}: the replay has no fixed_dt, so its frame count is unknown")
    return round(total / step) + 1


def check_tsv(path, frames):
    plays = {"camera": set(), "noise": set()}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            kind, _, rest = line.partition("\t")
            if kind in plays:
                plays[kind].add(int(rest.split("\t", 1)[0]))
    # The camera is logged before the frame advances: the last play frame has no camera line.
    for kind, count in (("camera", frames - 1), ("noise", frames)):
        if kind == "noise" and not plays[kind]:
            continue  # builds older than the noise line
        missing = set(range(count)) - plays[kind]
        need(not missing, f"{path.name}: {len(missing)} play frames lack a {kind} line, first {min(missing, default=0)}")


def check(run, frames, captured=(), expect_token=None):
    """Raises Refused, returns "vk" or "r4"."""
    run = Path(run)
    path = run / "game.log"
    need(path.is_file(), "no game.log")
    text = path.read_text(encoding="utf-8", errors="replace")
    command = re.search(r"CommandLine: .*", text)
    need(command, "the log has no CommandLine line")
    vk = "-renderer_r5_vk" in command[0]
    fails = [line for line in text.splitlines() if "result=FAIL" in line]
    if expect_token:
        need(fails, f"planted refusal '{expect_token}' did not happen: no result=FAIL")
        for line in fails:
            need(re.search(rf"\btoken={re.escape(expect_token)}(\s|$)", line),
                 f"planted refusal '{expect_token}': other refusal: {line.strip()}")
        return "vk" if vk else "r4"

    exit_file = run / "exit.txt"
    if exit_file.is_file():
        got = exit_file.read_text(encoding="utf-8-sig").strip()
        need(got == "0", f"the game's exit code is {got!r}")
    need(not fails, f"the log says {fails[0].strip()}" if fails else "")
    fatal = re.search(r".*\bfatal=1\b.*", text)
    need(not fatal, f"the log says {fatal[0].strip()}" if fatal else "")

    done = re.findall(r"immersion_replay: done frames=(\d+)", text)
    need(done == [str(frames + FLASH_FRAMES)],
         f"replay end: want one 'done frames={frames + FLASH_FRAMES}' ({frames} play frames), got {done}")
    if vk:
        need("R5VK collect validate result=PASS" in text, "no 'collect validate result=PASS'")
        # One "world presented" per presented frame; those before the first play frame are counted
        # by the preplay line.
        preplay = re.findall(r"R5VK collect preplay submitted=(\d+)", text)
        need(len(preplay) == 1, f"want one 'collect preplay submitted' line, got {len(preplay)}")
        shown = text.count("R5VK world presented") - int(preplay[0])
        need(shown == frames, f"{shown} play frames were presented, want {frames}")
    record = "R5VK collect capture" if vk else "R4DUMP display"
    for frame in captured:
        need(re.search(rf"{record} play={frame}\b", text), f"scored play {frame} has no '{record}' line")
    tsv = run / "frames.tsv"
    if tsv.is_file():
        check_tsv(tsv, frames)
    return "vk" if vk else "r4"


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    count = p.add_mutually_exclusive_group()
    count.add_argument("--replay", type=Path, help="the .imr the run replayed")
    count.add_argument("--frames", type=int, help="its play frames")
    p.add_argument("--captured", default="", help="scored play frames, comma separated")
    p.add_argument("--expect-token", help="planted refusal: the one token the run must refuse with")
    p.add_argument("runs", nargs="+", type=Path)
    args = p.parse_args(argv)
    if not (args.replay or args.frames or args.expect_token):
        p.error("give --replay or --frames")
    captured = [int(f) for f in args.captured.split(",") if f]
    status = 0
    for run in args.runs:
        try:
            frames = args.frames or (replay_frames(args.replay) if args.replay else 0)
            renderer = check(run, frames, captured, args.expect_token)
            print(f"ACCEPTED {renderer} {run}")
        except (Refused, OSError, ValueError, IndexError) as e:
            print(f"REFUSED {run}: {e}")
            status = 2
    return status


if __name__ == "__main__":
    sys.exit(main())
