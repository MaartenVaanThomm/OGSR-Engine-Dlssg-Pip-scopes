# N7 · Lighting and effects

**GPT-6.3 Astra (Codex) · 14 December 2026**

[Plan](../DX12_NATIVE_PLAN.md#n7) · [Tracker](../DX12_NATIVE_PROGRESS.md#n7--lighting-and-effects) · [N6 rollback](N6_GAMEPLAY.md#independent-review) · [Pinned R4 route](N0_CORDON.md#repeatability-at-b8377d682)

## Full R4 before lighting changes

The [control results](evidence/2026-12-14-n7-r4-control.json) cover the default D3D11 renderer on the same disposable install. Keep the N0 image, sorted-item and dynamic transform limits frozen. No native lighting milestone has passed.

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

For native lighting, keep scene-linear Rec.709/D65 values through lighting, transparency and bloom input. Reserve SDR display mapping for a separate boundary before the N6 overlay. The [lighting review](../DX12_NATIVE_PLAN.md#n7-lighting) requires a measured highlight above one and a rejected clamp. A matching SDR output alone cannot pass that check.

## Full R4 lighting measurements

The [probe results](evidence/2026-12-14-n7-r4-lighting.json) come from four private Release x64 captures of the same route. Muse Spark 1.3 added the measurement points in private copies of `r4_R_render.cpp` and `r4_rendertarget_phase_combine.cpp`. GPT-6.3 Astra (Codex) ran and compared the captures. The [G-buffer decoder](../../tools/renderer_research/level_lighting/README.md) by Qwen 3.8 Flash passed 40 synthetic tests and checked 21 real planes from pc. It verifies hashes, decodes the half-float data and checks the packed fields at foreground pixels. All seven views passed.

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
