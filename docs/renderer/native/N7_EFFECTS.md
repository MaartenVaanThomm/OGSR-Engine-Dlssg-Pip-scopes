# N7 · Sun receivers and effects

**Author — GPT-6.3 Astra (Codex) · 15 December 2026**

## Reference and scope

M4 starts with the [independently drawn shadow maps](N7_SHADOWS.md#m2-result) and [fault controls](N7_SHADOWS.md#m3-result). The observations here cover the dry Cordon replay at 2560 × 1440. Main plays are 80, 250, 251, 800 and 1775. PiP also renders at 250 and 251. Read the [M4 acceptance criteria](../../DX12_NATIVE_PLAN.md#n7), including the equipped first-person model, and the [highlight requirement](../../DX12_NATIVE_PLAN.md#n7-lighting) separately from the input measurements below.

### Where sunlight lands

The [receiver reference](../evidence/2026-12-15-n7-receiver-reference.json) records two new R4 runs on the M3 baseline. MAI Code 2 (GitHub Copilot) instrumented the real cascade accumulation matrices and captured each FP16 accumulator after its deferred list executed on the immediate context. The two runs had identical routes, all 21 matching accumulator hashes and the same 21 shadow depths as both earlier M2 references. Seven other attachments differed between the new runs, all at play 80, beginning at the TAA history input and continuing through display. The two unbound PiP velocity slots per run remain explicit.

For each view, compare the first accumulator with zero and subsequent accumulators with the previous cascade. A changed pixel identifies a contribution. An unchanged pixel can have zero lighting or an increment too small to change a half, so it cannot identify a missing draw.

| Diagnostic on the R4 captures | Pixels |
| --- | ---: |
| Changed across the three steps, summed over seven views | 1,541,373 |
| Different cascade using packed position depth | 284 |
| Different cascade using hardware depth | 39 |
| Fully shadowed prediction among 1,541,334 matching selections | 0 |
| Fully shadowed prediction after removing the comparison offset | 21,254 |

The diagnostic tests the camera point against the first two clip volumes in order, then uses the far cascade. Hardware depth gives the better estimate of volume coverage. Shadow lookup uses the separately reconstructed packed surface, corrected for R4 jitter and shifted by 0.015 along its normal. The projection uses the actual R4 receiver matrix. Apply the comparison offset in texels, use the far border and fade, then check whether an observed contribution would have received zero visibility. This one-sided check cannot detect every false positive, measure the magnitude of the final light or establish shading parity. The 39 selection differences remain visible in the result.

### Native receiver pilot

The [receiver pilot](../evidence/2026-12-15-n7-receiver-pilot.json) used the same route and sampling as the M3 positives. Release x64 required splitting the long shader source into adjacent literals. The joined HLSL was byte-identical. The tested header matches `9ddb27ee9`. The only other private change to `6a1371f36` was the post-capture test label. The wallmark switch was off.

All 21 native shadow lookup matrices matched the captured R4 words. The largest absolute difference between a recorded volume matrix and the inverse camera view times the recorded caster transform was below 0.000001. The 21 D24 maps stayed byte-identical to M3. So did all other sampled files except the seven sets of accumulation, scene and display planes. Removing the new receiver rows left all 46,087 level log rows unchanged.

At every 67th foreground pixel and every 31st animated pixel, the CPU check reconstructed the sun and local terms separately. It sampled four neighbouring D24 codes using the recorded projection, comparison offset and border rule. It applied the linearized visibility only to the sun. The comparison used the union of both pixel sets.

| Check | Short replay | Full replay |
| --- | ---: | ---: |
| Sampled views | 5 | 7 |
| Distinct positions checked | 281,243 | 399,269 |
| Largest absolute RGB error, rounded | 0.000824 | 0.000945 |
| Positions over 0.001 | 0 | 0 |
| Accumulation pixels changed from M3 | 10,361,802 | 14,027,478 |
| Increased accumulation components | 0 | 0 |
| Game time in seconds | 61.62 | 144.39 |

All 128 files from the short replay matched the corresponding files from the full replay. Each run restored the test install and session settings. This verifies the receiver calculation on the captured native inputs. The earlier caster and volume-selection differences still apply.

The [receiver cross-check](../evidence/2026-12-15-n7-receiver-native.json) reproduced both passes. In the full run 362,799 samples had zero sun visibility, 10,212 had partial visibility and 26,258 had full visibility. Pairing the same log and shadow maps with the earlier unshadowed accumulator failed in all seven views. Of 399,269 samples, 184,494 exceeded the 0.001 limit, with a peak error of 0.648926. Both comparisons use linear RGB before display mapping.

The [offline receiver checker](../../../tools/renderer_research/level_lighting/RECEIVER.md) at `a782e4e5d` validates all three cascade rows for each logged view before selecting the samples. The full water-input replay had 2,151 such groups and the short distortion control had 383. Only sampled views provide wind and receiver matrices. Both unfiltered logs passed. The full run matched 494,520 positions within 0.001 and the shorter run matched 324,039. On each log the checker rejected a missing first row, missing last row, repeated group, swapped cascades and a changed device frame. It also reproduced all seven failures on the earlier unshadowed accumulator. A whole missing group outside the sampled views cannot be detected from the remaining cascade rows alone.

### Workload matched to N0

The [scope inventory](../evidence/2026-12-15-n7-pass-inventory.json) compares the four accepted N0 holdouts with six later stock R4 runs. They agree on all 745 events under 59 scope names. For the immediate context the comparison checks names, nesting depths and order. Within each play, view, context kind and scope, it compares sorted pairs of exclusive and inclusive draw counts. This lets deferred contexts finish in a different order. The exclusive counts total 34,718 draws. Another 222 frame-level calls sit outside the two world views. Each context total balances, with no dropped events or open scopes.

The stock first-person omission control kept the same event sequence. The only exclusive difference was five fewer HUD draws in each main view. The enclosing split and renderer each lost five inclusive draws. The original, pre-freeze F and G captures differ from the accepted workload in 48 and 40 groups respectively. Use the accepted holdouts for comparisons.

| Required follow-up | R4 calls across the sampled views |
| --- | ---: |
| Detail manager | 108 |
| Distant LOD batch | 4 |
| Wallmarks | 34 |
| Emissive, including the second traversal | 50 |
| Priority-one mesh and particle draws | 121 |
| Sorted transparency | 102 |
| Distortion objects | 19 |
| Legacy bloom | 20 |
| SSFX bloom | 65 |

The two bloom chains each ran on five main frames. Neither ran inside PiP. The [R4 combine pass](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp) composites forward objects and distortion before the main legacy bloom pass. A PiP highlight therefore needs a check at the corresponding HDR boundary even when that view executes no bloom draws. The counts above describe the reference workload. Native verification still needs to account for the inputs and results of each pass.

### What the forward pass receives

DeepSeek V4.1 Flash Free (OpenCode) instrumented the native graph before commit. Both private observers preserved all 180 sampled M3 files. The [state and draw inventory](../evidence/2026-12-15-n7-forward-inputs.json) compares the second observer against four R4 pass logs. The graph contained 68 priority-one dynamic items. At play 800 one item had zero live particles, leaving 12 draws in that view. With that item excluded, all seven forward totals agree. The sorted list also matches all 102 R4 identities and distance words in order.

| Play | View | Wallmarks | Priority-one static | Priority-one dynamic draws | Sorted | Forward total | Distortion |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 80 | Main | 7 | 11 | 13 | 19 | 43 | 3 |
| 250 | PiP | 1 | 5 | 8 | 6 | 19 | 2 |
| 250 | Main | 7 | 11 | 13 | 19 | 43 | 3 |
| 251 | PiP | 1 | 5 | 8 | 6 | 19 | 2 |
| 251 | Main | 7 | 11 | 13 | 19 | 43 | 3 |
| 800 | Main | 7 | 10 | 12 | 24 | 46 | 3 |
| 1775 | Main | 4 | 1 | 0 | 9 | 10 | 3 |

Wallmarks precede lighting. The 34 observed items comprise 27 full meshes and seven progressive meshes. All use the same source-alpha blend, RGB write mask and depth test with writes off. Five stage-zero images already exist in the level texture catalog. Sorted transparency contains 40 particle entries as well as model and sight surfaces. The 25 emissive items are replayed twice on the reference path. These counts describe the source workload. They do not prove native draw coverage or HDR output.

### First-person geometry before native filtering

MAI Code 2 (GitHub Copilot) instrumented the opaque HUD traversal in a private build. The [first-person input record](../evidence/2026-12-15-n7-first-person-inputs.json) identifies the stock Cordon route and the [moving hands route](../../../tools/renderer_research/level_action/cordon-hands.imr). Both use the same save. The observer visits the stock draw before dispatch and the native entry before acceptance. Only the native mode registers arm slots.

The repeated comparison at plays 80, 250 and 251 matched all 30 entries after excluding the arm slot and its lifetime. The order, mesh ranges, shader and texture selections and all 16 transform words agreed. The native prefix also reproduced the M3 route and all 128 sampled files. The stock run had seven later TAA or display differences at play 80 against the earlier receiver run. The matching main-view depth and pre-present captures are retained privately, with hashes for five stock and 16 moving frames.

Every observed main list contained ten opaque entries. Four arm meshes used the two registered slots. Five equipment meshes used a separate parent, including two rigid and three single-weight skinned meshes. All five had CPU vertex and index replicas and the same high-quality HUD material family. They occupied ordinals 5 through 9. The remaining entry was the lens surface, whose ordinal changed with the view. Neither the order nor a particular model hash is an ownership test.

The baseline accepted only the arm slots. The missing body meshes were already present when the native graph was visited. Proving a fix still requires native pixels, movement and depth relative to the hands. The lens composite remains in N8.

### R4 first-person visibility masks

The [paired omission evidence](../evidence/2026-12-15-n7-hud-masks.json) tracks visible equipment independently of named assets and mesh positions in the list. MAI Code 2 (GitHub Copilot) added a private R4 control to the observer. On sampled main HUD lists it omits only the high-quality rigid and one-weight HUD bump shader pairs without tessellation. The observer still records the original list before filtering. The unmodified arm and lens passes remain active.

Both sides of each accepted pair have identical camera routes and all observed HUD poses. Each comparison uses the lower 24 depth bits. Count a pixel when the full frame is nearer than the omission and the full depth is within the first-person viewport, 0 to 0.02. No near pixel moved in the opposite direction. A second near surface can be an arm or the lens. Native IDs will distinguish them.

| R4 route | Main frames | Visible equipment samples | Other near surface revealed |
| --- | ---: | ---: | ---: |
| Stock | 5 | 3,055,652 | 377,711 |
| Moving | 16 | 10,960,154 | 974,548 |

The stock pair had no depth differences outside the first-person viewport. The full stock image at play 80 differed from the earlier input observer at six distant depth pixels, all above 0.99. The moving pair also had six distant differences at play 80. A repeat reproduced all 16 masks exactly with five additional distant differences at play 439. A separate attempt diverged at camera frame 434 and was excluded before comparison. The observations establish the R4 coverage target. See the [moving comparison](#native-first-person-coverage-and-hand-depth) and [integrated capture](#integrated-capture).

### R4 wallmark, emissive and particle observations

The [pass deltas and particle hashes](../evidence/2026-12-15-n7-forward-reference.json) come from three labeled R4 replays with the same camera route. MAI Code 2 (GitHub Copilot) instrumented the actual color and lighting targets around the existing draws. The wallmark pass changed 23,303 RGB pixels at main play 1775 and zero pixels in the other six views. Alpha stayed identical. The inputs to that pass varied at play 80 on one repeat, with zero changes across the pass on all three runs.

The emissive draws changed no accumulator pixels. The separate RGBA8 emissive target stayed black in all five main views. PiP skips this second draw. A visible emissive contribution needs a separate positive control. This target alone cannot establish the range of the FP16 scene entering bloom.

On two runs the observer redirected the existing particle vertex calculation to bounded CPU memory before copying the exact rows into the mapped R4 buffer. Each run submitted 8,224 quads across 67 priority-one draws, 40 sorted draws and 12 distortion draws. Both runs matched on the ordered hashes of all 32,896 vertices, with no culling and no HUD projection. The empty effect at play 800 issued no draw. The other two distortion draws using the same pixel shader used model geometry. The five reticle draws have their own shader pair.

The earlier native input observer visited dynamic pass groups in a different order at plays 250, 251 and 800. R4 iterates the priority-one pass map directly and preserves the item vector within each group. The insertion-order branch in the [dynamic traversal](../../../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp) applies only to the priority-zero rigid capture. Compare the sorted sprites in order and account for group order separately when checking the additive draws.

### Native first-person coverage and hand depth

The [native equipment measurements](../evidence/2026-12-15-n7-equipment.json) compare each replay with an earlier native build that drew only the arms in the HUD. The primary attachment has its own lifetime. On the main view the renderer submits two rigid meshes and three one-weight meshes after the arms. All 90 world transforms matched the R4 observer word for word. The arm receipts and all PiP outputs remained byte-identical. Outside the new equipment IDs, the native depth and ID bytes also stayed identical.

| Route | Matched main frames | Equipment samples | Arm samples covered | Arm samples still visible |
| --- | ---: | ---: | ---: | ---: |
| Stock | 5 | 3,404,971 | 400,255 | 626,817 |
| Moving | 13 | 9,277,038 | 648,755 | 1,116,352 |

Every covered arm sample had strictly nearer equipment depth. The moving capture used 13 of the 16 reference plays to fit the engine command line. A separate attempt diverged at camera frame 304 and was excluded. Away from the two zoomed frames the lowest silhouette intersection over union was 99.77% across both routes.

At plays 250 and 251 the full silhouette overlap dropped to 54.68% and 54.84%. Three extra R4 depth captures isolated the cause. The lens already occupied the same 174,799 nearer pixels with or without the body. The subsequent scope depth pass restored world depth there. All 174,799 pixels showed the body in the native run, behind the measured lens surface. The two independent camera routes reproduced these counts. Outside that region the overlap was 99.53% and 99.89%. Those figures explain the discrepancy. The full masks remain the comparison of record.

The paired images, poses and depth planes are retained privately. The [gameplay preview](#integrated-capture) now shows the equipped model in motion. N8 owns lens composition and temporal effects.

### Wallmark coverage and FP16 control

The [wallmark and range measurements](../evidence/2026-12-15-n7-wallmarks.json) compare native builds before and after applying the live projection and camera shifts and restoring the point mip selection. All 34 issued wallmark records stayed identical. Only main play 1775 changed. Of 23,303 pixels changed by the R4 pass, 22,509 also changed in the corrected native run, up from 18,707. The full mask intersection over union rose from 78.85% to 93.22%. The remaining difference includes 794 R4-only pixels and 844 native-only pixels. Of these, 15 and 39 respectively have no match within one pixel. Depth, IDs, direct lighting and all other sampled views were byte-identical across the two native runs.

This build also establishes a pre-effects control. The three independent RGBA16F readbacks and the scene plane before SDR mapping agreed byte for byte in all seven views. Six red-channel samples selected from earlier runs retained their exact values, including 1.380859375 on the main sky and 1.05078125 on a lit PiP surface during zoom. Both mapped to byte 255. The measurement uses linear Rec.709 with a D65 white point and unit pre-exposure.

The [witness checker](../../../tools/renderer_research/level_lighting/HIGHLIGHTS.md) verified the four paired samples. Separate half-word checks covered the two main-only plays. In temporary copies, setting the four paired transparent values to 1 triggered four failures with the SDR files unchanged. This tests the checker. The [live clamp control](#live-highlight-control) below extends this check through particle composition. Bloom remains open.

### Particle producer receipt

**Producer — MAI Code 2 (GitHub Copilot, T3 Code) · 15 December 2026**

The R4 `-level_fx` producer observes the live priority-one, strict-sorted and
distortion graphs immediately after the wallmark harvest. It keeps only real
`MT_PARTICLE_EFFECT` sprite draws, reproduces the existing particle expansion
in bounded CPU buffers, validates the selected pass, blend, depth, position
texture and decoded base image, and publishes only beside an active wallmark
stream with the same generation. It does not update particles, map or draw a
buffer, or mutate an R4 backend target. Additive and sorted draws require
exactly stages 0 and 1. Distortion requires exactly stage 0. Duplicate and
extraneous stages fail closed. Image validation uses the first-publish and
model-cache hashes. Per-draw checks cover metadata and bounds.

Sampled views add `LEVELPART` and `LEVELPARTDRAW` rows after the wallmark
family. Their phase ordinals count all graph entries, including zero-particle
effects and nonparticle entries, while each row retains the exact draw-phase
order, fog plane, image hash and little-endian vertex hash. Earlier receipts are
unchanged.

### Native sprite inputs before drawing

The [seven-view comparison](../evidence/2026-12-15-n7-sprites.json) matched all 119 R4 sprite draws by phase, quad count and hash of the expanded vertices. This covers 8,224 quads and 32,896 vertices. The 40 sorted draws and 12 distortion draws matched in exact order. The 67 additive draws kept their order within each texture and blend group, but the groups moved in all six views that contained them. At main play 80, for example, the last two additive draws in R4 appeared first on the native path. FP16 rounding can make such changes visible.

The collector ran without sprite rendering to isolate side effects. All 213 previously captured files matched the preceding native build byte for byte. The camera route also matched. All 2,297 presents retired, and unload reported zero live level resources. The isolated stock C++ suite passed all 765 tests. The next comparison needs to account for the actual pixels written into the linear scene.

### Additive and sorted sprite draws

The [native draw comparison](../evidence/2026-12-15-n7-sprite-draws.json) checked the records written after 67 additive and 40 sorted draws in the full replay. Together they issued 8,150 quads. Each record matched its live phase, ordinal, blend, quad count, image hash and vertex hash. Twelve distortion draws remained staged for the following pass.

The sprites changed 68,690 pixels between lit and transparent RGBA16F and 40,375 pixels at the RGBA8 display boundary. All display changes were inside the changed scene region. The last main view at play 1775 logged seven sorted draws and no changed pixels. The lit scene, camera depth, geometry, material and shadow inputs stayed byte-identical to the producer control. The six frozen highlight samples remained above 1 with their original half values. Bloom input and scene still matched the transparent plane exactly.

The full run retired 2,297 presents in 155.63 seconds. Unload reported zero level resources. A 64.34-second replay through play 251 matched all 156 corresponding files, including all five receipt files and the captured planes. Both executions used the same additive order, so this repeat leaves sensitivity to group ordering open.

The [moving replay](../evidence/2026-12-15-n7-sprite-motion.json) matched the earlier first-person route, all equipment and hand records, camera depth and IDs across 13 main views and two PiP views. The 255 issued sprite draws changed 109,044 pixels between the lit and transparent planes. None intersected the 9,277,038 visible equipment pixels or 1,116,352 visible arm pixels. The two albedo changes relative to the earlier build occurred outside those surfaces, at plays 1769 and 2500. That comparison spans the wallmark corrections as well as sprite integration. The first five views also matched all 156 files from the stock replay.

### Particle distortion

The [D3D12 distortion run](../evidence/2026-12-15-n7-sprite-distortion.json) issued all 119 sprite draws. The last 12 covered 74 quads in a separate RGBA8 displacement mask. The route and all particle input rows matched the preceding run. Transparent scene data stayed unchanged before the distortion step.

The independent calculation used the captured red and green codes to select a point sample and rejected shifts onto nearer surfaces. All four FP16 components matched at every one of 25,804,800 pixels. Skipping the depth test in the calculation gave 1,201 wrong predictions. Distortion changed 1,526 scene pixels and 1,474 display pixels. At play 1775 there were no distortion sprites, and the mask stayed at its clear value.

This checks the resolve using the measured native mask. The other seven distortion draws and bloom remain open.

### R4 forward coverage

The [forward comparison](../evidence/2026-12-15-n7-forward-composition.json) uses three R4 replays and the native sprite run at `0256137b6`. DeepSeek V4.1 Flash (OpenCode Go) added the private R4 capture points. All four routes matched across 1,911 frames. All seven R4 mask hashes repeated. Some other hashes changed at main play 80, including the input to the half-resolution bloom filter. The report retains the changes against both repeats and the earlier R4 capture.

R4 limits PiP rendering at plays 250 and 251 to x in [896, 1658) and y in [388, 1055). The traced scissor, D24 values below clear and nonzero packed positions agreed on all 508,254 pixels in each view. The whole-resource copy includes another 3,178,146 pixels outside that draw. Those pixels account for every mismatch in the independent R4 distortion prediction. The native PiP pass renders the full target.

| Changed pixels across seven views | R4 in bounds | Native in bounds | Shared locations | Native full target |
| --- | ---: | ---: | ---: | ---: |
| Forward RGB | 28,425 | 28,165 | 27,350 | 68,690 |
| Distortion mask, any channel | 1,608 | 1,517 | 1,463 | 3,079 |
| Displaced RGB | 604 | 570 | 400 | 1,526 |

R4 includes transparent meshes and sprites. Native includes sprites alone at this revision. A shared location means both passes changed that pixel. It says nothing about agreement in colour or displacement. Inside the PiP rectangle, R4 changed 23 and 24 mask pixels and native changed 22 and 23. At play 1775 neither changed any mask pixel. Empty coverage alone cannot establish that a draw was submitted.

R4's distortion output matched its bloom input byte for byte. Main draws produced a 256 × 256 RGBA8 legacy bloom target and a separate SSFX chain. SSFX took a 1280 × 720 RGBA8 blur and a full-size RGBA8 emissive target into 1280 × 720 RGBA16F build and filter targets. Emissive RGB was zero at all five samples. The recorded SSFX settings were (4, 4, 0, 0.5) and (1.7, 0.7, 0.5, 0.5), with mask and visor disabled. No PiP bloom calls were observed.

### Live highlight control

The [hardware control](../evidence/2026-12-15-n7-highlight-control.json) used a private shader edit by DeepSeek V4.1 Flash (OpenCode Go). It capped RGB at 1 on the final distortion sample across the whole resolve and preserved alpha. The short route matched all 262 rows through play 251, then diverged during shutdown at 252. The comparison covers five views at plays 80, 250 and 251.

The cap changed 81,149 components at 66,799 pixels in each of the bloom input and scene captures. Those ten files matched the predicted clamp exactly. The other 151 files, including all SDR outputs, remained byte-identical. The four paired red samples stayed at their expected values through lighting and transparency. Each failed at bloom input and scene, giving eight failures while display red stayed at 255.

At plays 250 and 251 the main sample at (1368, 9) retained 1.380859375 in the normal run. The PiP sample at (1245, 265) retained 1.05078125 but lies above the R4 scissor. Inside that rectangle the native RGB maximum was 0.308837890625 at all four FP16 stages in both frames. This establishes range in the full PiP target. Lens-visible highlights, native bloom and HDR presentation remain unverified.

### R4 bloom filter check

The [independent calculation](../evidence/2026-12-15-n7-bloom-filter.json) starts at the captured SSFX build and predicts the final filtered RGB. Across five main frames the largest absolute channel error was 0.00048828125. At play 80 both repeats had the same maximum. The preceding extraction is checked separately below. The blur check follows below. The final display blend remains open.

The [bloom pass](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_bloom.cpp#L97) calculates shader offsets at the nominal resolution. The [screen triangle helper](../../../ogsr_engine/Layers/xrRender/RenderTargetRenderScreenQuad.cpp#L3) resets the viewport to the allocated texture size. At 2560 × 1440 the sixth downsample writes 40 × 22 texels with vertical spacing based on 22.5. Both inputs to the first upsample come from that smallest texture. The final red and blue shifts use the full display extent.

| Calculation over 4,608,000 pixels | Pixels with RGB error above 0.001 |
| --- | ---: |
| Measured pass dimensions and grading | 0 |
| Fractional 22.5-row viewport | 862,033 |
| Channel offsets in half-resolution texels | 2,419,379 |
| Skip the blend with zero lens dirt | 246,418 |

Even at zero mask strength the blend passes black through the capture profile's log colour grading. Skipping that step mainly affects dark pixels at play 1775. These comparisons constrain an implementation. They do not prove a specific GPU rounding mode or native bloom coverage.

### Bloom extraction at sky edges

Each half-resolution pixel centre lands between four full-resolution depth samples. At play 80, always choosing the upper left texel gave 3,576 RGB predictions off by more than 0.001. Always choosing the lower right gave 16,511. The R4 build uses a point sample of position Z, halves sky RGB before raising each component to the fourth power, and adds emissive RGB, which was zero here.

Using the observed blur, play 80 isolated a consistent choice by column and row. For each axis, predict the higher index when the normalised centre has an exact finite binary representation, and the lower index otherwise. Across the next four samples and two repeated runs the largest absolute RGB error was below 0.000397. The [extraction results](../evidence/2026-12-15-n7-bloom-filter.json) include all four constant choices.

This is an empirical check on the capture adapter at 2560 × 1440. It does not uniquely identify depth where both choices give the same colour. Native verification should use the original interpolated screen-triangle coordinates and point sampling, then compare the actual output.

### Legacy bloom footprint

The [legacy build](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_bloom.cpp#L22) supplies a separate luminance chain. The first observer did not record its previous exposure texture. To check the sampling footprint, fit one exposure per main view on the even squares of a checkerboard and evaluate only the odd squares.

Across 163,840 held-out pixels, RGB and alpha were within one byte code of R4. Of those pixels, 11,686 differed in at least one RGB channel. Adding half an output pixel to the footprint and fitting exposure again left 69,388 pixels with RGB errors above one code. The [per-view estimates](../evidence/2026-12-15-n7-bloom-filter.json) are diagnostic only. The next observer tested the footprint again with measured exposure.

### Forward mesh inventory and particle order

DeepSeek V4.1 Flash (OpenCode Go) added a private, read-only observer after the particle harvest. The [mesh inventory](../evidence/2026-12-15-n7-forward-meshes.json) separates observations at every requested play from the views with paired draw receipts. Both the 1,911-frame stock replay and the 2,561-frame moving replay matched their earlier routes. All 2,297 and 2,947 presents retired respectively. Both unloads reached zero resident level resources.

| CPU candidates in sampled views | Stock, 7 views | Moving, 15 views |
| --- | ---: | ---: |
| Priority-one static | 54 | 131 |
| Sorted meshes | 62 | 159 |
| Distortion meshes | 7 | 17 |
| Emissive, one traversal | 25 | 85 |
| Total | 148 | 392 |

On the stock route the 54 static entries split into 40 vertex-lit surfaces and 14 water surfaces. Merging the sorted meshes with 40 sprites and the distortion meshes with 12 sprites accounted for every ordinal in the two corresponding R4 lists. Both R4 emissive traversals matched the per-view counts. These checks cover CPU selection and range availability. Submission, shader output and per-draw correspondence to R4 still need verification.

Both routes used the same two 32-byte level layouts. The first carries colour at byte 24 and base UV at byte 28. The second carries base UV at byte 24 and lightmap UV at byte 28. The animated candidates comprise rigid and single-influence meshes. Their selected ranges fit the retained vertex and index arrays. The additional observations on the moving route introduced no new shader or layout family.

On the stock route, 205 of 227 files matched the preceding native build. Six particle receipts changed additive group order. Within each group the draw order and inputs matched, and all sorted and distortion records matched. The first pixel differences appeared at transparency. Across seven views, 167 transparent pixels and 177 pixels in each of bloom input and scene differed by at most 0.000244140625. Display differed by one green code at one main-view pixel on play 251. Both orders passed the distortion calculation. This comparison does not isolate the cause of the group permutation.

The moving run issued 281 sprite draws, including 26 distortion draws. The independently predicted distortion result matched all four components at every sampled pixel. The mask changed 2,653 scene pixels, none over the first-person model or arms. The earlier moving control predates distortion, so its 476 files exclude the 15 new masks. The two runs retained identical camera depth, IDs, hand and equipment receipts.

### Measured R4 exposure and blur

DeepSeek V4.1 Flash (OpenCode Go) added six private main-view capture points. The [two R4 runs](../evidence/2026-12-15-n7-exposure.json) agreed byte for byte on both luminance reductions, both 1 × 1 exposure textures and the legacy bloom output at all five plays. The next exposure at play 250 became the previous exposure at play 251, including all 32 bits.

| Play | Previous scale | Next scale |
| ---: | ---: | ---: |
| 80 | 2.39766192 | 2.39765334 |
| 250 | 2.37351537 | 2.37342739 |
| 251 | 2.37342739 | 2.37335181 |
| 800 | 2.19266486 | 2.19309068 |
| 1775 | 3.16207027 | 3.16345882 |

With the captured previous scale, all 327,680 legacy RGBA pixels per run agreed within one byte code without fitting. The first reduction packs four luminance samples per texel at 64 × 64. Each sample uses the average of a 2 × 2 RGB block, weighted by (0.2125, 0.7154, 0.0721) and scaled by 9. The maximum absolute error was below 0.001975. Rounding the average to a byte first raised that error to 0.01893. The second reduction averages bands of 2 × 8 texels across all four channels. Its maximum error was below 0.001694.

Let L be the mean of the captured 8 × 8 RGBA values. The one-step prediction uses `lerp(previous, A / (B * pow(L, 2.2) + C), D)`. The observer reconstructed A, B and C from the active settings and read the updated adaptation weight D. The maximum absolute error was below 0.00000111. Each calculation starts from the measured input to that stage. Exposure drift over an entire native replay remains untested.

The two 16-tap blur passes read full-resolution FP16 postprocess colour and then half-resolution RGBA8. Both write 1280 × 720 RGBA8. Using display-pixel spacing for both passes predicted RGB within one code at all 9,216,000 output pixels across the five plays. At play 80, doubling the offsets put 713,385 first-pass and 536,667 second-pass pixels outside that bound. The repeat changed the postprocess and blur planes only at play 80. Recomputing both passes there kept the one-code bound.

### Sprite receipt checks

The [sprite checker](../../../tools/renderer_research/level_lighting/SPRITES.md) passed 61 synthetic tests and [six recorded profiles](../evidence/2026-12-15-n7-sprite-check.json). The full producer run logged 119 draws. The first draw implementation issued 107. The distortion build issued all 119 across 8,224 quads. Asking the two-phase checker to read the three-phase receipts failed on record count.

At play 80, the first two main-view additive draws shared the same blend, image and quad count. Swapping their vertex hashes in both the log and the matching binary receipt failed the independent reference check. Duplicating the second hash in both files also failed. Restoring those bytes passed. These checks permit complete additive groups to move while preserving the ordered contents and multiplicity of each group. They leave the pixel differences from group order visible in the separate image comparison.

### Estimated visibility of forward meshes

A [CPU depth comparison](../evidence/2026-12-15-n7-forward-depth.json) projected the observed priority-one static ranges into seven stock and fifteen moving views. The camera routes matched the respective R4 recordings byte for byte. The calculation used the native mesh selections and weather time in both cases. It included the water height animation and applied the recorded jitter only for the R4 comparison.

| Route and depth | Vertex-lit pixels projected | Water pixels projected | Pixels passing depth |
| --- | ---: | ---: | ---: |
| Stock D32F | 2,617 | 144,348 | 0 |
| Stock R4 D24 | 2,605 | 144,265 | 0 |
| Moving D32F | 6,025 | 394,395 | 0 |
| Moving R4 D24 | 6,009 | 394,352 | 0 |

Counts use one winding per shader per view. Reversing the winding gave the same totals. Relaxing the depth comparison by 0.00001 admitted one water pixel on each native route at the shared play 80. The closest depth gap there was 0.00000717.

For a positive control the same projection covered 1,109,065 of 1,109,070 visible ID pixels on the five largest non-instanced static draws in stock main 80 with the relaxed comparison. An initial control had included an instanced tree with no instance transform. The corrected selection excludes every ordinal in the tree receipt.

The estimate explains why matching colour alone cannot establish that these draws ran. It does not measure GPU occlusion, establish R4 mesh identity or cover intervening frames.

### Forward stream verification

DeepSeek V4.1 Flash (OpenCode Go) added the [priority-one producer](../../../ogsr_engine/Layers/xrRenderPC_R4/level_forward_bridge.h) in `51bea8110` and `f0b2f05c5`. It reads the ordered live selections and records the normal geometry ranges, base images, ambient and hemisphere colour, sun direction and height-fog flag. Water checks the ten texture stages. Only the base image is resolved for drawing at this step.

On the full 1,911-frame stock replay all 40 vertex-lit and 14 water rows agreed with the independent native observer on order, identity, geometry, selected window and base texture. Height fog was active throughout the seven sampled views. The [per-view hashes](../evidence/2026-12-15-n7-forward-stream.json) retain the original ordinals even when one shader family is selected. Play 1775 has one water draw and an empty vertex-lit subset.

All 227 captured files matched the preceding native observer byte for byte. Against the earlier distortion build, the same six additive permutations and single display-code difference recurred. The receiver check passed at 494,520 positions. All 2,297 presents retired and no level resources remained after unload. The isolated C++ run passed 775 tests. This run collected the inputs without issuing either new mesh family.

### Vertex-lit forward draws

The [D3D12 pass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_forward.h) at `4ffc9da5a` runs after the lit capture and before additive sprites. The [shader](../../../ogsr_engine/Include/level_forward_shader.h) uses the selected base image, packed vertex colour, hemisphere and sunlight terms, and distance and height fog. It blends into the FP16 scene with camera depth testing and no depth writes. Water remains open.

The [stock replay](../evidence/2026-12-15-n7-forward-vertex.json) recorded 40 indexed vertex-lit draws. Each 56-byte row followed its draw call. After retirement, all seven receipt files matched the previously frozen hashes. The ordinals retained gaps for 14 water selections. Main 1775 published an empty file. All 227 earlier files matched the producer control byte for byte, including geometry, lighting, transparency, distortion and display. All 119 sprite draws and 494,520 lighting samples passed. The run took 157.43 seconds, retired 2,297 presents and unloaded all level resources.

This verifies recording and retirement on the route. The [depth estimate](#estimated-visibility-of-forward-meshes) predicts no surviving vertex-lit fragments in those views. The unchanged scene therefore cannot verify the shader's visible colour.

A separate [8×8 hardware probe](../evidence/2026-12-15-n7-forward-visible.json) exercised visible triangles through the same pass at `4ffc9da5a`. The CPU prediction reused the pass constants and computed raster coverage, fog and blending independently. Across 16 covered pixels per case the largest channel difference was one FP16 step without height fog and three with it, within the four-step bound. An observed red value of 1.157227 survived blending. In both cases all 48 pixels outside the visible triangle kept the clear colour and all 64 depth values stayed exact. The second case included ten occluded pixels and verified issued ordinals 0 and 2 around the deferred water selection. The debug layer reported no warnings, errors or discarded messages.

### Compiled forward bindings

Across all observed plays the two [mesh observers](#forward-mesh-inventory-and-particle-order) reported 852 rows with 1,946 pixel texture slots. These include observations beyond the seven stock and fifteen moving views. The [binding inventory](../evidence/2026-12-15-n7-forward-bindings.json) matches every row to one of 15 shader pairs. All slot numbers and counts agree with the corresponding compiled shader layouts. None of the vertex shaders bind a texture.

For each of 24 distinct shader stages the private install had one matching cached Shader Model 5 object. Following the [R4 cache reader](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L890), the comparison checked the payload CRC after the two header words, then read the binding table with FXC. The recorded source CRC was not recomputed. The comparison checks the available layouts and does not prove which bytecode revision was bound during the R4 run.

| Pixel shader | Bindings that affect implementation |
| --- | --- |
| `vert` | One 2D base texture at t0. |
| `water_regular` | Two sky cubes at t4 and t5. Position, accumulation and the [scene copy](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L123) at t1 through t3. The four auxiliary maps at t6 through t9 are all 2D, including the rain input. |
| `model_env_lq` | The cube at t1 came from two distinct asset names across the observations. |
| `lmapE` | The cube at t3 uses [the first live environment map](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L97). |
| `3dss_reticle` | The shader calls t5 `s_prev_frame`. The pass actually selects the scope combine texture there and the main scene at t6. The name alone cannot establish history ownership. |

The table describes bindings. A resource can be present without contributing to the sampled output. The dry replay, for example, does not exercise rain ripples.

### Water inputs on the stock route

At `6038812a6` the [seven sampled views](../evidence/2026-12-15-n7-water-inputs.json) contained 14 water draws among 54 priority-one level surfaces. The producer checked the five render-target and sky names against their exact pixel stages. It resolved the four auxiliary textures from the same pass through the existing model image cache. Each slot had a distinct, stable hash across all 14 draws. All seven views reported the outdoor setting.

The paired run against `4ffc9da5a` issued the same 40 vertex-lit draws. The route and all 234 sampled files matched byte for byte, including the empty forward receipt at frame 1775 where the only selected surface was water. This checks input collection before enabling water shading. The hashes alone establish neither the GPU bindings nor the resulting pixels.

### Emissive geometry before implementation

The [emissive input inventory](../evidence/2026-12-15-n7-emissive-inputs.json) records 87 selections in 16 stock views and 93 in 17 moving views. The original seven stock samples contained 25 of those selections. All 180 entries used one base texture, the rigid or one-bone model vertex shader and one of two pixel shaders. All observed PiP lists were empty. The progressive meshes included nonzero index offsets even at full detail.

The hashes cover each ordered list once. R4 [draws the list into the lighting accumulator](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L782), then repeats it for the separate bloom target on main views with SSFX bloom enabled. The [live binding](../../../ogsr_engine/Layers/xrRender/Blender_Recorder_StandartBinding.cpp#L442) supplies the screen effect parameter used by `accum_emissivel`. Matching the mesh ranges alone cannot verify that parameter, the texture contents, either draw or the light contribution.

### Ordered transparent mesh ranges

The [input hashes](../evidence/2026-12-15-n7-transparent-inputs.json) preserve the mesh positions in each list before native drawing. Each record includes its original ordinal, shader family, geometry type, influence count, visual or child number, index range, vertex count and LOD word. The static lightmapped surfaces use absolute catalog indices. The animated meshes use indices relative to their own buffers.

| Sampled views | Sorted entries after merging particles | Distortion entries after merging particles |
| --- | ---: | ---: |
| Stock, seven views | 102 | 19 |
| Moving, fifteen views | 255 | 43 |

At every sample the mesh and particle ordinals filled the list exactly once. The additional observation frames have mesh hashes only. Both routes include static and progressive lightmapped surfaces, rigid and single-bone models, and glass distortion. The scope entries identify where the N8 lens pass belongs. The hashes cannot establish blend state, which texels reached the screen or the final lens image.

### Visible emissive control

The [hardware test](../evidence/2026-12-15-n7-emissive-visible.json) used the engine emissive pass on a 24 × 16 target. A rigid lamp and a single-bone model each covered 40 pixels at the existing depth of 0.5. A third triangle at 0.75 overlapped the lamp and failed the depth test. Camera depth and the surrounding pixels remained unchanged.

The first test compared the direct-light copy with the expected result after emission. The corrected probe retained that copy as an exact clear check and read the final FP16 image separately. The largest error was one half-precision step across both draws. The lamp exceeded 1.0 in lighting and saturated in the RGBA8 bloom mask. The mask stayed within one code of the calculation.

A second submission after fence retirement produced identical bytes with stable cache counts. Main recorded six draws, PiP recorded three and allocated no bloom target. An empty main list cleared bloom to black. The RTX 3090 debug run reported no warnings or discarded messages. This exercises the input to bloom. The filter itself needs a separate comparison.

### Visible water and reflected sky

The [64×64 water probe](../evidence/2026-12-15-n7-water-visible.json) used the real water pipeline with synthetic textures on the RTX 3090. The comparison covered all four channels at 992 interior pixels in each of two cases. Maximum errors were 2.0 half-precision steps for deep water underground and 3.8 for shallow water outdoors. The original tolerance was four steps plus 0.0015.

The first fixture reversed the texture upload and read past a single cube face. After those fixes, the largest error near an edge was still 23.1 steps. Rounding projected vertices to the nearest 1/256 pixel before computing interpolation weights reproduced the observed edge values. The test uses this adapter-specific model and an exactly representable clear colour.

At pixel (32, 48), toggling only the underground flag changed red from 0.85791 to 1.36426 with sky reflection enabled. The prediction was 0.85835 and 1.36470 respectively. Screen space reflections contributed zero in this fixture. The above-surface and occluded draws left the target clear. Both depth planes stayed exact. A second submission reproduced all seven readbacks byte for byte with no debug warnings or discarded messages.

### Combined forward and emissive replays

At `048902702` the [two Release replays](../evidence/2026-12-15-n7-water-emission.json) ran the interleaved vertex and water draws after the lit scene copy. Both ran emission into the direct-light accumulator before resolve. Main repeated the emissive draws into the bloom mask. PiP had no bloom target. The original accumulator copy still passed the independent receiver check at 494,520 positions, with maximum error 0.000947 rounded up.

| Route | Sampled views | Vertex | Water | Emissive inputs | Emissive draws across both passes | Presents retired |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Stock | 7 | 40 | 14 | 25 | 50 | 2,297 |
| Moving | 15 | 96 | 35 | 85 | 170 | 2,947 |

All 21 [forward receipt hashes](../../../tools/renderer_research/level_lighting/FORWARD.md) matched the stock pins. The moving comparison used the earlier mesh inventory for each of the 15 views. All 491 shared files matched, and the 58 additions were the expected receipts, post-emission planes and main bloom masks. The two routes showed no change between the pre-emission and post-emission accumulators. Every sampled main bloom mask remained black.

Against the stock vertex-only run, all seven forward receipts changed as expected. Additive particle groups also changed order in six views. This comparison found 167 changed transparent pixels and 177 changed scene pixels across five views. One displayed pixel changed by one code at play 251. Comparing instead with the earlier stock distortion run that had the same particle order gave exact equality across all 227 shared files. The [visible vertex](../evidence/2026-12-15-n7-forward-visible.json), [water](../evidence/2026-12-15-n7-water-visible.json) and emissive probes supply the separate pixel checks the replay positions could not provide.

### Grass and distant foliage reference

The [D3D11 reference](../evidence/2026-12-15-n7-vegetation-reference.json) records the normal camera pass after the world meshes and before the first-person model. The private overlay incorrectly identified this run as R5. The startup log identifies R4 on D3D11, and the pass captures precede the overlay. No footage from this run belongs in the native preview.

The 112 grass object visits produced 108 nonempty batches with 16,239 instances. Four distant foliage groups contributed 25 quads. Each view records the ordered SHA-256 of little-endian records. The five 32-bit words give the family (0 for a distant group, 1 for grass), group or object index, vertex count, index count and instance count. A 64-bit FNV-1a follows over the exact CPU bytes of the 76-byte quad vertices or 80-byte instance rows. Empty visits contribute no record.

| Play | View | Distant quads | Grass batches | Instances | Depth pixels changed by grass | Still present after HUD |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 80 | Main | 6 | 17 | 1,715 | 178,540 | 91,362 |
| 250 | PiP | 0 | 15 | 887 | 28,965 | 28,965 |
| 250 | Main | 6 | 17 | 2,346 | 180,683 | 177,583 |
| 251 | PiP | 0 | 15 | 887 | 28,959 | 28,959 |
| 251 | Main | 6 | 17 | 2,346 | 180,854 | 177,726 |
| 800 | Main | 7 | 17 | 3,732 | 250,972 | 122,460 |
| 1775 | Main | 0 | 10 | 4,326 | 2,392 | 2,392 |

All 851,365 changes brought D24 depth nearer. Of those, 629,447 kept their exact depth code through the final G-buffer capture. Distant foliage changed no depth codes in these views. Its submissions alone cannot prove visible shading.

The route digest matched four earlier references. Of 78 shared planes, 71 matched each of `ex2` and `fs`. The seven differences at play 80 started with the incoming TAA history. Against `hs0` and `ex1`, 64 planes matched each run and six depth samples differed at play 80. The other six views matched all four references throughout.

### Separating sun and local shadow work

The [deferred draw ledger](../evidence/2026-12-15-n7-local-ledger.json) splits the 115 deferred graph traversals in the N0 workload. For each view, pair each graph interval with its static and dynamic children on the same context. The three graphs ending before the near sun pass account for 18,527 static or instanced and 1,808 animated draws. Their counts match the three native cascades in every view of the combined forward and emissive run. The later graphs start after the far sun pass. Matching the two counts per graph avoids assuming an order for parallel local-light recording.

| Play | View | Local graphs | Static or instanced | Animated |
| --- | --- | ---: | ---: | ---: |
| 80 | Main | 18 | 1,287 | 126 |
| 250 | PiP | 14 | 1,009 | 136 |
| 250 | Main | 18 | 1,292 | 132 |
| 251 | PiP | 14 | 1,009 | 136 |
| 251 | Main | 18 | 1,292 | 132 |
| 800 | Main | 12 | 916 | 102 |
| 1775 | Main | 0 | 0 | 0 |

All six R4 runs agreed. The 94 graphs match the 90 shadowed point faces and four spots in the [independent light inventory](N7_LIGHTING.md). The spot accumulation scope counts 282 draws. Each of the 94 lights used two stencil mask draws and a shaded volume draw. The scope name alone would overstate volumetric work. The separate 47 unshadowed points account for 141 more calls.

At `e80290fa8` native direct lighting evaluated candidate lights but did not yet sample local shadows or projected light textures. The 6,805 static and 764 animated calls in the table are additional to the sun traversal. The earlier CPU direct-light check cannot verify their contribution.

### R4 local-light depth and projection reference

The [local-light reference](../evidence/2026-12-15-n7-local-reference.json) records the light identity, world transform, receiver matrices, shader, texture stages and D24 rectangle for each shaded volume. Muse Spark 1.3 instrumented the private R4 build after the shaded draw in [accum_spot](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_accum_spot.cpp). The observer copied the actual atlas slice on the immediate context. The R4 startup record and the fenced label witness agreed. The dry replay completed 1,911 frames.

Of 268 shadow candidates, 94 reached the shaded draw. All 94 matched the light identity and call order in both earlier input captures. Each of the six views with local shadows used nine 3072 × 3072 atlas slices. The 54 snapshots held 94 disjoint 1024 × 1024 rectangles, with 80,327,542 written depth samples. Every rectangle contained geometry. All depth codes outside those rectangles were clear. Play 1775 had no shadowed light draws.

The 90 point-light faces used the shadow map, position and albedo. The four spots also projected `lights\lights_spot01`. The receiver uses a one-texel inset on each side and a half-texel offset. The projected texture uses the full extent with the same half-texel offset. Reconstructing both matrices from the light transform, inverse camera view, depth scale and bias gave a maximum absolute element error of 0.00003612. These measurements are comparison data only.

Across five independent R4 controls, all 78 common attachments matched after play 80. The first sampled view differed on 7 to 14 attachments depending on the control, with zero or six differing depth codes. Both unavailable PiP velocity attachments were reported explicitly. This comparison checks the observer against the existing run variation. It does not establish native shadow coverage.

### Sorted transparency and vegetation in the same replay

The [two native runs](../evidence/2026-12-15-n7-transparent-replays.json) used `5057f1bfb` with the lighting initialization from `a7ebc3195` and the private R5 label. The earlier run stopped on a newly visible model at play 1392. Matching the R4 object lighting update on the normal pass let both routes finish. The control was the water and emission build at `048902702`. Local shadows were still disabled.

| Route | Retired presents | Sampled views | Sorted meshes | Glass meshes | Sprites | Grass instances | Distant quads |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Stock | 2,297 | 7 | 62 | 2 | 119 | 16,251 | 25 |
| Moving | 2,947 | 15 | 159 | 4 | 281 | 44,409 | 68 |

All 227 mesh records matched the independent input selection, including the gaps occupied by sprites. Stock had 174 changed transparent pixels outside the new grass coverage. Moving had 694, with an additional source of variation from reordered additive groups in 13 views. Both runs retained the exact distortion mask from their controls. The glass draws and distant quads produced no visible samples in these captures. The depth rejection and displacement calculation reproduced all 22 FP16 bloom inputs exactly.

Grass accounted for 1,081,390 stock pixels and 1,682,071 moving pixels. No grass pixel was farther than the previous surface or replaced a first-person pixel. Outside the new vegetation IDs, all four G-buffer planes stayed byte-identical to their controls. The stock sun receiver check passed at 494,418 positions with a maximum absolute error of 0.000947 rounded up.

The strict R4 vegetation comparison failed in the last stock view. All 102 group and batch records through play 800 matched, including the full instance hashes. At play 1775, five of ten batches matched exactly. Three changed count and two changed content at the same count. Native selected 4,338 instances and the first R4 run selected 4,326. This discrepancy remains open.

### Local caster selection and repeatability

The [paired local-light experiment](../evidence/2026-12-15-n7-local-casters.json) used one private R4 executable and the same recorded route twice. Native selected all 6,805 static draws and 750 of the 764 animated draws in the 94 shaded volumes. All 14 extra R4 draws came from object 8925 in sector 15. The light was in sector 16. The object's sphere missed the current light frustum but passed a frustum left in its sector by a previous traversal.

In the second R4 run the probe skipped any such stale admission before submitting the object. It used the traversal marker, with no object filter. All 750 remaining animated records matched native in order. All 98,566,144 D24 samples matched between the two R4 runs. Production R4 stayed unchanged. This isolates the selection difference. Native depth and lighting require separate comparisons. An earlier R4 run differed from this pair in four rectangles at play 251, affecting 3,332 depth codes.

Repeated grass selection at play 1775 also varied within each renderer. R4 selected 4,326 and 4,322 instances. Native selected 4,338 and 4,319. The four final R4 G-buffer hashes at that play matched across the repeats. All 28 native depth, ID, position and albedo files matched byte for byte across the seven views. The repeats show no visible change at the sampled positions. The strict selection mismatch remains recorded.

### Visible glass and distant foliage controls

The [offscreen D3D12 test](../evidence/2026-12-15-n7-glass-lod.json) placed synthetic geometry in front of the camera because the route's glass and distant foliage produced no visible samples. The test used the production pipelines on the RTX 3090. Rigid and single-bone glass each produced RGBA8 (137, 123, 7, 115), within two codes of the analytic prediction. The occluded and uncovered samples retained the exact clear colour. The distant quad wrote the expected ID, RGB (50, 100, 150), gloss 2 and view depth 0.325. The packed cutout input put 200 in the first channel and 10 in the third to catch a channel swap.

The first probe crashed after allocating one footprint for six cube faces. The second passed its pixel assertions but failed the debug check because the occluder used a different clear depth. The last run uploaded the complete D32 plane with that rectangle already in it. All assertions passed with zero stored or discarded debug messages. These controls cover visible shader output separately from the real draw records.

### Native local shadows and the culling control

The [native depth and receiver measurements](../evidence/2026-12-15-n7-local-native.json) cover seven stock views at 2560 × 1440. Muse Spark 1.3 and Muse Ember 1.0 implemented the local graphs, draws, receiver and validation. Each volume has its own caster list. A shared 64-slice D24 array holds a 1536 × 1536 surface per slice. The measured 1024 × 1024 tiles start at the top left. Sampled views copy depth before the next view reuses the array. Frame uploads peaked at 12,603,648 bytes within 16 MiB. Both runs retired all 2,297 presents and passed the lifetime checks.

The original texel adjustment changed clip W. The first playback view rejected the packet. Restoring the R4 fourth column fixed the projection check. The next comparison exposed a separate raster difference. The stock settings request two-sided opaque sun shadows and back-face culling on local lights. Build `041c0f533` used the sun setting for both. Build `f362968f9` selected a separate clockwise-front pipeline for local opaque draws. The alpha-tested, tree, animated and sun draws retained their original pipelines.

| D24 comparison against the same 94 R4 rectangles | Two-sided local | Back-face culling |
| --- | ---: | ---: |
| Shared coverage | 80,327,542 | 80,327,542 |
| Exact shared codes | 77,029,457 | 78,573,315 |
| Shared codes within four | 77,651,237 | 79,193,624 |
| Shared codes differing by more than 32 | 2,154,838 | 630,276 |
| Maximum absolute code difference | 1,920,930 | 1,382,067 |
| Native-only coverage | 48 | 10 |
| R4-only coverage | 0 | 0 |

All matched caster transforms and projected-texture matrices agreed word for word. The largest shadow matrix difference after restoring the atlas offset and scale was 0.000003815 rounded up. The matched volumes issued 6,805 level draws and 750 animated draws. The [stale sector control](#local-caster-selection-and-repeatability) accounts for the other 14 animated calls. Native also drew 174 candidates omitted by R4. None passed both the range and angular tests at any foreground pixel.

To measure the effect of the remaining depth differences, I recomputed local lighting twice at **all 24,483,777 foreground positions**. The second calculation substituted the R4 D24 rectangles offline. The native camera, normals, light data, receiver matrices and material calculation stayed fixed. With two-sided culling the substitution changed pixel (1732, 473) in PiP at both plays 250 and 251. Those were also the only two display samples that changed between the actual GPU runs. Their RGB moved from (32, 31, 27) to (53, 41, 27). With back-face culling the substitution changed no predicted RGB value. This comparison isolates depth sampling. It does not establish depth equality or agreement with the complete R4 lighting path.

The separate [receiver check](../../../tools/renderer_research/level_lighting/RECEIVER.md) compared predicted sun and local light against the captured FP16 accumulator at 494,418 sampled positions. The largest absolute channel error was 0.000946256. Clearing the local depth maps in the calculation changed 85 predictions by more than 0.001. Replacing the projected texture with white had no effect on these stock samples. The [moving replay](#moving-spotlight-and-final-stock-repeat) exercises projected lighting.

### Accounting for the N0 calls

The [scope ledger](../evidence/2026-12-15-n7-pass-ledger.json) assigns every row of the [reference inventory](../evidence/2026-12-15-n7-pass-inventory.json) once, separating immediate and deferred recording contexts. It uses exclusive counts. Summing parent and child scopes would count the same draw twice.

| R4 work | Calls | Native check or remaining owner |
| --- | ---: | --- |
| World geometry, sky, clouds, shadows and emission | 33,725 | Per-view lists, ranges, draw counts, attachments and isolated visibility tests. Includes the 14 stale local admissions. |
| Visibility, accumulation and first combine | 640 | Native shader evaluation replaces the queries, stencil masks and volume passes. Check the lighting result against native inputs and the separate R4 maps. |
| HUD geometry, strict sorting and distortion | 171 | 161 native submissions and 10 lens entries for N8. |
| Display, scope and postprocessing | 182 | N8 owns the full chain. N7 measures distortion and the linear bloom input. |
| Outside both world views | 222 | N0 identifies a 28-byte screen layout. Individual widget attribution remains open for N8. |
| **Total** | **34,940** | **34,718 in named scopes plus 222 outside them** |

The 4,943 immediate level draws split into 4,889 world and 54 forward draws. The 668 immediate dynamic calls split into 225 rigid, 376 skinned and 67 additive particle draws. The deferred lists account for 18,527 level and 1,808 animated sun draws, plus 6,805 level and 764 animated R4 local draws. Native local lists kept 750 of those animated draws. The other 174 native candidate volumes are additional work. Their lights failed the receiver geometry tests across these views.

The 50 HUD entries comprised 20 arm, 25 equipment and five lens draws. The sorted lists interleaved 62 meshes with 40 particle draws. The distortion lists contained 12 particle draws, two glass draws and five scope entries. The counts also matched 34 wallmarks, 50 emissive submissions, 108 grass batches and four distant foliage groups. The last grass batch comparison still differs at the instance level.

The ledger describes how the measured workload maps to native passes. It cannot retroactively identify the 679 dynamic material slots or eight accumulation resource identities absent from each [N0 ordered control](N0_CORDON.md#ordered-control-at-250-and-251). Later captures measure the live bindings and resulting attachments separately. Scopes with no exclusive draws remain in the ledger. Copies, dispatches and synchronization require separate evidence.

### Moving spotlight and final stock repeat

The [moving spotlight evidence](../evidence/2026-12-15-n7-torch.json) covers Release x64 `567c564de` with the private display and capture overlay. Muse Spark 1.3 implemented the two-image producer, content comparison, receiver selection and offline checker. Muse Ember 1.1 integrated staging and capture. The first moving run rejected the extra binding at play 491. Diagnostics on the next runs identified two objects with the same content hash. The final producer checks the dimensions, format, mip count and every byte before sharing that binding. The two distinct images and collision rejection have CPU coverage. This replay only exercises one distinct image per view.

At play 491 the moving torch added a 61st shadow volume. It left at 760. The reference and native routes matched. The reference took 54 atlas snapshots across six main views. All four active torch comparisons at 491, 710, 712 and 759 matched the transform and projected image matrix exactly. The largest shadow matrix difference after atlas adjustment was 2.98 × 10⁻⁸. The first torch map covered 641,187 texels against 641,195 in R4.

Changing only the projection texture to white in the offline calculation moved 31,448 sampled RGB results by more than 0.001. Removing the torch moved 15,570. Substituting R4 torch depths offline across 13,720,090 foreground positions changed the predicted torch contribution at 1,098 positions, 61 by more than 0.001. The peak difference was 0.016193. The native renderer received no R4 images. These differences remain open for visual matching.

#### Receiver precision

The frozen stock [receiver checker](../../../tools/renderer_research/level_lighting/RECEIVER.md) passed 494,418 positions in the final seven views. Maximum absolute RGB error was 0.000946256. On the additional moving route, an offline calculation using the recorded matrices and ideal comparison filtering exceeded 0.001 at **five of 1,189,298** sampled positions. Four had only sunlight and the fifth received a bright local light other than the torch. The largest error was 0.00172114. All seven components at or above 2 matched a half conversion toward zero. Four matched nearest rounding.

A private hardware probe by Muse Spark 1.3 and Muse Ember 1.1 measured all 16 binary comparison patterns at 256 × 256 subtexel positions on the RTX 3090. The debug layer stored and discarded zero messages. The 65,536 top-right-only results matched the separate two-by-two probe exactly. The measured weights alone plus truncation left one new error at play 759, pixel (391, 433). The double-precision reconstruction followed by casting UV to float placed Y at 229.5 grid steps within a texel. Float32 reconstruction and matrix multiplication placed it at 229.46875. These select adjacent weights.

With float32 reconstruction, the measured sun filter and positive half truncation, the largest absolute errors were 0.0009765625 moving and 0.0006103515625 stock. This is a hardware-specific explanation. The original measurements, stock checker and tolerance remain unchanged.

#### Integrated capture

On the last stock run all 54 forward receipts and 64 transparent mesh receipts matched. The 119 sprite submissions included 12 distortion draws. Two glass draws shared the mask. Distortion changed 1,551 pixels, none on the arms or equipment. The [four paired highlights](#live-highlight-control) passed again. Against the previous culled build, all 548 files were present. Six particle receipts and one meadow receipt changed. The FP16 scene differed at 178 pixels by at most 0.000244140625. One display pixel differed by one code. This repeat is not byte-exact.

The [combined preview checks](../evidence/2026-12-15-n7-preview.json) cover the same binary on the combined N6 route. All 2,962 presents retired. All 21 UI checks passed. Five captured frames matched the post-UI planes outside the label. The private 2560 × 1440 HEVC export has 1,280 gameplay frames followed by six identical menu frames and a 144-frame hold. It runs for 28.6 seconds at 50 fps, without audio. The label is present once. The renderer still uses a provisional SDR transfer. Interiors are dark, the zoomed lens is unfinished and the video does not demonstrate interactive play or real-time performance.

#### Reproduce the final checks

Use the M2 dry Cordon inputs, independent sun cascades and test mutex. Keep `-level_live_no_import`, all material and animation inputs, `-level_deferred` and `-level_sun`. Add `-level_fx`. Use a new capture directory per run. For stock use `cordon.imr` with `-level_live_frames 80,250,251,800,1775`. For movement use `n6-h.imr` with `-level_live_frames 80,250,251,439,441,489,490,491,710,712,759,760,1769,2500`. Both include PiP at 250 and 251. Check [lifetime](../../../tools/renderer_research/level_life/README.md) with `--local`. For the preview, replace the level capture selectors with `-level_ui -level_ui_dir <new-directory> -level_ui_frames 300,477,647,648,2957 -level_ui_exit_menu` and use `n6-all.imr`.

For the stock replay, use Python 3.11 with NumPy, set `$log` to the engine log, `$dump` to its capture directory and `$out` to a separate report directory. Use the paired witnesses from the private highlight archive. Run the same highlights command separately on the clamped control and require failure.

```powershell
$tools = "tools/renderer_research/level_lighting"
$pins = "docs/renderer/evidence/2026-12-15-n7"
py -3.11 -B "$tools/receiver.py" --local --log $log --dump $dump --pins "$pins-receiver-reference.json" --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 --output "$out/receiver.json"
py -3.11 -B "$tools/forward.py" --log $log --dump $dump --pins "$pins-forward-stream.json" --water-pins "$pins-water-inputs.json" --output "$out/forward.json"
py -3.11 -B "$tools/highlights.py" --dump $dump --witnesses $witnesses --output "$out/highlights.json"
```

## Independent review and additional controls

Claude Opus 5.5 at Medium reviewed `87e2feb47..31388b4c2` against Release `567c564de`. The initial review passed all four milestones and blocked HDR readiness. The four stock witnesses survived the transparency pass but no changed transparent pixel carried a highlight. The original clamp binary also predated the integrated renderer. The reviewer reran the stock receiver, forward and highlight checks, the earlier negative control and 688 lighting tests. The reviewer verified the first-person receipts and near depth against the earlier equipment capture, inspected decoded preview frames and compared sun receipts and depths. The reviewer did not repeat hardware runs.

### Animated sun receipts

[Final receipt comparison](../evidence/2026-12-15-n7-review-sun.json) uses the 65-word header followed by 12 words per bone. For each of the 21 maps the D24, static and tree files match the M2 and M3 positives. Five animated files differ. All 21 animated receipts match both later local-shadow runs `lc3` and `lk1` exactly.

At play 800 the middle and far lists retain the same objects and geometry. Object 8499, child 1, at zero-based record 70 in the middle list moved from (−208.98770, −19.44799, −140.18239) to (−208.95062, −19.40128, −139.95543). Its LOD changed from 0.33223844 to 0.33307266. Two palette records per list changed. The maximum absolute palette difference was 2.3892.

At play 1775 three entries in each cascade changed geometry or ownership. Two mesh hashes moved from object 8499 to 8485. The other entry changed from a 9,528-index selection on 8485 to a 258-index selection on 8499. The three list lengths stayed at 54, 87 and 100. This is measured actor and selection variation between builds. Its cause is unresolved. The same texels won the depth test despite those submission differences.

The review also flagged the inner `cookie_mismatch` diagnostic on an out-of-range volume index. The current harvest checks the complete sorted count against the 64-volume cap and reports `volume_count_limit` before entering the loop. The index starts at zero and advances once per item. The redundant inner diagnostic remains imprecise if a future caller bypasses that check. The two-image path still lacks a distinct-image GPU case. R4 colour matching for sprites and transparent meshes remains open.

### Requalifying the distortion clamp

The [H2 repeat](../evidence/2026-12-15-n7-review-clamp.json) used the unmodified final engine with the same private display label and a separate build changing only the final distortion sample. DeepSeek V4.1 Flash (OpenCode Go) supplied the RGB clamp. The baseline `hb1` and negative `hc1` used identical 265-frame inputs. Every route row matched. Both retired 651 presents. Compared with the full stock route, the short replay matched the first 262 rows through play 251 and diverged at shutdown.

The initial comparison with the full stock capture `ls` found a different additive group order. At main play 251 pixel (1573, 543), green changed from 58 to 59. A new unclamped replay reproduced the negative run's particle receipts. With that order matched all 397 files outside bloom input and scene matched byte for byte, including all five SDR images. Each of the two FP16 boundaries changed at 81,149 components across 66,799 pixels. All ten changed files exactly matched the predicted RGB cap with alpha intact. The four witnesses failed eight comparisons, with display red still 255. This requalifies the old clamp on the final revision.

### Additive sprite over a live highlight

The [H1 paired test](../evidence/2026-12-15-n7-review-add.json) uses controlled placement. None of the pixels changed by natural transparency in the seven stock views carried RGB above one before or after blending. The original highlights established preservation on untouched pixels. They could not detect a clamp confined to the transparent draws.

Muse Spark 1.3 added a private test draw after sorted particles and meshes, before the transparent capture. The production vertex and pixel shaders, additive pipeline, geometry depth, later distortion and capture code stayed unchanged. A quad used the normal index buffer, identity view-projection and clip depth 0.5. The first SRV returned white by component mapping and the second read the actual position plane. A red vertex with alpha one gave linear red one after the shader's depth falloff and power function. A one-pixel scissor selected the same coordinate in each view at plays 250 and 251. Blending added one to the existing red with the production ONE/ONE factors. The negative repeated that draw with a red-only MIN operation to cap the **blended** value at one before readback.

The prediction was frozen before either run. The positive matches the prediction. The table shows measured red for both runs. Lit, Transparent, Bloom input and Scene use RGBA16F in linear Rec.709/D65 with pre-exposure 1. Display uses RGBA8 UNORM.

| View and pixel | Case | Lit | Transparent | Bloom input | Scene | Display |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Main (1368, 9) | Add | 1.380859375 | 2.380859375 | 2.380859375 | 2.380859375 | 255 |
| Main (1368, 9) | Cap | 1.380859375 | 1 | 1 | 1 | 255 |
| PiP (1245, 265) | Add | 1.05078125 | 2.05078125 | 2.05078125 | 2.05078125 | 255 |
| PiP (1245, 265) | Cap | 1.05078125 | 1 | 1 | 1 | 255 |

The baseline `hb1`, additive `ha1` and capped `hn1` matched all 265 route rows and the five particle receipts. All three retired 651 presents each. Each comparison covered 407 files. Only 12 changed, each by one red component at the selected pixel. The four additive observations passed exactly. The cap failed all 12 expected comparisons at Transparent, Bloom input and Scene. In both comparisons the other 395 files, including all five SDR images, matched byte for byte.

For reproduction use the private overlay of `567c564de` with the short `n6-wx251.imr` route and `-level_live_frames 80,250,251`. Set `OGSR_HDR75` to `add` for the positive and `cap` for the negative. Use the same binary for both and separate empty output directories. Run [highlights.py](../../../tools/renderer_research/level_lighting/HIGHLIGHTS.md) with the positive witness object from the evidence for **both** captures. The plays and both views are mandatory. Compare the raw planes to the unmodified stock output with matching particle order. The private overlay, raw planes and executable stay outside the repository.

This proves range at the natural lighting and controlled blending boundaries. The PiP witness is outside the R4 lens scissor. Native bloom filtering, adaptive exposure, lens-visible highlights and HDR display output remain untested here.

### Independent recheck

**Claude Opus 5.5 at Medium passed HDR readiness and the full N7 phase.** The reviewer examined the changes from `31388b4c2` to `48df86481`, compared the private overlays with `567c564de`, reran the [witness checker](../../../tools/renderer_research/level_lighting/HIGHLIGHTS.md) and independently compared all 407 capture files in each pair. The reviewer used the archived hardware outputs and executable hashes without rebuilding or rerunning the game.

| Frozen expectations | Capture | Failures | First affected boundary |
| --- | --- | ---: | --- |
| [Additive sprite](../evidence/2026-12-15-n7-review-add.json) | Stock `hb1` | 12 | Transparent, because the controlled draw is absent |
| Additive sprite | Positive `ha1` | 0 | All four observations match |
| Additive sprite | Blended red capped in `hn1` | 12 | Transparent |
| [Original highlights](../evidence/2026-12-15-n7-review-clamp.json) | Stock `hb1` | 0 | All four observations match |
| Original highlights | Distortion RGB capped in `hc1` | 8 | Bloom input |

Both controls preserved the lit plane and every SDR output. The first detects range loss during transparent composition. The second isolates a later loss during distortion. The reviewer accepted the controlled placement and the documented [remaining differences](#animated-sun-receipts) within the dry replay scope. Neither test establishes final display parity.
