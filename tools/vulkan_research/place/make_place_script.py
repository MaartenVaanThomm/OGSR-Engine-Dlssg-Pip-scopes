"""GA's bind_stalker.script plus a one-time placement of the actor, and optionally the game time and
weather, for the V5 sun and wall scouting. R4 and Vulkan runs must load the same output file.
The output is a loose override for a disposable install; GA's script is read, never stored in the repo.
usage: make_place_script.py <gamedata.sq_configs> <output file> --yaw DEG [--pos X Y Z]
           [--time HH:MM] [--weather NAME]
yaw: forward is (sin yaw, cos yaw) in x, z. --time only moves the game clock forward.
--weather also stops the dynamic weather script from replacing it.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import argparse
import math
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parents[1] / "pond"))
from squashfs import Sq

ANCHOR = b"if rx_ai then rx_ai.actor_update() end"


def hook(yaw, pos=None, time=None, weather=None):
    lines = []
    if time:
        hours, minutes = (int(v) for v in time.split(":"))
        assert 0 <= hours < 24 and 0 <= minutes < 60, "time is HH:MM"
        lines += ["local now = level.get_time_hours() * 60 + level.get_time_minutes()",
                  f"level.advance_game_time((({hours * 60 + minutes} - now) % 1440) * 60000)"]
    if weather:
        assert re.fullmatch(r"\w+", weather), "weather is a section name"
        lines += ["dsh_cop_weather.get_weather_mgr().script_weather_enabled = false",
                  f'level.set_weather("{weather}", true)']
    if pos:
        lines.append("actor:set_actor_position(vector():set(%r, %r, %r), false)" % tuple(pos))
    lines.append(f"actor:set_actor_direction({math.radians(yaw):.4f})")
    lines.append('log1("N7PLACE applied")')
    body = "\n".join("\t\t" + line for line in lines)
    return f"""
local n7place_updates = 0
function n7place_step(actor)
	n7place_updates = n7place_updates + 1
	if n7place_updates == 5 then
{body}
	end
	if n7place_updates == 100 or n7place_updates == 600 then
		local p = actor:position()
		log1(string.format("N7PLACE at update=%d x=%.3f y=%.3f z=%.3f health=%.3f time=%02d:%02d weather=%s",
			n7place_updates, p.x, p.y, p.z, actor.health, level.get_time_hours(), level.get_time_minutes(), level.get_weather()))
	end
end
""".encode("ascii")


def main(argv=None):
    p = argparse.ArgumentParser()
    p.add_argument("archive")
    p.add_argument("out", type=Path)
    p.add_argument("--yaw", type=float, required=True)
    p.add_argument("--pos", type=float, nargs=3)
    p.add_argument("--time")
    p.add_argument("--weather")
    args = p.parse_args(argv)
    archive = Sq(args.archive)
    found = [n for path, n in archive.walk() if path.lower().endswith("bind_stalker.script")]
    assert len(found) == 1, f"{len(found)} bind_stalker.script in {args.archive}"
    script = archive.cat(found[0])
    assert script.count(ANCHOR) == 1, "anchor line not found exactly once"
    args.out.write_bytes(script.replace(ANCHOR, ANCHOR + b"\r\n\tn7place_step(self.object)")
                         + hook(args.yaw, args.pos, args.time, args.weather))


if __name__ == "__main__":
    main()
