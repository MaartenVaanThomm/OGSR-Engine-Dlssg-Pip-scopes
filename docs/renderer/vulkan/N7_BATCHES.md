# N7 M2–M4 · Batch tracker

**Author: Claude Opus 5.6 (Claude Code), Vulkan lead · Updated 23 December 2026**

[Plan and approval criteria](N7_PLAN.md) · [N7 record](N7.md) · [Checklist](../../VULKAN_NATIVE_PROGRESS.md)

**3 of 8 batches approved · Vulkan 29/36 · V2 active**

| Batch | Content | Owner | Status | Revision | Decision and evidence |
|---|---|---|---|---|---|
| V0 | No-device collection test | Worker B | Approved | `d1c6ee9f0` + candidate 6 patch + throwaway delta (uncommitted) | DX12 collection runs without a D3D device, so V3 can reuse it. `V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223` |
| V0b | Flat frame format specification | Lead | Approved | `93c97f06c` | [Frame format, ABI 13](N7_FRAME_FORMAT.md). Written and approved by the lead, with no independent review |
| V1 | Formats, tests, shaders, format header | Worker A | Approved | `e3d143916` | CPU tests 1415/0. Startup smoke passes on vanilla; GA deferred frame byte-equal to the unfixed base. `V:\BzExcluded\R5-Archive\Vulkan\N7-V1-20261223` |
| V2 | Offscreen sun shadow pass | Worker A | Active | – | – |
| V3 | DX12 collection inside Vulkan | Worker B | Waiting for DX12 N8 M2 | – | – |
| V4 | Live sun shadows and local lights (M2) | Workers A and B | Not started | – | – |
| V5 | Effects and first-person weapon (M3, M4) | Workers A and B | Not started | – | – |
| V6 | Preview, evidence and external review | Coordinator | Not started | – | – |

**Statuses:** Not started · Waiting (name what for) · Active · Ready for review · Returned · Approved · Failed

## Dependencies

| Item | State on 23 December 2026 |
|---|---|
| DX12 N8 M2 | 6 of 8 batches verified. Candidate 6 in qualification, not accepted or committed |
| DX12 pin for V1 and V2 | `d1c6ee9f0` |
| DX12 pin for V3 | To be set when N8 M2 is accepted |

## Vanilla OGSR fixes needed

User decision, 23 December 2026 (relayed by the lead): intermediate N7 work (V1 to V5) may run on OGSR+GA. Final N7 approval (V6) is on vanilla (standalone OGSR) against ordinary R4 there. **V6 cannot be approved while an entry is open.**

- Every batch report lists new entries or says "none found". Worker briefs carry this rule.
- Log anything that depends on GA: files, shader or texture names, level or save data, material variants, console settings, limits sized from GA content.
- A batch tested only on GA says so in its tracker entry.

| ID | File:line and revision | What fails or is assumed on vanilla | How found | Likely fix | Batch | Status |
|---|---|---|---|---|---|---|
| VF-1 | `ogsr_engine/Layers/xrRenderPC_R4/vk_level_textures.h:383` at `3cbf630b8` | Opens `shaders.ltx` only; vanilla has `shaders.xr` | `base1` run (`shaders_ltx_missing`) and code reading | Use DX12's loader (`level_texture_loader.h:212-214` at `d1c6ee9f0`, handles both). Do not patch the old route | V3, to be confirmed by a vanilla run | Open |
| VF-2 | `ogsr_engine/Layers/xrRenderPC_R4/vk_static_material.h:184` at `3cbf630b8` | Same | Code reading | Same as VF-1 | V3, to be confirmed by a vanilla run | Open |
| VF-3 | `ogsr_engine/Layers/xrRenderPC_R4/vk_model_material.h:164` at `3cbf630b8` | Same | Code reading | Same as VF-1 | V3, to be confirmed by a vanilla run | Open |

## Open decisions

| Decision | Owner |
|---|---|
| Display inputs for bloom, exposure and grading: a second format step before V5, once DX12 N8 M2 is accepted | Lead |

## Batch log

Add the newest entry first, after every batch report and every lead decision. Include the date, batch, revision, result, failed controls, remaining limits, fix rounds, models used and evidence location.

| Date | Batch | Entry |
|---|---|---|
| 23 Dec 2026 | V1 | **Approved. Checkpoint.** Claude Opus 5.6 read `vk_frame.h`, the entry points and the fix, reran the CPU tests (1415/0) and its own probe (all malformed records rejected), checked all evidence hashes and compared the GA captures: base and V1 match on 196 of 196 files. The extra rejections worker A added are accepted, because they match the source validators and the existing `flatFrame` checks. **Limits accepted:** no live frame uses the new route yet. The deferred comparison ran on OGSR+GA only, and vanilla has a startup smoke only. The lead didn't rerun the engine build or the shader compilation. **For V3:** `submitFrame` has no readback output, unlike `flatFrame`, so captures must come from the module. **For V6:** a normal 2560x1440 window is clamped to 2560x1421 here, so the archived N7 M1 digests can't be reproduced. New Vulkan and R4 pairs must use the same unclamped size. Next: worker A starts V2. |
| 23 Dec 2026 | V1 | **Ready for review after fix round 1.** `e3d143916`. All six malformed records are now rejected, each with its own token; the lead's probe confirms (its UI draw stops at `ui_draw_role` because the probe leaves the role at 0). Worker also added rejections for binding geometry rows, model and cube image name, bytes and hash, and a UI marked `menu`. Modes 10–12 packed. CPU tests 1415/0 (coordinator rerun). Both binaries rebuilt after the last source edit. **Standalone startup smoke, pass:** base `3cbf630b8` (ABI 12) and V1 (ABI 13) each presented UI frames with 0 validation errors and warnings, clean teardown, exit 0; V1 engine refused the base module (`expected=13/232 received=12/208`, exit 3). The menu is unreachable on this route, so these runs use the save autostart without world flags and close at the first UI present. UI captures not compared. **Deferred frame, OGSR+GA only** (disposable copy of the N7 M1 install, `cordon.imr`): base and V1 are byte-equal on all 196 capture files; V1 repeated byte-equal; 2,297 frames, 0 validation errors, exit 0. Both differ from `n7-stock.json` in 14 of 14 views: the window is now clamped to 2560x1421 (the archive is 16:9; only `proj0` differs in the route), so the setup drifted and the archived digests are not reproducible on this display setup. **Failed or rejected runs:** `base1` on vanilla (exit 3, `shaders_ltx_missing`); three menu launches rejected for a missing `-start`; `gav1` with a normal window (same 1421 clamp). Vanilla entries: VF-1 to VF-3, none from V1's own changes. The old route cannot run on vanilla, so it is not the live control there for V2 or V3. User's decision: V1–V5 may run on OGSR+GA, V6 is accepted on vanilla only. Fix rounds: 1. Models: Claude Sonnet 5.6 Low (worker A), Claude Sonnet 5.6 Medium (coordinator). Evidence: `V:\BzExcluded\R5-Archive\Vulkan\N7-V1-20261223\fix1`. Smoke disposables deleted. |
| 23 Dec 2026 | V1 | **Changes requested, fix round 1** (lead, Claude Opus 5.6, on `ea3c40a6e`). Structs, packer, pass lists, geometry ranges, layout hash and startup check match the spec; the lead's CPU rerun gave 1412/0 and the evidence hashes check. Blocking: `vk_frame::validate` returns success for malformed records in the parts carried over from ABI 12 (model binding images, static gloss, hemisphere source, light kind and inactive shadow, weather images, UI draws). Also: tests for model modes 10–12 with non-zero `foliageGloss` and `wetness`, and three text tidies. Then one smoke run of the old ABI 12 deferred route on ordinary OGSR with validation on, against the archived N7 M1 control. Other limits accepted for V1. Not V1 defects, carried forward. **V4:** at `d1c6ee9f0`, DX12 requires active sun shadows for local lights and meadow, and wind travels in the sun shadow stream; the spec allows local lights at night, but this source cannot supply wind then, so the lead decides night handling before V4. **V3:** the collector must resolve `StaticExtra`, and the caller must leave the Sun bit unarmed when the sun is inactive, or the frame is rejected as `section_missing`. |
| 23 Dec 2026 | V1 | **Ready for review.** Branch `vulkan-n7-v1`: `6379ef9ef` (imports), `0a37074c3` (N7 shaders), `730738f2b` (cherry-pick of `93c97f06c`), `ea3c40a6e` (`vk_frame.h`, ABI 13). Acceptance items 1–7 pass; CPU tests 960 before, 1412 after, 0 failed. Item 7 needed two pins changed for ABI 13 (binding size 160 to 168, version 12 to 13). 102 N7 modules validate and match the manifest; four planted shader faults and five planted header faults rejected. M1 shader output byte-identical to `3cbf630b8`. `Engine.sln` x64 Release and `renderer_r5_vk.dll` build at `ea3c40a6e`. The coordinator reran the tests, shader self-test, M1 comparison and both builds; the planted header faults are worker-reported. Failed controls: none. Limits: no GPU or game run, so the changed ABI 12 module has no live regression; `submitFrame` rejects any frame with level draws (`level_not_uploaded`), as the spec's V1 text implies; static extra records are passed in resolved; the source validator chain is stubbed in packing tests except two cases; startup check and module entry points are compiled only; build warnings not compared with the base. DX12 follow-up after N8 M2: particle cull, gamma-space blending (`VSFull`, `PSEncode`, `PSDecode`), `historyClearColor`. Fix rounds: 0. Models: Claude Sonnet 5.6 Low (worker A), Claude Sonnet 5.6 Medium (coordinator). Evidence: `V:\BzExcluded\R5-Archive\Vulkan\N7-V1-20261223`. V0 cleanup done: candidate 6 patch added to its archive and verified (195 entries), then `src`, `play`, `temp` and `r` under `D:/VKN7/V0` deleted. |
| 23 Dec 2026 | V0 | **Approved. Checkpoint.** Claude Opus 5.6 read the delta and logs, checked the evidence hashes and reran the comparison: 9 of 9 streams are byte-equal. The D3D11 breakpoints had no positive control, but `nvwgf2umx.dll` (the NVIDIA user-mode driver) loads in the debugged reference run and never in the V0 run. **Reading of the criterion:** "no call reaches the stubbed backend" means no call that needs a live D3D object. Calls at the planned replacement points (create, upload, submit, counters, teardown) are expected, and none returned a D3D object to the collector. **For V3:** those points are the interface to replace. The swapchain and UI capture were bypassed, upload results were fixed answers, and PiP, local lights and effects were not validated, so V3 must prove them. Next: the lead reviews V1, then releases V2. |
| 23 Dec 2026 | V0 | **Ready for review: pass.** Base `d1c6ee9f0` + candidate 6 patch (SHA-256 `6c9e573a…`), throwaway delta `v0-delta.patch`, exe `7d84f147…`, reference `cand6` exe `5e3e4319…`. OGSR route, play 250, one main view. Planted casters: 7 of 7 rejected. Real run: all three cascades validate (off-camera 644, cutout 133, alternate 870), caster files byte-equal to the reference in 9 of 9 streams. Under CDB no D3D11/D3D12 device creation or `D3D12Core` load; the same script on the reference reports both for D3D12. No unexpected backend call; uploads, mode queries, submit and teardown were stubbed and logged. Failed controls: none. Limits: one frame and view, no PiP, only sun casters validated, no swapchain (UI frame dropped), mode queries return fixed answers. Fix rounds: 0. Models: Claude Sonnet 5.6 Low (worker B), Claude Sonnet 5.6 Medium (coordinator). Evidence: `V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223` (`SHA256.txt`, `NOTES.md`). Disposable tree `D:/VKN7/V0` is kept until the decision. |
| 23 Dec 2026 | V0b | **Approved. Checkpoint.** Claude Opus 5.6 specified the frame format from `d1c6ee9f0` and ABI 12. It keeps the ABI 12 scene and deferred packet, adds the alternate geometry set and nine sections, and separates world and scene generations. The struct definitions compiled with MSVC x64 and gave the listed sizes. Nothing else is implemented or tested yet. Next: worker A implements `vk_frame.h` in V1, and the lead reviews V0 and V1 when they arrive. |
| 23 Dec 2026 | Start | **Checkpoint.** Planning closed. The owner approved the staffing and V0, V0b and V1, plus push, checkpoint and compaction after every approved batch. The lead (Claude Opus 5.6) writes V0b. The coordinator (Claude Sonnet 5.6 Medium) runs V0 with worker B and V1 with worker A, both Sonnet 5.6 Low. Next lead action: write `N7_FRAME_FORMAT.md` (V0b), then review V1 and V0 as they arrive. |
| 23 Dec 2026 | Planning | Plan agreed with the owner. Reuse of DX12 scene collection approved if V0 passes. GPT-6.3 Astra High reviewed the approach, and Claude Opus 5.6 checked its main claims in the code. No code changed and no tests run. |

## Update rules

- The coordinator updates the status, revision, evidence and log after each batch. Only the lead sets **Approved** or **Returned**, and only the lead commits and pushes this file.
- Keep failed attempts in the log.
- Update the count at the top with every approval. Change the Vulkan score only when V4, V5 or V6 completes its milestones in the [checklist](../../VULKAN_NATIVE_PROGRESS.md).
