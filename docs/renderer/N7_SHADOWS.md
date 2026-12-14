# N7 · Sun shadows

**Author — GPT-6.3 Astra (Codex) · 14 December 2026**

## Full R4 reference

The [capture record](evidence/2026-12-14-n7-sun-reference.json) covers the dry Cordon route at 2560 × 1440. This is the reference side of M2. The [first native comparison](#static-depth-comparison) covers ordinary and alpha-tested static geometry. Tree and dynamic submissions and the M3 omission and transform controls remain open.

Muse Spark 1.3 added a private observer to `render_sun::accumulate_cascade` on top of `bd2070313`. After each submitted list and before context release, the immediate context copied the rendered sun depth texture and recorded the fitted culling matrix and the matrix used for drawing. An unrendered cascade produced an error. The observer never issued copies from a shadow worker. The recorded context 9 is the immediate context. The shadow list contexts at play 250 were 1 through 6.

Both Release x64 launches used the same executable, route and settings. Use the [N0 inventory](N0_CORDON.md) with ordered R4 draws, level and pass inventory, stationary capture, draw offset 200, snapshots and bounds. Select attachment plays 80, 250, 251, 800 and 1775 with a 5120 MiB budget. At 250 and 251, PiP precedes main. The scope has its own sun pass with tight culling enabled. Extra planes restrict caster selection only on the applicable PiP views. The cascade fits use the full rays. Sun detail grass is off and two-sided shadows are on.

| Cascade | World span | Edge in pixels | Bias |
| --- | ---: | ---: | ---: |
| Near | 25 m | 2048 | −0.0000625 |
| Middle | 60 m | 2048 | −0.00015 |
| Far | 160 m | 1024 | −0.0004 |

Each run produced 21 distinct maps and 21 distinct transforms. All 16 float words of each culling matrix matched the drawing matrix, and the two independent runs agreed bit for bit. Each transform was finite, invertible and orthographic with horizontal and vertical basis lengths of 2 divided by the world span. At play 250 every available caster projection snapshot agreed with the corresponding recorded matrix.

All 66,060,288 D24S8 pixels matched byte for byte, including 60,237,866 below clear depth. Stencil was zero throughout. Each run also wrote 78 other attachments and two expected `velocity_unbound_pip` records. Fourteen other attachment hashes differed, all at play 80 on main, starting in the G-buffer. Exclude those planes from the shadow reference. All 5,591 ordered `R4CAST` rows, 19,195 snapshot rows and 7,542 level inventory rows matched. Tree inventory order varied with equal row multiplicities. Two layout entries exchanged enumeration order.

The [offline checker](../../tools/renderer_research/level_lighting/CASCADES.md) at `c129652d8` passed 22 tests and the paired captures. Despite the M1 label in the commit subject, this is M2 work by GLM 5.3 Flash. Require the exact format and extent on every role, ordered views and roles, matching device frames and jitter, and a valid hash before comparing depth. The level inventory pair and the dynamic inventory pair with `--require-matrices` both reported zero differences.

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

The [traversal record](evidence/2026-12-14-n7-sun-walk.json) includes a second private Release build. It runs the same walk once per playback view at one of two sites. The early site joins particle, bone and sector work after the static wait, before camera dynamic selection. The late site runs after the first-person work. Both used the same short route through play 251, including the two PiP samples. Both retired 651 presents and restored the four session file groups.

At play 250 compare multisets within each view and cascade. The static key includes visual, type and shader. Both orders found all 3,706 R4 keys and two additional leaves, visual 81 with shader 59 in both far maps. These are ordinary items using a tree shader. Keep them separate from the instance batches pending investigation. This is a membership check. Draw order, slide windows and actual depth require issued receipts and GPU copies.

| Dynamic comparison at 250 | Full R4 | Late | Early |
| --- | ---: | ---: | ---: |
| Rows | 510 | 498 | 498 |
| Matched to R4 by type, owner and model | 510 | 492 | 492 |
| Also matched all 16 world words | 510 | 459 | 459 |

The 18 R4-only items belong to owners 7634, 7646 and 7666. The six native-only items belong to 7660 and 7635. The two native orders agree on all 498 identities and 488 complete transforms. The other ten transform changes leave the total matches to R4 unchanged.

Keep the late site for the first static pass. It reproduced all 262 route rows and 68 sampled files through 251 from the longer late build. Across the two binaries, 30 of 295 shader group rows moved in the unsorted map iteration. The multisets agreed, including view and cascade. Moving the walk earlier changed six of those files, all rigid or skin receipts. Through 251 the two orders differed on one camera view summary, one tree summary, 74 rigid summaries, 74 rigid key summaries and 231 skin summaries. Both matched 97 of the 106 skinned camera worlds. Neither placement closes the dynamic gap. The short pair took 114.54 seconds of game time compared with 264.87 seconds for the earlier full pair with different instrumentation. This comparison guides diagnostic scheduling only.

## Static depth pipeline check

Muse Spark 1.3 implemented the [portable caster contract](../../ogsr_engine/Include/level_shadow.h), [targets](../../ogsr_engine/Layers/xrRenderDX10/r5_native_shadow_targets.h), [depth shaders](../../ogsr_engine/Include/level_shadow_shader.h) and [pipeline](../../ogsr_engine/Layers/xrRenderDX10/r5_native_shadow_pipeline.h). The coordinator reran the repository suite at `88c3a2edc`. All 618 cases passed, including 17 shadow cases. A rotated basis checks the lengths of columns 0 and 1 of the row-vector transform. The expected lengths are 2 divided by the cascade span. Measuring rows instead rejected all 21 real transforms.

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

The [first native run](evidence/2026-12-14-n7-sun-static.json) used Release x64 `72f145836`. Muse Spark 1.3 implemented the static pass, the CPU producer, the target lifetime and the [submission checker](../../tools/renderer_research/level_lighting/STATIC_CAST.md). Add `-level_sun` once to the M1 deferred route. The switch requires active sunlight on playback views, independent PiP cascades and map edges 2048, 2048 and 1024. The pass runs after geometry and before the lighting resolve. Lighting still ignores the depth maps.

The prefix produced 1,149 cascade records for 383 playback views. Sample main at plays 80, 250 and 251 and PiP at 250 and 251. All 15 transforms matched the R4 words. Native issued 9,392 static draws across those maps, including 9,158 alternate meshes, 85 regular opaque meshes and 149 regular alpha-tested meshes with UVs at byte 28. Each depth copy contains the low 24 bits in a little-endian 32-bit word. The upper byte was zero throughout.

At play 250, both R4 route files identify device frame 647. The checker originally looked up the R4 block by play number and failed. At `3437063da` it requires the route CSV and keeps the play number for the native directory. It passed 25 CPU tests and both recorded references. All 3,706 submissions matched in order, preserving gaps for the 1,359 tree batches. Independently deriving the six 16-word-per-draw files from the catalog, R4 ranges, selected shader pairs, live material bindings and alpha threshold produced identical bytes. The two unbatched tree-family leaves in the far cascades remain pending.

Full R4 covered 7,783,504 more texels across the 15 maps. Native covered no extra texels. Of 34,692,300 jointly covered samples, 13,076,608 matched D24 exactly, 578,315 stored a nearer native depth and 21,037,377 a farther one. The off-camera near PiP sample at (1884, 1186) matched code 13,861,866. Depth agreement alone cannot establish caster identity. Preserve this result as a baseline for adding trees and dynamic casters.

Against the late traversal pilot through 251, all 262 route rows, 23 common marker families and 68 pre-existing sampled files agreed. The no-import and parallax lifetime checks passed. All 651 presents retired and unload reported zero live resources. The debug layer was disabled for this run. The locked test took 60.56 seconds. It was queued before the live label update.
