# N7 · Lighting and effects

**GPT-6.3 Astra (Codex) · 14 December 2026**

[Plan](../../DX12_NATIVE_PLAN.md#n7) · [Tracker](../../DX12_NATIVE_PROGRESS.md#n7--lighting-and-effects) · [N6 rollback](N6_GAMEPLAY.md#independent-review) · [Pinned R4 route](N0_CORDON.md#repeatability-at-b8377d682)

## Full R4 before lighting changes

The [control results](../evidence/2026-12-14-n7-r4-control.json) cover the default D3D11 renderer on the same disposable install. Keep the N0 image, sorted-item and dynamic transform limits frozen. No native lighting milestone has passed.

Run the [N0 procedure](N0_CORDON.md#repeatability-at-b8377d682) at draw offset 200 with separate empty destinations. Capture main at plays 80, 250, 251, 800 and 1775, plus PiP at 250 and 251. Both views use 2560×1440. Verify the executable, profile, prefetch, save and route hashes, 1,911 replay frames, 2,269 main TAA passes, all 78 attachment lengths and hashes, and the two expected unbound PiP velocity records. Compare original order and per-object transforms separately from the issue and snapshot summaries. Check the five sampled frames with the full image gate. Preserve every failed comparison.

| Pair | Ordered dynamic check | Image gate | Byte-identical targets |
| --- | --- | --- | --- |
| N6 release `442e43264` twice, n7ra and n7rb | Pass | Pass | 54/78 |
| Original N0 `b8377d682` twice, n7rc and ca | Pass | Pass | 54/78 |
| Fresh N6 and fresh N0, n7ra and n7rc | Fail | Pass | 43/78 |
| Archived N0 BS and fresh N0, n7rc or ca | Fail | Fail | 6/78 |
| Archived N0 BS and fresh N6, n7ra | Fail | Fail | 6/78 |

Between fresh N6 and fresh N0, 13 of 37 PiP and 55 of 132 main dynamic rows differed at the same ordinal at play 250. For example, owner 8443 issued parts 2 and 1 at PiP ordinals 6 and 8 in BS and n7rc. The same parts appeared in reverse order in n7ra. The original issue and snapshot summaries matched across all six pairs. They cannot establish this order.

BS compared with either fresh launch of the original executable retained the draw order. One attachment on owner 8443 moved 1.445 mm and changed its basis by up to 0.0021104 in the two opaque views and all six cascade lists. That owner requires bit-exact transforms. Both comparisons failed 66 image metrics across 26 targets, split into 8 metrics at 250, 14 at 251 and 44 at 800. The second launch used the original argument spacing and a two-character capture suffix. The route and all pass and batch checks still agreed. The measurements do not identify the cause of the image differences. Treat historical parity as open. Keep comparisons within a repeatable build and profile distinct from cross-revision claims.

## Colour and pass boundaries

The live R4 position attachment uses RGBA16F. Its first two channels store an octahedral view normal, the third stores view-space depth, and the fourth encodes hemisphere and material bits. The colour attachment holds encoded albedo and gloss in RGBA8. Decode colour only where the lighting model expects it. Do not apply a transfer function to material bits, gloss, depth or coverage. The legacy combine shader converts its lighting result to an encoded colour before fog. Its FP16 storage alone cannot establish linear light.

For native lighting, keep scene-linear Rec.709/D65 values through lighting, transparency and bloom input. Reserve SDR display mapping for a separate boundary before the N6 overlay. The [lighting review](../../DX12_NATIVE_PLAN.md#n7-lighting) requires a measured highlight above one and a rejected clamp. A matching SDR output alone cannot pass that check.

## Full R4 lighting measurements

The [probe results](../evidence/2026-12-14-n7-r4-lighting.json) come from four private Release x64 captures of the same route. Muse Spark 1.3 added the measurement points in private copies of `r4_R_render.cpp` and `r4_rendertarget_phase_combine.cpp`. GPT-6.3 Astra (Codex) ran and compared the captures. The [G-buffer decoder](../../../tools/renderer_research/level_lighting/README.md) by Qwen 3.8 Flash passed 40 synthetic tests and checked 21 real planes from pc. It verifies hashes, decodes the half-float data and checks the packed fields at foreground pixels. All seven views passed.

To reproduce the measurements, select the same five plays as above. Read the sky target after the sky draw, then the accumulator after the sun, before local lights and at combine entry. Count the sorted entries just before `render_lights` consumes the package. Discard the original pa pre-local measurement taken after consumption. The pb revision moved the measurement. The final pc and pd revision also recorded the render-side environment bindings. Compare the sky target after clouds, after the first combine, after the forward pass and at the legacy bloom input. Main also records the two inputs to SSFX bloom. PiP returns earlier.

| Play and view | Point | Spot | Shadowed entries | Pixels changed by local lighting | Resolved RGB above 1 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 80 main | 10 | 0 | 60 | 3,653 | 23,768 |
| 250 PiP | 3 | 0 | 14 | 1,791 | 0 |
| 250 main | 10 | 0 | 60 | 3,319 | 22,906 |
| 251 PiP | 3 | 0 | 14 | 1,789 | 0 |
| 251 main | 10 | 0 | 60 | 3,288 | 22,735 |
| 800 main | 11 | 0 | 60 | 2,719 | 52,473 |
| 1775 main | 0 | 0 | 0 | 0 | 0 |

Counts include shadow faces. They cannot establish how many distinct sources survived occlusion. The pixel columns count pixels with any channel changed or above one. The sun was active throughout. The environment blend weight advanced from 0.008801 to 0.040190. Rain and wetness stayed zero, leaving wet weather untested.

All 142 planes per launch passed length and hash checks. For the standard comparison, remove only the 64 extra records and restore the original sequence numbers and filenames. Preserve the remaining bytes, order, metadata and two unbound velocity records. The final repeats passed the 78-target gate. Both matched the uninstrumented n7ra issue, snapshot, pass, batch and dynamic checks. Both failed six frozen image metrics against n7ra at play 251 main across G-buffer velocity, pre-AA velocity, AA output and TAA history output. Keep that temporal difference open.

Of the extra 64 planes, 60 matched byte for byte between pc and pd. At play 80 main the same six pixels differed in position, colour, depth, resolve, forward and legacy bloom input. The maximum absolute RGB difference in the last three was 0.0260467529296875. The half-resolution SSFX bloom input differed by one code value at three pixels. The sorted counts and all logged combine parameters agreed. The six-pixel difference was already present in the G-buffer.

The accumulator and first scene target are RGBA16F. At resolve, every pixel above one lay outside the foreground marked by the low stencil bit. This set stayed unchanged through forward rendering and, for main, at the legacy bloom input. SSFX bloom reads an RGBA8 half-resolution blur and a separate RGBA8 full-resolution emissive target. The two bloom inputs must be checked separately. These observations cannot prove native linear highlight preservation.

## Portable lighting inputs with the switch off

Release x64 `f41a95ba3` adds a default-inactive [lighting packet](../../../ogsr_engine/Include/level_lighting.h) to the live view. This build has no lighting producer or native lighting draws. The [rollback comparisons](../evidence/2026-12-14-n7-unarmed.json) use the original N0 image gate on full R4 and the [N6 hands route](../../../tools/renderer_research/level_action/cordon-hands.imr) with flat UI off on the reduced paths.

- Full R4 passed against N6. Of 78 attachments, 56 matched byte for byte, including all 26 G-buffer planes.
- The N6 executable repeat and the second new native run each reproduced the N6 route, observed streams and all 142 sampled files. The fresh R4 opaque control matched all 142 files. Its tree and view digests differed from its N6 recording at loading frame 88, before playback.
- The first new native run failed against that opaque control. Rigid and skin digests differed at plays 691–1372 inclusive. At the five affected samples only owner 7567 changed, with a different orientation on rigid child 18 and three skinned draws. IDs matched everywhere. At plays 710 and 712 the colour image changed at two pixels each and depth at four and three pixels respectively. All changed pixels carried ID `0xc0000041`. The route, texture and interaction checks passed on both runs. The repeat passed the hands comparison. The first failure remains unexplained.

The full R4 PiP view and the reduced PiP control have different coverage. At plays 250 and 251, the full 2560 × 1440 surface had 508,254 foreground stencil pixels, exactly the rectangle [896, 1658) × [388, 1055). The N6 native hands run covered that whole rectangle and more than 3.39 million pixels in total per PiP. Use the actual per-view [scissor](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp) for the full comparison. Derive it from the view each time.

The portable suite at `9e52d84fc` passed 476 C++ tests including 33 [lighting cases](../../../tests/test_level_lighting.cpp). The 13 offline suites at `6dd7fb84c` passed 807 tests including 40 [G-buffer checks](../../../tools/renderer_research/level_lighting/README.md) and 59 [paired input checks](../../../tools/renderer_research/level_lighting/INPUTS.md). These test counts do not measure rendered lighting.

## Candidate lights and shaded volume submissions

The two [full R4 input captures](../evidence/2026-12-14-n7-light-inputs.json) used a private Muse Spark 1.3 probe on `f41a95ba3`. It recorded the sorted package before [light processing](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp) and tapped the shaded [point](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_accum_point.cpp) and [spot](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_accum_spot.cpp) calls after each volume draw. Mask and volumetric draws are excluded. Both runs emitted the same 561 records after removing log decoration. The original image gate passed for the uninstrumented build against the first capture and for the two captures against each other. Each comparison had 61 of 78 planes byte-identical.

| Across seven views | Candidates | Shaded volume calls |
| --- | ---: | ---: |
| Shadowed point faces | 240 | 90 |
| Spots | 28 | 4 |
| Unshadowed points | 47 | 47 |

Each submission matched a unique candidate in its own view by source position, direction, range, type, shadow and HUD flags. Both PiP views submitted all 17 candidates. Each corresponding main view submitted 28 of 70. Keep the candidate inventory separate from actual issue order and from measured pixel contributions. A shadowed point can supply several face records.

The CPU reconstruction matched all 141 view-space positions exactly. Using float32 arithmetic on the logged source values differed from the issue-site probe by one float step on two RGB channels in each of three calls, and on the attenuation coefficient in 14 calls. These differences remain recorded. Neither the repeat check nor the native packet comparison gains a tolerance from them. The sky used two 1024-square textures and two 32-square environment textures. Both cloud slots referenced the same 1024-square image. The route had no rain.

## D3D12 lighting attachment checks

A standalone hardware probe exercised [LightTargets](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_light_targets.h) at `c2ccd45be`. The first probe failed during creation of an invalid denied R32_UINT texture. The corrected probe supplied a legal D32_FLOAT depth texture with shader access denied. It also has the wrong format for the ID input, so this test cannot isolate the denial bit.

The probe uploaded known RGBA8 and RGBA16F patterns, including 2.5 and 4.0, and retired each submission before reading it. Three slot indices and two view sizes ran sequentially, with resize, same-size ID replacement, failed setup, sampled and unsampled reuse, moves and reset. All 192 plane checks across 36 captures passed, including repeated reads after moves. The D3D12 debug layer reported zero warnings or errors. This verifies storage and readback. The HDR review still requires a real scene highlight through lighting, transparency, bloom input and display mapping.

## Material bindings on the full R4 route

The [material inventory](../evidence/2026-12-14-n7-materials.json) records the first normal pass at priority zero on the immediate context, plus the first pass of each opaque HUD item. A private Qwen 3.8 Max probe logged 16,256 rows across the same seven views. The original pass, batch, dynamic and image checks passed against the uninstrumented build. Of 78 attachments, 56 matched byte for byte.

| Scope | Pass groups or HUD items | Texture bindings | Distinct texture names | Most bindings at once |
| --- | ---: | ---: | ---: | ---: |
| Static and trees | 1,364 | 7,868 | 588 | 14 |
| Dynamic | 393 | 946 | 177 | 6 |
| First person | 50 | 140 | 16 | 3 |

Every view had a terrain group with 14 texture slots. These included the mask, four detail layers, four bump layers and water inputs. Static groups included 1,017 lightmap bindings. Tree passes used stage 257 for wind in 37 groups. A six-texture table cannot cover this inventory. Keep the actual shader stage and slot when transporting bindings.

The main LOD list had six entries at 80, 250 and 251, seven at 800 and none at 1775. Both PiP lists were empty. Check [impostor rendering](../../../ogsr_engine/Layers/xrRender/r__dsgraph_render_lods.cpp) separately from the listed tree instances. The HUD count includes all opaque items, beyond the two arm slots measured in N6.

The first probe reported hull and domain wrappers for every group. R4 [creates null wrappers](../../../ogsr_engine/Layers/xrRenderDX10/Blender_Recorder_R3.cpp) and [binds their underlying handles](../../../ogsr_engine/Layers/xrRender/R_Backend.h). We excluded both wrapper counts from the inventory. A second capture checked the underlying handles. Both stages were active in 56 of 393 dynamic groups and 20 of 50 HUD items, with none active in the 1,364 static groups. These groups matched the tessellation variants in the vertex shader names. All 16,256 rows agreed with the first run after excluding the two stage flags. The second capture passed the same checks against the uninstrumented build with 63 of 78 attachments byte-identical.

## FP16 position plane on D3D12

The [packing test](../evidence/2026-12-14-n7-packing.json) rendered the [shared shader](../../../ogsr_engine/Include/level_gbuffer_shader.h) into a 256 × 32 RGBA16F surface. A second pixel shader loaded the surface and wrote decoded normals, depth and material data to two RGBA32F targets. The private hardware probe covered all 256 hemisphere codes crossed with all 32 material codes. It cycled through 14 directions and eight exactly representable depths from 0.125 to 1,000.

The first run stopped at hemisphere code 5 because the CPU check divided directly by 254.8. The compiled shader multiplies by a rounded reciprocal. The corrected CPU check pins the two float32 multipliers to the compiled values `0x3b809a53` and `0x3d302c0b`. This changes the expected hemisphere result for 114 codes and the material result for four codes. The production shader and all limits stayed unchanged.

All 8,192 stored material words, depths and reconstructed surface pairs matched bit for bit. Octahedral coordinates differed by at most one half-precision step. The largest normal round-trip error was 0.00276213 against a 0.003 limit. No D3D12 warnings or errors were reported. The 5,120 pixels above one in Z measure depth. The lighting review requires a separate scene-colour measurement.

## Live lighting inputs

Release x64 `669738fa1` adds [opt-in input collection](../../../ogsr_engine/Layers/xrRenderPC_R4/level_lighting_bridge.h). Reproduce the [N6 first-person pair](N6_GAMEPLAY.md#m3--first-person-animation-and-reversible-input) with `-level_light_inputs` on both launches. This restores the sun update and exports local light candidates for each view. It leaves GPU visibility, accumulation and shading for separate tests. The first main view in each launch had identity projection, unavailable play and sector −1. Both logs marked it as a single unsampled bootstrap at device frame 29.

The [paired verifier](../../../tools/renderer_research/level_lighting/INPUTS.md) compared plays 0 through 2550 with samples at `80,250,251,439,440,441,489,490,710,712,759,760,800,1769,2125,2500`. The [measurements](../evidence/2026-12-14-n7-live-inputs.json) distinguish the reduced pair (`lc12`, `lc4`), the same executable with collection off (`lo12`) and the native launch on the original N0 route (`lb12`).

- All 2,801 playback views agreed, including 250 PiP views. The 18 sampled packets matched word for word, with 955 candidates and an active sun in all 18. The lighting logs also matched across loading after removal of timestamps and thread IDs.
- The reduced pair passed the existing startup, hands, texture, walk and input checks. All 142 sampled files matched byte for byte. The native run retired all 2,947 presents, including 2,919 direct frames. The unarmed pair failed the lighting verifier with 6,338 missing records and no samples.
- With collection off, the route, world markers and 142 files matched the earlier native control. Turning it on changed 35 files on each path. On the same native executable, 754 rigid key rows and 1,768 skin rows changed despite identical route bytes. [Sun visibility](../../../ogsr_engine/Layers/xrRender/LightTrack.cpp) tests dynamic objects and can trigger bone updates. The [sun-only run](#sun-update-isolation) reproduced the changes.

### Comparison with full R4

Use the original N0 route without the added torch inputs. Its route CSV matched the independent R4 capture (`ia`) byte for byte. All seven views agreed on camera and projection, ambient, environment, sun, fog, rain and wetness. All 315 candidates matched in order by type, shadow flag and range. Three main-view LOD words differed by 2.98 × 10⁻⁸, one each at plays 80, 250 and 251.

For the 141 actual shaded volume calls, all position, attenuation and specular words matched. Six of 423 RGB words differed, with a maximum absolute error of 0.00156863. The differences occurred on the same point light at main plays 250 and 251. Reconstruction from the original candidate list also found a colour difference on a co-located spot that did not issue in those views. The reconstruction includes separate float32 arithmetic differences and cannot replace the issue-site observations. Keep both comparisons open with the original limits.

### Which lights could reach a visible surface?

The [coverage check](../evidence/2026-12-14-n7-light-coverage.json) combined the input probe (`ia`) with a separate full R4 accumulator capture (`pc`). Reconstruct foreground positions at pixel centres from stencil bit zero and the FP16 view depth. Subtract the recorded NDC jitter and divide the two screen coordinates by the projection scales before multiplying by depth. For a candidate, require squared distance times inverse squared range below one. Restrict spots to their cone and divide shadowed points into six faces by the dominant world-space axis, choosing X before Y before Z on ties.

Across the seven views, 61 of 315 candidate regions contained foreground samples. All 61 had actual shaded calls. The candidate and issued masks covered exactly the same 46,319 pixels. Two foreground depths at play 80 differed between captures. Neither pixel changed during local lighting. Every one of the 16,559 pixels that changed between the two FP16 accumulator reads had matching foreground depth and lay inside the issued mask.

At main plays 250 and 251, the point with the RGB discrepancy had zero foreground samples even inside its full three-metre radius. Its co-located spot had half the radius. In contrast, removing candidate 60 from the CPU mask left 1,688 and 1,667 changed pixels uncovered respectively. Removing face 11 from the corresponding PiP masks exposed 1,363 and 1,364 changes. These are geometric omission checks. They do not measure each light’s contribution or settle the RGB or LOD differences.

### Pose, fog and orientation controls

The [input controls](../evidence/2026-12-14-n7-input-controls.json) measure two separate effects. The first is a change in real rendered poses. The second tests candidate shader calculations on captured R4 inputs.

**Pose changes.** On the first-person route, the lighting switch changed 569 pixel locations across 18 views. The ID, colour and depth counts were 19, 439 and 522 with overlap. Main plays 439–441 accounted for all ID changes. Four NPCs had different current bone palettes, with IDs 8485, 8499, 8596 and 8893. Only 8893 had a different rigid transform. The sampled draw headers matched, and the per-view counts and owners agreed with the reduced R4 comparison. The first skin key change occurred during loading at device frame 34, the first rigid key change at 175. Both precede the recorded walk.

**Fog distances.** On the original route, the [environment](../../../ogsr_engine/xr_3da/Environment_misc.cpp) supplied fog start distances of 38.28–38.39 m and end distances of 445.85–447.09 m. Treating density 0.9 as inverse metres would fully obscure 14,924,171 of 18,594,239 foreground samples. Only four reached the measured far distance. Use the actual per-view endpoints from `LEVELSKY`. This calculation checks the linear fog interval only.

**Face orientation.** Transform each of the 240 original cube-face directions into view space and back, then compare the signed dominant axis. For row vectors the inverse rotation is the transpose of the orthonormal view rotation. All 240 round trips preserved the axis. Reusing the forward rotation for the return trip changed 160 axes.

### Sun update isolation

A [private comparison](../evidence/2026-12-14-n7-sun-isolation.json) restored only the [sun update](../../../ogsr_engine/Layers/xrRender/Light_DB.cpp) in the native first-person run with lighting collection disabled. The Muse Spark 1.3 probe added two lines after the normal lighting hook in [CalculateInternal](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp) at `669738fa1`. No candidate export or lighting receipts ran. The executable, input profile and prefetch list were restored after the replay. All 2,947 presents retired and no targets remained at unload.

The route, all tracked world markers including loading and every one of the 142 sampled files matched the run with collection enabled. Against the disabled control, the probe reproduced all 35 file differences and the same 769 rigid rows, 754 rigid keys and 1,768 skin rows changed. Updating the adapted sun was sufficient to reproduce the pose changes on this route. This experiment does not isolate a particular ray or bone callback. Retain the sun update on both sides of lighting comparisons and keep the N6 rollback separate.

## Local light response on foliage

The [normal comparison](../evidence/2026-12-14-n7-flora.json) holds R4 geometry fixed. At each foreground pixel of capture `pc`, reconstruct the view position from pixel centre, manifest jitter, projection and half-float depth. Decode the octahedral normal and material code. Use the ordered `lb12` candidates with the range, cone and cube-face tests from the [first deferred shader](../../../ogsr_engine/Include/level_deferred_shader.h) at `4fbbf522b`. Calculate local diffuse in double precision before applying albedo, shadows or half rounding. Predict a response if any channel is positive. Count an observation if any R4 accumulator RGB channel changes across the local light pass.

Of 18,594,239 foreground pixels, 46,319 fell inside an effective light radius and 16,559 changed in R4. Play 1775 had no pixels within range. The second calculation changed only the local lighting normal for material values within 0.05 of 0.15, following the original foliage rule.

| Local normal | Predicted and observed | Observed only | Predicted only |
| --- | ---: | ---: | ---: |
| Decoded geometry | 11,614 | 4,945 | 6,192 |
| Toward the light on foliage | 16,559 | 0 | 9,278 |

All 4,945 misses had material code 3, which decodes to approximately 0.129. Facing the light recovered every observed response and added 3,086 extra predictions. This identifies a material-dependent input for the native path. It leaves the excess coverage and intensity differences open. A native comparison needs the actual material channel, light visibility and surface response. No threshold was changed.

## First deferred build

Release x64 `4fbbf522b` (SHA-256 `40cda9ff269ab7e911e5f1c8958c7457836b80dcd0860189d046ea2bec0c0e1d`) matched all 3,586 staged source files. The portable suite passed 476 cases. At `838ee0a46` the 13 offline suites passed 857 tests, including 50 for [deferred planes](../../../tools/renderer_research/level_lighting/DEFERRED.md). The invalid-scene NaN fixture emitted a NumPy cast warning and was rejected. The native switch `-level_deferred` requires `-level_light_inputs` with the no-import first-person path. Each real main and PiP view requires active rigid, skin and lighting streams from one generation. Only main carries hands. The initial identity-projection exception stays on the earlier path.

The [standalone hardware probe](../evidence/2026-12-14-n7-deferred-probe.json) exercised the real [deferred pass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_deferred.h) at 97×19 and 31×7 with three independently retired slots per size. The first attempt ended before measurement. The test ID resource needed render-target usage and state. A subsequent lock request expired during manual PC use. The corrected probe also checks SDK severity order at compile time. It passed with zero warnings, errors, corruption or discarded messages.

With sun and point light enabled, the first foreground pixel retained 54.531 and 55.094 respectively in both FP16 accumulation and resolve. Both displayed as white. Disabling either light reduced these values. Moving the point outside range matched sun alone, and reversing the surface normal produced zero direct light. The sky retained (2.5, 0.5, 0.25). Clamping these logged highlights to one changes the scene values but leaves their SDR display codes unchanged. The [lighting review](../../DX12_NATIVE_PLAN.md#n7-lighting) still requires tracing highlights through native bloom input and transparency.

**Stopped first live attempt.** At 2560×1440 during loading, the 50 consecutive main intervals beginning at device frames 105–154 with 70 candidates had a median of 1,118.5 ms between lighting log rows. This measures wall time between submissions. The operator stopped the test at frame 162 before replay, then verified restoration of the executable, configuration, prefetch list and Windows test settings. No live sample passed on this attempt.

Compiling `PSAccum` with strict SM5 optimization produced 360,524 bytes, 265 temporary registers and approximately 11,670 instruction slots. The light loop used immediate indexing for all 4,096 constant vectors. Its body included 7,176 AND and 4,092 OR instructions. Keep the 1,024-light capacity and verify dynamic indexing in the generated code before repeating the walk.

## Animated lamp timing

A [private trace](../evidence/2026-12-14-n7-lamp.json) in [CHangingLamp::UpdateCL](../../../ogsr_engine/xrGame/HangingLamp.cpp) logged the animation immediately before the light colour changed. It selected a five-metre region around the two discrepant lights on device frames 430–675. Object 7613 matched the exact position and ambient scale. The full R4 replay passed the original pass, batch, dynamic and image gates. The reduced native replay matched the uninstrumented lighting inputs and all 54 sampled files. Both replay routes were byte-identical.

R4 updated the lamp 153 times in the interval. Native updated it 43 times. All 43 shared updates agreed on frame, clock, animation, colour, ambient scale, position and visibility stamp. At plays 250 and 251, R4 refreshed the lamp on device frames 647 and 648. Native still held its update from device frame 642.

| Path | Animation frame | RGB before scaling |
| --- | ---: | --- |
| Full R4 | 12 | 100, 165, 224 |
| Reduced native | 11 | 98, 164, 222 |

Reconstructing the spot colour with its LOD and the point colour with the measured ambient factor 0.2 recovered both captures exactly. Only the point was submitted by R4. This accounts for all six differing issued RGB words. The three LOD differences remain separate.

The [object list](../../../ogsr_engine/xr_3da/xr_object_list.cpp) updates a queue each frame. Both [render traversal and scheduled work](../../../ogsr_engine/xr_3da/xr_object.cpp) can put an object back on that queue. The trace establishes the update gap without identifying which traversal caused it. Recheck as shadow and light passes return. Do not force updates or substitute sampled colours.

## Indexed light reads and static materials

At `8719b5a5c`, [the accumulation shader](../../../ogsr_engine/Include/level_deferred_shader.h) reads each 64-byte light through four indexed raw loads. The [D3D12 pass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_deferred.h) binds the existing 64 KiB upload at t5 as a root SRV. Capacity remains 1,024 lights. The [compiler and probe records](../evidence/2026-12-14-n7-light-lookup.json) use the same strict SM5 optimization settings.

| Accumulation shader | Bytecode bytes | Approximate slots | Temporaries |
| --- | ---: | ---: | ---: |
| Constant array at b1 | 360,524 | 11,670 | 265 |
| Raw buffer at t5 | 6,476 | 169 | 8 |

The six hardware cases produced byte-identical logs before and after the change, with no debug faults or discarded messages. The second build also includes the local foliage correction at `7030eda45`. Its local light direction uses the true distance while attenuation keeps its lower bound. The probe does not cover every material or light distance.

The [static traversal](../../../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp) reads the stage-zero texture material and pass shader for each accepted group. Each static draw and tree batch gets one value in draw order. The [surface pass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_surface.h) uploads that value at byte 88 in the deferred constant buffer. The original issue record is unchanged. Sampled views log groups of up to 16 material words in `LEVELGBMAT`. Static hemisphere and gloss remain provisional, as do the neutral colours on animated meshes.

**Rejected replay db12.** Release x64 `8719b5a5c` matched all 3,586 staged source files and passed 476 C++ tests. The last world submission was device frame 36. An unsupported static pixel shader stopped collection during loading. This build did not record its name. All 2,297 presents retired, including eight direct and 2,289 blank frames. Process exit was zero. The error marker and missing samples invalidate the replay.

## Hemisphere and gloss inputs

The [channel inventory](../evidence/2026-12-14-n7-hemi-inputs.json) counts all 18,594,239 foreground pixels in the seven full R4 views. Hemisphere used all 256 codes, with a median of 85. Gloss used 247 codes, with a median of 14. Nine pixels reached hemisphere code 255. None combined that code with zero gloss, the provisional static defaults. These are aggregate distributions across all foreground families.

Separately, the same seven views in the native input control `lb12` contained 2,182 lightmapped static draws covering 7,372,764 visible pixels. The [level catalog](../../../ogsr_engine/Include/level_texture.h) already holds all eight required hemisphere images as single-mip 1024×1024 BC3 textures. Of 549 shader records including the reserved entry, 389 have a lightmap in the third texture slot. The [R4 selection rule](../../../ogsr_engine/Layers/xrRender/uber_deffer.cpp) uses that slot. [The mode check](../../../ogsr_engine/xr_3da/x_ray.cpp) selects the original game's RGB average on this build. A lightmap uses its own linear clamp sampler and signed short UVs scaled by 1/32768.

Every selected lightmapped buffer has the base coordinate at byte 24 and the second coordinate at byte 28. Another 238 non-lightmapped draws use this same layout, so the declaration alone cannot select the lighting source. Tree instances already carry hemisphere scale and bias in their fourth row. These observations identify available inputs. The two captures have different visibility and cannot establish per-pixel parity from these totals.

### Independent lightmap sampling

A CPU check decoded the eight original BC3 lightmaps after verifying their file hashes against the N4 inventory. For each lightmapped draw in `lb12`, project its indexed triangles using the view matrix product and the jitter of full R4 capture `pc`. Take the pixel centre nearest the projected centroid. Require all three clip W values above 0.1, projected area greater than four square pixels, barycentric weights above 0.1, a foreground stencil and an absolute depth difference below 0.000002. Interpolate the second coordinate with perspective correction. Bilinearly sample the clamped RGB average, then scale by 255.9 and truncate.

Of 7,151 qualifying triangle samples, 6,178 matched R4 exactly. The RGB prediction differed by more than two codes on 210 samples. Using the alpha channel instead raised that to 6,254. All 210 larger RGB differences occurred where the projected and observed depths differed by more than two D24 codes. With closer depth agreement, all 2,426 samples were within two hemisphere codes. The largest difference across the whole set was 122. The [per-view results](../evidence/2026-12-14-n7-hemi-inputs.json) retain every group. A depth match alone cannot identify the winning primitive, and several triangles can sample one pixel. These counts diagnose the source channel without setting a parity tolerance.

## Terrain and hemisphere builds

The [input-only control and build records](../evidence/2026-12-14-n7-hemi-builds.json) separate the loading fix from the change to surface shading. At `8719b5a5c`, disabling deferred shading in `bb12` kept the route, nine world marker streams and all 54 sampled files byte-identical to `lb12`. The paired light input check passed seven views. All 2,297 presents retired, with 2,269 direct frames and 28 blank. Both subsequent Release x64 builds matched all 3,587 staged files.

* `679b8b006` recognizes six exact terrain pixel shader names after checking the original material outputs. They select 0.95. The foliage override remains restricted to one exact shader. The first occurrence of each terrain variant and a rejected shader name are recorded as `LEVELGBPASS`. Unsupported families still fail.
* `c31545f55` selects the [hemisphere source](../../../ogsr_engine/Include/level_hemi.h) for each deferred static draw. It binds the third material texture for lightmapped geometry at t6, with a linear clamp sampler at s1. Terrain takes the base texture alpha. Ordinary vertices supply normal alpha. Trees apply the per-instance hemisphere scale and bias before interpolation. Gloss remains zero in this build.

Z.ai GLM 5.3 Flash implemented selection and its tests. Muse Spark 1.3 implemented the bindings, shader and [material validator](../../../tools/renderer_research/level_lighting/MATERIALS.md). The coordinator reran 508 C++ tests in the isolated build tree at `117890965` and 888 Python tests across 13 suites. All passed. These checks cover source selection, receipt integrity and packed material codes on synthetic inputs. They do not establish live shading accuracy.

## Static shader coverage

Across all seven views, the 4,889 stage-zero texture names from full R4 `mb` matched the ordered first texture names of native `bb12` static draws. The [comparison](../evidence/2026-12-14-n7-hemi-inputs.json) expands each R4 pass group once per ordinary item and tree batch. Equal names cannot distinguish a swap of two draws sharing a texture. Classify the original pixel shader at each position, then count visible pixels using native IDs. The pixel counts belong to the native control, including its full PiP viewport.

| Shader family | Draws | Draws with visible pixels | Pixels |
| --- | ---: | ---: | ---: |
| Terrain | 238 | 143 | 8,645,791 |
| Foliage override | 623 | 307 | 6,043,792 |
| Detail bump | 2,427 | 708 | 5,565,013 |
| Bump | 243 | 15 | 1,798,965 |
| Detail colour | 644 | 261 | 996,107 |
| Flat | 714 | 87 | 367,310 |

The flat family writes gloss code 2. The dedicated foliage shader interpolates the live dry and wet specular settings using the [environment wetness](../../../ogsr_engine/Layers/xrRender/Blender_Recorder_StandartBinding.cpp). Other families need texture inputs, including the bump red channel and detail factors. A single gloss per material code would lose that distinction.

### Additional texture storage

The [storage estimate](../evidence/2026-12-14-n7-hemi-inputs.json) counts distinct logical names in the sampled static pixel shader slots, excluding the vertex wind texture. The 403-image catalog already covers 202 of the 587 names. Of the 385 additional names, 384 resolved in the pinned archives. Together their DDS payloads occupy 412,243,788 bytes. The missing Cordon puddle mask also triggered the original [R4 missing texture path](../../../ogsr_engine/Layers/xrRenderDX10/dx10Texture.cpp) in capture `mb`. Keep that discrepancy explicit when testing wet weather.

Base bump red, detail alpha or detail bump red, and four terrain bump inputs together require 176 additional names in these views. All 176 resolved. They account for 224,799,344 bytes including mip chains. This estimate excludes the DDS headers, GPU allocation alignment and upload footprints. These seven views do not bound the full walk or loading.

## First deferred replays

The [rejected trials](../evidence/2026-12-14-n7-deferred-trials.json) preserve the failures separately from later builds. Both runs of `679b8b006` selected `deffer_impl_flat_d` on device frame 29 and `deffer_impl_flat` on 37. Both chose material 0.95. This carried the renderer past the previous loading failure. Startup, resource retirement and the seven-view static material checks passed.

* In `dc2`, the first route difference against `bb12` was play 590. Recorded mouse deltas, actions and markers matched, but camera angles diverged. The comparison rejected 1,311 lighting summaries and two sampled word sets. The cause remains open.
* In `dc3`, the route, all 2,151 playback lighting summaries, all seven sampled light packets and the geometry receipts matched. Seven ID pixels and 232,469 depth pixels still differed. At unchanged IDs, the depth differences comprised 8,765 rigid, 19,774 skinned and 203,924 hand pixels. The largest displacement was 43 float steps. Static geometry contributed none of those differences.
* In `dh12`, build `c31545f55` stopped at the first boot presentation. The sky pipeline paired an empty input layout with the mesh vertex shader. Commit `0bb013751` selects the sky vertex shader for both forward and deferred rendering.

In the animated vertex shaders, marking the extra view depth interpolator `precise` also changed the compiled clip W calculation. FXC generated separate multiplies and adds where the original used a multiply and three multiply-adds. Commit `5564a3f82` removed the qualifier from that interpolator in the [rigid](../../../ogsr_engine/Include/level_rigid_shader.h) and [skin](../../../ogsr_engine/Include/level_skin_shader.h) variants. The depth and ID comparisons still require identical bytes.

### Light lookup cost during loading

Reading the same 64-byte light rows through a raw buffer reduced the compiled accumulation shader from 11,670 to 169 instruction slots and from 265 to eight temporaries. Its two standalone probe logs had identical hashes. Across 50 consecutive intervals with 70 light candidates each, the median wall time between logged frames fell from 1,118.5 to 42.5 ms. The 95th percentile fell from 1,133.85 to 52.1 ms. These observations cover a loading segment in two different builds. They do not measure gameplay frame rate or isolate GPU time.

## Deferred coverage and lighting on hardware

The [seven-view comparison](../evidence/2026-12-14-n7-deferred-live.json) uses the **same Release x64 executable** at `0bb013751` for `di12` and `di0`. Both runs requested light inputs. Only `di12` requested deferred shading. Staging matched all 3,587 tracked source files. The 508 C++ and 888 Python tests passed. Each replay retired all 2,297 presentations, including 2,269 direct frames and 28 blank frames. Neither unwrapped nor composed an imported scene. Hybrid services remained active and the engine debug layer was off.

Both routes and all 2,151 playback lighting summaries matched. The seven sampled light packets, geometry receipts, IDs and depth buffers matched byte for byte. This resolves the animated depth regression across 25,804,800 pixel positions, including two PiP views. The input-only control also matched the earlier `bb12` route, nine world marker streams and all 54 files.

The [deferred check](../../../tools/renderer_research/level_lighting/DEFERRED.md) found 24,481,284 foreground pixels and 12,196,722 with nonzero accumulation. Display RGB changed at 25,159,721 positions across the whole image. The largest difference from the CPU transfer was one byte value. The [material check](../../../tools/renderer_research/level_lighting/MATERIALS.md) matched 4,889 draw words to 23,416,978 visible static pixels with zero incorrect codes. Rotating the draw values produced 8,458,008 incorrect pixels. Replacing them with zero failed at every static pixel.

### Independent shading checks

A private CPU calculation reconstructed view-space position and normal from the sampled buffers, evaluated the sun and ordered local candidates, then used the captured accumulation to check the resolve separately. It sampled every 67th foreground position, every 31st animated or rigid position and every 17th foreground highlight, deduplicating the union. Across 399,196 positions the maximum absolute errors were 0.000827 for accumulation and 0.000245 or less for scene RGB. Removing the sun changed 187,916 samples by more than 0.001. Removing local lighting changed 624 and substituting density-only fog changed all 399,196.

Of 1,323,516 background pixels, 645,849 had at least one scene channel above one. The independent sky ray calculation matched the diagnostic gradient within 0.001 everywhere. Clamping before comparison failed on 644,753 pixels. This check covers the current gradient only. The HDR review still requires a highlight through bloom and transparent composition.

### Hemisphere observations

The CPU check used the original vertex and index buffers, submitted instance transforms, BC3 images and per-view matrices. A projected centroid is a candidate pixel. Multiple triangles of the same visual can cover it. The original visual ID and approximate depth test alone left 349 lightmap comparisons more than two codes apart.

Rechecking **all 12,125 lightmap witnesses** with the nearest covering triangle of that visual, float32 depth and original primitive order on ties changed 367 triangle choices. There were 10,858 exact matches and no differences above two codes. For example, two overlapping faces at PiP play 250, pixel (2259, 586), predicted codes zero and five. They tied at D32 precision. The earlier face wrote zero under strict LESS.

For vertex and tree inputs the diagnostic separately records disagreement in view depth and interpolated normal. Of 859 vertex and 14,229 tree candidates, 822 and 11,173 respectively agreed on those attributes. None of those exceeded two codes. The remaining candidates still lack confirmed triangle identity. Of 2,170 terrain candidates, six differed by more than two codes, with a maximum of four. The CPU terrain estimate uses mip-zero bilinear filtering while the runtime uses the base sampler. Those residuals remain open.

### Full R4 comparison

Full R4 capture `pc` and native `di12` still differ in coverage. Native alone covers 6,024,380 positions, including the larger PiP footprint. R4 alone covers 137,335. The per-view comparisons preserve both masks, view-depth proximity, material codes, normals, albedo and display differences. Accurate gloss, animated materials, sky and weather, shadows and the remaining R4 passes are still open. Same-build coverage agreement establishes a control for those changes.

### Walk and interaction

The [2,551-play walk](../evidence/2026-12-14-n7-deferred-live.json) repeated the comparison on `dj12` and `dj0`. Each retired all 2,947 presentations, including 2,919 direct and 28 blank. Both runs passed startup and lifetime checks. All 2,801 playback lighting summaries, all 18 sampled light packets, all IDs, depth values and geometry receipts matched. Every one of the 60,480,596 visible static pixels carried the expected material code. Across 1,029,534 sampled foreground positions, no accumulation or resolve error exceeded 0.001. The input-only run also matched all 142 archived files from `lc12` and passed the earlier hands check against the opaque R4 control `lc4`.

The [action](../../../tools/renderer_research/level_action/README.md) and walk validators passed 34 and 13 checks respectively. The torch changed state at plays 490 and 760, 50 ticks after each press. Neither of the two near-camera candidates was present in the play 490 light sample. Counts rose by two on the following frame. At plays 710, 712 and 759 a 30 m spot and 1 m point were within two metres of the camera. Both were absent by play 760.

The CPU counterfactual zeroed those two rows' colour and specular contribution, with all other inputs fixed. Sampling every 37th foreground pixel on play 710 gave 23,253 scene RGB differences above 0.001 out of 90,668 positions. Removing the point alone affected 4,145 positions, all on the arms. On play 759 removing the point alone affected none, while removing the spot affected 22,733. This links observed shading to the candidates. The packet does not encode the owning game object, and the arm projection and materials are still approximate.

With both N7 switches off, `dk0` matched the archived `lo12` route, all 11 marker streams and all 142 sampled files. The log contained no N7 lighting or material markers.

### Load-time texture inventory

The [private load probe](../evidence/2026-12-14-n7-texture-slots.json) recorded both normal shader elements immediately before [texture loading](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp). Replay `sl12` retained the route, nine world marker streams, all 2,151 playback lighting summaries, all sampled light packets and all 82 files of `di12`. The stage comparison joined each native static draw's shader ID to the original R4 pass order from `mb` on the same seven views.

All 4,889 draws matched the vertex shader, pixel shader and complete set of pixel texture stage numbers and names. Of those, 4,113 matched only element zero, 158 only element one and 618 matched both. Using the first element alone would lose the 158 low-detail selections. Draw collection must use the selected pass.

Across the level, 1,080 of 1,094 normal passes fell into priority group zero under the renderer's integer division by two. Of these, 1,052 used one of 23 deferred shader variants. The remaining 28 used other shaders outside the observed static G-buffer path. Registering the needed gloss maps for both elements adds 301 distinct images to the existing 403, compared with 176 additional images in the sampled subset. All 301 resolved in the pinned archives. They contribute 3,117 mip levels and 307,323,892 bytes of DDS payload before GPU alignment.

The [portable gloss selector](../../../ogsr_engine/Include/level_gloss.h) classified all 1,052 supported pass entries into the expected modes, rejected the other 28 and matched the planned stage lists. Replacing each used image ID in turn with 704, one past the last valid ID, failed validation in every case. The isolated test archive initially omitted the PiP replay scripts and configuration. With the fixtures restored from the same commit, the unchanged binary passed all 519 C++ tests. This checks binding selection and bounds. GPU sampling remains a separate check.

### Static gloss on hardware

The [gloss build](../evidence/2026-12-14-n7-static-gloss.json) at `3bbe03ac8` collected the selected pass for each static draw. It used the real wetness and foliage constants, red channels of bump maps, detail alpha or detail bump red, and four masked terrain maps. The gloss value occupies albedo alpha. The native pass still used the original mesh coordinates without parallax offsets. The two routes were dry.

| 2560 × 1440 capture | Stock Cordon | Torch walk |
| --- | ---: | ---: |
| Gloss build / same-build input control | `gl12` / `gl0` | `gm12` / `gm0` |
| Earlier zero-gloss control | `di12` | `dj12` |
| Matching playback light summaries | 2,151 | 2,801 |
| Sampled views, including two PiP | 7 | 18 |
| Static draws | 4,889 | 14,673 |
| Static pixels with nonzero gloss | 14,585,186 | 37,895,016 |
| Changed FP16 scene pixels | 3,102,230 | 8,482,071 |

With both N7 switches off, `gn0` reproduced the route, 11 marker streams and all 142 files of `dk0` without any lighting or G-buffer markers. The input controls reproduced all 54 and 142 files of `di0` and `dj0` respectively. The gloss runs matched their own input controls on all IDs, depth values, draw receipts, lighting packets and routes. The torch pair passed all 34 action and 13 walk checks. Against the zero-gloss controls, base RGB, packed position and accumulation were unchanged. All scene changes were on static pixels. The independent CPU calculation found no absolute difference above 0.001 in either lighting accumulation or resolved RGB at 399,196 stock and 1,029,534 torch foreground samples.

All 704 images matched the independently read source payloads, including format, dimensions, mip count, byte length and hash. The [lifetime checker](../../../tools/renderer_research/level_life/README.md) rejected both new loads under the original 403-image profile. Its explicit `--gloss` profile requires 704 images and 551,347,240 bytes. Both loads passed with all presents retired and no resources left at shutdown. Applying that profile to `gl0` failed as expected.

The [offline gloss verifier](../../../tools/renderer_research/level_lighting/GLOSS.md) initially misread the keyed texture header and the trailing image fields. With the parser corrected it passed both captures. Substituting the old zero-gloss images failed the flat and foliage byte checks on each of the seven stock views.

The private comparison matched all 4,889 stock bindings to the R4 pass inventory and rejected a one-draw rotation at 1,282 positions. All 23,416,978 static pixels fell inside the ranges implied by the relevant channels across all source mips. This range check cannot establish the exact UV or mip. The stock and torch routes diverge before sample 800. Applying the stock pass list blindly to the torch run failed at 1,068 versus 1,104 draws. Only five torch views with byte-identical ordered draw records reused the stock pass comparison, covering 3,735 draws. All other torch bindings were checked against the available load-time variants for the shader ID.

On the same 10,767,199 static pixels near R4 depth, mean absolute gloss error fell from 10.920 to 0.365 codes out of 255. Exact matches increased from 4,629,997 to 8,772,958. These diagnostics use the earlier proximity rule and do not establish matched geometry or image parity. Detail textures and terrain still differ. The baseline mean normal angle differs by 87.56° on the foliage override and 14.85° on detailed terrain. Both still use mesh normals in this build.

### Foliage and dry terrain normals

The [normal comparison](../evidence/2026-12-14-n7-foliage-terrain.json) uses the Release snapshot `71abc0042`. All 3,589 staged source files matched `56a1e58ea` after the shader commit. All 524 C++ tests passed. The [surface shader](../../../ogsr_engine/Include/level_surface_shader.h) uses the selected pass's stage-one texture for the foliage override. For detailed terrain it uses the four masked normal maps and interpolated tangent basis. The existing 704-image catalog contained the required images.

Mean angle to the full R4 `pc` normals on the original stock depth-proximity set, in degrees. The last two columns replace the measured world-space normal with a control before computing the angle.

| Surface | Compared pixels | Mesh only | Mapped | Swap X and Z | Straight up |
| --- | ---: | ---: | ---: | ---: | ---: |
| Foliage override | 1,146,245 | 87.56 | 4.39 | 29.28 | 32.54 |
| Detailed terrain | 4,625,220 | 14.85 | 4.25 | 32.22 | 21.96 |

34,405 foliage and 4,034 terrain pixels still differed by more than 30 degrees. Restricting the diagnostic to the 1,136,492 nearby foliage pixels with the expected R4 gloss byte of 51 gave 3.86 degrees mean error. This subset does not replace the broader counts or establish surface identity.

A separate check decoded the native normals, reversed the camera rotation and recovered the two dry foliage texture channels from the ratios to the positive up component. All 6,043,792 stock foliage pixels fell within the BC3 channel ranges across all mips with three byte values of slack. Swapping the two recovered channels failed on 186,613 pixels. The old mesh normals failed the up or range check on 5,520,715 pixels. On the R4 side, the same test failed on 5,279 nearby pixels and zero in the gloss-matched subset.

Compare `na12` and `nb12` with the preceding `gl12` and `gm12` captures. The independent pass lookup matched all 623 and 1,939 foliage normal bindings respectively. Each sampled foliage draw logs `LEVELGBLEAF` with device frame, view, ordinal and texture ID. Both pairs retained every ID, depth, packed view depth, hemisphere and material code, base RGB, gloss byte and draw receipt. Normal, accumulation and scene changes stayed within the two selected surface classes. The earlier input controls `gl0` and `gm0` reproduced the routes, light packets and geometry. Both launches retired every present. No error exceeded 0.001 at 1,428,730 sampled foreground positions in the CPU lighting comparison. All 34 interaction and 13 walk checks passed on the torch route.

These checks cover dry conditions. Other static bump materials, animated surfaces, weather and the earlier full-renderer differences remain open.

### Sky texture and direction check

The [CPU pilot](../evidence/2026-12-14-n7-sky-pilot.json) compares the R4 `pc` sky attachment with independently decoded source textures. Recover the view ray at every ninth pixel starting at (4, 4), subtracting the recorded jitter in pixels. On PiP the nonzero sky filled exactly the rectangle from (896, 388) inclusive to (1658, 1055) exclusive. Retain the full 2560 × 1440 projection and restrict the check to that rectangle.

Reconstruct the [sky mesh](../../../ogsr_engine/Layers/xrRender/dxEnvironmentRender.cpp) by scaling each ray until its largest absolute component is one. On this route the rotation was zero. Keep X and Z and interpolate Y through the pairs (−1, −1.01), (−0.01, −1) and (1, 1). Sample both 1024-square cubes with bilinear filtering. Truncate the live blend factor and colour channels to eight bits before blending and applying the 1.7 tint scale. The separate 32-square environment cubes are for lighting. Both cloud bindings pointed to the same 1024-square BC3 image.

Of 239,632 active samples, 219,567 had all four bilinear taps on one face. Pillow's BC decoder and the reconstructed blend gave at most 0.00536 absolute channel error against the FP16 sky at those positions. Swapping the two cubes exceeded 0.01 at every checked position. Using the first cube alone with the unmodified ray exceeded 0.01 at 213,629 positions. The initial calculation without jitter or PiP clipping is retained separately. The diagnostic excludes cube seams and does not set a parity threshold. The cloud pass changed 73,829 sampled positions on main and none in PiP. Native sky textures, cloud motion and lighting from the environment remain open.

### Static bump normals and detail colour

Release `7f25564c0` uses the selected material's base normal and detail textures in [deferred shading](../../../ogsr_engine/Include/level_surface_shader.h). The shader reads tangent-space XYZ from alpha, blue and green. For detail bump it adds the correction texture, combines the two normals and rotates the result through the interpolated tangent basis. The instance transform also rotates this basis on trees. Detail colour multiplies base RGB by twice the detail RGB. Coverage still uses the original alpha. Flat detail reads the actual texture scale. [Portable validation](../../../ogsr_engine/Include/level_gloss.h) rejects incomplete bindings before drawing.

**Inputs.** The extra inventory pass preserved the first 704 IDs and added 88 images with 938 mips and 50,159,336 bytes. The [lifetime gate](../../../tools/renderer_research/level_life/README.md) with `--detail` requires 792 images and 601,506,576 bytes during active use. All per-image upload hashes matched the independently read source mip bytes. Sampled `LEVELGBDETAIL` rows identify the device frame, view, draw ordinal, detail and correction image IDs and the flat-detail scale bits.

The older gloss rows left 215 draws ambiguous on the torch route. To check the selected variant independently, read the visual's bounding sphere from the level and recover the eye from the inverse lighting view. Compare the eye-to-centre distance minus radius with the [renderer threshold](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp). On the pinned profile the threshold is approximately 500 m in main and 988 m in PiP. The closest decision was 7.2 cm from the threshold. This reproduced all 4,889 available stock R4 pass selections. On the torch route, only the five views with identical ordered draws reused the stock pass list. At play 800 the lists contain 1,104 and 1,068 draws respectively. The other torch views use the independent distance calculation and load-time inventory.

| Route | Static draws | Flat detail | Detail bump | Extra bindings if forced to high detail |
|---|---:|---:|---:|---:|
| Stock | 4,889 | 96 | 2,427 | 158 |
| Torch | 14,673 | 290 | 7,066 | 515 |

**Images.** Compare `ea12` and `eb12` with `na12` and `nb12` across 25 sampled views. All 92,160,000 IDs, hardware depths, packed view depths, hemisphere and material words, gloss bytes and all geometry receipts matched. RGB changed only on surfaces with detail colour. Normals and light accumulation changed only on bump surfaces. The CPU lighting calculation found no error over 0.001 at 1,428,730 sampled foreground pixels. All 533 C++ and 950 Python tests passed.

The [per-family comparison](../evidence/2026-12-14-n7-static-detail.json) uses the same nearby-depth rule as the foliage test. Across 4,741,741 eligible pixels in the affected stock families, mean absolute error per RGB channel fell from 12.82 to 10.08 byte values. Mean normal error fell from 11.64° to 10.52°, but 310,786 pixels exceeded 30° compared with 281,928 previously. The lightmapped steep variant without detail regressed from 12.89° to 13.00°. Neither result constitutes parity. The next comparison holds these pixels fixed while testing the selected height maps and UV displacement.

**Repeatability.** The same-build input-only controls `ea0` and `eb0` matched both routes, all 4,952 playback lighting summaries, all sampled light packets and the sampled geometry. The torch pair passed 34 action and 13 walk checks. The N6 rollback `en0` matched `gn0` on all 142 files and 11 streams with lighting disabled.

The stricter full-stream comparison failed outside the original samples. On stock, `ea0` differed from both `ea12` and the previous `gl0` on 59 skin rows at plays 1125–1183. On the torch route, `eb12` differed from both `eb0` and the previous `gm0` on 84 rigid and skin rows at plays 1090–1173. The current-pose keys differed through the penultimate frame in each case. The last difference was confined to the history-inclusive digest. The stock control and torch deferred launch were the two outliers. This does not isolate a cause. Keep the failed comparisons and check additional samples within the affected interval.

### Targeted pose repeats

The [repeats on the detail build](../evidence/2026-12-14-n7-pose-repeat.json) add samples at plays 1089, 1090, 1124, 1125, 1150, 1172, 1173, 1182 and 1183. Compare deferred and input-only launches in pairs, stock `es12` against `es0` and torch `et12` against `et0`. Both pairs passed the lighting and geometry checks over 16 views each. On each route the nine additional frames contained 372 rigid, 706 skinned and 36 first-person draws. Each pair matched byte for byte, including the previous transforms and palettes.

The full marker streams also matched the earlier controls `gl0` and `gm0`. The two original outliers still disagree with these repeats over the same intervals. Those original launches lack detailed pose samples in the affected intervals, so the repeating draws cannot identify the original object or cause. The additional readbacks change the execution schedule. Keep the two original failures open.

### R4 cloud motion and channel order

The [cloud pilot](../evidence/2026-12-14-n7-cloud-pilot.json) starts with the R4 `pc` sky attachment and predicts the change at the cloud pass. Use the same jitter, active rectangle and sample grid as the sky pilot. Intersect the rays with the 160 triangles in the [quality 2 hemisphere](../../../ogsr_engine/xr_3da/xrHemisphere.cpp), reversing the (10, 0.4, 10) scale first. Interpolate the three vertices' Y values raised individually to the 25th power. Use the route clock in seconds, two scrolling UV sets, bilinear wrapping on the decoded cloud image and source-alpha blending.

The [R4 input layout](../../../ogsr_engine/Layers/xrRenderDX10/dx10BufferUtils.cpp) reads the packed colour word as four consecutive UNORM bytes. The cloud vertex shader takes wind and colour in memory order, so the first component is blue. The first calculation also had the wrong sign on the heading cosine. With both corrected, the largest absolute RGB channel error across 239,632 active positions was 0.00370. No error exceeded 0.01. Conventional RGBA unpacking exceeded that threshold at 46,431 positions, swapping wind alone at 46,435, freezing time at zero at 46,953 and omitting clouds at 63,791. Both PiP samples were unchanged by clouds, so the main views provide the motion evidence. This calibrates the R4 comparison only.

### Static parallax

The [parallax measurements](../evidence/2026-12-14-n7-parallax.json) use Release x64 `aecb7cf70` at 2560 × 1440. All 3,589 staged source files matched the revision. The offline tools at `d1364f666` include the `--parallax` lifetime profile by Nemotron 3 Ultra. That commit's author note incorrectly repeats Mistral Large 4, while its model trailer identifies the actual worker. The CPU suites passed 544 C++ and 963 Python tests.

The [selected pixel shader](../../../ogsr_engine/Include/level_gloss.h) determines whether to use classic offset mapping, steep parallax or neither. A third pass over the load inventory adds 243 stage-2 height images without changing the existing IDs. The 1,035 images contain 10,331 mip levels and 821,343,872 bytes. The sampled draw bindings matched the independently reconstructed pass selection, texture inventory and settings. The stock run `pa12` had 3,045 classic and 111 steep draws. The torch run `pb12` had 8,991 and 322.

The [surface shader](../../../ogsr_engine/Include/level_surface_shader.h) samples alpha for the classic offset with height 0.02. The unrefined steep path uses the measured settings (16, 12, 0.035, 0.4). Beyond 12 m the steep path still reads red at the final UV for occlusion and packed view depth. Both paths retain the original coverage test. A degenerate tangent-space eye vector produces zero lateral offset.

**Fixed R4 comparison.** Select stock static pixels in the affected families where R4 stencil bit 0 is set and the *earlier* detail depth agrees with R4 within the greater of 5 cm and 0.2% of R4 view depth. Keep those same 4,719,642 pixels for both builds. This controls selection bias from the new depth offset. Depth proximity cannot prove surface identity.

| Metric | Detail | Parallax |
|---|---:|---:|
| Mean normal error | 10.57° | 5.67° |
| Normal error over 30° | 310,736 | 99,938 |
| Mean absolute RGB error per channel, byte values | 10.12 | 5.16 |
| Mean absolute gloss error, byte values | 0.186 | 0.180 |
| Mean absolute packed depth error | 13.85 mm | 4.51 mm |

Mean normal error on steep surfaces within 12 m fell from 12.73° to 3.64°. Beyond that distance their mean normal error remained 2.38°. Across 25 sampled views, `pa12` and `pb12` matched the detail builds on all 92,160,000 IDs and hardware depths, draw receipts, hemisphere and material codes, and all unaffected pixels. Input-only controls `ea0` and `eb0` matched the lighting packets and sampled geometry. The original `ea0` skin discrepancy persists. Both new runs matched the older baseline marker streams. All 34 action and 13 walk checks passed on the torch route. At 1,428,730 sampled foreground pixels the CPU lighting comparison had no error above 0.001. The clamp control was insensitive on those samples, so they cannot qualify highlight retention.

**Depth sign.** A first check inferred the sign of the depth offset from the octahedrally decoded normal. Five stock and twenty torch pixels failed. Diagnostic runs `za12` and `zb12` replaced the static position channels with signed normal Z before octahedral encoding, sampled height, packed depth and original view depth. Only the diagnostic G-buffer is meaningful in these runs. Original and packed depths matched the respective builds exactly on all 30,100,181 affected pixels. Every offset had the correct sign against the directly measured component. Quantization of the two encoded coordinates changed the inferred sign at grazing angles. For example, at play 1775 pixel index 243377, the decoded Z was +0.001009 and direct Z was −0.000496.

Check that the interval for original depth plus 0.05 m times signed normal Z times height intersects the interval for packed depth, using the adjacent half values around each observation. All intervals intersected. Negating the direct component failed at 17,778,992 pixels. This check is separate from the exact depth and sign comparisons. Neither the diagnostic nor the improvement in surface metrics establishes full R4 parity.

### Native sky and moving clouds

The [weather measurements](../evidence/2026-12-14-n7-weather.json) cover Release x64 `fdea8755f` at 2560 × 1440 on adapter 10de:2204. The staged engine matched all 3,593 source files. The [weather packet](../../../ogsr_engine/Include/level_weather.h) carries the current mixer's two sky cubes, packed colours, wind, clock, transforms and indexed geometry. The [native pass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_weather.h) draws the 12-vertex sky box and 91-vertex cloud dome for each deferred view. Each retired slot and view owns separate upload storage for each binding. This prevents a later copy overwriting a pending cube upload. The two cloud slots shared the same image on this route. The weather cache is separate from the 1,035-image material catalog.

Run the stock and torch routes with the parallax switches above. Keep `pa12` and `pb12` as the respective pre-weather controls. Run [deferred.py](../../../tools/renderer_research/level_lighting/DEFERRED.md) with `--weather` against the input-only controls `ea0` and `eb0`. Keep the exact lighting, materials, startup and `--parallax` lifetime checks. The native stock run `wa12` retired 2,297 presents and torch run `wb12` retired 2,947. Both unloaded with completed fences and zero live targets. Across seven stock and eighteen torch views, IDs, hardware depth, draw receipts, packed position, albedo, accumulation and foreground scene pixels matched the corresponding parallax captures exactly. All nine compared marker streams and both route CSVs matched those controls. The 59 previously identified skin rows in `ea0` still differ. The torch run passed all 34 interaction and 13 walk checks. At `66bcbc3d9`, 559 C++ and 984 Python tests passed.

**Independent checks.** Reconstruct directions from each view's unjittered camera and the sky box's vertical mapping. Use the same cloud calculation as the R4 pilot, with the full native rectangle. At pixels starting at (4,4) and spaced nine pixels apart, compare the pre-cloud sky against the two bilinearly sampled cubes wherever the filter stays on one face. Compare the cloud result against a prediction using the captured sky at every grid location. Check the maximum absolute encoded RGB error per position against 0.01.

Pillow's block decoder exceeded that limit at four of 1,042,249 sky positions. All four were behind geometry in torch plays 1769, 2125 and 2500. The contributing BC3 blocks had identical RGB565 endpoints `c638` and `0821` with selector 2. A separate hardware probe used a synthetic 256 × 256 BC3 texture with 64 × 64 blocks. Set the endpoints to `c018 | (blockX << 5)` and `0801 | (blockY << 5)`, opaque alpha and selectors 0 through 3 in each row. Load texels directly into RGBA8 and read back after the fence. All endpoints, repeated rows and alpha checks passed with zero debug faults. Green decoded to 138 where Pillow gave 134. Applying the measured green table to every BC3 sky texel left the original grid and threshold unchanged. Maximum error was 0.005384 for sky and 0.006934 for 1,136,000 cloud positions. The table is specific to the tested hardware. The evidence retains the original failures. Swapping the cubes, reusing one upload region, freezing the clock or reversing wind channels each failed on both routes.

**Linear highlights.** The legacy sky and cloud blend enters the FP16 scene through a single power of 2.2. Across both routes, 489,385 of 4,482,792 visible background pixels exceeded 1.0 in at least one linear channel. The peak reached 1.736328125. Four locations were selected from the R4 and pre-weather captures before the native run. At play 80, pixel (1319,22), R4 red stayed at 1.17578125 from clouds to the pre-bloom tap. Native red was 1.1767578125 after clouds, 1.4296875 after conversion and 255 on the display. Clamping only the scene sample to 1.0 in a temporary copy caused one `weather_conversion_mismatch` while the display file remained byte-identical. This tests the sky path through scene resolve. The N7 review still requires native bloom and transparency evidence. The samples cover dry weather, with no sun disc, wet-weather validation or R4 PiP mask parity.

**Short iteration.** Keep stock Cordon through zoom down. Change the following wait to 1,320 ms, end the segment, release zoom, wait 20 ms and quit. On the same build, `wp12` reproduced all 262 route rows through play 251 including flash, 18 marker types and all 68 files at plays 80, 250 and 251. It reproduced the same single-channel failure. The 255-play run took 61.34 seconds plus 0.066 seconds for the lock. The 1,901-play stock run took 128.33 seconds plus at most 0.79 seconds for preflight and lock acquisition. Use this prefix only for verified early main and PiP diagnostics. Keep full routes for late effects, history, regression and acceptance.

## Environment lighting cubes

[Measurements and per-view checks](../evidence/2026-12-14-n7-environment.json) · Release x64 `2a2a305c4` · 2560 × 1440. All 3,593 staged source files matched Git. The 560 portable tests passed through `265225221`.

Both active environment textures come from the live weather mixer, including views without a cloud dome. The ordered mip-zero cubes are 32 × 32 per face, BGRA8 and BC3. Their recorded hashes matched independent reads of the two source files. Each retired slot and view owns separate staging space for all six weather inputs. The resolve reads the two environment cubes at t6 and t7 with a linear clamp sampler. It combines diffuse lighting from the squared world-normal weights with a roughness-dependent specular reflection. Gloss, material, foliage and the weather blend affect the response.

The 255-play prefix `ep12` and 1,901-play stock run `en12` passed startup and lifetime checks. The first 262 route rows through play 251, 19 marker types and all 68 sampled files agreed. Against the previous full weather run `wa12`, 82 files covering geometry, sky, clouds and direct accumulation stayed byte-identical. Foreground scene RGB changed at 24,480,846 positions. The input-only control `ea0` still has its previously recorded 59 different skin rows. The sampled attachments, light inputs and materials passed their separate checks.

**Independent prediction.** Reconstruct the camera direction and surface parameters from the packed planes. Sample every 67th foreground pixel and every 31st animated pixel, taking the union. Decode the source cubes separately and predict the mip-zero gathers, ambient response and fog using the recorded direct accumulation. Omit 25,087 positions where a bilinear footprint crosses a face boundary. The largest linear RGB channel error over 374,109 checked positions was 0.000962. At a difference of 0.001 from the original prediction, swapping the cubes changed 270,770 positions, using only the first changed 30,866, removing the environment changed 304,931 and removing its specular term changed 4,478.

**Highlight.** The prefix identified a foreground pixel at (1245,265) in both PiP views. The full run reproduced linear red 1.05078125, against an independent prediction of 1.05104 at play 250. Direct accumulation was zero and SDR red was 255. A clamp would change linear red by about 0.051 with the same displayed code. All 1,941 foreground positions above 1.0 were in the two PiP samples.

**R4 comparison.** Freeze the static mask using `wa12` IDs, `ea12` depth and R4 foreground stencil, requiring view depth within the greater of 5 cm and 0.2% of R4 depth. Compare native scene RGB raised to 1/2.2 without clipping with the R4 resolved image. Mean absolute RGB error across 10,767,199 matched positions fell from 0.07466 to 0.03592. It fell from 0.07800 to 0.03767 below 12 m and from 0.06803 to 0.03244 farther away. Error increased at 2,422,730 positions. This dry-route comparison still includes differences in jitter, shadowing, occlusion, fog and the PiP mask. Animated surfaces still use neutral materials. Direct lighting and the sun disc remain separate work.

## Direct sunlight and local lights

[Measurements and negative controls](../evidence/2026-12-14-n7-direct.json) · Release x64 `2f915f84d` · 2560 × 1440. Both the failed and corrected builds matched 3,593 staged source files. All 566 portable tests passed with the direct input packet.

The deferred pass reads albedo and gloss during light accumulation. The FP16 accumulator now contains shaded linear RGB and zero alpha. Resolve adds the environment response once, then applies distance fog. The per-view `LEVELBRDF` row records the two specular controls, two foliage controls and unscaled weather sun colour separately from the adapted sunlight in the existing light receipt. The data came from the live renderer. The dry replay used 0.95, 0.5, 4 and 1 for the four controls. The 288-byte constant buffer has a 512-byte allocation. Albedo stays shader-readable from the start of accumulation through resolve.

**Reference surfaces.** Hold the seven R4 G-buffers fixed, apply their recorded projection jitter, then evaluate the candidate lights on CPU. Compare the observed pre-local to post-local change with the predicted local contribution. Across all 16,559 positions where the R4 accumulator changed, mean absolute RGB error dropped from 0.000468 to 0.0000645. The prediction contributed at every changed position. This set cannot detect extra contributions on unchanged pixels. On every 67th R4 foreground position, 277,528 in total, the mean absolute error against the full accumulator fell from 0.005733 to 0.004893. The native candidate list still lacks R4 visibility decisions, projected light textures and shadows.

**GGX regression.** Build `214816fd4` compiled and reflected successfully but failed the hardware check. Its GGX distribution omitted the division by π. Multiplying just the independent specular prediction by π reproduced the defect. Restoring the factor in the shader fixed it without changing the 0.001 limit. Sample the union of every 67th nonzero ID and every 31st animated or rigid ID in raster order. Use the maximum absolute linear RGB channel difference at each position.

| Prefix capture | Positions | Above 0.001 | Above 0.01 | Maximum | Above 0.001 with specular × π |
| --- | ---: | ---: | ---: | ---: | ---: |
| `bp12` before correction | 281,062 | 53,479 | 548 | 0.031654 | 0 |
| `bq12` corrected | 281,062 | 0 | 0 | 0.000243 | 53,585 |

**Full routes.** Stock `bn12` matched all 68 prefix files and 20 marker types through play 251. Against the environment-only stock control, the route and 75 files outside accumulation, scene and display stayed byte-identical. On the fixed 10,767,199 R4 static positions the mean absolute encoded RGB error fell from 0.03592 to 0.03245. The direct calculation passed 399,196 stock and 1,029,534 torch positions with maxima 0.000437 and 0.000455. The separate scene calculation passed 374,109 and 962,425 positions with maximum error 0.000962. The same PiP highlight remained at linear red 1.05078125. The torch control `wb12` predates the environment change, so the two contributions cannot be isolated by subtracting its scene.

The torch switch was recorded at play 490. The point and shadowed counts first increased at 491. The sampled light data contains no candidate within 3 m at 489 or 490. At 710, 712 and 759 it contains one 1 m point light and one 30 m spotlight near the camera. Neither remains at 760. Removing just these two candidates from the CPU prediction while holding the recorded surfaces fixed produced 16,348, 16,190 and 11,355 differences above 0.001 respectively. At 710 the point-only removal affected 7,045 hand positions and the spot-only removal affected 9,297 static positions. The two effects overlap. Both torch launches passed all 34 interaction and 13 walk checks.

**Repeatability remains open.** Both torch runs failed strict full-stream agreement against `wb12`. The first (`bt12`) had two differing skin digests during loading on device frames 202–203. The repeat (`bu12`) matched those rows but reproduced the earlier `eb12` variation at plays 1090–1173. The repeat matched `eb12` across all 11 route, draw and action marker streams. Between `bt12` and `bu12`, 253 of 55,157 compared rows differed. The route and all 250 sampled files were byte-identical. The sample list does not include that interval. Neither the repeated timing nor the digests establish which object changed or why. Retain the original failures and the stock input-only differences.

Animated surfaces still use neutral albedo. These measurements cover the unshadowed dry profile. They leave the shadow, transparency, bloom and phase review checks open.

## Direct-light regression check

The [offline checker](../../../tools/renderer_research/level_lighting/DIRECT.md) at `66076a8ef` reconstructs direct illumination from the logged light and response values plus the captured G-buffer. It takes every 67th foreground pixel and every 31st animated pixel in scan order, deduplicates their union, and fails if any sampled RGB channel differs from the FP16 accumulator by more than 0.001.

| Capture | Views | Positions | Above 0.001 | Largest error |
| --- | ---: | ---: | ---: | ---: |
| Original prefix `bp12` | 5 | 281,062 | 53,479 | 0.031654 |
| Corrected prefix `bq12` | 5 | 281,062 | 0 | 0.000243 |
| Stock `bn12` | 7 | 399,196 | 0 | 0.000437 |
| Torch `bt12` | 18 | 1,029,534 | 0 | 0.000455 |
| Torch repeat `bu12` | 18 | 1,029,534 | 0 | 0.000455 |

All five original views failed solely on the direct-light comparison. Of the 53,479 failing positions, 548 exceeded 0.01. All 1,008 Python tests passed across 13 suites, including 24 direct-light tests. This check covers the unshadowed accumulation at sampled positions. The scene resolve, coverage, pose history and R4 comparison have separate checks.

## Animated surface inventory

A private build from `2f915f84d` measured the actual pass and the retained vertex data at each accepted rigid, skinned and first-person draw. The probe reads the existing lighting state after its ordinary per-item update. It adds no update, texture load or draw. The instrumented executable SHA-256 was `964175777a7c927f6b4045246b52a92d8adabb5e074e3d620cc0d505741a7b49`. All 3,593 staged files matched the production revision after restoration.

The 1440p torch capture `an12` contained 92,489 rigid, 154,552 skinned and 11,672 first-person draws, counting loading and both views. The observed counts matched all 9,257 stream summaries. Every accepted draw had a six-face lighting estimate. Values ranged from 0.00392 to 0.80944. The 118 passes used eight pixel shader variants.

| Selected surface | Draws | Dry pixel texture slots in order |
| --- | ---: | --- |
| Flat | 100,549 | Base |
| Flat with alpha test | 18,141 | Base |
| Bump | 6 | Base, normal |
| Classic parallax | 55,823 | Base, normal, height |
| Classic parallax with detail | 50,035 | Base, normal, height, detail, detail normal, correction |
| PN triangles with bump | 22,484 | Base, normal |
| PN triangles with detail | 3 | Base, normal, detail, detail normal, correction |
| First-person PN triangles | 11,672 | Base, normal |

The first-person third slot holds the rain texture. Omitting that slot for dry shading leaves 248 distinct images, 2,471 mip levels and 412,229,948 tight bytes. The 34,159 draws with active hull and domain shaders require a separate check of tessellated geometry. Preserve the existing coverage comparison while testing material inputs, then measure the alpha-test and tessellation changes separately.

For the first occurrence of each of 140 mesh keys, all 233,657 UV pairs were finite. The counts by influence were 114 single, 24 double and two triple. On 36 keys, 3,265 tangent pairs in total were non-finite or had a vector shorter than 0.000001. Three keys had at least one non-finite pair. The existing mesh key excludes these extra vertex channels, so the new cache must hold the original vertex block and distinguish its layout. Record repairs and retain the mesh normal where the tangent frame cannot be used.

The route and all 250 sampled files matched `bt12`. The strict input comparison failed on four of 24,448 rows, all skin digests on loading frames 197–198 and 202–203. The nine targeted plays between 1089 and 1183 matched the `et12` object, child, mesh, world and palette checks on 372 rigid and 706 skinned draws. This run did not reproduce the alternate in-play pose history. The sampled file match leaves those earlier failures open.

## Local Release iteration

On 14 December the private DX12 build replayed the GGX correction from `214816fd4` to `2f915f84d` in an isolated copy using the VS 2022 Release x64 compiler, librarian and linker commands from the build logs. Recompiling the changed translation unit took 1.44 seconds and updating the renderer library took 0.96 seconds. SHA-256 changed for the header, object and library. Both linkers then consumed the same updated inputs.

| Link | Seconds | Embedded shader check |
| --- | ---: | --- |
| Cold incremental, original revision | 91.69 | Original formula only |
| Warm incremental, corrected revision | 40.08 | Corrected formula only |
| Full LTCG, corrected revision | 81.70 | Corrected formula only |

The warm link recompiled six of 252,535 functions. These are individual link times. They exclude MSBuild scheduling, test queue time and game execution. Use incremental linking only for private iteration with verified source and toolchain provenance. Retain the normal Release build for qualification. Neither benchmark executable entered a capture.

## Animated material calibration

The first textured build `edce77ed3` retained the native rigid and skinned vertex streams, including their original draw ranges. A second stream supplies UVs, tangents and binormals from the full retained vertex block. Progressive draws can use only a subset. The producer pins the source block and its layout, validates the block on publication and zeros both tangent vectors on a bad row. The pixel shader uses the mesh normal where the basis degenerates. The model image cache retains every mip of each selected dry texture. PiP and main share staging until the frame fence retires.

The Release x64 executable SHA-256 was `bc551dbd998a318a697f26dedc3c48f049cc831c4ffd5fb10307ab81ad568a82`. The 255-play prefix `mo12` and 1,901-play stock walk `ms12` agreed on 262 route rows through play 251, all 68 common sample files and all 482 model bindings in those samples. Stock had 621 sampled bindings, 181 distinct sampled texture hashes and 152 geometry declarations across the run. The latter covered 251,430 rows with 3,406 repairs, including 14 non-finite rows. There were 137 distinct geometry hashes. Identical sanitized data can belong to distinct pinned source blocks.

Across seven stock views, hardware depth, IDs, issue receipts, sky and weather remained byte-identical to the neutral `bn12` control. All 1,064,306 animated pixels changed display RGB. No other pixel changed. The sampled material codes and flat gloss matched throughout. The direct-light check passed 399,196 positions with maximum error 0.000437. The route and nine compared marker streams matched `bn12`. The 59 previously identified skin rows still differed against `ea0`.

### Animated view rotation

The first calibration reduced the scene RGB error but made the average normal error slightly worse. The vertex shaders dot a world vector with each uploaded camera axis. The producer had supplied rows of the row-vector view matrix. It needed the columns for all three axes. This affected normals, tangents and the parallax eye. The [rigid](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_rigid.h) and [skinned](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_skin.h) uploads changed at `10465d747`. The projection and draw ranges stayed unchanged.

For comparison, retain pixels with an animated ID in the neutral capture and a foreground stencil in the full R4 pilot where absolute view-depth disagreement is at most `max(0.05, 0.002 × R4 depth)`. Hold those positions fixed across builds. Decode the two octahedral channels from [0,1] to [−1,1] before unfolding. The first private calculation omitted that conversion. The corrected decoder matched the [G-buffer reader](../../../tools/renderer_research/level_lighting/gbuffer.py) at all 66,049 positions on a 257 × 257 grid. Normal error is the mean of one minus the unit-vector dot product. Scene error is the mean absolute RGB difference after raising linear native scene values to the power 1/2.2.

The fixed set includes 275 of 11,265 rigid pixels, 33,178 of 35,074 skinned pixels and 625,261 of 1,017,967 first-person pixels. The totals mostly measure first-person shading. The correction predicted from the seven uncorrected views alone gave mean normal error 0.006548. Keep rigid coverage, cutouts, PN triangles and wet materials open.

### Link-mode controls

The first build of `10465d747` used a private incremental LTCG cache. It was cold. The linker reported compiling all 253,325 functions. SHA-256 was `9a59dae79981e45e8381a2fc48c963183029feabdb50d8f915134d0d96db6d96`.

The stock run `mr12` passed the seven sampled material and direct-light checks. The fixed-set normal error was 0.006565 and scene RGB error was 0.024268. All 621 sampled model rows and 343 sampled lighting chunks matched `ms12`. The **route comparison failed**. There were 238 changed view-matrix fields across 87 route rows. The strict comparison rejected 92 lighting summaries. There were 171 different first-person records. The rigid and skinned records agreed.

On the torch route `mt12`, 684 camera fields changed across 226 rows compared with `bt12`. The checker rejected 302 lighting summaries and sampled words at plays 759, 760, 800 and 2500. The material check also rejected all four samples. At 759 there were changes outside animated geometry in 3,895 accumulation pixels, 798 scene pixels and seven display pixels. At 760 object IDs changed. At 800 and 2500 first-person receipts changed. The direct calculation against the run's own inputs still passed at 1,029,534 positions, with maximum error 0.000455. This illustrates why an internally consistent result still needs a matched replay.

### Full Release replay and animated coverage

The regular Release x64 build of the same `10465d747` sources took 105.41 s. All 3,601 staged files matched. Executable SHA-256 was `5a7822ba0cb24be7e287afcebb115d8d6580552db11f8ba67ec6c10d1ad6e62d`. Both full routes recovered their original camera tracks and lighting inputs. On the stock route all 96 sampled files were byte-identical across link modes, even though the incremental run failed the whole-route check. This comparison does not isolate a compiler cause. Keep normal Release linking and full-route checks for qualification.

The [animated surface check](../../../tools/renderer_research/level_lighting/MODELS.md) at `b28915c6c` passed all seven stock views in `mf12` against `bn12`. All 621 bindings, 152 geometry declarations and 1,064,306 animated pixels were accounted for. The corrected view transform preserved depth, object IDs and receipts against the uncorrected `ms12`. The neutral, original and corrected cases used the same 658,714 eligible pixels against R4.

| Animated subset | Eligible pixels | Normal error before | Normal error after | Scene error before | Scene error after |
|---|---:|---:|---:|---:|---:|
| Rigid | 275 | 1.184698 | 0.060984 | 0.041524 | 0.065249 |
| Skinned | 33,178 | 1.711470 | 0.014044 | 0.027071 | 0.033296 |
| First person | 625,261 | 0.574523 | 0.006144 | 0.028195 | 0.023771 |
| All | 658,714 | 0.632043 | 0.006565 | 0.028144 | 0.024268 |

Normals improved in each subset. First-person pixels dominate the aggregate scene improvement. Scene error increased in the two world subsets. Neutral scene error was 0.270917 overall. The earlier 59 skin differences against `ea0` remain.

The torch capture `mu12` **failed** the strict comparison against `bt12` at plays 710, 712, 759, 760 and 800. Each of the five skin receipts differed on three draws belonging to object 8499. One changed its current and previous world transforms, two changed bone palettes. Every sampled object ID agreed. Hardware depth differed at seven pixels on 710 and ten on 712, all on skinned draw 45 (ID `0xc000002d`). The 328 differing gameplay skin rows cover plays 623–826 and 883–1006. Two more differed during loading against `bt12`. The observed difference remains open.

Separately, all 1,888 sampled bindings matched the independent animated pilot on object, child, mesh, mode and texture hashes, with maximum six-face hemisphere error below 0.000000005. These included 700 rigid, 1,124 skinned and 64 first-person draws. Direct-light checks passed 399,196 stock and 1,029,534 torch positions with maximum absolute errors 0.000437 and 0.000455. Matching these inputs does not resolve the pose failure. All 1,055 Python tests passed at `b28915c6c`.

### Animated alpha cutouts

A second uncut torch run (`mv12`, same executable as `mu12`) matched the full camera route and all 11 marker streams against `eb0`. All 18 views passed the material and deferred checks. The uncut neutral capture `bt12` again differed on two loading skin rows at device frames 202–203. The repeat did not reproduce the gameplay drift. Use `mv12` as a matched input for this specific comparison and retain `mu12` as a failed repeat.

On the first uncut run the two affected palettes had 18 and 44 bones. The first ten bones in each were unchanged in all five samples. Multiplying each changed 3 × 3 transform by the inverse of its counterpart showed a small rotation around Y. At play 710 the relative XZ entries were about −0.000059 for bone 10 and −0.000118 for bones 11 onward. The effect reversed sign at 759. This pattern narrows the animation investigation but does not identify a cause.

The deferred producer captures the live alpha threshold for each animated cutout draw. The shader tests the base sample at the original UV. The Release x64 build at `fbfd25412` verified 3,601 staged files and passed 595 C++ tests. Executable SHA-256 was `3f992003f8af062de26c06109fbcc6e722b90c9c9d7a830fd1443d3e7fe153c6`. The [cutout profile](../../../tools/renderer_research/level_lighting/MODELS.md) at `66107255c` rejected all 43 stock threshold words. The engine default 200/255 rounds to `3f48c8c9`. The pinned configuration loads 0.78431, observed as `3f48c88a`. The corrected check at `cdfa40ea1` accepts only the captured word and tests rejection of the default.

In the seven stock views (`mc12` against `mf12`), all 6,892 visible pixels from the transparent source were removed and exposed static geometry. No other ID changed. All retained depths, all receipts, sky and weather planes and every other pixel in the five shading planes agreed exactly. The direct calculation passed 398,984 sampled positions with maximum error 0.000437. The per-pixel structural and weather checks ran separately using the previous textured display as the colour control. Maximum transfer error was one display code. The original deferred comparison against the input-only run still requires identical geometry and applies to the uncut controls.

On the 6,873 changed positions with a foreground stencil in the full R4 pilot, the number within the earlier view-depth tolerance rose from 0 to 5,282. Mean absolute scene RGB error fell from 0.115073 to 0.031167, measured on that same set without a depth filter. Of the 6,892 changes, 6,106 were on play 800. No mixed-alpha texture appeared in the stock sample.

A separate physical D3D12 test used a 256 × 1 RGBA8 texture with every alpha code, a pixel-centred sample and the real model pixel helper. The first probe failed command-list close with an invalid texture copy destination. The second returned the correct pixels but failed debug warning 820 for a missing optimized clear value. Supplying the matching transparent black clear removed the warning. The unfiltered run passed all 1,536 pixels and reported zero faults. For thresholds 0.78431, 0, 1, 0.5 and 0.79, the numbers of surviving codes were 56, 256, 1, 128 and 54. The flat control kept all 256 codes at 0.78431.

The torch capture `md12` passed the 18-view cutout comparison against `mv12` with 122 threshold words. All 19,867 transparent pixels exposed static geometry. The one visible mixed-alpha pixel survived. Display RGB changed at 19,865 positions. Both routes needed the synthetic sweep to check the threshold boundary. The torch direct calculation passed 1,028,869 positions with maximum error 0.000455. The pixel, weather, input, action, lifetime and startup checks passed. All 1,074 Python tests across 13 suites passed at `cdfa40ea1`.

**Full replay still failed.** Compared with `mv12`, 41 rigid and 41 skin rows differed on plays 1255–1295, with 40 different rigid key rows on 1255–1294. There were no samples in that interval. Of 30 archived torch logs covering plays 1254–1296, 21 matched the `bt12` main-view skin records throughout, eight differed throughout and only `md12` exhibited this 41-row pattern. These captures span different engine builds. They do not measure the probability of a mismatch on a single build.

The same cutout executable repeated the full torch route in `me12`. All 250 sampled files and the route CSV were byte-identical to `md12`. All 11 marker streams agreed with the matched uncut run `mv12`. The two cutout runs differed on the same 41 unsampled plays identified above. The repeated files therefore give no evidence that animation was deterministic between samples.

### Animated PN triangles

At `bd2070313` the three animated modes with a live hull and domain shader carry the accepted draw's LOD and projection. The world path uses the view projection **without** the view transform. The first-person path uses the HUD projection, with its own near plane. The [shared patch shader](../../../ogsr_engine/Include/level_model_pn_shader.h) consumes view-space positions, uses power-of-two partitioning and keeps the original linear interpolation on exact edges. The [D3D12 binding](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_model_bind.h) selects the patch or triangle pipeline and input topology at each transition. Both pipeline states are owned and released together. This covers the dry PN variants. Height displacement and temporal jitter remain outside this check.

Release x64 took 115.04 s. All 3,602 staged files matched and 601 C++ tests passed. Executable SHA-256 was `89457b02b1018d1479f9c2ab9f282a191fe65676f4a8535cda7186ce0d2458c0`. The uncut stock samples contained 76 PN draws and the uncut torch samples contained 232. No sampled rigid PN pixel was visible in either set. Skinned PN accounted for 1,736 stock and 2,341 torch pixels. First-person PN accounted for 1,017,967 and 2,604,408 respectively. These are counts before tessellation.

The first two launches (`pn1`, `pn2`) failed **before renderer startup**. Both local dumps show the DirectInput system mouse creation call returning `DIERR_DEVICENOTREG` (`0x80040154`), then a null dereference at [Xr_input.cpp](../../../ogsr_engine/xr_3da/Xr_input.cpp#L81). The Release definition of [CHK_DX](../../../ogsr_engine/xrCore/xrDebug_macros.h#L43) evaluates the call without testing the result. Windows reported zero present pointing devices. Neither launch yielded renderer evidence. The disposable executable, configuration and prefetch hashes matched their originals after both attempts. Check for a pointing device before launching another replay and again after acquiring the shared lock.

### PN replay and R4 depth

After Windows reported a pointing device again, the unchanged executable completed both routes. The [offline gate](../../../tools/renderer_research/level_lighting/PN.md) at `de9280529` checked the LOD, derived patch factor, projection, draw order and affected pixels. Every world projection matched the lighting input bit for bit. Multiplying the camera rotation without translation by the HUD projection reproduced the first-person transform within the gate's bounds. The [capture report](../evidence/2026-12-14-n7-animated.json) includes the earlier material and cutout controls.

| Measurement | Stock `pn3` against `mc12` | Torch `pn4` against `me12` |
|---|---:|---:|
| Presentations retired | 2,297 | 2,947 |
| Matched playback lighting summaries | 2,151 | 2,801 |
| Sampled views | 7 | 18 |
| PN draws, including first-person | 76 | 232 |
| First-person draws at factor 7 | 20 | 64 |
| Changed IDs | 10,508 | 25,979 |
| Changed depth samples | 1,026,891 | 2,624,993 |
| Changed display pixels | 945,054 | 2,216,028 |

The camera routes, nine stock and eleven torch marker streams, geometry receipts, sky and weather matched their controls. No changed ID, depth, position, albedo, accumulation, scene or display value lay outside the union of the two PN masks. Both runs passed startup, lifetime and retirement checks. The torch route passed 34 action and 13 walk checks. All 1,112 Python tests passed across 13 suites.

**Effect on R4 agreement.** Keep all 10,508 stock positions where the object ID changed. All had R4 foreground stencil. Count agreement when packed view depth differs by at most the greater of 5 cm and 0.2% of R4 depth. The count rose from 804 to 4,171. Mean absolute depth error fell from 2.709 to 0.469 and mean normal error (one minus dot product) fell from 0.7004 to 0.5009. Mean absolute scene RGB error **rose** from 0.0730 to 0.0806 in encoded units. For 1,016,566 first-person positions retaining the same ID, scene error fell from 0.0631 to 0.0602.

In the five main views, R4 foreground at hardware depth up to 0.02 covered 3,682,511 positions. Native arms covered 1,027,072, of which 1,004,283 overlapped the R4 near range. The [arm collector](../../../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp#L1257) admits only the two registered hand slots. Other first-person geometry can occlude them in R4. The near range does not identify an object. Keep the coverage gap separate from patch arithmetic.

### Final dry lighting comparison

The final stock capture and R4 `pc` both covered 18,456,904 of 25,804,800 positions. Native alone covered 6,024,380, including 5,766,109 in the two full-rectangle PiP views. R4 alone covered 137,335. Both left 1,186,181 uncovered. The table uses the same depth criterion as above within the common foreground. A depth match alone does not establish matching object identity. Scene error compares unclamped native linear RGB raised to 1/2.2 with the R4 resolve tap. Albedo and gloss errors use byte units.

| Native class | All pixels | Depth matches | Exact material codes on matches | Mean normal error | Mean albedo error | Mean gloss error | Mean scene error |
|---|---:|---:|---:|---:|---:|---:|---:|
| Static and trees | 23,414,767 | 10,744,915 | 10,715,005 | 0.01180 | 5.524 | 0.358 | 0.03244 |
| Rigid | 4,373 | 275 | 272 | 0.06338 | 4.581 | 0.000 | 0.06558 |
| Skinned | 35,072 | 33,182 | 33,068 | 0.01425 | 2.109 | 0.351 | 0.03331 |
| Arms | 1,027,072 | 629,325 | 626,237 | 0.00507 | 1.863 | 0.345 | 0.01919 |

**Independent predictions.** The [direct-light check](../../../tools/renderer_research/level_lighting/DIRECT.md) evaluated 399,253 stock and 1,029,633 torch positions. Maximum absolute linear channel error was 0.000437 and 0.000455 respectively. For scene resolve, start with the recorded FP16 accumulated RGB. It already contains the material response. Add the independently sampled environment term and apply linear fog as in the [environment check](#environment-lighting-cubes). Exclude 25,130 and 67,182 cube-edge positions. Of the 374,123 and 962,451 remaining positions, none exceeded 0.001. Maximum error was 0.000962 on each route.

The 50 pre-cloud and post-cloud planes were byte-identical to `wa12` and `wb12`. The [weather highlight](#native-sky-and-moving-clouds) at play 80 retained linear red 1.4296875. Both PiP views on both routes retained linear red 1.05078125 at (1245,265), against a prediction of 1.05104 at play 250. Both highlights displayed as red 255. The phase review still needs the native transparent and bloom passes.

### Hardware patch controls and rollback

A separate hardware probe on the same adapter created the rigid and skinned triangle and patch pipelines, then alternated triangle, patch and triangle for each. The first attempt failed at creation of the additional synthetic pipeline with `0x80070057`. The probe specified all blend and depth defaults and matched the synthetic pixel input declaration to the complete domain output. Both changed together. The original failure does not isolate a cause.

On the repeat, shader reflection checked the stage interfaces. The probe paired the production hull and domain shaders with synthetic vertices and a position readback shader. On a 64 × 64 target, factor 1 covered 2,048 samples at depth 0.5. Input factor 7 covered 2,134, moved centre depth to 0.707928 and reproduced the entire output byte for byte on repeat. The skinned variant gave the same coverage and centre depth. The back-facing case covered zero pixels. An invalid corner normal disabled that rejection and covered 2,048. The D3D12 debug layer reported zero faults and zero discarded messages. The game replays ran with the debug layer off.

**Rollback.** Omit both `-level_light_inputs` and `-level_deferred` from the torch launch. With `bd2070313`, both `pn5` and `pn6` reproduced the archived `lo12` route and [all 142 sampled files](../evidence/2026-12-14-n7-unarmed.json) with aggregate SHA-256 `059efcfab1142752076e170a4e3763a11d9a561a7da7162be9fa03bfb331320c`. Both passed 34 action and 13 walk checks, retired all 2,947 presents and emitted no N7 lighting, material or weather markers.

The first run failed strict full-stream agreement. Skin differed on loading frames 217–218. Rigid, rigid-key and skin digests differed on every play from 1,335 through 1,383 inclusive, between sampled plays 800 and 1,769. The repeat matched all eleven streams. This demonstrates that the variation can occur with the deferred switches off. It leaves the trigger and object identity unresolved.
