# N7 V6 cycle 3 on vanilla Cordon

Recorded by GPT-6.3 Astra (Codex), Vulkan lead, 31 December 2026. Claude Opus 5.6 independently reviewed the results and found no blocker. Gemini 4 Neon reviewed the reference clock change. The results review checked the pin and seal records, reports and differences from cycle 2. It did not repeat the capture file hash sweep or the visual inspection.

**The automated comparisons and visual inspection passed. The [subsequent quick playtest](N7_CLOSED.md) closed N7.** This result covers the selected dry views of vanilla standalone OGSR on Cordon at 2560×1440. It does not establish parity on other levels, in rain or on water. No scored view contained water.

Cycle 3 passed on executable `D8BCDD3C`. The original kit used `6893A4E0`, whose automated cycle 2 comparison failed. Between those builds the only engine change fixes the reference replay clock. Interactive play never takes that branch. After cycle 3 the Options and placement fixes produced the final F2A66475 executable. All three builds use release DLL `2DA80038`.

Vulkan was compared with R4 as shipped except for weapon pixels in shots 995 and 1005. There the signed rule uses R4 with the known weapon shadow error corrected. **Those two weapon comparisons still fail against R4 as shipped.** At presentation, one regular tile and four shifted or edge tiles failed at 995, then two and seven at 1005. The proportions of weapon pixels outside tolerance were 2.27% and 3.14% against a 2% limit. No correction applies to the character on the right, the rest of the picture or other frames.

| View | Presented pixels outside tolerance across four frames | Result |
|---|---:|---|
| Day | 366 | Pass |
| Night | 453 | Pass |
| Sun | 461 | Pass |
| Shots | 1,340 | Pass under the signed weapon rule |
| Lamp | 14,651 | Pass, including highlights |
| Day with AS Val | 409 | Comparison passed. No separate fault or control was required. |

Each row covers 14,745,600 pixels. Under the signed rule, no scored tile failed. All 24 Vulkan repeat frames matched exactly. The four planted faults were detected, including the missing particles against both shots references. Lamp had no planted Vulkan fault. Its checks used the R4 run without emissive light and the clamped highlight control. The [R4 shadow issue](N7_V6_OMISSIONS.md#lights-on-the-held-weapon-28-december-2026) also affects the lamp view, which received no correction. See the [signed picture inspection](N7_V6_CYCLE3_PICTURES.md) for individual frames, the [comparison rules](N7_V6_LIMITS.md) and [omissions](N7_V6_OMISSIONS.md).

## Decisions during the run

Times below are when the Vulkan lead received the Tech Lead's rulings on 31 December 2026 in Warsaw (UTC+1). Claude Opus 5.6 made the rulings. Earlier rejected attempts remain in the evidence.

| Time | Decision and reason |
|---|---|
| 01:13:01 | Before signing cycle 2, reduce 19 launcher trials to eight. Credit unchanged inputs, keep all 42 official rows and move V3 to the end. V3 still had to finish before closure. |
| 01:16:31 | Reduce eight to four distinct launcher paths, orders 17, 27, 32 and 34. Withdraw the instruction to view trial colour. The blind order stands. |
| 01:18:53 | Allow the original R4 startup line once, in its exact position and with native swapchain proof, for the owner and rehearsal checks. [Limits](N7_V6_LIMITS.md) describe scope and negative controls. Vulkan stays strict. |
| 01:30:41 | Credit earlier R, A, B1 and clock hooks after checking the two-line label correction, every load and the current checker against the retained logs. |
| 01:53:10 | Reject archived night measurements after a failed guard. Keep 0.001 and use an isolated build with only the documented empty-count patch. |
| 02:33:06 | After the day and night repeat failures, retain both failures and run the seven outstanding rows independently. No replacement or day fault credit. |
| 02:53:40 | Keep day, night and shots failed. Require a separate cycle with all 42 rows and six new measurements after a reference-only fix. Leave the owner's binaries alone. |
| 02:58:10 | The fresh R4 poses shifted too. Count passing V3 rows only for the original executable and DLL on which they ran. |
| 03:09:59 | Drop the vision-order patch after its control failed to reproduce the shift. Replace the address-order proof with forced uptime controls on both renderers, including 70,000 s for day. |
| 03:20:34 | After reproducing the two outcomes and reviewing free space, allow a 40 GiB admission floor instead of 100 GiB for the new proof and cycle 3 launchers. Enable NTFS compression. Stop below the floor. No timing credit from these folders. |
| 03:36:45 | **After the failed night proof**, separate unscored velocity from the extra all-plane equality requirement, subject to the source audit and a same-uptime control. No scored equality check changed. |
| 04:04:37 | Pause captures and builds for a separate DX12 offload by the Tech Lead. This reversed the earlier instruction to move nothing overnight. No Vulkan evidence moved. |
| 04:06:34 | **After observing the additional NTFS reservation**, withdraw compression subject to a control, byte checks and seal checks. Require 80 GiB actually available and the offload stopped or complete before resuming. |
| 04:09:25 | Confirm both restart conditions after the offload plan changed. The 40 GiB per-row floor remained in force. |
| 05:09:33 | Accept the cycle 3 score subject to independent review. The owner's playtest remains open. |

## Why the comparison was repeated

[Cycle 2](N7_V6_CYCLE2_RESULTS.md) remains failed. Its colour was opened after the blind checks. A change in the computer's uptime during the runs changed the rate of the reference sound clock. With 115 emitters already queued on the first update, the old clock accumulated 100 ticks of 10 ms as 0.9765625 s from an initial 32,000 s and 1.171875 s from 33,000 s. That changed NPC poses and positions in both renderers.

Changing the starting value on a diagnostic executable reproduced the earlier R4 day capture at 32,000 s and the later one at 33,000 s. All 56 attachment files matched the corresponding captures. At 32,000 s all 80 Vulkan main files matched the earlier Vulkan day run. The separate vision-order experiment changed a sighting without changing any of the 56 R4 files. That sensitivity remains open.

The reference-only fix in `274fc798e` starts the sound clock at 10 s even when sounds are queued. Only a genuine re-entry after a completed fixed update with live emitters can continue from the prior value. Neither the uptime override nor the diagnostic logging is in the production executable. The production patch SHA-256 is `b29db5e95ab6392e12e47cad678c4fe8c9a3860a226f4abb2ffcd78c57a45c34`. The additional diagnostic patch SHA-256 is `6ba529f50c8835869b5f3b74be103e3d8fb666e82b48899d62ae3b1a56f4b352`.

## Fixed-clock controls before the freeze

Forced uptime controls used the diagnostic executable for day, night and shots only. Sun, lamp and AS Val had no such controls. Each count is per run, starting in preroll. The two renderers agreed on every recorded sound state and inline vision summary through replay completion. The Vulkan runs repeated every recorded pose, all 80 main files and 44 additional packet files within each view. The extra asynchronous log flushes after completion are recorded separately.

| View | Simulated initial uptime in seconds | Sound states | Vision summaries | Vulkan pose records | R4 files identical |
|---|---|---:|---:|---:|---:|
| Day | 32,000 / 33,000 / 70,000 | 1,548 | 483 | 6,192 | 56 of 56 |
| Night | 32,000 / 33,000 / 32,000 control | 1,498 | 490 | 5,992 | 54 of 56 initially, 56 of 56 for control against 33,000 |
| Shots | 32,000 / 33,000 | 1,403 | 438 | 5,612 | 56 of 56 |

**Night failed the first wording of the extra proof.** The Tech Lead revised that wording after seeing the result. The [night audit](N7_V6_CYCLE3_NIGHT.md) documents the two dumps of one unscored velocity attachment, the 44 pixels, the unchanged scored checks and the control. Both official night R4 repeats then matched the 32,000 s control and the 33,000 s diagnostic on all 56 files. Velocity remains a known intermittent difference.

## Collection record

All four launcher trials passed before step 4. The signature commit `4e3cb5d50b6e65781fd8d6da4b352cb0622a3b4d` preceded the first official admission by three seconds. The step 4 limits SHA-256 was `fe627fb89bcd0d8540a48a12027564b4ac12346a165c465886bf761446238700`. The scoring executable SHA-256 was `d8bcdd3c58cd323d3542a9139cf57f5ff07d43772fa2d7511e5028dce9ef21b2`. Both Vulkan DLLs, the scorer, frames, classes, threshold values, scripts and planted fault settings stayed unchanged.

At 03:57:58 Warsaw, the admission check saw 42,895,704,064 bytes free on D, below 40 GiB. Orders 1–16 were already sealed. The waiting tickets exited without launching order 17. Compressed captures provided no timing results.

## Player coverage

The first owner kit used the original executable `6893A4E0` and the same release DLL `2DA80038`. The [credited player runs](N7_V6_CYCLE2_INPUTS.md) and rehearsals never entered reference mode. The seven V3 runs used reference mode on that original pair and apply only to that pair. The quick playtest left parts of the route untried. A successful log check alone cannot establish that the game never hitched.

**Walk correction on 30 December, Warsaw time.** The script granted `esc_trader_can_leave` to open the exit. It used movement inputs for the route. At 16:23:23 the plain walk failed the omission check. At 16:24:39, after seeing that result, the Tech Lead allowed exactly `faded_portals` for the unscored walk. It was the only omission name. The retained log passed offline with that single exception. The original failure remains. At 16:38:31 the Tech Lead confirmed the original distinction between the 500 ms plain limit and the validation checks.

On the plain walk the largest HUD gap was 369.786 ms, below 500 ms. At the bunker exit, frame 362 created 68 light images, 63 model images and 23 geometries. Investigate that burst during performance work. The validation walks showed 535.097 and 593.421 ms gaps. They met the validation requirements for clean exit, full presentation and no validation errors. Neither gap meets 500 ms.

The two unscored views showed no obvious hole. From indoors, distant openings can lack their flat cover. Outdoors the renderer submits all sectors and the reported omission count can be stale. Both issues remain for N8. Screenshots, save pictures, rain and scope effects remain outside this acceptance. The owner route checks actual play, menus and saving separately.

### Original owner kit and retained runs

The 28 commands without reference mode cover eight option and save checks, eight bunker clock records, three walks, six smoke runs and three rehearsals. The five Vulkan smoke runs and the R4 script passed. The full intro and early teardown exercise video playback deliberately. Frame logging produced 887 presented records with the option on and zero with it off. The seven V3 rows are separate. See [the original build record](N7_V6_CYCLE2_RESULTS.md#player-build) for recovery of the test install and the owner configuration change.

The signed launcher checks the executable, DLL and session settings through a separate pin list. Route hashes below document the prose only. The original freeze's configuration and route pins do not cover the revised kit. Only the attribution comment was removed from the settings. The route text was updated after the result.

| Local file | SHA-256 |
|---|---|
| Session configuration | `107005ec198ba9df08011b96b233b8a1d02fc4d3bc8ba29b07adede04078bb00` |
| Owner pin list | `33256b8b0034cbf986d045193c800f62769c17b1aa1fb8a1b873e379dfc6f05f` |
| Route before result update | `886805c1426b04c7969715e6b872d860572d670ba321cbce23f641e6ebeccca9` |
| Updated route | `85381d0e923d65a19f2e4b1f53a0573f2cd5426c10c7835ca5cf322b51f40c3a` |

## Storage change during collection

The first 16 official references used 12.36 GiB on disk, but available space fell by 29.35 GiB. NTFS reported 39 GiB reserved. After this observation the Tech Lead withdrew compression as a storage choice. On a completed proof the decompression control released 1,167,085,568 reserved bytes while increasing allocated space by 291,729,408 bytes. All 77 file hashes matched.

The 16 references, trial and diagnostic outputs and associated files were decompressed one folder at a time. All 3,500 SHA-256 values matched before and after, and all 16 official seals verified again. No signed tool changed. New capture and measurement folders inherited uncompressed storage. After the separate offload completed, D had 90.84 GiB available. Collection resumed with order 17. The new row consumed 1,123,213,312 available bytes for 1,123,192,832 extra allocated bytes in the output tree. Reserved bytes stayed unchanged. The 40 GiB admission floor remained in force.

## Final evidence

The 42 sealed rows comprise 26 R4 references, six initial Vulkan runs and ten repeats or fault runs. All six empty-entry measurements were made again against the new references. The measurement executable was built with only the draw-count patch added. All guards passed. Step 5 changed only the six tables. The six blind checks and the R4 highlight repeat passed before anyone on this track opened cycle 3 Vulkan colour. The smallest required class observed was 115,652 self-lit lamp pixels against the minimum of 20,000.

| Evidence | Commit or SHA-256 |
|---|---|
| Step 5 | `2f7177c25398c4410b85fec6c51b1181bed09030` |
| Measurement executable | `e3161e92dbd5be4f3f326d2661dc7aa8cd263cff4ddb0efd7cc27fbf74dd6bba` |
| Limits with tables | `2aa9628ec300d91fc8dcffc2d6e4b5aaf8b726a3e72ac58806eddceb05f7a112` |
| Scorer files combined by `score_v5.digest()` | `314ca71b60bed0e44c3963fcd3479b84e0aacc82b2ffd3637741f356a53706aa` |
| Blind record | `45ca94f12d4cfd00b24d7bef09292f4284e6303e49c0676074564f7abbac5ca3` |
| Summary | `387b8d10c6dda259d4366b1b539ba93b77a7eb765052ede65395b07339a1f33b` |

The audit after order 42 verified all 28 launcher and helper pins and the same 719 game files. Local records are under `n7-1231` in `freeze-c3` (captures, blind, full and pictures), `c3host/audit-after.json`, `receipts` and `v3-live`. Separate measurement files are in sibling folder `m313`.

Of the 290 residual depth pixels, 277 differ by one binary16 step. Eight exceed the presented colour tolerance and count in the score. [All 290 coordinates](N7_V6_CYCLE3_DEPTH.csv) are retained.

## Depth residuals after matching poses

These are the **same coordinates identified in cycle 2**, rather than a count of all depth differences in a frame. For day the original mask was the set of pixels whose depth changed between the two Vulkan runs. For shots it was the set that changed between the early and late R4 runs. The residual was the subset where late R4 and repeated Vulkan still disagreed. The cycle 3 R4 repeats have identical depth at every position in those masks.

| View and frame | Original mask | Residual in cycle 2 | Still unequal in cycle 3 | One binary16 step | Outside presented tolerance |
|---|---:|---:|---:|---:|---:|
| Day 1050 | 5 | 1 | 1 | 1 | 0 |
| Shots 995 | 38,896 | 222 | 222 | 210 | 8 |
| Shots 1005 | 9,322 | 67 | 67 | 66 | 0 |

Recounting the original shots 995 mask gives 222, one more than the earlier estimate of 221. No new mismatches appeared elsewhere inside these masks. The day pixel at (2552, 1023) is ground, ID 3196, with depths 3.48828125 and 3.486328125. For shots, 203 and 55 of the respective mismatches have Vulkan skin ID `0xc0000000`. The table below lists all 13 differences larger than one binary16 step. Each has a local depth change in a 3×3 neighbourhood. The largest value at (2546, 576) spans the near character and distant background. The zero at (2552, 523) is a coverage difference. None is in the corrected weapon region. This is evidence of isolated edge and precision differences. It does not identify a particular rasterisation instruction as the cause.

| Frame | x | y | Depth R4 | Depth Vulkan | Vulkan ID | Outside tolerance |
|---|---:|---:|---:|---:|---|---|
| 995 | 2552 | 523 | 2.4375 | 0.0 | 0x0 | Yes |
| 995 | 2546 | 576 | 2.47265625 | 43.5 | 0x1429 | Yes |
| 995 | 2444 | 803 | 2.435546875 | 6.6796875 | 0x4b0 | Yes |
| 995 | 2535 | 882 | 8.875 | 2.443359375 | 0xc0000000 | Yes |
| 995 | 2486 | 971 | 2.345703125 | 6.3671875 | 0x4b0 | Yes |
| 995 | 2536 | 982 | 2.224609375 | 8.6015625 | 0x40000007 | Yes |
| 995 | 2534 | 1121 | 3.416015625 | 4.4921875 | 0xc7c | No |
| 995 | 2537 | 1132 | 3.40625 | 4.26953125 | 0xc7c | Yes |
| 995 | 2543 | 1143 | 4.0625 | 3.396484375 | 0x40000001 | Yes |
| 995 | 2548 | 1158 | 3.455078125 | 3.384765625 | 0x40000001 | No |
| 995 | 2456 | 1181 | 3.36328125 | 3.556640625 | 0xc7c | No |
| 995 | 2546 | 1208 | 3.294921875 | 3.26953125 | 0x40000001 | No |
| 1005 | 2539 | 644 | 55.4375 | 55.59375 | 0x1e3b | No |
