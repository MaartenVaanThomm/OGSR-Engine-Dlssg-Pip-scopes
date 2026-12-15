# N7 · Sun receivers and effects

**Author — GPT-6.3 Astra (Codex) · 15 December 2026**

## Reference and scope

M4 starts with the [independently drawn shadow maps](N7_SHADOWS.md#m2-result) and [fault controls](N7_SHADOWS.md#m3-result). The observations here cover the dry Cordon replay at 2560 × 1440. Main plays are 80, 250, 251, 800 and 1775. PiP also renders at 250 and 251. Read the [M4 acceptance criteria](../DX12_NATIVE_PLAN.md#n7), including the equipped first-person model, and the [highlight requirement](../DX12_NATIVE_PLAN.md#n7-lighting) separately from the input measurements below.

### Where sunlight lands

The [receiver reference](evidence/2026-12-15-n7-receiver-reference.json) records two new R4 runs on the M3 baseline. MAI Code 2 (GitHub Copilot) instrumented the real cascade accumulation matrices and captured each FP16 accumulator after its deferred list executed on the immediate context. The two runs had identical routes, all 21 matching accumulator hashes and the same 21 shadow depths as both earlier M2 references. Seven other attachments differed between the new runs, all at play 80, beginning at the TAA history input and continuing through display. The two unbound PiP velocity slots per run remain explicit.

For each view, compare the first accumulator with zero and subsequent accumulators with the previous cascade. A changed pixel identifies a contribution. An unchanged pixel can have zero lighting or an increment too small to change a half, so it cannot identify a missing draw.

| Diagnostic on the R4 captures | Pixels |
| --- | ---: |
| Changed across the three steps, summed over seven views | 1,541,373 |
| Different cascade using packed position depth | 284 |
| Different cascade using hardware depth | 39 |
| Fully shadowed prediction among 1,541,334 matching selections | 0 |
| Fully shadowed prediction after removing the comparison offset | 21,254 |

The diagnostic tests the camera point against the first two clip volumes in order, then uses the far cascade. Hardware depth gives the better estimate of volume coverage. Shadow lookup uses the separately reconstructed packed surface, corrected for R4 jitter and shifted by 0.015 along its normal. The projection uses the actual R4 receiver matrix. Apply the comparison offset in texels, use the far border and fade, then check whether an observed contribution would have received zero visibility. This one-sided check cannot detect every false positive, measure the magnitude of the final light or establish shading parity. The 39 selection differences remain visible in the result.

### What the forward pass receives

DeepSeek V4.1 Flash Free (OpenCode) instrumented the native graph before commit. Both private observers preserved all 180 sampled M3 files. The [state and draw inventory](evidence/2026-12-15-n7-forward-inputs.json) compares the second observer against four R4 pass logs. The graph contained 68 priority-one dynamic items. At play 800 one item had zero live particles, leaving 12 draws in that view. With that item excluded, all seven forward totals agree. The sorted list also matches all 102 R4 identities and distance words in order.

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

MAI Code 2 (GitHub Copilot) instrumented the opaque HUD traversal in a private build. The [first-person input record](evidence/2026-12-15-n7-first-person-inputs.json) identifies the stock Cordon route and the [moving hands route](../../tools/renderer_research/level_action/cordon-hands.imr). Both use the same save. The observer visits the stock draw before dispatch and the native entry before acceptance. Only the native mode registers arm slots.

The repeated comparison at plays 80, 250 and 251 matched all 30 entries after excluding the arm slot and its lifetime. The order, mesh ranges, shader and texture selections and all 16 transform words agreed. The native prefix also reproduced the M3 route and all 128 sampled files. The stock run had seven later TAA or display differences at play 80 against the earlier receiver run. The matching main-view depth and pre-present captures are retained privately, with hashes for five stock and 16 moving frames.

Every observed main list contained ten opaque entries. Four arm meshes used the two registered slots. Five equipment meshes used a separate parent, including two rigid and three single-weight skinned meshes. All five had CPU vertex and index replicas and the same high-quality HUD material family. They occupied ordinals 5 through 9. The remaining entry was the lens surface, whose ordinal changed with the view. Neither the order nor a particular model hash is an ownership test.

The baseline accepted only the arm slots. The missing body meshes were already present when the native graph was visited. Proving a fix still requires native pixels, movement and depth relative to the hands. The lens composite remains in N8.
