# N7 V4 notes (submitFrame: wind, sun, local, R4 cull state)

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

## What differs from R4, and what comparisons need

- A local light whose volume holds no caster gets no light, as in R4: it needs `mapNormalCount` or `mapMatrixCount` above 0 (`r2_R_lights.cpp:49`) and is otherwise erased from the light task (`r2_R_lights.cpp:91-101`).
- R4 can draw grass into local shadow maps (`R2FLAG_LIGHT_DETAILS`, `r2_R_lights.cpp:64-71`). V4 does not. Compared runs need grass off (`-r4_no_grass`), and each run records `r2_light_details` and `r2_sun_details`.
- R4 samples shadow casters with `r__tf_aniso_smap` and `r__tf_mipbias_smap` (defaults 1 and 0, `xrRender_console.cpp:203-204`). The caster sampler has neither, so compared runs must use those values.
- A new-route frame without the Sun section has no direct sun (R4 with `bSUN` false). New-route captures from before `f55125613` had an unshadowed sun; do not compare their accum, colour or scene planes.
- R4 `pre_aa/scene_color` is `pow(x, 1/2.2)` with fog applied after encoding. `PSResolve` fogs in linear space with a linearised fog colour and near/far endpoints instead of R4's `fog_params`, so fogged pixels do not match.
- `result.section` is a section index from `vk_frame::validate` but a section bit from the module's "not drawn" rejection.
- All caster and cookie images are re-uploaded when a frame's image set changes (no performance work yet).

## Lit-colour limits: PROPOSED, not approved

No Vulkan frame has been scored. The numbers are judgment, not measurements; only the R4 repeat run may be looked at before approval, and nothing is loosened after a Vulkan frame is scored.

Compared: Vulkan `main.scene.raw` (linear), encoded as `pow(x, 1/2.2)`, against R4 `pre_aa/scene_color`, on the frames, matrices and inputs the G-buffer gate already requires.

| Item | Proposed |
|---|---|
| Bad pixel | any RGB channel differs by more than 8/255 (twice the albedo limit) |
| Max bad ratio | opaque lit 0.02, unlit 0.02, trees 0.05 |
| Bias | mean signed difference per class and channel within 2/255 (catches an error that stays under the pixel limit) |
| R4 repeat (still-a against still-b) | bad ratio at most 0.001, else the viewpoint is rejected |
| Planted run | one cascade's caster dropped (`vk-cutout` / `vk-offview`): bad ratio rises by at least 0.02 |
| Minimum class size | 20000 pixels |

Classes, exclusive, in order: sky (not gated), fogged (report only: R4 fog factor above 1/255), geometry missing on one side (counts as bad in its class), trees, unlit, opaque lit. Pixels covered by sections that are not drawn yet (wallmarks, grass, emissive, forward, blended) need an R4 mask or a viewpoint without them; without one they count as bad.
