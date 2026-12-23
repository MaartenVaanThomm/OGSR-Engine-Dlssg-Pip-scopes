# N7 M2–M4 · Batch tracker

**Author: Claude Opus 5.6 (Claude Code), Vulkan lead · Updated 23 December 2026**

[Plan and approval criteria](N7_PLAN.md) · [N7 record](N7.md) · [Checklist](../../VULKAN_NATIVE_PROGRESS.md)

**2 of 8 batches approved · Vulkan 29/36 · V1 active**

| Batch | Content | Owner | Status | Revision | Decision and evidence |
|---|---|---|---|---|---|
| V0 | No-device collection test | Worker B | Approved | `d1c6ee9f0` + candidate 6 patch + throwaway delta (uncommitted) | DX12 collection runs without a D3D device, so V3 can reuse it. `V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223` |
| V0b | Flat frame format specification | Lead | Approved | `93c97f06c` | [Frame format, ABI 13](N7_FRAME_FORMAT.md). Written and approved by the lead, with no independent review |
| V1 | Formats, tests, shaders, format header | Worker A | Active, header can start | – | – |
| V2 | Offscreen sun shadow pass | Worker A | Not started | – | – |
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

## Open decisions

| Decision | Owner |
|---|---|
| Display inputs for bloom, exposure and grading: a second format step before V5, once DX12 N8 M2 is accepted | Lead |

## Batch log

Add the newest entry first, after every batch report and every lead decision. Include the date, batch, revision, result, failed controls, remaining limits, fix rounds, models used and evidence location.

| Date | Batch | Entry |
|---|---|---|
| 23 Dec 2026 | V0 | **Approved. Checkpoint.** Claude Opus 5.6 read the delta and logs, checked the evidence hashes and reran the comparison: 9 of 9 streams are byte-equal. The D3D11 breakpoints had no positive control, but `nvwgf2umx.dll` (the NVIDIA user-mode driver) loads in the debugged reference run and never in the V0 run. **Reading of the criterion:** "no call reaches the stubbed backend" means no call that needs a live D3D object. Calls at the planned replacement points (create, upload, submit, counters, teardown) are expected, and none returned a D3D object to the collector. **For V3:** those points are the interface to replace. The swapchain and UI capture were bypassed, upload results were fixed answers, and PiP, local lights and effects were not validated, so V3 must prove them. Next: the lead reviews V1, then releases V2. |
| 23 Dec 2026 | V0 | **Ready for review: pass.** Base `d1c6ee9f0` + candidate 6 patch (SHA-256 `6c9e573a…`), throwaway delta `v0-delta.patch`, exe `7d84f147…`, reference `cand6` exe `5e3e4319…`. OGSR route, play 250, one main view. Planted casters: 7 of 7 rejected. Real run: all three cascades validate (off-camera 644, cutout 133, alternate 870), caster files byte-equal to the reference in 9 of 9 streams. Under CDB no D3D11/D3D12 device creation or `D3D12Core` load; the same script on the reference reports both for D3D12. No unexpected backend call; uploads, mode queries, submit and teardown were stubbed and logged. Failed controls: none. Limits: one frame and view, no PiP, only sun casters validated, no swapchain (UI frame dropped), mode queries return fixed answers. Fix rounds: 0. Models: Claude Sonnet 5.6 Low (worker B), Claude Sonnet 5.6 Medium (coordinator). Evidence: `V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223` (`SHA256.txt`, `NOTES.md`). Disposable tree `D:/VKN7/V0` is kept until the decision. |
| 23 Dec 2026 | V0b | **Approved. Checkpoint.** Claude Opus 5.6 specified the frame format from `d1c6ee9f0` and ABI 12. It keeps the ABI 12 scene and deferred packet, adds the alternate geometry set and nine sections, and separates world and scene generations. The struct definitions compiled with MSVC x64 and gave the listed sizes. Nothing else is implemented or tested yet. Next: worker A implements `vk_frame.h` in V1, and the lead reviews V0 and V1 when they arrive. |
| 23 Dec 2026 | Start | **Checkpoint.** Planning closed. The owner approved the staffing and V0, V0b and V1, plus push, checkpoint and compaction after every approved batch. The lead (Claude Opus 5.6) writes V0b. The coordinator (Claude Sonnet 5.6 Medium) runs V0 with worker B and V1 with worker A, both Sonnet 5.6 Low. Next lead action: write `N7_FRAME_FORMAT.md` (V0b), then review V1 and V0 as they arrive. |
| 23 Dec 2026 | Planning | Plan agreed with the owner. Reuse of DX12 scene collection approved if V0 passes. GPT-6.3 Astra High reviewed the approach, and Claude Opus 5.6 checked its main claims in the code. No code changed and no tests run. |

## Update rules

- The coordinator updates the status, revision, evidence and log after each batch. Only the lead sets **Approved** or **Returned**, and only the lead commits and pushes this file.
- Keep failed attempts in the log.
- Update the count at the top with every approval. Change the Vulkan score only when V4, V5 or V6 completes its milestones in the [checklist](../../VULKAN_NATIVE_PROGRESS.md).
