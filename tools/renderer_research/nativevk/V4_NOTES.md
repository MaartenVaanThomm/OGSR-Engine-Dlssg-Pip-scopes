# N7 V4 notes (submitFrame: wind, sun, local, R4 cull state)

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

## What differs from R4, and what comparisons need

- A local light whose volume holds no caster gets no light, as in R4: it needs `mapNormalCount` or `mapMatrixCount` above 0 (`r2_R_lights.cpp:49`) and is otherwise erased from the light task (`r2_R_lights.cpp:91-101`).
- R4 can draw grass into local shadow maps (`R2FLAG_LIGHT_DETAILS`, `r2_R_lights.cpp:64-71`). V4 does not. Compared runs need grass off (`-r4_no_grass`), and each run records `r2_light_details` and `r2_sun_details`.
- R4 samples shadow casters with `r__tf_aniso_smap` and `r__tf_mipbias_smap` (defaults 1 and 0, `xrRender_console.cpp:203-204`). The caster sampler has neither, so compared runs must use those values.
- A new-route frame without the Sun section has no direct sun (R4 with `bSUN` false). New-route captures from before `f55125613` had an unshadowed sun; do not compare their accum, colour or scene planes.
- R4 `pre_aa/scene_color` is `pow(x, 1/2.2)` with height fog applied after encoding. The `submitFrame` route applies the same fog (`PSResolve` with `heightFog` 1); the M1 route keeps its linear fog, so its fogged pixels do not match R4.
- `result.section` is a section index from `vk_frame::validate` but a section bit from the module's "not drawn" rejection.
- All caster and cookie images are re-uploaded when a frame's image set changes (no performance work yet).
- The `submitFrame` resolve also blends into the sky as R4 does: `combine_1.ps` returns `fog^3` of the distance fog and `combine.s` blends it with the sky and clouds in encoded values. The module copies the scene plane before the resolve and uses a Vulkan-only variant (`deferred_skyblend_PSResolve`, made by `compile_n7.py`); the shared shader text is unchanged. For the DX12 list: DX12 pin `d1c6ee9f0` has no such blend.
- Tree hemisphere: R4 clamps to 0.3..1 per vertex in `deffer_tree_bump.vs` and `deffer_tree_branch_bump-hq.vs`, not in the flat or `deffer_tree_s_` shaders. The `submitFrame` route uses Vulkan-only clamp variants of `VSTree` for tree wind 1 or 3 with a non-Flat gloss. With tree wind off the frame does not name the family and nothing is clamped. For the DX12 list: the shared `level_surface_shader.h` `VSTree` has no clamp.
- V3 known difference reopened (trunk visual 3302, about 6/255 less hemisphere light): 33 to 47% of its vertices have an unclamped hemisphere below 0.3 on its six instances, so the missing clamp is the likely cause. Not proven per pixel; check on the next capture that holds that trunk.

## Lit-colour limits

See [N7_V4_LIMITS.md](../../../docs/renderer/vulkan/N7_V4_LIMITS.md) and `tools/vulkan_research/v4_r4_limits.json`.

## ABI 14

- A main-view height-fog flag. ABI 13 has none, so the `submitFrame` route always applies height fog and the engine rejects a frame with `ssfx_height_fog` off (`height_fog_off`).
