#!/usr/bin/env python3
"""External reconciliation of one R5AUDIT run against a CDB log.

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

Input: the log written by cdb.exe running audit_cdb.txt (debuggee stdout and
debugger lines may share the file) and optionally the game log of the same run.
Counts ID3D12CommandQueue::ExecuteCommandLists as seen by breakpoints inside
D3D12Core, split by the calling module, and D3D11 / 11On12 device creations.
D3D12 submissions made after the engine's last R5AUDIT line still reach CDB, so
they appear as a total mismatch. Hooked calls after the "late" line, D3D11
included, are reported by the process itself in the R5TAIL record.

  py -3 reconcile.py --cdb <cdb.log> [--log <game.log>]

Exit codes: 0 = equal (or parsed, without --log), 1 = mismatch, 2 = bad input.
"""

import argparse
import json
import re
import sys

NOISE = re.compile(r"\*\*\* (?:WARNING|ERROR):[^\n]*\n")
# The debuggee writes its log to the same file as CDB, so game output can be
# glued in front of a breakpoint header or its end marker. Search, never anchor at
# the line start; a header that still does not parse fails the run.
HEAD = re.compile(r"R5EXT ecl q=\s*([0-9a-fA-F`]+) n=([0-9a-fA-F]+)"
                  r"(?: tid=([0-9a-fA-F]+) rsp=([0-9a-fA-F`]+) lists=([0-9a-fA-F`]+) list0=([0-9a-fA-F`]+))?\s*$")
# bm lists what it resolved; the direct queue's class must be among them.
RESOLVED = '@!"D3D12Core!CCommandQueue<0>::ExecuteCommandLists"'
CREATE = re.compile(r"R5EXT create11 api=(\w+) caller=(.*)$")
EXIT = re.compile(r"R5EXT exit=(\d+)")
TAIL = re.compile(r"R5TAIL d3d11=(\d+) d3d12=(\d+)$")
SKIP_MODULES = ("d3d12core", "d3d12sdklayers")  # the runtime and debug-layer wrapper


def _origin(frames):
    for frame in frames:
        module = frame.split("!")[0].split("+")[0].lower()
        if module in SKIP_MODULES or frame.endswith("!r5_audit::`anonymous namespace'::executeThunk"):
            continue
        if module == "d3d11on12":
            return "on12"
        if module == "warp_probe" or module.startswith("xrengine"):
            return "engine"
        return "foreign:" + module
    return "unknown"


def parse_cdb(text):
    text = NOISE.sub("", text.replace("\r\n", "\n"))
    lines = text.split("\n")
    out = {"ecl": 0, "lists": 0, "on12": 0, "engine": 0, "other": [], "on12_create": 0,
           "d3d11_create": 0, "replay": 0, "av": 0, "present": 0, "exit": [], "armed": False,
           "core_hits": 0, "unparsed": 0, "tail": [], "tail_calls": [], "adjacent_identical": []}
    previous = None  # (identity, log line, hit ordinal)
    exception = False
    hits = 0
    resolved = False
    i = 0
    while i < len(lines):
        s = lines[i].strip()
        exception = exception or "(first chance)" in s
        # Game output can put a creation and the exit marker on one line.
        created = CREATE.search(s)
        exited = EXIT.search(s)
        if s.endswith(RESOLVED):
            resolved = True
        elif ".echo " in s or ".printf " in s:
            pass  # the debugger echoing its own script
        elif "R5EXT armed" in s:
            out["armed"] = resolved  # printed by the script either way
        elif "R5EXT second_chance_av" in s:
            out["av"] += 1
        elif exited or created or "R5EXT on12_create" in s:
            out["on12_create"] += "R5EXT on12_create" in s
            if created:
                # Every route ends in D3D11CoreCreateDevice, called from inside
                # d3d11.dll; count only calls that enter d3d11.dll from outside.
                api, caller = created.groups()
                out["core_hits"] += api == "core"
                if not caller.lower().startswith("d3d11!"):
                    out["d3d11_create"] += 1
            if exited:
                out["exit"].append(int(exited[1]))
        elif TAIL.match(s):
            # After the exit breakpoint, or it is not the teardown tail.
            if out["exit"]:
                out["tail"].append(tuple(int(n) for n in TAIL.match(s).groups()))
        elif s.startswith("R5TAIL call "):
            out["tail_calls"].append(s[len("R5TAIL call "):])
        else:
            m = HEAD.search(s)
            # Any other marker text is one that did not parse: fail closed.
            if not m and "R5EXT " in s and "R5EXT end" not in s:
                out["other"].append("unparsed-header")
                out["unparsed"] += 1
            if m:
                frames = []
                first = i + 1
                hits += 1
                i += 1
                while i < len(lines) and "R5EXT end" not in lines[i]:
                    f = lines[i].strip()
                    if "!" in f or "+0x" in f:
                        frames.append(f)
                    i += 1
                if i == len(lines):
                    out["other"].append("truncated-block")
                    break
                if any("!NDebug::CCommandQueue::DeferredCommand" in f for f in frames):
                    out["replay"] += 1  # debug-layer replay of a held submission
                    i += 1
                    continue
                # Listed only: two real calls can look alike, and every
                # hit is still counted, so a mismatch still fails the run.
                if m.group(3):
                    identity = m.groups() + (tuple(frames),)
                    if previous and previous[0] == identity and previous[2] == hits - 1:
                        out["adjacent_identical"].append(
                            {"lines": [previous[1], first], "tid": m.group(3), "rsp": m.group(4),
                             "lists": m.group(5), "list0": m.group(6), "exception_between": exception})
                    previous = (identity, first, hits)
                exception = False
                origin = _origin(frames)
                out["ecl"] += 1
                out["lists"] += int(m.group(2), 16)
                if origin == "foreign:dxgi" and any("CDXGISwapChain::Present" in f for f in frames):
                    out["present"] += 1
                elif origin in ("on12", "engine"):
                    out[origin] += 1
                else:
                    out["other"].append(origin)
        i += 1
    return out


def compare(ext, totals, rows):
    """totals: dict of the R5AUDIT total line; rows: the 12 site rows."""
    errors = []
    if not ext["armed"]:
        errors.append("CDB breakpoints were never armed (no resolved ExecuteCommandLists breakpoint)")
    if ext.get("av"):
        errors.append("unhandled access violation under CDB")
    if ext.get("unparsed"):
        errors.append("%d CDB markers could not be parsed" % ext["unparsed"])
    replay = ext.get("replay", 0)
    want = [
        ("ecl_replay", totals.get("ecl_replay", 0), replay),
        ("on12 creations", rows.get("on12"), ext["on12_create"]),
        ("device11 creations", rows.get("device11"), ext["d3d11_create"]),
    ]
    if replay:
        # A held submission reaches D3D12Core only as a replay, without its
        # original caller, so only the grand total can be compared.
        want.append(("ecl (direct + replayed)", totals.get("ecl"), ext["ecl"] + replay))
    else:
        want += [
            ("ecl", totals.get("ecl"), ext["ecl"]),
            ("lists", totals.get("lists"), ext["lists"]),
            ("ecl_on12", totals.get("ecl_on12"), ext["on12"]),
            ("ecl_present", totals.get("ecl_present"), ext["present"]),
            # An in-process tool can be the exe (ImGui) or another module, so
            # these are compared together.
            ("engine+untagged+tool+driver+foreign", None if "ecl_engine" not in totals else
             sum(totals[k] for k in ("ecl_engine", "ecl_untagged", "ecl_tool", "ecl_driver", "ecl_foreign")),
             ext["engine"] + len(ext["other"])),
        ]
    engine_devices = rows.get("on12", 0) + rows.get("device11", 0)
    if ext["core_hits"] < engine_devices:
        errors.append("D3D11CoreCreateDevice breakpoint hit %d times for %d engine devices" %
                      (ext["core_hits"], engine_devices))
    # No allowance: the engine's devices are gone by the late line, so any hooked
    # call after it is unexplained.
    if len(ext["tail"]) != 1:
        errors.append("teardown tail record: %d after the exit hit, want 1" % len(ext["tail"]))
    elif ext["tail"][0] != (0, 0):
        errors.append("calls after the late line: d3d11=%d d3d12=%d [%s]" %
                      (ext["tail"][0] + ("; ".join(ext["tail_calls"]),)))
    for name, inside, outside in want:
        if inside != outside:
            note = ""
            if name.startswith(("ecl", "lists", "engine")) and None not in (inside, outside) and outside > inside:
                note = " (CDB counts until process exit: includes submissions after the block or the late line)"
            errors.append("%s: in-process=%s external=%s%s" % (name, inside, outside, note))
    return errors


def parse_log(text):
    totals, rows = {}, {}
    for line in text.splitlines():
        m = re.search(r"R5AUDIT total (.*)$", line)
        if m:
            totals = {k: int(v) for k, v in (p.split("=") for p in m.group(1).split())}
        m = re.search(r"R5AUDIT row (\w+) (\d+)\s*$", line)
        if m:
            rows[m.group(1)] = int(m.group(2))
    return totals, rows


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--cdb", required=True)
    ap.add_argument("--log")
    args = ap.parse_args(argv)
    try:
        with open(args.cdb, "rb") as f:
            ext = parse_cdb(f.read().decode("utf-8", errors="replace"))
        errors = []
        if args.log:
            with open(args.log, "rb") as f:
                totals, rows = parse_log(f.read().decode("utf-8", errors="replace"))
            errors = compare(ext, totals, rows) if totals else ["no R5AUDIT total line in the log"]
    except OSError as e:
        print(e)
        return 2
    print(json.dumps({"external": ext, "errors": errors}, indent=2))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
