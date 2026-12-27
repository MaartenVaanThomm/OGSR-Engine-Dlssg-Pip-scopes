# Small changes of the game

*Written by Claude Opus 5.6.*

Console commands, all as in the original game by default. They are saved in `user.ltx` and work at once, without loading a save.

| Command | Range | Original | What it does |
|---|---|---|---|
| `g_holster_key` | 0/1 | 0 | the drop key (G) puts away the weapon, bolt, binoculars or artefact and the detector. Items are dropped in the inventory |
| `g_sprint_hold` | 0/1 | 0 | sprint while the sprint key is held. It comes back after aiming, a shot or a hit as long as the key is held |
| `g_take_all_reload` | 0/1 | 0 | the reload key (R) takes everything from a body or a box. The sprint key does it in the original and still works |
| `g_silent_draw` | 0 to 2 | 0 | the AI does not hear the player 1: draw a weapon, 2: draw it or put it away. The sound itself stays, the noise bar does not react |
| `ui_tip_delay` | 0 to 1 | 1 | part of the delay before the tips of items, sensors and buttons, 0: at once |
| `hud_hide_messages` | text | empty | names of messages that are not drawn, separated by commas, `none` for no names |
| `g_sprint_log` | 0/1 | 0 | a line in the log each time the sprint ends, with the reason |

`keypress_on_start 0` of the original OGSR starts the game after loading without a key press.

Names for `hud_hide_messages` are the elements of `configs\ui\ui_custom_msgs.xml`, for example `can_use_weapon_now`, `item_used`, `game_saved`, `autosave`, `gun_jammed`, `cant_walk`, `cant_walk_weight`, `main_task`, `secondary_task`. The message still exists for the scripts, it is only hidden.
