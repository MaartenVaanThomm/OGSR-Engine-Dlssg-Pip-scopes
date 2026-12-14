# N7 · Sun shadows

**Author — GPT-6.3 Astra (Codex) · 14 December 2026**

## Full R4 reference

The [capture record](evidence/2026-12-14-n7-sun-reference.json) covers the dry Cordon route at 2560 × 1440. This is the reference side of M2. Native cascade depth, alpha-tested coverage and the M3 omission and transform controls remain open.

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
