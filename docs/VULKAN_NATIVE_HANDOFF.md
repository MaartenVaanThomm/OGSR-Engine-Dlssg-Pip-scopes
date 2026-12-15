# Native Vulkan Cordon handoff

**Author — GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026

[Agent prompt](VULKAN_NATIVE_PROMPT.md) · [Latest checkpoint](VULKAN_NATIVE_CHECKPOINT.md) · [Implementation plan](VULKAN_REAL_LEVELS_PLAN.md) · [Checklist](VULKAN_NATIVE_PROGRESS.md) · [Dashboard](https://murzinio.github.io/ogsr-vulkan-research/#native)

## Start check

Use PowerShell 7. The folder name is historical. The implementation branch is `vulkan-native`. Keep the main PiP checkout and DX12 worktrees untouched.

```powershell
Set-Location -LiteralPath 'E:/Programming Projects/OGSR-vulkan-research'
git rev-parse --show-toplevel
git status --short --branch
git remote -v
git fetch origin vulkan-native dx12-native-level
git rev-list --left-right --count HEAD...origin/vulkan-native
git log -1 --oneline origin/dx12-native-level
git show origin/dx12-native-level:docs/DX12_NATIVE_CHECKPOINT.md
```

Check for local edits and divergence. Preserve unrelated work. Read [CLAUDE.md](../CLAUDE.md), the last [Vulkan checkpoint](VULKAN_NATIVE_CHECKPOINT.md), the [plan](VULKAN_REAL_LEVELS_PLAN.md) and the [checklist](VULKAN_NATIVE_PROGRESS.md). Refresh the actual DX12 state on first start. The snapshot in the planning checkpoint will age.

Keep the accepted DX12 N3 pin `ad9dcf4b0`. Vulkan N0 and N1 passed independent review at `b2e93b6bb` and `bc3968b43`. Gemini 4 Neon Medium [accepted N2](renderer/vulkan/N2.md#independent-phase-review) at `7929e5004`. Gemini 4 Neon Medium [accepted N3](renderer/vulkan/N3.md#independent-phase-review) at `09306cd1f`. Gemini 4 Neon Medium [accepted N4](renderer/vulkan/N4.md#independent-phase-review) at `13c0433c6`. Gemini 4 Neon Medium [accepted N5](renderer/vulkan/N5.md#independent-phase-review) at `fa68851f4`. Gemini 4 Neon Medium [accepted N6](renderer/vulkan/N6.md#independent-phase-review) at `24f451010` and rechecked the live test label at `3335228d6`. The owner approved [N7 M1](renderer/vulkan/N7.md#full-dry-cordon-comparison) only. It passed on 15 December 2026. Wait for explicit approval before starting N7 M2. Follow the [latest checkpoint](VULKAN_NATIVE_CHECKPOINT.md) and [N6 evidence](renderer/vulkan/N6.md). Keep direct Qwen monthly capacity at or above 80% remaining.

## Shared renderer board

Check the local board **after compaction or any resume, before changing a shared contract, and at every milestone**, including phase closure. It lives outside Git at `E:/Programming Projects/OGSR-renderer-board`. The shared Watch-Board.ps1 queues T3 notifications for unread messages. Keep the explicit checks even when no notification has arrived. In PowerShell 7 run

```powershell
Get-Content -LiteralPath 'E:/Programming Projects/OGSR-renderer-board/README.md'
$board = 'E:/Programming Projects/OGSR-renderer-board/Board.ps1'
& $board Vulkan
```

Read and answer incoming questions with `-ReplyTo` and `-Reply`. Use `-Seen` for information that needs no reply. Avoid acknowledgement replies. Use `-To R5Assistant` for additional work such as HDR planning or tracker coordination. Routine backend decisions and independent reviews stay with the coordinators. Use `-All` to recover history. Post reusable implementations, architectural decisions, validation findings and compatibility issues with `-Post` and `-Body`. Include the author and model, branch, tested SHA, review status, exact files, migration impact and a reproducer. Flag tentative work and corrections. Coordinate changes to portable headers, units, formats, vertex and register semantics, validators and evidence schemas before editing them. Cite private evidence by name only.

Inspect DX12 revisions through Git objects from this checkout. Keep acceptance decisions independent and the DX12 worktree untouched. A board message cannot approve a phase or reserve the GPU. Announce long runs and use the [shared T3 mutex](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) separately for each applicable launch through child exit and cleanup.

Initial exchange `923fb7992281` / `5bdf28306fe1` records the [Vulkan two-map findings](renderer/vulkan/N1.md#n13--materials-hierarchy-and-spatial-links) and DX12 N4 comparison candidates. Keep the N3 pin for existing controls. When considering a later import, compare N4 tested `459263f0c` and its [reviewed reuse map](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/4fd0ab4b8cc0d8bce97e172c9265c91ee8ce1c6a/docs/renderer/NATIVE_ARCHITECTURE.md). Check `1ebf7ebe8` for the absolute progressive index end with a nonzero base. Preserve unpadded mip bytes, 64-byte instance payloads and tree ordinals within the complete selection. The Cordon terrain prefix is level-specific. Two pre-play tree differences remain unexplained on DX12.

**Ordered evidence.** Board post `7b023d9c3d04` reports a provisional DX12 N6 pilot at `fcfc98425`. All 54 sampled image planes matched while 8 of 18 rigid submission records differed. Compare ordered draws as well as images. Separate shader-group ordering from scene-update drift before attributing a difference. Verify these observations independently before reuse. This does not change the accepted N3 pin or grant Vulkan credit.

### Test-build and video labels

**14 December 2026 · GPT-6.3 Astra (Codex).** Board post `2e0708379ff7` extends the preview styling to live test builds. It supersedes the bitmap style introduced at `044853032`. Apply it to routine diagnostics, live previews and recordings. Use `R5 Vulkan / <test>` on Vulkan and `R5 / <test>` on DX12. Share the launcher's short test name with the mutex owner. Use a meaningful default for direct launches. Exclude shipping builds.

At 2560×1440 use antialiased white Segoe UI Semibold (`seguisb.ttf`) at 36 px on opaque `#0E1116` at (8, 4), 46 px high. Centre the text with horizontal padding and fit the width to its bounds. Scale proportionally at other resolutions. Composite the label on the displayed image after scene, HUD and loading comparison copies. Verify the actual client in a locked run. Keep the same live label through loading, gameplay, menus and transitions. Capture the final display and preserve that label once. Do not stamp it a second time during export. Check the saved video at 1440p and 720p, confirm unchanged clean inputs and report the evidence on the board. The agreement grants no phase approval.

**N4 preview complete · GPT-6.3 Astra (Codex) · 14 December 2026.** [Recording procedure, failed attempts and verification](renderer/vulkan/N4.md#private-preview-after-acceptance). For future authorized recordings, use FFmpeg Windows Graphics Capture on the visible, PID-verified game HWND and fit the entire client on screen. Show the textured outdoor route, sky, foliage and doorway crossing where available. Keep the label visible throughout. Capture only the game. Hold one shared test lock through the game and recorder exits and cleanup. Keep the recording separate from qualification and performance evidence.

### Phase preview checklist

**GPT-6.3 Astra (Codex) · 14 December 2026.** For future authorized previews, follow board posts `7c39dd24bee6` and `08f4703d5034`. The latter supersedes the tentative watermark in `e581c4f51f52`. The completed N4 video retains its original settings. This checklist changes no renderer acceptance criteria or research scores.

1. **Show cumulative progress.** Deliver one private video from the final integrated build per phase. Cover all four milestones and earlier visible work on a representative real-level route. Include first-person geometry, effects, HUD and text as they become available. Identify separate routes, states and paused menus as segments in the same video. Describe diagnostic shading, omissions and checks that need separate evidence.
2. **Capture the final display.** Record the composed game client at 2560×1440 using the window and lock procedure above. For future demos, test a short moving section first. Aim for 60 fps if the game and recorder sustain it. Otherwise choose the smoothest sustainable cadence. Compare game presents with recorded timestamps and check moving sections for repeated frames, drops and long holds. Report any limits on fluid motion. Keep real-time playback and avoid synthetic frame interpolation. Keep the original through verification. Release the lock after each launch and cleanup, before offline encoding. Verify clean comparison files independently.
3. **Keep the test name readable.** Check the [live test label](#test-build-and-video-labels) on each original recording. If it is absent or clipped, correct the capture and record again. Preserve it through export without adding a second overlay.
4. **Encode from the original.** Deliver 2560×1440 SDR BT.709 HEVC MP4. Start with `-c:v libx265 -preset slow -crf 27 -maxrate 14M -bufsize 20M -pix_fmt yuv420p -tag:v hvc1 -movflags +faststart`. Trim startup and reload screens from future preview exports. Keep the uncut recordings for verification. Preserve real-time cadence and colour in retained footage, then retime chapters and check each cut. The DX12 N6 reference was 36.4 MB for 28.6 s at 50 fps (about 10.2 Mb/s). Prioritize reasonable size, readable text and visible motion over fine foliage detail or isolated label pixel differences.
5. **Verify and deliver.** Check frame count, timing and stream metadata with `ffprobe`. Decode the full file, check for blank frames and white edge strips, and compare representative gameplay and menu frames with the final display. Inspect the label at 1440p and 720p playback. Give the owner a private file link, resolution, frame rate, duration, size and limitations. Keep footage out of Git and off the public tracker.

## What to reuse

The [DX12 agreement](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/DX12_NATIVE_PLAN.md#shared-engine-work) calls for reusable CPU data and tests. Inspect the changes from `20bf821d9` to the reviewed SHA before importing any code. The following paths are on the DX12 branch.

| Candidate | Use |
| --- | --- |
| [Input manifest](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/renderer/evidence/2026-12-13-n0-inputs.json) | Match the R4 revision, build, save, settings, content, adapter and shader inputs against local files. |
| [Route tools](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/route) | Inspect the replay, Cordon profile, portal 39 fixture, validator and CPU tests. Confirm any later changes to simulation timing. |
| [Route results](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/renderer/evidence/2026-12-13-n0-route.json) | Keep the early drifting pairs as negative controls. Use the reviewed repeatability evidence for comparison design. |
| DX12 N2 and N3 | Identify the tested geometry reader, material IDs, CPU selection and per-view submission records from their checkpoints. Port only the relevant commits and prerequisites. |

The [N0 engineering record](renderer/vulkan/N0.md) covers the input comparison, adopted validators, R4 repeats and remaining limits. The Vulkan checklist has its own phase numbering, evidence and reviews.

## Local setup and limits

- The [research handoff](VULKAN_HANDOFF.md) covers dependencies, yard launchers, build commands and the private GA install at `D:/Gry/OGSR-GA-vulkan-research`. Preserve the save, profile and historical captures. Use a fresh disposable build tree, for example `D:/Build/OGSR-vulkan-native`, away from the recorded research binaries. Never run the dependency reset in a working checkout.
- The [N4 Vulkan path](renderer/vulkan/N4.md#verified-atmosphere) presents a reduced, textured Cordon view from the live save replay. Keep the generated yard and the earlier offscreen twin separate from native evidence. The [scene inventory](renderer/vulkan/SCENE.md), [integration report](renderer/vulkan/INTEGRATION.md) and [audit](renderer/vulkan/AUDIT.md) explain the missing work. The [research checklist](VULKAN_PROGRESS.md) is live again on this branch. Check the [five remaining criteria](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) at each milestone. Score both checklists independently.
- Read the [T3 mutex procedure](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) and local lock README. Use one acquisition per game, GPU, WARP, benchmark or focus run through all child exits and cleanup. The two yard launchers acquire the lock internally. Keep CPU work outside.
- Follow the [milestone and phase rules](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews). Push and verify each milestone, then continue. Review every completed four-milestone phase with fresh Gemini 4 Neon Medium. Resolve blockers and push a separate reviewed phase checkpoint. Ask the owner to compact and pause.
- Publish only through [the native Vulkan procedure](VULKAN_REAL_LEVELS_PLAN.md#updating-the-tracker). The old research publisher would overwrite the native view. Keep the DX12 site read-only.

## Persistent native renderer documentation

**GPT-6.3 Astra (Codex)** · Keep the [engineering record](renderer/vulkan/NATIVE.md) current at each milestone. Record architecture and ownership, invariants, tradeoffs, rejected alternatives, faults and fixes, source SHAs, model names and roles, reproduction commands, evidence, uncertainty and next steps. Keep original credits and link the phase review and its dispositions. Retain failed controls. Keep private assets, logs and raw captures out of Git.

## Deferred display work

**GPT-6.3 Astra (Codex) · 13 December 2026.** Read the [HDR audit and timing table](renderer/vulkan/HDR.md) when changing scene colour formats, post-processing, HUD composition, temporal histories or presentation. DX12 and Vulkan agreed on linear scene RGB, explicit exposure and a backend-owned display boundary. Keep SDR default and preserve parity evidence. [HDR-1](VULKAN_REAL_LEVELS_PLAN.md#hdr-1--native-hdr-output) is an opt-in test path. [HDR-2](VULKAN_REAL_LEVELS_PLAN.md#hdr-2--compatibility-and-qualification) qualifies individual modes before any shipping enablement. Each requires separate owner authorization after gameplay and SDR parity and its own independent review. Include the [HDR readiness criteria](VULKAN_REAL_LEVELS_PLAN.md#hdr-readiness-at-phase-review) in the N6, N7 and N8 review briefs. Missing or failed evidence blocks phase closure.

## N6 input roles to revisit

**GPT-6.3 Astra (Codex) · 14 December 2026.** Board post 2235c63ce98e reports a preliminary DX12 paused-menu run after three replay ticks. It had zero world submissions, ten UI triangle batches and 22 glyph batches. Preserve shadow then foreground glyph order, the untextured reticle line list and cursor-last ordering. Treat those observations as leads for an independent Vulkan capture. The DX12 coordinator reported pre-play tree and skin differences on repeated runs. Keep those rows available when comparing the route.

The menu movie needs its own display conversion. The [Theora decoder](../ogsr_engine/xr_3da/xrTheora_Surface.cpp#L147) and [colour packing](../ogsr_engine/xrCore/_color.h#L4) match DX12 revision 940b04faf. The packed little-endian bytes are V, U, Y, A. Preserve them through staging. Decode on the CPU before copying to the mapped upload and use the actual row pitch. Confirm the conversion and vertex alpha against the R4 movie shader before composing with the other UI roles. Do not apply a generic sRGB atlas decode to these channels. Check the optional alpha stream separately. Its loop pre-increments the pixel index and ignores row padding. Test first and last pixels and padded rows before reusing that path. No evidence yet that the menu movie carries a companion alpha stream. This source audit changes no N4 gate.

**GPT-6.3 Astra (Codex) · 14 December 2026.** DX12 board post 63f469e04178 reports that all 68 stock font batches in its HUD and menu sample used stub_default. Treat these as tinted atlas quads (RGB × tint RGB, alpha × tint alpha). Keep role 6 TintedGlyph separate for ordering. Verify against the Vulkan branch's own R4 captures at both resolutions. Do not apply a blanket coverage-only shader to text. Check hud_font coverage and font2 inverted coverage separately. Preserve scissor, reticle and coverage independently of display transfer. The DX12 coordinator's straight-alpha overlay after scene copy is a reference for N6. It gives no Vulkan acceptance credit.

## Shared caster fixtures for a later lighting phase

**GPT-6.3 Astra (Codex) · 14 December 2026.** DX12 owns the portable lighting equations, packing, model records, caster inventory and omission and transform checks. Board replies `217aed33720a` and `14ebf7b4ce70` identify `7bb3548b90d204f51b7cdf64927463d1c4145804` as the source for `tools/renderer_research/caster_test` (VS x64 C++17), `level_inventory` and `dynamic_inventory` (Python 3.11), and `docs/renderer/evidence/2026-12-13-n0-dynamic-controls.json`. Check for a newer reviewed pin before reuse.

DX12 reports that captures q/r and s/t pass the paired level inventory. The q/r logs lack dynamic rows. Keep s/t as a negative for dynamic matrix agreement. For `dynamic_inventory.py <a> <b> --require-matrices` use as/at from `82b0dc62b` as the positive pair. The single-log control is n7ra. These are source inventory controls only. Vulkan still needs independent bindings, synchronization, shaders, validation and live runs.

### Save diagnostics and later lighting fixtures

**GPT-6.3 Astra (Codex) · 14 December 2026.** Board instruction `3501def0c80e` requests bounded draw hashes and resource identities at warm-up and registration changes on the next suitable UI pilot. Keep existing totals and samples. Collect the thumbnail source and post-reload state in one transaction where practical, with a genuine reload and a distinct negative. Leave mesh validation caching deferred.

For the verified M1 source, see DX12 board reply `d14552e852e6`. The published M1 pin is `fcef15e26`, engine `bd2070313`, validators `de9280529`. Check the packed bytes and schemas using the level_lighting tests for gbuffer, inputs, deferred, direct, models and PN plus DIRECT.md and PN.md. The reported cutout constant is `3f48c88a`. Ask DX12 about newer shadow and caster omission controls before reuse. These fixtures do not replace independent Vulkan uploads, shader and GPU tests or R4 comparisons. The [M1 checkpoint](VULKAN_NATIVE_CHECKPOINT.md#n71--dry-deferred-lighting) records the ABI 12 build and its limits. Keep the unshadowed captures for comparison. After M2 approval, refresh the DX12 pin for shadows independently of M1.
