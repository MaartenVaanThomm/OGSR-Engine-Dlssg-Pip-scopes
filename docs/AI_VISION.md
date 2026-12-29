# How enemies see

*Written by Claude Opus 5.6.*

Console commands, all off or as in the original game by default. They are saved in `user.ltx` and work at once, without loading a save.

| Command | Range | Original | What it does |
|---|---|---|---|
| `g_ai_vision` | 0/1 | | 0 turns off everything below, whatever the other values are. Default 1 |
| `g_ai_fog` | 0/1 | 0 | the fog on the screen limits the sight |
| `g_ai_fog_calm` | 0 to 0.95 | | contrast that a figure needs in the fog to be noticed by a calm enemy. Default 0.5 |
| `g_ai_fog_fight` | 0 to 0.95 | | the same in a fight. Default 0.35 |
| `g_ai_bush` | 0 to 1 | 0 | transparency of one layer of a bush or a crown of a tree, 0 is the value of the game (0.70). Reeds have 0.35 |
| `g_ai_body` | 0 to 1 | 0 | part of the body that has to show between plants, 0: one point is enough |
| `g_ai_grass` | 0 to 3 | 0 | grass hides what is below its tops, 1 is as dense as on the screen |
| `g_ai_fire_memory` | 0 to 30 s | 10 | how long stalkers with automatic weapons fire at the place where they lost their enemy |
| `g_ai_mutant_fog` | 0/1 | | `g_ai_fog` also for mutants. Default 1 |
| `g_ai_mutant_plants` | 0/1 | | `g_ai_bush`, `g_ai_body` and `g_ai_grass` also for mutants. Default 0 |
| `g_ai_vision_log` | 0/1 | 0 | a line in the log each time an enemy starts or stops seeing the player |

Stalkers see each other by the same rules. The plants do not hide mutants, stalkers see them as in the original. The actor's own sight and hearing are not touched.

What they do with it, what they hear and remember is in [AI_STEALTH.md](AI_STEALTH.md).

## Fog

The original uses `1 - fog^5` and the sight of a stalker ends at about 95 m, so a fog of 150 m slows the noticing down by 10 % at 95 m, where the player sees 26 % of the contrast. With `g_ai_fog` the sight ends where the fog on the screen leaves the given part of the contrast (`fog_visible_distance` in `visual_memory_manager.cpp`). The rest of the formula stays, it slows the noticing down towards the end of the sight. The mist of `near_fog` counts, with the constants of the shader pack that draws it. Weather in which this distance is beyond the sight changes nothing.

## Plants

A ray from the eye to a random point of the body is multiplied by the transparency of every collision triangle on its way (`gamemtl.xr`) and is blocked below 0.4 for stalkers, 0.25 for most mutants. The engine writes the materials with a transparency between 0 and 1 to the log when it starts. One layer of reeds (`bush_sux`) is enough to hide, a bush (`bush`) needs three.

The original keeps the first point that it finds, so one hole between the leaves is enough. `g_ai_body` tests that point and 8 random ones and remembers the share of the last traces with a weight of 0.6 per trace, 200 to 500 ms each. Points behind something solid do not count: a head above a wall is seen as in the original. The share also slows the noticing down.

Grass has no collision. `CDetailManager::transparency` walks up to 20 m from the body to the eye and adds the average grass of each 2 m slot (`level.details`), with the sizes and the density of the console variables that draw it. The outline of a plant is a cone fitted to 27 kinds of grass of a level.

`plants_hide(target)` leaves mutants out of all three settings. Most of them are no higher than the grass, so with the rules for people stalkers stood by while mutants chased the player. Share of places on Zaton where a stalker sees a mutant 25 m away with nothing solid between them, `g_ai_bush 0.35`, `g_ai_body 0.25`, `g_ai_grass 1`:

| Height | Original and now | With the rules for people |
|---|---|---|
| 0.35 m (tushkano) | 84 % | 13 % |
| 0.7 m (dog) | 82 % | 21 % |
| 1.0 m (flesh, boar, snork) | 80 % | 48 % |
| 1.8 m (bloodsucker) | 80 % | 72 % |
