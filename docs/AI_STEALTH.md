# What enemies know about the player

*Written by Claude Opus 5.6.*

In the original game an enemy often knows where the player is without seeing or hearing him: the position of an enemy in the memory is the real one, a hit tells the exact place of the shooter forever, one stalker who sees the player tells the whole squad, a mutant runs to the player through half of the map. Other things do not work at all: nobody hears the steps of the player, after a fight nobody hears his shots, the memory in a save is loaded with the wrong age.

Console commands, all off or as in the original game by default. They are saved in `user.ltx` and work at once. `g_ai_stealth 0` turns off all of them, whatever the other values are. How the enemies see is in [AI_VISION.md](AI_VISION.md).

| Command | Range | Default | What it does |
|---|---|---|---|
| `g_ai_stealth` | 0/1 | 1 | the main switch |
| `g_ai_save_fix` | 0/1 | 0 | the memory of the enemies is the same after loading a save |
| `g_ai_danger_fix` | 0/1 | 0 | enemies are no longer deaf to the player after a fight, a shot matters more than a step, impacts of bullets are heard at the impact |
| `g_ai_memory_fix` | 0/1 | 0 | combat, cover fire, smart covers and grenades use the remembered position instead of the real one |
| `g_ai_hit_memory` | 0/1 | 0 | a hit tells where the shot came from, not where the shooter goes later |
| `g_ai_hit_error` | 0 to 50 m | 15 | error of that place when the weapon was silenced |
| `g_ai_share` | 0 to 300 m | 0 | members of a squad further than this from the one who sees the player know only the last report. 0: they always know the live position |
| `g_ai_search_time` | 0 to 1800 s | 0 | how long stalkers search before they forget the player. 0: as in the original |
| `g_ai_alarm_time` | 0 to 1800 s | 0 | how long they stay alarmed by a danger. 0: as in the original |
| `g_ai_close` | 0 to 10 m | 0 | the player this close and in the field of view is noticed after `g_ai_close_time` |
| `g_ai_close_time` | 0.05 to 10 s | 0.5 | that time in the light |
| `g_ai_close_dark` | 0.05 to 20 s | 2 | that time in the dark |
| `g_ai_notice_fade` | 0 to 60 s | 0 | the notice bar falls to zero in this time instead of at once |
| `g_ai_light` | 0/1 | 0 | the torch, lamps and fires light the player up |
| `g_ai_mutant_lost` | 0/1 | 0 | a mutant that lost sight runs to the last seen place |
| `g_ai_mutant_dogs` | 0 to 20 s | 5 | how long dogs still follow the player after losing sight |
| `g_ai_mutant_feel` | 0/1 | 0 | mutants feel the player from 3 m, but not through walls |
| `g_ai_mutant_shot` | 0/1 | 0 | a calm mutant goes to the place of a shot nearby |
| `g_ai_hear` | 0/1 | 0 | own hearing distances of the shots and steps of the player, see below |
| `g_ai_hear_mutants` | 0/1 | 0 | stalkers hear mutants that they do not see and aim at the sound, see below |
| `g_ai_rain`, `g_ai_storm` | 0 to 1 | 0 | part of the hearing distance taken away by rain and by thunderstorms, for the player and for mutants |
| `g_ai_rain_shots` | 0 to 1 | 1 | how much of that applies to shots |
| `g_ai_walls` | 0/1 | 0 | walls muffle the player in Lab X8 and in the Jupiter underground |
| `g_ai_bodies` | 0/1 | 0 | no cry after a deadly shot in the head. With the scripts: bodies are found and raise an alarm |
| `g_ai_drag` | 0/1 | 0 | Shift + use drags a dead human, use again lets him go |
| `g_ai_witness` | 0/1 | 0 | neutrals turn against the player only when someone saw the attack or the victim survived it for 10 s |
| `g_ai_hunt` | 0/1 | 0 | for the scripts: squads that hunt the player go to where he was when they chose him |
| `g_ai_quests` | 0/1 | 0 | for the scripts: scenes that start an alarm by distance wait until the player is seen or heard |

## Hearing

With `g_ai_hear 1` the distance of a shot depends on the class of the weapon (`ef_weapon_type`), not on the sound file, and the one of a step on how the player moves.

| Command | Default | | Command | Default |
|---|---|---|---|---|
| `g_ai_hear_rifle` | 65 m | | `g_ai_hear_silenced` | 10 m |
| `g_ai_hear_sniper` | 100 m | | `g_ai_hear_special` (silencer built in: VSS, AS Val) | 5 m |
| `g_ai_hear_mg` | 80 m | | `g_ai_hear_run` | 14 m |
| `g_ai_hear_pistol` | 50 m | | `g_ai_hear_walk` | 3 m |
| `g_ai_hear_shotgun` | 50 m | | `g_ai_hear_crouch` | 2 m |
| | | | `g_ai_hear_low` (low crouch) | 0 m |

Whoever is within the first third of the distance of a shot knows its place to about 3 m. The others know only the direction and go up to 25 m that way. Launchers keep the distance of their sound file.

`ai_player_sound` in `ai_stealth.cpp` changes the distance, `IGame_Level::SoundEvent_Register` calls it. The volume of the HUD sounds does not count then: in the original the factor of the first-person steps makes a run audible from 2 m and a walk from nowhere. Rain counts from `rain_density` 0.1 up, a storm is a weather with `bolt_period` above 0.

### Mutants

Plants hide mutants from stalkers like people ([AI_VISION.md](AI_VISION.md)), and in the original a calm stalker never reacts to a sound of a mutant: `xr_danger.script` drops it at any distance. With `g_ai_hear_mutants 1` a mutant tells the stalkers around twice a second where it is:

| Command | Default | When |
|---|---|---|
| `g_ai_hear_mutant_voice` | 30 m | it attacks or hunts and its voice is playing |
| `g_ai_hear_mutant_run` | 20 m | it moves faster than 3.5 m/s |
| `g_ai_hear_mutant_walk` | 6 m | it moves slower |

A standing, eating or sleeping mutant is not heard, poltergeists neither. Rain, storms and `g_ai_walls` count as for the steps of the player. The sound files do not decide: many of them have no type, which makes them inaudible for the AI, others have a distance of 2 or 300 m, and steps are played only within 20 m of the camera.

`CBaseMonster::make_noise` puts the mutant into the sound memory of the stalkers (`CSoundMemoryManager::hear_mutant`). It becomes a danger of the type `eDangerTypeEnemySound`, on which a stalker stands and aims at the sound instead of running for cover and going to search. He shoots when he sees the mutant. In a fight a heard mutant is one more enemy, that is the original code. Calm stalkers need the changed `xr_danger.script`.

### Walls

Without `level.som` the player is heard through all walls. `g_ai_walls` counts them with a ray where the weather is an `indoor` one (Lab X8 and the Jupiter underground), each leaves 0.3 of the distance: 65 m, 20 m, 6 m. It has to be the distance and not the power of the sound, because `CBaseMonster::feel_sound_new` takes every shot in range as one of power 1 and the threshold of the stalkers is so low that one wall would take 3 m of 65. On the big maps the ray would count hills and trees.

Pairs of places from `level.ai` with the listener in range, in the collision geometry of X8: a clear line in 6 % of them for a rifle and in 26 % for a run. All mutants in range heard the shot without this, 15 % of the pairs do with it.

## Memory

- `m_level_time` and `m_last_level_time` in a save are ages. The original adds them to the current time on loading, so an old memory comes back as the freshest one, enabled and shared with the whole squad. `load_times` subtracts them and keeps the masks. The format of the saves did not change: the highest bit of the last time marks a forgotten memory, so saves work both ways.
- `CDangerManager::add` puts whoever made a danger during a fight on a list that is never cleared and is written to the saves. This is why nobody reacts to the player's shots later. With `g_ai_danger_fix` only the dead stay there, the player is also removed from it on loading.
- `CMemoryManager::enemy_position` is the place to ask for the position of the enemy. It returns the real one only for whoever sees the player or stands within `g_ai_share` of a member of the squad who does.
- `make_object_visible_somewhen(enemy, source)` passes what the teller knows. Calls from the scripts, without a source, keep the real position.

## Scripts

`g_ai_bodies` (finding bodies), `g_ai_hear_mutants` for calm stalkers, `g_ai_hunt`, `g_ai_quests`, the walk to a heard step and the alarm of a base need changed game scripts. They are made from the scripts of the game, so they are not in this repository. Without them the engine part still works.
