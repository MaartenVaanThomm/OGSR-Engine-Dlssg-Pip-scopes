# N7 · Vulkan frame format, ABI 14: display section and corrections

**Author: Claude Opus 5.6 (Claude Code), Vulkan lead · 24 December 2026**

**Corrections (transparent state source, old-style lens flare, grass sun shadows, lamp flares, volumetrics, item UI, interactive preview, bloom z): Claude Sonnet 5.6 (Claude Code), on the lead's instruction · 25 December 2026**

**Sun disc, ABI 16: Claude Sonnet 5.6 (Claude Code), on the lead's ruling · 27 December 2026**

> **Status: final, 24 December 2026.** Checked against the accepted DX12 N8 M2 (`2f2ca804c`). `vk_frame.h` moves to ABI 14 in V5, on top of the build that V4 is approved on, not before.
>
> Changed since the draft: particle culling has three states instead of one bit, HUD particles get their own matrix (the draft named the wrong one), and the scene's encoding has a rule.

[Plan](N7_PLAN.md) · [Tracker](N7_BATCHES.md) · [ABI 13](N7_FRAME_FORMAT.md)

V5 has to match the picture ordinary R4 shows, so it needs what R4 does between the lit scene and the UI. ABI 14 adds one section for that and fixes the gaps found in ABI 13 during P1 and P2. All other ABI 13 rules stay.

**Sources.** R4 at `3ed48b0f6`: order in `r4_rendertarget_phase_combine.cpp:205-510`, shaders in `gamedata/shaders/r3`. Settings: the frozen vanilla `p.ltx` of the V3 install. DX12 at `2f2ca804c`: `level_exposure.h`, `level_post_bloom.h`, `level_post_shafts.h`, `level_post_pp.h`, `level_flare_bridge.h`, `level_live_bridge.h:3445-3551`. DX12 is a second reading of R4, not the reference.

## ABI 15: plain OGSR HUD weapons (V6)

**Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, approved by the lead · 26 December 2026**

No record changes size or layout. `vk_game::version` is 15 because one mode word is new.

| Item | Rule |
|---|---|
| Model mode 13, `HudFlat` | `deffer_base_hud_flat`, dry weather. Flat shading with gloss 0 and the first-person pairing. One stage (base). Equipment bindings only |
| Mode 2, `Aref`, in the equipment section | `deffer_base_hud_aref_flat`. Clip at `ps_r_alphatest_threshold`, the value R4 binds in `m_taa_jitter.w` with any AA setting |
| HUD material influences | 1 or 2 (rigid parts are stored as 1). 3 and 4 are refused |
| Emissive section influences | 0, 1 or 2; 3 and 4 are refused |
| Rain drops on the HUD | Not drawn. While `ssfx_hud_drops_1.y > 0` the collector reports `hud_rain_drops` (it outlasts the rain while the drops dry) |

The shared headers take these only through a `vkHud` argument, false by default.

## What R4 runs after the lit scene

| Step, in order | Vanilla settings | N7 |
|---|---|---|
| Wet-surface reflections (`r_sslr_enable`) | On, but only when `wetness_factor` is not 0. Uses the previous frame | **Refused by name** when wetness is not 0. N8, with the other temporal inputs |
| Forward, transparent, particles, distortion | On | ABI 13 sections, on the encoded scene |
| Luminance and exposure (`phase_bloom`, then `phase_luminance`) | On. The old bloom image is only the source of the luminance: the new bloom replaces it in the final combine | Drawn |
| Tone mapping (`combine_tonemap`) | On, with the ACES curve (`ssfx_use_aces`) | Drawn |
| Temporal anti-aliasing (`r_aa_mode`) | TAA in `p.ltx` | Off on both sides in every N7 comparison. N8 |
| Sun shafts, OGSE mode | On when shaft intensity times sun brightness is not 0 | Drawn |
| Blur chain | On. The new bloom reads its half-size output | Drawn, half-size level only |
| New bloom (`phase_ssfx_bloom`) | Always on (`ssfx_bloom` has no console command). Includes a second copy of the emissive draws | Drawn, without the mask branch |
| Depth of field | Off unless a script sets it | **Refused by name** when any parameter is not 0 |
| Lookup-table grading (`ssfx_lut`) | Off | **Refused by name** |
| Visor, gas mask, night vision, heat vision, `r2_rain_drops` | Off | **Refused by name** |
| Final combine: bloom, screen-space sun flare, lamp flares, exposure, saturation, gamma, colour grading | On | Drawn, except lamp flares: R4 draws none, the only enabling call is commented out (`HangingLamp.cpp:115`). The refusal `lamp_flares` stays as a guard |
| Motion blur (`r2_mblur_enable`), sky debanding, indirect light | Off | **Refused by name** |
| Terrain parallax (`r_terrain_parallax_enable`) | Off | **Refused by name** (`terrain_parallax`), interactive included; drawing it is N8 (Claude Sonnet 5.6) |
| Sun gradient sprite (`RenderFlares`) | On. The old-style flares stay off in the vanilla mode | Drawn |
| Old-style lens flare (`r_lens_flare_mode old_style_flare`) with `r_lens_flare` on | Off in the vanilla mode | **Refused by name** |
| Grass sun shadows (`r2_sun_details`, grass in the sun shadow maps up to cascade `ssfx_grass_shadows.x`) | Off in `v4.ltx`; R4 skips it during precache | **Refused by name** (the collector does not read it) |
| `phase_pp`: tint, grey, noise, double vision, brightness | Always runs. Neutral unless a script or an injury sets it | Drawn, without the colour map (`param_color_map_influence` above 0.001 is refused) |
| Volumetric sun shafts (`SS_VOLUMETRIC`: `volumetric`, `combined_ogse`) with shaft intensity above 0 | Off | **Refused by name** (`sunshafts_volumetric`) |
| Volumetric lights (`accum_volumetric`: a shadowed light marked volumetric, with `R2FLAG_VOLUMETRIC_LIGHTS`) | Depends on the level's lamps | **Refused by name** (`volumetric_lights`). The engine tests the light list, so a light that R4's occlusion query would have dropped is refused too |
| 3D item UI (`RenderActiveItemUIQuery`, main view) | Only with such an item active | **Refused by name** (`item_ui`) |
| Rain (`rain_density` above 0), thunderbolt, dynamic wet surfaces (`render_rain::init`'s test), fading portals, 3D PDA, HUD sorted geometry | Run-time | **Refused by name** (`rain`, `thunderbolt`, `wet_surfaces`, `faded_portals`, `pda_3d`, `hud_sorted`) |
| Scopes (3DSS lens and reticle) | Run-time | Not in N7. A replay logs `NOT DRAWN scope play=<n>` for each such frame and goes on |
| Ambient occlusion (`r2_ssao`), `ssfx_shadows_enable`, `ssfx_sss_enable`, fog volumes with `r3_volumetric_smoke` | Off; the level may have no fog volume | **Refused by name** (`ambient_occlusion`, `ssfx_shadows`, `ssfx_sss`, `volumetric_smoke`) |
| Anti-aliasing other than off (`r_aa_mode`) | TAA in `p.ltx`: comparisons must set it off | **Refused by name** (`anti_aliasing`) |
| UI | On | ABI 13 |

"Refused" means that the engine reports the setting by name and the frame is not submitted. A comparison must never pass because an effect was silently left out.

The interactive preview (`-n7_interactive`, never a source of reference frames) does not end on a condition of the game state: every run-time condition above, wetness, depth of field, the colour map, volumetric lights, the item UI, anti-aliasing and scopes. It logs `R5VK collect NOT DRAWN <name>` once per level, draws the frame without the effect, and logs `NOT DRAWN <name> frames=<n>` when the level is unloaded. User settings are refused there too.

## Scene encoding

R4 keeps the scene gamma-encoded from `combine_1` to the tone map, in `R16G16B16A16_SFLOAT` (`r4_rendertarget.cpp:253`). Forward draws, transparent models and particles blend on those values, and `tonemap()` (`common_functions.h:32`) decodes them itself. The module's scene is linear after sky and fog, so:

1. The module encodes the scene once, `pow(max(c, 0), 1/2.2)`, after sky and fog and before the first `Forward` or `Blended` draw.
2. Everything from there to the tone map reads and blends encoded values. There is no decode step. DX12 needs one, with a special case for untouched pixels, because its tone map takes linear input. Do not port that.
3. The encode runs on every frame with `display`, also when `Forward` and `Blended` are empty.
4. `main.scene.raw` stays the linear image from before the encode, so that the V3 and V4 comparisons keep their meaning. The encoded image before the tone map gets its own dump, `main.scene.encoded`, to compare with R4's `pre_tonemap/scene_color`.

## Display section

`Section::display = 1u << 9`; `Section::all` becomes `0x3ff`. `View` gets `const Display* display` as its last field. The section belongs to the main view.

```cpp
struct SunShafts                 // OGSE mode
{
    float intensity, length, radius; // intensity includes R4's factor 3.3
};
struct FlareQuad                 // sun gradient sprite
{
    float corners[4][4];         // world xyz, w = 1; a strip with UVs (0,0) (0,1) (1,0) (1,1)
    float color[4];
    uint32_t image, reserved;    // Frame::images
};
struct FinalPass                 // phase_pp
{
    uint32_t color, gray;        // vertex colours, alpha: noise and grey amount
    float brightness[3];
    float base0[4], base1[4], noise[4]; // u0 v0 u1 v1
    uint32_t noiseImage;         // Frame::images
};
struct Display
{
    const SunShafts* shafts;     // null: R4 draws none this frame
    const FlareQuad* flare;      // null: R4 draws none this frame
    const FlareQuad* sunDisc;    // ABI 16: the sun disc; null: R4 draws none this frame
    FinalPass final;
    float middleGray[4];         // phase_luminance: x, y, z and the adaptation factor of this frame
    float bloom[4];              // ssfx_bloom_1 after presets: threshold, exposure, unused (0), sky
    float blur[4];               // ssfx_bloom_2: radius, vibrance, lens, dirt
    float exposure, gamma, saturation, flareBlend; // flareBlend 0: no screen-space sun flare
    float grading[3];            // pp_img_cg
    float sunDirection[3];       // world space, the way the light travels
    float sunColor[3];           // L_sun_color
    uint32_t reserved;           // 0. The shafts' far plane is the constant 180 in R4's shader
    uint32_t blueNoise;          // Frame::images
    uint32_t flags;              // bit 0: USE_ACES. Bit 1: the final combine adds the bloom and flares
};
```

Sizes: `SunShafts` 12, `FlareQuad` 88, `FinalPass` 72, `Display` 216 (ABI 16, with the sun disc). Matrices, eye position and time come from the deferred packet of the same view.

### Sun disc (ABI 16)

`sunDisc` is R4's source quad: `dxEnvironmentRender::RenderSky` calls `eff_LensFlare->Render(cmd_list, TRUE, FALSE, FALSE)`, and `effects_sun` draws it with `srcalpha`/`one` on colour and alpha. ABI 15 belongs to the V6 HUD change, which takes 17 when both are merged.

- Gates, exactly R4's: `bRender`, `m_Current`, `flSource`, a texture. Neither `fBlend` nor the gradient value matters.
- Size `m_Source.fRadius * far_plane * 0.75`. Colour is white with `ignore_color`, else `LightColor`; only alpha is multiplied by `m_StateBlend`; then R4's 8-bit rounding (`level_flare.h`).
- The module draws it into the weather pass's scratch image after the sky and before the clouds, in R4's encoded space, before the 2.2 power, with the level sampler (anisotropy and mip bias). It is not part of the display chain.
- **Known deviation:** R4's shader clips against the previous frame's position buffer (HUD pixels under 1.7 m). The native pass does not clip. Only sky pixels that the weapon covered one frame earlier can differ.

### Exposure history

The scale lives in the module: two 1x1 `R32_SFLOAT` images that swap after every main view, as `rt_LUM_pool`. It is the only state the section keeps between frames.

- `bloom_luminance_3` blends the previous scale towards the new one by `middleGray[3]`. The engine computes that factor as R4 does, from the frame time (`r4_rendertarget_phase_luminance.cpp:161`).
- Both images start with R4's clear value (`0x7f7f7f7f`, `r4_rendertarget.cpp:428`). DX12 jumps to the target on the first frame instead. The module follows R4.
- **Keep this R4 quirk:** `bloom_build` reads `$user$tonemap` before this frame writes it. That image was swapped, so it holds the scale of two frames ago, not of the last one. `combine_tonemap` reads it after the write and gets this frame's scale.
- The old bloom threshold (`r2_ls_bloom_threshold`) isn't an input: it only reaches the alpha of the old bloom image, which the luminance passes don't read.
- `r2_tonemap` off isn't a special case: the engine then sends 1, 0, 1 with the factor.
- The images swap when the frame's commands reach the queue, as in R4, even if the present is then dropped (`present_out_of_date`). A frame that is skipped or rejected before that changes neither image. The engine's factor has moved on by then, so a comparison run must have no such frames.
- Captured frames also write the scale, so that a difference in exposure is told apart from a difference in light.

### Rules

1. The engine takes every value at the point where R4 reads it, once per view. `phase_pp` draws random numbers for its noise offset, so the engine computes the UVs and the module never does.
2. The emissive draws feed the bloom's own target, cleared to black, with the scene depth. They are the `Emissive` section's draws. `display` without `emissive` is allowed and means an empty emissive target.
3. Targets have R4's formats. Several passes store 8-bit values between steps, so a wider format is a visible difference, not an improvement. The worker lists each target's format with its R4 line.
4. The lens dirt is multiplied by `mask_control.x`, which is 0 while the masks are off, and those are refused. So the dirt image is not an input, but the `blend_soft` with 0 stays, because it is not an exact copy. Its graded black is a constant that the module computes from `exposure`, `saturation` and `grading`.
5. Bit 1 of `flags` is R4's test `m_hud_params.x < 1 || fakescope.y <= 0` in `combine_2_naa.ps`. `flareBlend` is 0 unless `r_lens_flare` is on in the shader mode, which is R4's `m_actor_position.w`.
6. `FlareQuad::color` holds R4's 8-bit vertex colour, not the value before rounding. The sprite is drawn over the final combine's image, before `phase_pp`, so it is missing from the `post_combine2` dump and first shows in `post_pp`.
7. R4 adds `r__tf_mipbias` to every sampler, so the noise images get it too.
8. The shafts have no dust: `ssss_ogse_final.ps` multiplies it by `jitter_hq`, and the engine never creates that texture, so R4 reads 0.
9. The final target is the swapchain image, and the UI is drawn over it.

### Validation

- All floats are finite. `exposure`, `gamma` and `saturation` are 0.5 to 1.5 and `grading` is 0 to 1, as their console ranges (`xrRender_console.cpp:1160`, `:1186-1188`).
- `bloom` and `blur` stay in their console ranges (`:1175-1176`). With presets, `bloom` comes from the weather and only has to be finite and not negative.
- `middleGray[0]` and `middleGray[2]` are above 0, `middleGray[1]` and `middleGray[3]` are not negative (R4 doesn't clamp the factor). `flags` has no other bits.
- `sunDirection` has length 1 within 1e-3.
- Every image index exists.
- `shafts->intensity` is above 0.
- Tokens: `display_bloom_range`, `display_image_index`, `display_sun_direction` and so on, in the ABI 13 form.

## Corrections to ABI 13

| Record | Change | Why |
|---|---|---|
| `Wallmarks` | `LevelDraw::mode` gets values: 1 alpha, 2 multiply (destination colour, source colour), 3 opaque with depth write. No size change | `effects_wallmarkblend`, `mult` and `set` differ only there |
| `ParticleDraw` | `reserved` becomes `state`. Bits 0 and 1 cull: 1 none, 2 back faces (`CULL_CCW`), 3 front faces (`CULL_CW`). Bit 2: clamped sprite. Bit 3: HUD projection | R4 picks one of three cull states per effect (`ParticleEffect.cpp:563`). The front face is clockwise on screen |
| `Blended` | Adds `const float* hudViewProjection` as its last field: 16 floats, `Device.mFullTransform_hud2`. Null exactly when no particle has the HUD bit. The size grows by 8 | HUD particles are in world space, and `mFullTransform_hud2` contains the camera position (`device.cpp:241-244`). `FlatScene::handsProjection` is `mFullTransform_hud`, which doesn't, so it must not be used here. These draws use the viewport depth range 0 to 0.02, as the hands |
| `TransparentDraw` | `reserved` becomes `state`: bits 0 to 7 blend (1 alpha, 2 additive one/one, 3 source-alpha additive), bit 8 depth write. The value is read from the pass (source, destination, operation, depth write), never from the family or the shader pair. Any other combination is refused by name | `forward_collimator.s` blends srcalpha/invsrcalpha (1); `models_collimator.s` and `models_collimsight.s` blend srcalpha/one (3, not 2) |
| `SunShadows` | `reserved` becomes `twoSided` | `r_smap_2side`, on by default |
| `LocalShadows` | Adds `twoSided` and `reserved`, size 32 | `r_smap_lights_2side`, off by default |
| Validator | `blended` requires `forward` | Both use the scene copy that forward creates |
| Exposure history | Survives a new `sceneGeneration`; reset only on resize or when the device or module is recreated | ABI 13 discards it. R4 keeps its scale images across level load (`r4_loader.cpp:681`, `:977`). Unchecked: whether loading a game resets R4's device |
| Main view | A height-fog flag | Until then the submit route always applies height fog and the engine refuses frames with `ssfx_height_fog` off |
| `Result::section` | Always the section index, also in the "needs" checks | The module returns a section bit in one path |

Unknown bits and modes are rejected. Values start at 1, so a forgotten field fails.

## Runtime wallmarks, tracers, HUD emissive

| Record | Change |
|---|---|
| `WallmarkBatch` (new, 32 bytes) | `vertices` (24 bytes each: position, colour, UV), `vertexCount`, `image`, `mode` (2 multiply, 4 blood), `cull` (1 none, 2 back faces), `blood[2]` (`ssfx_blood_decals` x and y, 0 unless mode 4) |
| `Wallmarks` | Adds `runtime`, `runtimeCount`, `runtimeReserved`, size 120. The section exists when either list has entries. Runtime batches draw before the level draws |
| `TracerBatch` (new, 16 bytes) | `vertices`, `vertexCount`, `image` |
| `Display` | Adds `tracers` (null: none), size 208 |
| `Emissive` | Adds `hudCount`, `reserved`, size 24. The last `hudCount` draws are HUD draws in R4's order; their `wvp` is `world` times `FlatScene::handsProjection` |

**Cigarette tip** (`l_special` of `models_light_red.s` and `models_light_low.s`): two new `EmissiveDraw::mode` values, on rigid and one-bone meshes (`shadow_direct_model_0` and `_1`). No size change.

| Mode | Pixel shader | Colour |
|---|---|---|
| 3 | `models_light_red` | (2, 0, 0) |
| 4 | `models_light_low` | (2, 2, 2) |

Depth test on, depth write off, fog off, no blend, RGB write only, no texture. `Emissive::affects` does not apply to them. `EmissiveDraw::image` is "none" (the validator refuses an image, `emissive_flat_image`); modes 1 and 2 still need exactly one. The other `l_special` shaders (`models_selflight_det_3[_aref]`, `models_lfo_black*_lens_weapons`) are not added.

All vertex lists are triangle lists in world space, at most 16,384 triangles.

**Runtime wallmarks** are what `CWallmarksEngine::Render()` draws: one batch per R4 flush, in slot order, static marks then skeleton marks within a slot. They use R4's shifted matrix, which is `Wallmarks::viewProjection`. The vertex colour is grey 128; the mark's age is in alpha. The collector ages, expires and clears the marks once per main view. An unknown shader is refused (`wallmark_runtime_shader`).

| Mode | Shaders | Blend | Colour write | Depth |
|---|---|---|---|---|
| 2 | `effects_wallmark` / `stub_default_ma`, sampler `smp_rtlinear` | destination colour, source colour | RGB | test less-equal, no write |
| 4 | `effects_wallmark_blood` (both), sampler `smp_base` | source alpha, inverse source alpha (alpha too) | RGBA | test less-equal, no write |

Both pixel shaders read the vertex colour swizzled `bgra`. Mode 2 is `stub_default_ma.ps`: `a *= 1 - colour.a`, `rgb = lerp(colour.rgb, rgb, a)`, clip at `a <= 1e-7`. Mode 4 is `effects_wallmark_blood.ps`, which also reads `blood`.

**Bullet tracers** are the CPU half of `CBulletManager::Render()`. R4 draws them in `CLevel::OnRender`: after `phase_pp`, before the UI, with the unshifted view and projection, no depth buffer, cull none, blend one/one. `effects_bullet_tracer.ps` tests depth itself: `clip(gbufferDepth - viewZ - 0.1)`, with a depth below 0.01 read as 100000; colour is `texture * vertexColour.bgra` (`smp_base`). Another tracer shader is refused (`display_tracer_shader`).

## Tests before the ABI is accepted

1. Everything ABI 13 tests, with the new section active, inactive and wrong in one field at a time.
2. An offscreen pass per step (exposure over several frames, tone mapping, shafts, blur and bloom, final combine, flare sprite, `phase_pp`) with a CPU expectation and planted faults. Each has a tolerance committed before its first scored run. Planted faults include steps in the wrong order, `bloom_build` with last frame's scale, a wider target format, and bloom without the emissive copy.
3. In the game, R4's own dumps are the reference: `pre_aa/scene_color`, `post_combine2/display_color` and `post_pp/base_color`. Compare each stage, so that an error is found at its own step.
4. Offscreen cases for the encoding and the particle states. Planted faults: blending on linear values, encoding twice, swapped cull directions, and `mFullTransform_hud` in place of `mFullTransform_hud2` with a camera away from the origin.
5. An R4 repeat run first. Noise offset and sun blending depend on time, so the repeat run shows whether the reference clock covers them.

## Checks, answered

Details for 1 to 5: `N7_DISPLAY_CHECKS.md` (branch `vulkan-n7-display-checks`, `f0b1f5273`).

| # | Question | Answer |
|---|---|---|
| 1 | Lamp flares | R4 draws none: the only call that enables a flare is commented out (`HangingLamp.cpp:115`). The refusal stays as a guard |
| 2 | Wetness | 0 at the captured frames. Refused by name elsewhere |
| 3 | Depth of field | 0 at the captured frames. Refused by name elsewhere |
| 4 | States on the routes | Particle blends and the clamp bit occur. Additive transparent models, multiply and opaque wallmarks, culled particles and HUD particles don't, so offscreen cases must cover each of them |
| 5 | Exposure settling | From code: 8 % error after 250 scene frames, 0.1 % after 690. **Comparison captures come from play 800 or later** |
| 6 | DX12's changes in M2 | Below |

What M2 changed in DX12's inputs, `d1c6ee9f0` to `2f2ca804c`:

| Change | Effect here |
|---|---|
| Shafts are added to the tone-mapped image, and bloom is built after them | None: the step table already has R4's order |
| Particles blend on encoded values | "Scene encoding" above |
| Particle culling and HUD mode | The two corrected rows above |
| `jitter_hq` counts as absent when it isn't registered | None: rule 8 |
| Frames before the route starts also get sun, emissive draws and particles | No format change. The exposure history then sees the same scene as R4. Comes with the M2 import |
| Pre-transformed pass on world geometry is skipped: R4 can't create its input layout and draws nothing | No format change. Comes with the M2 import |
| Local volumes: 80 instead of 64 | A limit in the validator and `local_lights`, not a layout change |
| Scope housing, lens edge, reticle lighting | None: scopes are outside N7 |
