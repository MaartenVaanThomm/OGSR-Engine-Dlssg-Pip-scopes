# Grass plan

*Written by Claude Opus 5.6.*

`level.details` decides which plants grow in each slot of 2x2 m and how densely, but the height of a plant is one random range for the whole game. With a mod that puts the same kinds of grass everywhere, each slot looks like a lawn of the same average height. A plan changes the height and the amount by place without touching `level.details` and without the level editor.

| Command | Default | Effect |
|---|---|---|
| `r_grass_plan` | 1 | use `level.grass` of the level, if there is one. The grass is placed again right away |

Without the file nothing changes.

## File

`gamedata\levels\<level>\level.grass`, little endian:

| Type | Meaning |
|---|---|
| u32 | version, 1 |
| float x, z | world position of the corner of the first cell |
| float | size of a cell in metres |
| u32 x, z | number of cells |
| u8 x 2 for each cell, rows along x | height: 128 is the largest scale of the plant (0.9 of `m_fMaxScale`), amount: 255 keeps all plants of `level.details`, 0 none |

Between the centers of the cells the values are interpolated.

## Code

`CDetailManager::plan_load`, `plan_get` and `cache_Decompress`:

- The amount is the chance that a plant stays. It cannot add plants where `level.details` has none.
- Plants whose model is at least 0.5 m high at the largest scale (`CDetail::tall`) get the height of the plan with 15% of chance to both sides. To the sides they change half as much (`plan_width`), so low grass still covers the ground. Smaller plants keep their size.
- Plants that lie on the ground (`CDetail::flat`), like leaves, ignore the plan.
- `r__detail_scale` and `r__detail_density` work on top of it.
- A slot can end up without plants. It is marked as empty, its bounds would be invalid.
- `CDetailManager::transparency` ([AI_VISION.md](AI_VISION.md)) reads the same plan, so the AI sees over low grass and through bare places.

The plan is made outside of the engine. For Zaton it comes from the mask of the terrain (grass, earth, sand, cracked mud, asphalt), the water, the collision model (fences, walls, trunks) and the camps. Such a file derives from game data, so it does not belong into this repository.
