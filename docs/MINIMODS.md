# Small changes of the game

*Written by Claude Opus 5.6.*

Console commands, all as in the original game by default. They are saved in `user.ltx` and work at once, without loading a save.

| Command | Range | Original | What it does |
|---|---|---|---|
| `g_holster_key` | 0/1 | 0 | the drop key (G) puts away the weapon, bolt, binoculars or artefact and the detector. Items are dropped in the inventory |
| `g_sprint_hold` | 0/1 | 0 | sprint while the sprint key is held. It comes back after aiming, a shot or a hit as long as the key is held |
| `g_keep_speed` | 0 to 1 s | 0 | the actor keeps his speed when he lands after at most this time in the air |
| `g_take_all_reload` | 0/1 | 0 | the reload key (R) takes everything from a body or a box. The sprint key does it in the original and still works |
| `g_silent_draw` | 0 to 2 | 0 | the AI does not hear the player 1: draw a weapon, 2: draw it or put it away. The sound itself stays, the noise bar does not react |
| `ui_tip_delay` | 0 to 1 | 1 | part of the delay before the tips of items, sensors and buttons, 0: at once |
| `hud_hide_messages` | text | empty | names of messages that are not drawn, separated by commas, `none` for no names |
| `g_sprint_log` | 0/1 | 0 | a line in the log each time the sprint ends, with the reason, and after each landing, with the time in the air and the speed |

`keypress_on_start 0` of the original OGSR starts the game after loading without a key press. In the original it also skips the intro of a new game, because the engine starts the intro only after that key press. Here the intro plays either way (`CGamePersistent::game_loaded`).

Names for `hud_hide_messages` are the elements of `configs\ui\ui_custom_msgs.xml`, for example `can_use_weapon_now`, `item_used`, `game_saved`, `autosave`, `gun_jammed`, `cant_walk`, `cant_walk_weight`, `main_task`, `secondary_task`. The message still exists for the scripts, it is only hidden.

## Log only after a crash

The log of a run stays in memory (`xrCore/log.cpp`). `SaveLog` writes it to the usual file in `_appdata_\logs` when the game crashes: a failed assertion, a fatal error or an unhandled exception (`xrCore/xrDebugNew.cpp`). Lines after that, such as the stack trace, are appended at once. A normal exit leaves no file, and neither does a frozen game that is ended in the task manager. The console shows the log as before.

## Speed on uneven ground

The limit of the actor's speed is his acceleration divided by 10: 9.5 m/s in a sprint. When the ground falls away by more than 0.1 m on the last 0.5 m, the physics takes the control away (`b_lose_control` in `PHSimpleCharacter.cpp`) and `CActor::g_cl_CheckControls` leaves an acceleration of 1. The limit is then 0.1 m/s, and the first physics step on the ground cuts the speed to it. Getting back to 9.5 m/s takes about 0.4 s. The sprint itself goes on all the time, only the speed is lost.

A model of a run through the water of Zaton (1500 runs of 16 m) leaves the ground in 25 % of the runs in a sprint and in less than 1 % without it, 98 % of the time for less than 0.4 s. A jump takes about 0.6 s, so `g_keep_speed 0.4` does not change it.
