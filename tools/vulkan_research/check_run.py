#!/usr/bin/env python3
"""Refuses a game run folder that did not do what it was launched to do. A Vulkan replay whose
collection stops still exits 0, so the exit code alone proves nothing.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D

usage: check_run.py (--replay X.imr | --frames N) [--captured 800,1769] [--expect-token T]
                    [--expect-switch NAME=VALUE]... run...
       check_run.py --frames N --loads L [--captured 250] run...

A run folder holds game.log, and may hold exit.txt, frames.tsv and *.ltx (the launchers put the ltx the
engine rewrote on exit there as run.ltx). The renderer is read from the
engine's CommandLine line. All runs: no "LEVELUI error" line but KNOWN_UI_LINE; neither the log nor an ltx has g_actor_shadow on; exit.txt, if present, is 0; no line has fatal=1 or result=FAIL;
the replay ran to its end with the expected play frames; frames.tsv, if present, has its camera lines
(and, from diagnostic builds that write them, a noise line) for every play frame.
Vulkan also: "collect validate result=PASS", and one world presentation per play frame.
A V6 view run (--replay ...\\V6\\views\\<view>.imr, or the scorer on V6 limits) also needs exactly one
"N7PLACE applied" line: without it the placement hook did not run. A planted refusal is not asked for it.
--captured also needs the record of each of those scored frames (R5VK capture, R4DUMP display).
--dry-weather refuses an R4 run whose scored frames do not all log rain=0 wetness=0 thunderbolt=0.
--expect-token is for a planted refusal: the run must log result=FAIL, every one with that token.
--loads L is for a run with a planned level reload (engine test OGSR_VK_RELOAD_AT). The reload cuts the
replay, so --frames is given, not read from the replay: the reload's play frame + 2. It needs L save
loads, the engine's "frames after the reload, quit" line and, for Vulkan, preview views after each
load, a first-pass validate PASS for each level the module loaded, one "preplay submitted" line, and
presented = preplay submitted + play frames + (L - 1) reload frames + preview views after the replay.
A same-level reload keeps the module's level, so it logs no second PASS or "preplay submitted".
Switches (the engine's "Test switch NAME=VALUE" lines): every --expect-switch must be there with that
value, and no other OGSR_ switch may be. Allowed without being named: OGSR_VK_WORLD_CAPTURE and
OGSR_VK_OUTPUT (folder names) on Vulkan, and OGSR_DIAG_* in a diagnostic run (it has frames.tsv and is
never scored).
Exit: 0 accepted, 2 refused.
"""
import argparse
import json
import re
import sys
from pathlib import Path

import check_validation

FLASH_FRAMES = 10  # the replay's lead-in; "done frames=" counts it
# Logged by the old N6 flat route at shutdown (vk_flat_bridge.inl). Not a UI capture failure.
KNOWN_UI_LINE = "LEVELUI error incomplete_selection 0 of 3"
# Play frames of the replay of each viewpoint, for the scorer. test_check_run.py holds them to the replays.
PLAY_FRAMES = {
    "v5": {"stock": 1901, "torch": 1231, "pond": 1201, "fire": 541, "shots": 1035, "sun": 1271},
    "v6": {"day": 1180, "night": 1130, "sun": 1130, "shots": 1035, "lamp": 980},
}


class Refused(Exception):
    pass


def need(condition, message):
    if not condition:
        raise Refused(message)


# Cycle 2 (Claude Sonnet 5.6): the role r4-fixed is R4 with one corrected line in accum_base.ps. The launcher
# records that shader and the three shadow blobs built from it in hashes.json; the limits pin both kinds.
R4_FIXED = "r4-fixed"
R4_FIXED_VIEW = "shots"
ACCUM_BASE = "/gamedata/shaders/r3/accum_base.ps"
SHADOW_SHADERS = ("accum_omni_normal", "accum_spot_normal", "accum_spot_fullsize")


def shader_pins(pins, fixed):
    """{hashes.json path ending: pinned SHA-256} of the corrected or of the shipped shader."""
    mark = "_fixed" if fixed else ""
    blobs = pins.get(f"shadow_blob{mark}_sha256", {})
    want = {ACCUM_BASE: pins.get(f"accum_base{mark}_sha256")}
    want.update({f"#r4blob.{name}": blobs.get(name) for name in SHADOW_SHADERS})
    for ending, sha in want.items():
        need(sha, f"limits: r4_fixed pins no {'corrected' if fixed else 'shipped'} hash for {ending}")
    return {ending: sha.lower() for ending, sha in want.items()}


def check_shaders(run, pins, role):
    """r4-fixed ran the corrected shader and its blobs, every other role the shipped ones."""
    fixed = role == R4_FIXED
    want, other = shader_pins(pins, fixed), shader_pins(pins, not fixed)
    need(all(want[k] != other[k] for k in want), "limits: a corrected shader pin equals the shipped one")
    path = Path(run) / "hashes.json"
    need(path.is_file(), f"{role}: no hashes.json")
    entries = json.loads(path.read_text(encoding="utf-8-sig"))
    have = [(e["Path"].replace("\\", "/").lower(), e["Hash"].lower()) for e in entries]
    for ending, sha in want.items():
        got = [h for p, h in have if p.endswith(ending)]
        need(len(got) == 1, f"{role}: hashes.json has {len(got)} entries for {ending}, want 1")
        need(got[0] == sha, f"{role}: {ending} is not the pinned {'corrected' if fixed else 'shipped'} one")


def check_role(run, limits, viewpoint, role):
    if role == R4_FIXED:
        view = limits.get("viewpoints", {}).get(viewpoint, {})
        need(viewpoint == R4_FIXED_VIEW and "corrected_weapon_frames" in view and "r4_fixed" in limits,
             f"the role r4-fixed exists only for {R4_FIXED_VIEW} with corrected_weapon_frames in the limits, "
             f"not for {viewpoint}")
    if "r4_fixed" in limits:
        check_shaders(run, limits["r4_fixed"], role)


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


def check_actor_shadow(run, text):
    """A run condition: with the actor's own shadow on, the run is no reference."""
    for name, body in [("game.log", text)] + [(p.name, p.read_text(encoding="utf-8", errors="replace"))
                                              for p in sorted(run.glob("*.ltx"))]:
        on = re.search(r".*\bg_actor_shadow[ \t]+(on|1)\b.*", body)
        need(not on, f"{name} has g_actor_shadow on: {on[0].strip()}" if on else "")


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


def check_loads(lines, loads, vk):
    """The planned loads happened and each drew; returns the preview views after the replay's end."""
    at = [i for i, line in enumerate(lines) if "is successfully loaded from file" in line]
    need(len(at) == loads, f"{len(at)} save loads, want {loads}")
    quit_after = [m for line in lines if (m := re.search(r"TEST reload: (\d+) frames after the reload, quit", line))]
    need(len(quit_after) == 1, "the run did not reach 'frames after the reload, quit'")
    if not vk:
        return 0
    for n, (start, end) in enumerate(zip(at, at[1:] + [len(lines)]), 1):
        need(any("R5VK collect preplay view" in line for line in lines[start:end]), f"load {n} has no preplay view")
    levels = sum("R5VK collect level_Load " in line for line in lines)
    passes = sum("R5VK collect validate result=PASS" in line and "play=4294967295" in line for line in lines)
    need(levels and passes == levels, f"{passes} first-pass validate PASS for {levels} level loads in the module")
    done = next(i for i, line in enumerate(lines) if "immersion_replay: done frames=" in line)
    views = sum("R5VK collect preplay view" in line for line in lines[done:])
    least = int(quit_after[0][1])
    need(views >= least, f"{views} preview views after the reload, want at least {least}")
    return views


def check_switches(text, expected, vk, diag):
    count = re.findall(r"Test switches count=(\d+)", text)
    got = {k: v.rstrip() for k, v in re.findall(r"Test switch (\w+)=([^\r\n]*)", text)}
    need(len(count) == 1 and int(count[0]) == len(got), "the log does not list its test switches")
    for name, value in expected.items():
        need(got.get(name) == value, f"switch {name}: want {value!r}, the log has {got.get(name, 'none')!r}")
    for name, value in got.items():
        standard = vk and name in ("OGSR_VK_WORLD_CAPTURE", "OGSR_VK_OUTPUT") or diag and name.startswith("OGSR_DIAG_")
        need(name in expected or standard, f"unexpected switch {name}={value}")


def check_dry(text, captured):
    """R4 logs the weather of each scored frame: no rain, dry ground, no bolt."""
    for frame in captured:
        records = re.findall(rf"R4DUMP display play={frame}\b([^\r\n]*)", text)
        need(records, f"scored play {frame} has no 'R4DUMP display' line")
        for record in records:
            fields = re.findall(r"\b(rain|wetness|thunderbolt)=(\S+)", record)
            values = dict(fields)
            need(len(values) == len(fields), f"scored play {frame}: a weather value is logged twice")
            for name in ("rain", "wetness", "thunderbolt"):
                need(name in values, f"scored play {frame}: the log has no {name} value")
                need(float(values[name]) == 0, f"scored play {frame}: {name}={values[name]}, want 0")


def v6_view(replay):
    """A replay of a V6 view: ...\\V6\\views\\<view>.imr. The V6 launchers pass no flag, only this path."""
    path = Path(replay).resolve()
    return [p.name.lower() for p in path.parents[:2]] == ["views", "v6"]


def validation_off(command):
    return not re.search(r"(?<=\s)-vk_validation(?=[\s\]])", command)


def check(run, frames, captured=(), expect_token=None, loads=1, switches=None, dry=False, off_allowed=False,
          placed=False, shaders=None):
    """Raises Refused, returns "vk" or "r4". switches=None leaves them to the caller (the scorer has its own rule).
    shaders: (limits, viewpoint, role) of a V6 run, for the shader and blob pins."""
    run = Path(run)
    path = run / "game.log"
    need(path.is_file(), "no game.log")
    text = path.read_text(encoding="utf-8", errors="replace")
    commands = re.findall(r"CommandLine: .*", text)
    need(len(commands) == 1, f"want one CommandLine line, the log has {len(commands)}")
    command = re.search(r"CommandLine: .*", text)
    vk = bool(re.search(r"(?<=\s)-renderer_r5_vk(?=[\s\]])", command[0]))
    check_actor_shadow(run, text)
    if shaders:
        need(shaders[2] != R4_FIXED or not vk, "r4-fixed is an R4 run, its command line says Vulkan")
        check_role(run, *shaders)
    # OGSR_VK_NO_UPLOAD_VERIFY is a diagnostic: a run that skipped the light-image
    # upload check is not evidence (Claude Sonnet 5.6).
    need("R5VK light image upload verify=off" not in text, "the light-image upload check was off")
    # placed: the run is of a V6 view, decided by its replay (main) or the scorer's replay set.
    if vk and placed:
        need("R5VK light image upload verify=on" in text, "a V6 run without an 'upload verify=on' line")
    if switches is not None:
        check_switches(text, switches, vk, (run / "frames.tsv").is_file())
    fails = [line for line in text.splitlines() if "result=FAIL" in line]
    if expect_token:
        need(fails, f"planted refusal '{expect_token}' did not happen: no result=FAIL")
        for line in fails:
            need(re.search(rf"\btoken={re.escape(expect_token)}(\s|$)", line),
                 f"planted refusal '{expect_token}': other refusal: {line.strip()}")
        if vk:  # no teardown after a refusal; the layer is on and reported nothing all the same
            failures = check_validation.check_log(text, teardown=False)[0]
            need(not failures, "; ".join(failures))
        return "vk" if vk else "r4"

    exit_file = run / "exit.txt"
    if exit_file.is_file():
        got = exit_file.read_text(encoding="utf-8-sig").strip()
        need(got == "0", f"the game's exit code is {got!r}")
    need(not fails, f"the log says {fails[0].strip()}" if fails else "")
    fatal = re.search(r".*\bfatal=1\b.*", text)
    need(not fatal, f"the log says {fatal[0].strip()}" if fatal else "")

    ui = next((line for line in re.findall(r"LEVELUI error[^\r\n]*", text) if line != KNOWN_UI_LINE), None)
    need(not ui, f"the log says {ui}")

    if placed:
        count = text.count("N7PLACE applied")
        need(count == 1, f"want one 'N7PLACE applied' line, the log has {count}")

    done = re.findall(r"immersion_replay: done frames=(\d+)", text)
    need(done == [str(frames + FLASH_FRAMES)],
         f"replay end: want one 'done frames={frames + FLASH_FRAMES}' ({frames} play frames), got {done}")
    if vk:
        need("R5VK collect validate result=PASS" in text, "no 'collect validate result=PASS'")
        # One "world presented" per presented frame; those before the first play frame are counted
        # by the preplay line.
        preplay = re.findall(r"R5VK collect preplay submitted=(\d+)", text)
        need(len(preplay) == 1, f"want one 'collect preplay submitted' line, got {len(preplay)}")
    if loads > 1:
        after = check_loads(text.splitlines(), loads, vk)
    if vk:
        # The reload's own frame is presented and not counted; the views after it are presented too.
        want = frames + (loads - 1 + after if loads > 1 else 0)
        shown = text.count("R5VK world presented") - int(preplay[0])
        need(shown == want, f"{shown} play frames were presented, want {want}")
    record = "R5VK collect capture" if vk else "R4DUMP display"
    for frame in captured:
        found = len(re.findall(rf"{record} play={frame}\b", text))
        need(found, f"scored play {frame} has no '{record}' line")
        need(found == 1, f"scored play {frame} has {found} '{record}' lines, want 1")
    if dry and not vk: # Vulkan refuses rain, wet ground and a bolt by name itself
        need(captured, "a dry-weather check needs the scored frames")
        check_dry(text, captured)
    tsv = run / "frames.tsv"
    if tsv.is_file():
        check_tsv(tsv, frames)
    # The validation layer ran and reported nothing, unless the criteria name the run as one without it.
    if vk and not (off_allowed and validation_off(command[0])):
        failures = check_validation.check_log(text)[0]
        need(not failures, "; ".join(failures))
    return "vk" if vk else "r4"


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    count = p.add_mutually_exclusive_group()
    count.add_argument("--replay", type=Path, help="the .imr the run replayed")
    count.add_argument("--frames", type=int, help="its play frames")
    p.add_argument("--captured", default="", help="scored play frames, comma separated")
    p.add_argument("--expect-token", help="planted refusal: the one token the run must refuse with")
    p.add_argument("--loads", type=int, default=1, help="save loads of a run with a planned reload")
    p.add_argument("--expect-switch", action="append", default=[], metavar="NAME=VALUE", help="repeatable")
    p.add_argument("--dry-weather", action="store_true", help="R4: rain, wetness and thunderbolt 0 on --captured")
    p.add_argument("--validation-off-allowed", action="store_true",
                   help="only for a run the criteria name as run without -vk_validation")
    p.add_argument("--limits", type=Path, help="V6: check the shader and blob pins; with --viewpoint and --role")
    p.add_argument("--viewpoint")
    p.add_argument("--role", help="the run's name, for example r4-a or r4-fixed")
    p.add_argument("runs", nargs="+", type=Path)
    args = p.parse_args(argv)
    if not (args.replay or args.frames or args.expect_token):
        p.error("give --replay or --frames")
    if args.loads > 1 and not args.frames:
        p.error("--loads needs --frames: the reload cuts the replay")
    if not all("=" in s for s in args.expect_switch):
        p.error("--expect-switch takes NAME=VALUE")
    if len({bool(args.limits), bool(args.viewpoint), bool(args.role)}) != 1:
        p.error("--limits, --viewpoint and --role go together")
    switches = dict(s.split("=", 1) for s in args.expect_switch)
    captured = [int(f) for f in args.captured.split(",") if f]
    status = 0
    for run in args.runs:
        try:
            shaders = (json.loads(args.limits.read_text(encoding="utf-8")), args.viewpoint,
                       args.role) if args.limits else None
            frames = args.frames or (replay_frames(args.replay) if args.replay else 0)
            renderer = check(run, frames, captured, args.expect_token, args.loads, switches,
                             args.dry_weather, args.validation_off_allowed,
                             placed=bool(args.replay) and v6_view(args.replay), shaders=shaders)
            command = re.search(r"CommandLine: .*", (run / "game.log").read_text(encoding="utf-8", errors="replace"))
            off = renderer == "vk" and validation_off(command[0])
            print(f"ACCEPTED {renderer} {run}" + (" (validation off)" if off else ""))
        except (Refused, OSError, ValueError, IndexError) as e:
            print(f"REFUSED {run}: {e}")
            status = 2
    return status


if __name__ == "__main__":
    sys.exit(main())
