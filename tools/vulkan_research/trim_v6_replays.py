"""End each V6 replay 30 play frames after its last scored frame. Run at frame signing, before the R4 references.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D

usage: trim_v6_replays.py --views D:\\VKN7\\V6\\views [--limits v6_r4_limits.json] [--write]

Only the last wait is shortened, never lengthened; quit stays. A view whose replay already ends before
last scored + 30 is left as it is. --write rewrites the .imr files (a .bak-pretrim copy is kept) and
PLAY_FRAMES["v6"] in check_run.py. Without it the plan is printed. Every view needs frames first.
"""
import argparse
import json
import re
import shutil
import sys
from pathlib import Path

import check_run

HERE = Path(__file__).resolve().parent
TAIL = 30


def trim(text, last):
    """The replay text ending at play frame last + TAIL; unchanged if it ends there or earlier."""
    lines = text.splitlines(keepends=True)
    words = [line.split() for line in lines]
    step = next((float(w[1]) * 1000 for w in words if w[:1] == ["fixed_dt"]), None)
    waits = [i for i, w in enumerate(words) if w[:1] == ["wait"]]
    if not step or not waits:
        raise ValueError("the replay needs fixed_dt and a last wait")
    end = waits[-1]
    if any(w and w[0] != "quit" for w in words[end + 1:]):
        raise ValueError("only quit may follow the last wait")
    other = sum(float(w[1]) for i, w in enumerate(words) if i != end and w[:1] == ["wait"])
    other += sum(float(w[3]) for w in words if w[:1] == ["mouse_smooth"])
    wait = round((last + TAIL - 1) * step - other)
    if wait >= float(words[end][1]):
        return text
    if wait <= 0:
        raise ValueError(f"last scored frame {last} is before the replay's last input")
    lines[end] = lines[end].replace(words[end][1], str(wait))
    return "".join(lines)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--views", type=Path, required=True)
    p.add_argument("--limits", type=Path, default=HERE / "v6_r4_limits.json")
    p.add_argument("--write", action="store_true")
    p.add_argument("--check-run", type=Path, default=HERE / "check_run.py")
    args = p.parse_args(argv)
    views = json.loads(args.limits.read_text(encoding="utf-8"))["viewpoints"]
    counts, changed = {}, {}
    try:
        for view in check_run.PLAY_FRAMES["v6"]:
            frames = views[view].get("frames")
            if not frames:
                raise ValueError(f"{view} has no frames yet")
            path = args.views / f"{view}.imr"
            text = path.read_bytes().decode("utf-8")
            new = trim(text, max(frames))
            if new != text:
                changed[path] = new
            step = float(re.search(r"fixed_dt\s+(\S+)", new)[1]) * 1000
            total = sum(float(w[1]) for w in map(str.split, new.splitlines()) if w[:1] == ["wait"])
            total += sum(float(w[3]) for w in map(str.split, new.splitlines()) if w[:1] == ["mouse_smooth"])
            counts[view] = round(total / step) + 1
            print(f"{view}: last scored {max(frames)}, play frames {check_run.replay_frames(path)} -> {counts[view]}")
    except (OSError, ValueError, KeyError) as error:
        print(f"refused: {error}", file=sys.stderr)
        return 2
    if not args.write:
        return 0
    source = args.check_run.read_bytes().decode("utf-8")
    entry = "{" + ", ".join(f'"{view}": {count}' for view, count in counts.items()) + "}"
    source, found = re.subn(r'("v6": )\{[^}]*\}', lambda m: m[1] + entry, source)
    if found != 1:
        print("refused: PLAY_FRAMES v6 not found in check_run.py", file=sys.stderr)
        return 2
    for path, new in changed.items():
        backup = path.with_name(path.name + ".bak-pretrim")
        if not backup.exists():
            shutil.copy2(path, backup)
        path.write_bytes(new.encode("utf-8"))
    args.check_run.write_bytes(source.encode("utf-8"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
