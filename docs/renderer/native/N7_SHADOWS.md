# N7 · Sun shadows

**Author — GPT-6.3 Astra (Codex) · 15 December 2026**

## Full R4 reference

The [capture record](../evidence/2026-12-14-n7-sun-reference.json) covers the dry Cordon route at 2560 × 1440. This is the reference side of M2. The [first native comparison](#static-depth-comparison) covers ordinary and alpha-tested static geometry. The [tree comparison](#tree-depth-comparison) adds wind and alpha-tested branches. The [animated caster diagnostics](#animated-caster-diagnostics) include a failed lifetime check. The [loading experiment](#loading-traversal-and-animated-history) explains the missing crow draws. The [first full comparison](#full-animated-comparison) covers all 21 maps. See the [M2 result](#m2-result) for the corrected timing and repeat. The [M3 controls](#m3-result) detect omitted casters and incorrect GPU transforms.

Muse Spark 1.3 added a private observer to `render_sun::accumulate_cascade` on top of `bd2070313`. After each submitted list and before context release, the immediate context copied the rendered sun depth texture and recorded the fitted culling matrix and the matrix used for drawing. An unrendered cascade produced an error. The observer never issued copies from a shadow worker. The recorded context 9 is the immediate context. The shadow list contexts at play 250 were 1 through 6.

Both Release x64 launches used the same executable, route and settings. Use the [N0 inventory](N0_CORDON.md) with ordered R4 draws, level and pass inventory, stationary capture, draw offset 200, snapshots and bounds. Select attachment plays 80, 250, 251, 800 and 1775 with a 5120 MiB budget. At 250 and 251, PiP precedes main. The scope has its own sun pass with tight culling enabled. Extra planes restrict caster selection only on the applicable PiP views. The cascade fits use the full rays. Sun detail grass is off and two-sided shadows are on.

| Cascade | World span | Edge in pixels | Bias |
| --- | ---: | ---: | ---: |
| Near | 25 m | 2048 | −0.0000625 |
| Middle | 60 m | 2048 | −0.00015 |
| Far | 160 m | 1024 | −0.0004 |

Each run produced 21 distinct maps and 21 distinct transforms. All 16 float words of each culling matrix matched the drawing matrix, and the two independent runs agreed bit for bit. Each transform was finite, invertible and orthographic with horizontal and vertical basis lengths of 2 divided by the world span. At play 250 every available caster projection snapshot agreed with the corresponding recorded matrix.

All 66,060,288 D24S8 pixels matched byte for byte, including 60,237,866 below clear depth. Stencil was zero throughout. Each run also wrote 78 other attachments and two expected `velocity_unbound_pip` records. Fourteen other attachment hashes differed, all at play 80 on main, starting in the G-buffer. Exclude those planes from the shadow reference. All 5,591 ordered `R4CAST` rows, 19,195 snapshot rows and 7,542 level inventory rows matched. Tree inventory order varied with equal row multiplicities. Two layout entries exchanged enumeration order.

The [offline checker](../../../tools/renderer_research/level_lighting/CASCADES.md) at `c129652d8` passed 22 tests and the paired captures. Despite the M1 label in the commit subject, this is M2 work by GLM 5.3 Flash. Require the exact format and extent on every role, ordered views and roles, matching device frames and jitter, and a valid hash before comparing depth. The level inventory pair and the dynamic inventory pair with `--require-matrices` both reported zero differences.

## Off-screen caster selection

At play 250, device frame 647, the six R4 lists contain 5,583 submissions. Each near list ends with two accumulation draws. Each middle and far list ends with one. Exclude all eight from caster geometry. The remaining 5,575 comprise 3,706 static submissions, 1,359 instanced draws and 510 dynamic draws. The static total includes 442 progressive submissions. The dynamic inventory identifies the rows tagged `missing` by the static classifier.

| View | Cascade | Alternate | Regular | Instanced | Dynamic | Accumulation | Outside and absent | Of which alternate |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| PiP | 0 | 199 | 6 | 51 | 16 | 2 | 16 | 14 |
| PiP | 1 | 515 | 10 | 128 | 75 | 1 | 144 | 140 |
| PiP | 2 | 972 | 29 | 388 | 165 | 1 | 429 | 419 |
| Main | 0 | 234 | 5 | 89 | 18 | 2 | 20 | 19 |
| Main | 1 | 554 | 11 | 204 | 71 | 1 | 132 | 127 |
| Main | 2 | 1139 | 32 | 499 | 165 | 1 | 504 | 491 |

All 3,706 static ranges resolved against the level catalog, including the 442 selected progressive windows. They reference 1,218 distinct visuals. The 3,613 alternate draws use a position-only 12-byte layout. The other 93 use 32-byte layouts with the first texture coordinates at byte 28 (81 draws) or 24 (12 draws). None of these 93 had alternate geometry available. Every index was below the selected vertex count and every range fit its buffer. The largest exclusive end index was 1,048,575.

Count submissions per view and cascade, including repeated visuals. For each static submission, match the level visual index, type and shader to its header. Cross-check the available bounds snapshots. Test all eight box corners against the same view's camera view and projection matrices using row vectors. Require a common clip half-space with every corner at least 0.001 outside in clip coordinates. Separately test membership in the static camera list by visual index.

Of the static submissions, 1,820 were absent, 1,248 were outside and 1,245 satisfied both tests. Of those, 1,210 used alternate geometry. The same classification held on the earlier M1 capture without the shadow depth observer. Drawing the camera list alone would miss casters in every cascade.

**Diagnostic sample.** For each outside and absent alternate submission, read its indexed triangles from `level.geomx` and project into the corresponding shadow viewport. For triangles with all three depths inside (0, 1) and absolute doubled area above 16 square pixels, test the pixel containing the projected centroid. Keep in-bounds centres with each barycentric weight above 0.15. Compare the interpolated depth rounded to D24 against the recorded low 24 bits. The evidence includes matches within four codes, nearer and farther observations and sample coordinates. For example, PiP near visual 2875, ordinal 30, triangle 25 predicts 13,861,867 at (1884, 1186). R4 stored 13,861,866. Overlap and raster precision limit attribution. This diagnostic helps select omission candidates. It sets no acceptance tolerance and cannot establish pixel ownership.

## CPU traversal pilot

Muse Spark 1.3 added a private probe to the native deferred route. After the main graph's dynamic selection and first-person work for each playback view, call `r_sun.init()` and `r_sun.calculate()`. The latter fits the cascades and joins the three shadow graph walks. Read the graphs, restore the last cascade's chain mode and release the contexts. This test stopped before any shadow draw or accumulation call.

The two stock runs (`w7a`, `w7b`) matched on every one of 6,453 cascade records over 2,151 playback views, the 418 selected shader groups, all 96 sampled files and the lighting streams. Both retired 2,297 presents with zero remaining level targets. All 21 selected transforms matched full R4 bit for bit. No higher pass or priority contributed. At play 250 the six tree-batch counts matched R4. The middle and far graphs had four and two fewer dynamic items respectively in each view. Each far graph also held a single tree-shader leaf outside the instance batches.

**Effect on camera draws.** Against the M1 route `pn3`, all 96 sampled files had matching names and 88 matched byte for byte. The three changed skin streams differed only in current and previous world transforms. Bone palettes matched. Owners 8417, 8499 and 8485 changed at main plays 250 and 251, and 7628 at main play 1775. IDs and final colour matched throughout. All changed raster samples had ID `0xc0000008` (owner 8499). Two depth samples and one packed-position sample differed at 250. At 251 one depth, two position and one linear-scene sample differed. Across the route, 380 rigid digests, 990 skin digests and 179 lighting summaries differed. All sampled lighting words agreed.

For each of the 106 skinned camera draws at play 250, the combination of view, gameplay object and index count selected a single R4 dynamic record. Compare all 16 current world words. The M1 control matched 96 and the late walk matched 97, including the newly matching draw of owner 8417. Both full R4 references and the older capture `pc` gave the same result. This comparison covers camera transforms only.

## Traversal order

The [traversal record](../evidence/2026-12-14-n7-sun-walk.json) includes a second private Release build. It runs the same walk once per playback view at one of two sites. The early site joins particle, bone and sector work after the static wait, before camera dynamic selection. The late site runs after the first-person work. Both used the same short route through play 251, including the two PiP samples. Both retired 651 presents and restored the four session file groups.

At play 250 compare multisets within each view and cascade. The static key includes visual, type and shader. Both orders found all 3,706 R4 keys and two additional leaves, visual 81 with shader 59 in both far maps. These are ordinary items using a tree shader. Keep them separate from the instance batches pending investigation. This is a membership check. Draw order, slide windows and actual depth require issued receipts and GPU copies.

| Dynamic comparison at 250 | Full R4 | Late | Early |
| --- | ---: | ---: | ---: |
| Rows | 510 | 498 | 498 |
| Matched to R4 by type, owner and model | 510 | 492 | 492 |
| Also matched all 16 world words | 510 | 459 | 459 |

The 18 R4-only items belong to owners 7634, 7646 and 7666. The six native-only items belong to 7660 and 7635. The two native orders agree on all 498 identities and 488 complete transforms. The other ten transform changes leave the total matches to R4 unchanged.

Keep the late site for the first static pass. It reproduced all 262 route rows and 68 sampled files through 251 from the longer late build. Across the two binaries, 30 of 295 shader group rows moved in the unsorted map iteration. The multisets agreed, including view and cascade. Moving the walk earlier changed six of those files, all rigid or skin receipts. Through 251 the two orders differed on one camera view summary, one tree summary, 74 rigid summaries, 74 rigid key summaries and 231 skin summaries. Both matched 97 of the 106 skinned camera worlds. Neither placement closes the dynamic gap. The short pair took 114.54 seconds of game time compared with 264.87 seconds for the earlier full pair with different instrumentation. This comparison guides diagnostic scheduling only.

## Static depth pipeline check

Muse Spark 1.3 implemented the [portable caster contract](../../../ogsr_engine/Include/level_shadow.h), [targets](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_shadow_targets.h), [depth shaders](../../../ogsr_engine/Include/level_shadow_shader.h) and [pipeline](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_shadow_pipeline.h). The coordinator reran the repository suite at `88c3a2edc`. All 618 cases passed, including 17 shadow cases. A rotated basis checks the lengths of columns 0 and 1 of the row-vector transform. The expected lengths are 2 divided by the cascade span. Measuring rows instead rejected all 21 real transforms.

The private hardware check used the same pipeline and targets on adapter `10de:2204`. It compiled against the clockwise-front correction at `e44396eea`. One run exercised three D24 depth maps, first without sampling and then with lazy readback. The depth-plane footprints reported format 39 and pitches 8192, 8192 and 4096 bytes. Map after the submission fence and zero the unused high byte. Repeat the recording and compare every returned byte. Check rejection of reads before capture, after a fresh ensure, on the moved-from owner and after reset.

Both recordings passed on all three maps. Opaque triangles wrote in both windings. The UV24 and UV28 cutouts passed with alpha 255, discarded with alpha 100 and culled a reversed opaque-alpha triangle. Read the depth endpoints exactly as 0 and 16,777,215. The test used constant textures, so it checks pipeline setup, winding, thresholding and readback. It cannot establish UV accuracy on a varying texture. The queue reported zero warnings or worse and zero discarded messages. The lock wait took 0.051 seconds and the process took 0.584 seconds.

| Private probe artifact | SHA-256 |
| --- | --- |
| Source | `64b4c575267c3b910887f448b3c0d8d392c46456054171ab2566689c2043e5cd` |
| Executable | `d1818193e1d7f9f5c50aa0f7db2d2e0ec130def993380bf0e65323eac3b0b67d` |
| Log | `26fd3aaaf45d9d5eeb918b2e52132a7995ce296fce220bc5dcf948e088ca3065` |

## Independent tree reference

At play 250, split `TREEINV tree` by view and command context. Ordinals advance within a context across both views of the device frame. Later work can reuse the same context. Locate the complete ordered sequence of instanced base vertices, first indices and index counts from `LEVELINV cast` within each group. All six sequences matched uniquely at offset zero in contexts 0, 1 and 2. Use the context from the tree observer. The execution ordinal in the caster log has a separate meaning.

| View | Cascade | Batches | Progressive | Instances |
| --- | ---: | ---: | ---: | ---: |
| PiP | 0 | 51 | 33 | 123 |
| PiP | 1 | 128 | 98 | 328 |
| PiP | 2 | 388 | 329 | 1,253 |
| Main | 0 | 89 | 57 | 198 |
| Main | 1 | 204 | 162 | 529 |
| Main | 2 | 499 | 417 | 1,736 |

The two full R4 launches agreed on all 1,359 selected batches and their instance digests. Cross-check the 1,096 progressive windows and 263 full ranges against the catalog using the normal vertex and index buffer IDs, offsets and shader. Several visuals can share that key. The 4,167 ordered instances are covered by the per-batch FNV-1a 32-bit hash of the first 16 floats of each instance, excluding stride padding. The maximum batch size was 135. The CPU traversal matched all six batch and instance totals. Comparing the uploaded geometry and wind deformation remains separate.

## Static depth comparison

The [first native run](../evidence/2026-12-14-n7-sun-static.json) used Release x64 `72f145836`. Muse Spark 1.3 implemented the static pass, the CPU producer, the target lifetime and the [submission checker](../../../tools/renderer_research/level_lighting/STATIC_CAST.md). Add `-level_sun` once to the M1 deferred route. The switch requires active sunlight on playback views, independent PiP cascades and map edges 2048, 2048 and 1024. The pass runs after geometry and before the lighting resolve. Lighting still ignores the depth maps.

The prefix produced 1,149 cascade records for 383 playback views. Sample main at plays 80, 250 and 251 and PiP at 250 and 251. All 15 transforms matched the R4 words. Native issued 9,392 static draws across those maps, including 9,158 alternate meshes, 85 regular opaque meshes and 149 regular alpha-tested meshes with UVs at byte 28. Each depth copy contains the low 24 bits in a little-endian 32-bit word. The upper byte was zero throughout.

At play 250, both R4 route files identify device frame 647. The checker originally looked up the R4 block by play number and failed. At `3437063da` it requires the route CSV and keeps the play number for the native directory. It passed 25 CPU tests and both recorded references. All 3,706 submissions matched in order, preserving gaps for the 1,359 tree batches. Independently deriving the six 16-word-per-draw files from the catalog, R4 ranges, selected shader pairs, live material bindings and alpha threshold produced identical bytes. The two unbatched tree-family leaves in the far cascades remain pending.

Full R4 covered 7,783,504 more texels across the 15 maps. Native covered no extra texels. Of 34,692,300 jointly covered samples, 13,076,608 matched D24 exactly, 578,315 stored a nearer native depth and 21,037,377 a farther one. The off-camera near PiP sample at (1884, 1186) matched code 13,861,866. Depth agreement alone cannot establish caster identity. Preserve this result as a baseline for adding trees and dynamic casters.

Against the late traversal pilot through 251, all 262 route rows, 23 common marker families and 68 pre-existing sampled files agreed. The no-import and parallax lifetime checks passed. All 651 presents retired and unload reported zero live resources. The debug layer was disabled for this run. The locked test took 60.56 seconds. It was queued before the live label update.

## Tree integration build

At `31315f018`, the native sun walk interleaves static draws and instanced trees in each cascade. Each batch carries its selected visual, vertex and index ranges, progressive window and 16 floats per instance. The recorder writes the `.trees` receipt after the indexed draw and publishes it after the frame fence retires. The existing `.issued` file retains its static-only layout.

The two traversal pilots agree on 5,092 tree batches across the 21 sampled maps. At play 250 the six R4 lists contain 1,359 tree batches and 4,167 instances. The expected split is 692 moving trunk batches with 2,411 instances, 31 still batches with 32 instances and 636 alpha-tested branch batches with 1,724 instances. Compare the selected ranges, ordinals and instance hashes against the R4 inventory before using any depth difference to assess the wind calculation.

The live shadow element supplies the wind image through its vertex texture binding. The [wind lifetime profile](../../../tools/renderer_research/level_life/README.md) expects exactly one extra image after the parallax catalog. Its nine mip levels occupy 349,524 bytes after expansion to RGBA8. The active total is 1,036 images and 821,693,396 bytes. Earlier profiles retain their own counts.

Muse Spark 1.3 implemented the tree packet, scene collection, shaders and recording. Nemotron 3 Ultra added the lifetime profile. The stock C++ suite passed 625 tests, including 24 shadow tests. The test sources and portable headers stayed unchanged from `da59d43dd` through the integration commit. All 417 lighting tests and 96 lifetime tests passed from an archive of `31315f018`.

The private Release x64 static and tree builds share a presentation-only label overlay. The overlay uses the Segoe UI Semibold rasterizer adapted by Muse Spark 1.3 from Gemini 4 Hydrogen Medium’s Vulkan helper at `3335228d6`. The two executable SHA-256 values are `6d3a21bc6800887bff3572deff0cb042e058d7f3818e3f11109ccc07f7810730` and `3125e58a86f1be713fb02e7b569329544a5f4eba1c45c0fcf27019a0ae0b9998`. Removing the overlay restored all 3,608 and 3,610 staged files to their respective Git contents after line-ending normalization.

## Tree depth comparison

The [tree capture record](../evidence/2026-12-14-n7-sun-trees.json) pairs the full static-only run `z7b` with `t7b` on the same recorded inputs. Both reproduced the R4 route hash and all 21 cascade transforms. All 2,297 presents retired in each run, no scene import occurred, and unload released all targets. The in-game debug layer was disabled.

At play 250 all 3,706 static draws and 1,359 tree batches matched the independent R4 inventory in order. The tree comparison includes the selected ranges, window, batch size and the 32-bit hash of the instance bytes. Across all sampled maps the recorder issued 5,092 batches with 15,550 instances. The original 1,035 texture records stayed identical. Both hashes of the new wind image matched the independent decoded bytes at `072fee848fea0157`.

| Across 21 maps | Static only | Static and trees |
| --- | ---: | ---: |
| R4 alone covered | 9,810,793 | 231 |
| Native alone covered | 0 | 16 |
| Both covered | 50,427,073 | 60,237,635 |
| Identical D24 among shared coverage | 18,362,717 | 56,427,078 |
| Within four D24 codes, including identical | 19,731,645 | 60,182,513 |

Adding trees moved 40,478,023 texels nearer, including 9,810,578 previously clear texels. No depth moved farther. Animated casters still need their own comparison. Neither aggregate coverage nor close depths identify the caster responsible for an individual sample.

All 96 sampled camera files, all 6,453 sun summaries and all lighting and hands summaries matched the static baseline. Outside the sampled plays, 69 rigid summaries, 68 rigid key digests and 134 skin summaries differed in main views between plays 958 and 1150. Only digest fields differed. A repeat with the same tree executable and five additional sample plays matched every static-baseline actor summary and all 159 files shared with the first tree run. The two tree runs have different sample schedules. The cause of the earlier pose differences remains unresolved.

## Private presentation check

In the locked `z7b` game run the post-draw backbuffer witness matched a separate Win32 text rasterization byte for byte. The label at (8, 4) occupied 212 × 46 pixels with 423 intermediate-coverage pixels and 1,180 white pixels. The 15 common D24 maps matched the earlier unlabelled prefix exactly.

A hardware probe on adapter `10de:2204` created, reset and recreated three tree and ten animated shadow pipelines. Its first metadata check omitted the literal `label=` prefix and failed despite a matching pixel witness. After correcting that expectation, the probe verified the full target around the label, repeated the cached draw and checked the pixels at 2560 × 1440 and 1280 × 720. The half-size box at (4, 2) measured 106 × 23. Both runs reported zero debug faults and zero discarded messages. The probe did not draw animated casters. The next exported preview still needs both playback checks.

## Animated caster diagnostics

The [animated shadow record](../evidence/2026-12-14-n7-sun-models.json) compares depth before filtering. The model path follows each cascade’s own pass-0 matrix list after the interleaved static and tree draws. A rigid draw uses the current single-bone world transform. A skinned draw uses its object transform and current bone palette. The caster pass reads the selected mesh’s positions and UVs, its complete index buffer and the selected index window. Alpha-tested draws bind the actual stage-0 image and threshold. No camera visibility test supplies the caster list.

Muse Spark 1.3 implemented mesh and transform checks at `effb33ed1` and `d4b757351`, model pipelines at `b726187d5`, recording and retirement at `24bd6f284` and `2196a3b0f`, and the scene producer at `edc250d29`. All 648 stock CPU tests passed at `24bd6f284`. MSVC accepted the integrated renderer sources. The Release build matched 3,615 tracked input files before and after the temporary presentation overlay.

**Rejected prefix `a7a`.** The run retired 651 of 651 presents and restored the session. The lifetime checker reported 708 targets at both unload and shutdown. Idle drain had kept the shared shadow model cache, and the counter added it once per slot. With three slots and two buffers per mesh, 708 represented 118 retained meshes. The fix at `9f1f6fe1e` resets the pass on successful idle drain and counts shared buffers once. Keep the failed run as diagnostic evidence only.

All 68 sampled camera files matched the tree-only prefix. Two skin digests differed on loading frames 52 and 53. All 1,149 sun summaries matched. At play 250 the [tree checker](../../../tools/renderer_research/level_lighting/TREE_CAST.md) at `499665a3b` matched both R4 captures across 3,706 static draws, 1,359 tree batches and 4,167 ordered instances. Each of the 15 sampled maps retained its static and tree receipts and exact R4 cascade matrix.

Across those maps, 1,248 animated draws included 715 skinned draws and 83 cutouts. Adding them moved 2,652 depth samples nearer and none farther. Of the changed samples, 2,593 moved closer to the R4 value and 59 moved away. No near-map value changed. R4-only coverage fell from 226 to 27 and native-only coverage grew from 11 to 14. Among 42,475,777 jointly covered texels, 38,786 differed by more than four D24 codes. Matching coverage alone cannot establish matching depth.

At play 250 all 498 issued dynamic records matched the late traversal pilot by view, cascade, type, owner, model and object transform. Full R4 issued 510. Comparing multisets, 492 matched through the index range, 478 also matched the LOD word, 459 also matched all 16 object-world words and 416 also matched the submission ordinal. All 18 R4-only and six native-only records were crow components. [Crow flight](../../../ogsr_engine/xrGame/ai/crow/ai_crow.cpp) advances on render traversal or on a scheduled update when a crow has not recently rendered. The reference random streams alone do not guarantee identical flight paths.

## Loading traversal and animated history

The corrected build at `b8d14036c` combined two Muse Spark 1.3 changes. The idle drain releases the shared shadow model cache and counts it once across all slots (`9f1f6fe1e`). Immutable meshes and textures still undergo full validation on publication and first GPU registration. Three per-view checks now use `validatePublished` to validate draw ranges, metadata, bones and transforms without hashing the same assets on every draw. All 651 stock CPU tests passed.

The [paired diagnostic](../evidence/2026-12-14-n7-sun-models.json) used one executable for both runs. With the loading traversal off (`a7b`), all 128 sampled files and 1,149 cascade summaries matched the rejected prefix. The run retired 651 of 651 presents and the target count reached zero. Runtime fell from 126.59 to 61.22 seconds. The medians for main alone and paired views fell from 215.74 and 364.83 ms to 59.70 and 98.39 ms. These figures include the diagnostic workload.

With the traversal on (`a7c`), device frame 29 retained its boot exception. On every main view from 30 through 396 the renderer fitted the sun cascades and built the CPU graphs once, restored the chain and released the contexts. All 367 walks were active. The renderer published no loading shadow packets and issued no loading shadow draws. The replay, route and executable hashes matched the off run.

| Play 250 across six lists | Walk off | Walk on | Full R4 |
| --- | ---: | ---: | ---: |
| Animated draws | 498 | 510 | 510 |
| Matching identity and index range | 492 | 510 | 510 |
| Also matching LOD word | 478 | 506 | 510 |
| Also matching world and ordinal | 416 | 500 | 510 |
| Exact skinned camera worlds | 97 | 102 | 106 |

All crow membership differences disappeared. Across the 15 sampled maps, adding the animated casters to the tree baseline moved 3,169 depths nearer and none farther. Of those changes 3,167 reduced the absolute error against R4 and two increased it. All 15 static receipts and all 15 tree receipts were unchanged.

**Camera effect.** The two loading modes differed in 41 of 68 camera files and in four loading light digests. Against the repeatable R4 G-buffer at plays 250 and 251, 747 native camera depth pixels changed. Absolute D24-normalized distance decreased for 359 and increased for 388. The largest change between native runs was 0.000000716. Four packed view depths changed, three toward R4. Play 80 is excluded from that comparison because the two R4 camera captures differed. The traversal restores reference caster selection, with no general camera pixel improvement claimed.

**Remaining animated differences.** At play 250 the two R4 captures agree. Each of the ten differing object transforms for owners 7561 and 7567 equals a camera draw transform for that same owner and view in its own renderer. The four differing LOD words occur within these ten draws. The same owners account for all four unmatched skinned camera worlds. This locates an input difference before shadow projection. The cause of the pose difference remains open.

## Full animated comparison

Muse Spark 1.3 restricted the [unbatched tree exception](../../../ogsr_engine/Include/level_shadow_layout.h) at `628b8c342`. The unbatched item uses an alpha-tested tree shader on an ordinary mesh. Its stride-32 declaration has COLOR0 at byte 24 and TEXCOORD0 at byte 28. It lacks COLOR1 and COLOR2 required by the instance transform. Both R4 inventories omit the matching range at play 250. An input-layout failure before indexed submission explains this observation in the source, though neither capture recorded a layout HRESULT. Only the exact shader, catalog, geometry and layout signature can remain pending. A different unbatched tree combination rejects the view.

The loading walk landed at `1e8ab6d3b`. The Release x64 build and 668 stock CPU tests used the same Git tree, `1b1646f172397f8d9e0765fd1e99d2f07cee6abe`. The commit message changed after staging. All 3,616 staged files matched the final revision. The clean executable SHA-256 was `d70eedaaccfb7189427950a4ffe1541177c218e397be42b89b18eacc22ccb98c`. The private game build added only the operator label.

Run the M1 stock route with `-level_sun` in addition to the native deferred switches and keep sun sharing off. Use the same plays and view order as the [R4 reference](#full-r4-reference). The [wind profile](../../../tools/renderer_research/level_life/README.md) requires 1,036 images and 821,693,396 bytes. The `a7d` run retired all 2,297 presents with no imported world, used at most 7,262,720 arena bytes and released all level targets. It emitted 6,453 cascade summaries across 2,151 playback views. All 128 common files and 1,131 summaries through play 251 matched the shorter `a7c` run. The two replay inputs diverge after that comparison window.

At the seven sampled views the renderer issued 13,435 static draws, 5,092 tree batches with 15,550 instances and 1,808 animated draws. These include 1,053 skinned and 127 alpha-tested animated draws. The six pending items are reported separately. Against the tree-only run every static and tree receipt matched. Animated draws changed 4,206 texels, all nearer. Of those, 4,204 approached the reference and 4,135 reached the exact R4 code.

| Full stock depth comparison | Texels |
| --- | ---: |
| Inspected | 66,060,288 |
| R4 alone covered | 32 |
| Native alone covered | 16 |
| Shared coverage | 60,237,834 |
| Identical on shared coverage | 56,431,213 |
| Different by one to four codes | 3,755,435 |
| Different by more than four codes | 51,186 |
| Different by more than 65,536 codes | 451 |

Use the [depth checker](../../../tools/renderer_research/level_lighting/SUN_DEPTH.md) at `ea92c238d` with the [reference pins](../evidence/2026-12-14-n7-sun-reference.json) and each R4 capture. Both comparisons returned `compared` with `depth_equal=false`. All 21 native matrices matched word for word. An independent calculation agreed on each native SHA-256, coverage, signed depth counts and maximum absolute error. Four codes is a reporting bin. The maximum shared delta was 5,860,858 codes. The R4 repeat itself was exact.

For play 250 use the [static](../../../tools/renderer_research/level_lighting/STATIC_CAST.md), [tree](../../../tools/renderer_research/level_lighting/TREE_CAST.md) and [animated](../../../tools/renderer_research/level_lighting/MODEL_CAST.md) checkers with the R4 route and inventory, plus the native log for the animated check. Both references matched 3,706 static draws, 1,359 tree batches, 4,167 instances and all 510 ordered animated identities and index ranges. The animated checker at `008b5c092` returned `invalid` for `a7d`. Four LOD words and ten object transforms differed. Its cumulative ordinal check includes those fields, so only 500 records matched through every field. The independent order check matched 510.

The [animated evidence](../evidence/2026-12-14-n7-sun-models.json) includes a repeat of the alternate-geometry centroid calculation against the fully populated native maps. PiP had 5, 106 and 103 predictions matching both renderers exactly in near, middle and far order. Main had 9, 67 and 105. The PiP near sample at (1884, 1186) still read 13,861,866 on both sides. The independent camera exclusion and receipt checks establish selection. Pixel ownership needs the separate M3 controls.

All 1,249 Python tests passed at `ea92c238d` across 13 suites, including 493 lighting and 96 lifetime cases. Muse Spark 1.3 wrote the static, tree, animated and native D24 comparison tools. The real replay results above are separate from synthetic test success.

## Selection and pose timing

The [timing experiment](../evidence/2026-12-14-n7-sun-models.json) separated two decisions. The shadow graph selects objects and stores object transforms. Reading a selected skeleton supplies the current animation pose. The correct time for selection can be too early to read the pose.

In a private prefix through play 251 (`e7a`), the renderer waited for static geometry, particles, bones and sector updates, then moved the entire sun walk ahead of the dynamic camera pass. Compared with the late prefix (`a7c`), this restored all 510 ordered R4 animated records at play 250, including the LOD words and world matrices. All 106 skinned camera worlds matched the three captures. The only six camera files that changed were rigid and skin receipts. No sampled camera pixel changed.

The draw inventory alone missed a regression. At plays 250 and 251, the pose check joined each shadow draw to a unique camera draw in the same view by owner, mesh name hash and child. Skinned draws also had to agree on influence and palette counts. The check compared every current and previous palette word or rigid transform. A pose equal to both counted as current.

| Linked draws at 250 and 251 | Current in late run | Current in early run | Previous only in early run |
| --- | ---: | ---: | ---: |
| PiP skinned | 118 | 50 | 68 |
| PiP rigid | 36 | 30 | 6 |
| Main skinned | 230 | 230 | 0 |
| Main rigid | 134 | 134 | 0 |

Moving both operations early brought 70 D24 values closer to R4 and moved 899 farther away. All 899 regressions were in PiP. This ruled out using the early graph’s pose data as the baseline.

### What the full replay must show

The final comparison checks three things separately.

* **Selection.** The R4 inventory at play 250 fixes the six ordered caster lists and their matrix and LOD words. Static and tree receipts must also stay byte-identical to the late run on every sampled map.
* **Animation.** Across all seven sampled views in the late run, the same join found 604 skinned and 306 rigid shadow draws with a unique camera match. Compare their current pose words independently of the object transform check. Off-screen draws need no camera match.
* **Depth.** Compare every native texel with each archived R4 capture. Report one-sided coverage, exact matches on shared coverage and the residual distribution. A depth difference remains visible in the report even if the inventories agree.

## M2 result

**The native renderer reproduced the ordered R4 caster inventory at play 250 and compared all 21 depth maps.** Depth still differs from R4. These shadow maps have no effect on the deferred receiver yet.

At `e5b8c63ea`, Muse Spark 1.3 split [sun graph preparation](../../../ogsr_engine/Layers/xrRenderPC_R4/level_shadow_bridge.h) from [pose capture](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp). After static traversal, the main thread waits for particles, bones and sector updates. It calculates the cascades once before dynamic camera work. On playback a local owner holds the three contexts until the camera and hands finish. The walk uses the stored object matrices and LOD inputs, then reads the current bone transforms and skin palettes. Cleanup restores the cascade chain and releases the contexts. Unarmed views acquire no contexts. Loading views release theirs immediately after calculation.

The [final capture record](../evidence/2026-12-14-n7-sun-models.json) identifies `a7e` as the positive run. At device frame 647 both R4 captures matched the following native submissions across PiP and main.

| Play 250 | Matched |
| --- | ---: |
| Static draws | 3,706 |
| Interleaved tree batches | 1,359 |
| Ordered tree instances | 4,167 |
| Animated draws through identity, range, LOD, matrix and ordinal | 510 |
| Skinned camera world matrices against three captures | 106 |

Of those static draws, [1,245 were outside the camera and absent from its draw list](#off-screen-caster-selection), including 1,210 alternate draws. All six lists had alternate-geometry sample points matching both depth maps exactly. These checks show that the shadow walk includes off-screen casters. Overlap still limits attribution of an individual pixel to a single draw.

Across all 21 maps, static draws comprised 13,087 alternate, 129 regular opaque and 219 regular cutouts. The 5,092 tree batches included 2,375 alpha-tested branch batches with 6,416 instances. Of 1,808 animated draws, 1,053 used skinning and 127 used alpha testing. All 604 linked palettes and 306 linked rigid transforms matched the current camera pose. The six unbatched items with the proven non-submission signature stayed outside the draw count.

Against `a7d`, the static and tree receipts and all 6,453 sun summaries matched. Six sampled camera receipts changed, with no change to any sampled camera pixel. Unsampled camera history still matters. For example, main selection counts differed at play 1430. The comparison with `e7a` confirmed that all 899 PiP depth regressions moved back toward R4. Relative to `a7d`, 70 texels improved and none worsened. Against the tree-only run, adding animated casters changed 4,204 texels. All improved, 4,203 matched R4 exactly and the last was within four codes.

| Final D24 comparison against either R4 capture | Texels |
| --- | ---: |
| Inspected | 66,060,288 |
| R4 alone covered | 32 |
| Native alone covered | 16 |
| Shared coverage | 60,237,834 |
| Identical on shared coverage | 56,431,281 |
| Different by one to four codes | 3,755,436 |
| Different by more than four codes | 51,117 |
| Different by more than 65,536 codes | 451 |

All 21 transforms matched exactly. The largest shared difference was 5,860,858 D24 codes on the main middle cascade at play 251. Both comparisons returned `compared` with `depth_equal=false`. The stage measures depth before filtering. Keep these residuals separate from the M3 omission and wrong-transform controls.

**Repeat and build checks.** The independent native repeat `a7f` matched all 180 sampled files byte for byte, including 96 camera files, 63 draw receipts and 21 D24 planes. All 6,453 sun summaries and every compared rigid, skin, hands and lighting marker matched. Each run retired all 2,297 presents, used at most 7,262,720 arena bytes, passed the no-import and wind lifetime checks, released all targets and restored the session. Both private test labels matched the independent rasterization. The documented offline commands reproduced all eight reports for `a7e` against the two R4 captures.

The two hardware runs used a private labeled Release executable. The separate Release x64 qualification build omitted the overlay. The staged sources matched all 3,616 tracked inputs before and after qualification. The isolated stock C++ suite passed 668 tests. The 1,249 Python tests used the same validators as the final runs.

### Reproduce the comparison

Use Python 3.11 with NumPy from the repository root. Set `$nativeDump` to the live capture root containing the five play directories. Supply the corresponding native log and route, and the log, route and attachment directory for one R4 reference. Run again with the second R4 reference and a separate output directory. Both route files must cover the same recording.

```powershell
$tools = 'tools/renderer_research/level_lighting'
$pins = 'docs/renderer/evidence/2026-12-14-n7-sun-reference.json'
$inventory = @('--dump', $nativeDump, '--play', '250', '--reference', $r4Log, '--route', $r4Route)
foreach ($kind in 'static', 'tree', 'model') {
    $extra = @()
    if ($kind -eq 'model') { $extra = @('--log', $nativeLog) }
    py -3.11 -B "$tools/${kind}_cast.py" @inventory @extra --output "$out/$kind.json"
    if ($LASTEXITCODE) { throw "$kind inventory failed" }
}
py -3.11 -B "$tools/sun_depth.py" --dump $nativeDump --log $nativeLog --route $nativeRoute `
    --reference $r4Dump --pins $pins --output "$out/depth.json"
if ($LASTEXITCODE) { throw 'Depth comparison failed' }
(Get-Content "$out/depth.json" -Raw | ConvertFrom-Json).sums
```

The inventory checks use the R4 device frame mapped from play 250. They cover six ordered lists. The depth check uses the native route, validates the matrix words and compares all 21 planes. Inspect the reported counts even when the process exits successfully. Keep the two reference captures, the positive native run and their hashes together. Reuse a positive only after verifying the build, inputs, settings, route, view order and plane hashes.

## M3 result

**The depth comparison rejected six real GPU faults at play 250.** Each run changed one map. A separate check identified the intended fault from the depth samples and issued draws. The [measurement record](../evidence/2026-12-15-n7-sun-controls.json) includes the draw keys, depth witnesses, per-file hashes, route checks and timings.

### Omitted casters

Each omission skipped one indexed draw at submission. The selected stream and all later ordinals stayed intact. The issued list lost precisely the skipped record and the other 17 lists stayed identical. Every changed depth became farther from the light.

| Control selector | Omitted draw | Changed texels | Became clear | Previously exact against both R4 captures |
| --- | --- | ---: | ---: | ---: |
| `static:pip:0:30` | Visual 2875, off-camera alternate mesh | 197,635 | 80,347 | 197,634 |
| `model:main:1:815` | Object 7561, child 0, 60-bone palette | 15 | 0 | 15 |
| `tree:main:2:1549` | Visual 10756, 51 alpha-tested branch instances | 149,768 | 0 | 140,892 |

The [M2 centroid candidate](#off-screen-caster-selection) at PiP (1884, 1186) changed from 13,861,866 on both renderers to clear (16,777,215). This establishes that the selected alternate draw supplied the winning depth. Removing the skinned draw exposed other geometry at all 15 texels. A coverage-only comparison would miss that fault.

### Incorrect shadow transforms

Three independent launches shifted the bound static transform right by 16 texels. All CPU matrix words and issued records stayed unchanged. The blind check rejected the depth changes alone. For an independent measurement, compare changed, nonclear candidate pixels to baseline pixels at 65 horizontal offsets from −32 through +32. Use the same interior for every candidate, excluding 32 columns at either side and the outer rows. The strongest match was +16 on all three maps.

| Control selector | Changed | Nearer | Farther | Exact matches at +16 | Best other offset count |
| --- | ---: | ---: | ---: | ---: | ---: |
| `matrix:main:0:0` | 1,486,787 | 70,138 | 1,416,649 | 1,265,981 | 698 |
| `matrix:pip:1:0` | 1,259,110 | 97,213 | 1,161,897 | 994,455 | 49 |
| `matrix:pip:2:0` | 276,712 | 38,526 | 238,186 | 180,090 | 1 |

### Isolation and precision

The two full positives matched on 180 files, 6,453 sun summaries and all 1,911 route rows. The first also matched the M2 positive on all 180 files. All eight comparison reports against the archived R4 pair reproduced byte for byte. The [M2 residuals](#m2-result) remain, including 51,117 jointly covered texels differing by more than four codes. The M3 equality check compares same-build native runs exactly. It does not use a four-code tolerance.

The shortened positive matched the full run through play 251 on 262 route rows, 1,131 sun summaries and all 128 shared files. Each negative matched that positive on 265 route rows and 1,149 sun summaries through exit. Only the target D24 plane and, for omissions, one receipt changed. All 68 camera files stayed identical in each run, including FP16 accumulation and scene colour. At play 250 the main sky red channel at (1368, 9) retained 1.380859375, and PiP foreground red at (1245, 265) retained 1.05078125. Both displayed as SDR code 255. This preserves measurable headroom. The receiver still uses unshadowed direct light. The [N7 lighting check](../../DX12_NATIVE_PLAN.md#n7-lighting) still needs bloom, transparent composition and a deliberate clamp control.

All nine runs passed startup, label, session restoration and wind lifetime checks. Each full run retired 2,297 presents and each short run retired 651. D3D11On12 remained loaded on the hybrid path. The full positives took 146.93 and 151.76 seconds. The short positive took 64.94 seconds, and all six fault runs together took 368.53 seconds. Lock waits are separate. The stock Release x64 build without the private label and control define passed, as did 668 stock C++ and 1,265 Python tests.

### Reproduce the controls

Use renderer `b879b7411` and tools through `ef00e6112` on `dx12-native-level`. Enable `OGSR_N7_SHADOW_CONTROLS` only for the private labeled Release build of `r5_device.cpp`. The stock build excludes the selector. Keep the M2 Cordon inputs and launch flags, including `-level_sun`, 2560 × 1440, independent cascades and the wind profile. Use the [shared test lock](../../DX12_NATIVE_PLAN.md#t3-test-mutex) separately for each launch. Give every run a fresh dump root.

1. Unset `OGSR_N7_SHADOW_CONTROL` for the full-route positive. Repeat the [M2 comparisons](#reproduce-the-comparison) against both archived references.
2. With the variable still unset, validate the prefix on the same binary. Use the stock replay through `action wpn_zoom down`, followed by `wait 1320`, `marker seg_end`, `action wpn_zoom up`, `wait 20`, and `quit` on individual lines. Use LF including the final newline. The replay SHA-256 is `4856f1784949fb1b368e2f15eafb7d50e3203cee655f17d180b9c7d72fcc1f0d`. Sample 80, 250 and 251. If the prefix differs through the last sample, run the full route for the controls.
3. Set the environment variable to one selector from the tables per process. The renderer applies it only at sampled play 250. For the matrix runs the final zero is a placeholder. Static draws add `32 / edge` to row-major transform word 12 at b0 binding. Trees and models retain their transforms. Both views render every time.
4. Use the [paired checker](../../../tools/renderer_research/level_lighting/SUN_CONTROL.md) below for each capture. Inspect the named depth failure even if the receipt also failed. Compare every other sampled file independently. Unset the variable and repeat the full route for the final positive.

```powershell
$check = 'tools/renderer_research/level_lighting/sun_control.py'
$pair = @('--baseline', $prefixPositive, '--dump', $negative)
py -3.11 -B $check @pair --output "$out/blind.json"
if ($LASTEXITCODE -ne 1) { throw 'Expected a rejected control' }
$blind = Get-Content "$out/blind.json" -Raw | ConvertFrom-Json
if ($blind.failures.code -notcontains 'depth_changed') { throw 'Missing depth evidence' }
py -3.11 -B $check @pair --expect $selector --output "$out/diagnosis.json"
if ($LASTEXITCODE) { throw 'Control did not match the intended fault' }
py -3.11 -B $check --baseline $fullPositive --dump $repeat --output "$out/repeat.json"
if ($LASTEXITCODE) { throw 'Full positive repeat differed at play 250' }
```
