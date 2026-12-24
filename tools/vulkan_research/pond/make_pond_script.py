"""GA's bind_stalker.script plus a one-time move of the actor to the pond, for the V5 pond check.
The output is a loose override for a disposable install; GA's script is read, never stored in the repo.
usage: make_pond_script.py <gamedata.sq_configs> <output file>
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import sys
from squashfs import Sq

# Feet just above the pond floor (-14.18 in level.cform), looking level at (-245.9, -21.0).
HOOK = b"""
local n7pond_updates = 0
function n7pond_step(actor)
	n7pond_updates = n7pond_updates + 1
	if n7pond_updates == 5 then
		actor:set_actor_position(vector():set(-240.3, -14.0, -15.3), false)
		actor:set_actor_direction(-2.365)
		log1("N7POND teleport")
	end
	if n7pond_updates == 100 or n7pond_updates == 600 then
		local p = actor:position()
		log1(string.format("N7POND at update=%d x=%.3f y=%.3f z=%.3f health=%.3f", n7pond_updates, p.x, p.y, p.z, actor.health))
	end
end
"""
ANCHOR = b"if rx_ai then rx_ai.actor_update() end"

archive = Sq(sys.argv[1])
found = [n for p, n in archive.walk() if p.lower().endswith('bind_stalker.script')]
assert len(found) == 1, f'{len(found)} bind_stalker.script in {sys.argv[1]}'
script = archive.cat(found[0])
assert script.count(ANCHOR) == 1, 'anchor line not found exactly once'
open(sys.argv[2], 'wb').write(script.replace(ANCHOR, ANCHOR + b"\r\n\tn7pond_step(self.object)") + HOOK)
