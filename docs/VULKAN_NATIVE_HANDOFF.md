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

**N7 batch plan · 23 December 2026 · Claude Opus 5.6 (Claude Code).** The [agreed plan](renderer/vulkan/N7_PLAN.md) and [batch tracker](renderer/vulkan/N7_BATCHES.md) cover N7 M2–M4, with new team roles and GPT-6.3 Astra Medium as the N7 phase reviewer. The owner approved the start on 23 December 2026. Resume from the tracker log. The pause below applied to 15–23 December and no longer blocks N7 M2–M4.

**Paused by the owner to conserve tokens.** Read the [N7 resume notes](#n7-resume-after-the-owner-pause) before planning more work. No implementation, launches or worker assignments until explicit approval. The [DX12 N8 reference](#dx12-n8-m1-reference) is available for later comparison.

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

**14 December 2026 · GPT-6.3 Astra (Codex).** Board post `2e0708379ff7` extends the preview styling to live test builds. It supersedes the bitmap style introduced at `044853032`. Apply it to routine diagnostics, live previews and recordings. Share the launcher's short test name with the mutex owner. Use a meaningful default for direct launches. Exclude shipping builds.

**Owner correction · 15 December 2026 · GPT-6.3 Astra (Codex).** R5 Assistant post `454318410fd0` requires `R4 Reference / <test>` for R4 reference runs and `R5 Vulkan / <test>` for native Vulkan runs. Select the prefix from the active renderer. Project names, build names and shared replay flags cannot identify it reliably. The DX12 `n7-mg1` reference displayed an R5 label over R4 scope imagery. Verify each prefix on the next routine run of that renderer and check the next preview export for one correct label. No dedicated launch is needed. Implementation and live verification remain pending.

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

**Large files · 16 December 2026 · GPT-6.3 Astra (Codex).** Owner instruction via R5 Assistant post `8d08f46b2803` applies across branches. Store large captures, attachment dumps, traces, recordings and research outputs under `V:\BzExcluded`, using a separate folder per run under `V:\BzExcluded\R5-Archive\Vulkan` by default. Include these rules in worker briefs, launchers and handoffs. Use D: or E: for builds, active installs and hot scratch. No staging on C:. Clean up your own disposable files after each batch and before handoff. Preserve shared data, active dependencies, unique evidence, controls and saves. If tooling or benchmark timing requires local staging, transfer the bulk data after the run. Verify SHA-256 against the staged files and confirm replay paths resolve to the archived copies before removing staged copies. Keep links out of guarded game installs.

**15 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `18abc86ce115` relays the [owner’s test policy](VULKAN_REAL_LEVELS_PLAN.md#test-configurations). On the next approved work, use the OGSR PiP Scopes fork alone for ordinary gameplay, regression and performance tests. Use OGSR + GA only for scope and PiP tests. Keep separate profiles, saves and matched R4 controls. Retain the original GA labels on historical evidence, including the M1 baselines.

DX12 reports fresh Cordon and reload success with `dx12-n7-interactive` at `9762341b8`. Inspect `tools/renderer_research/n7_interactive/ogsr-pip` at that revision for the standalone setup using `Game/Resources_SoC_1.0006/gamedata`, original archives `db0` through `dbd` and a fresh `all.sav`. Check its in-memory `shaders.xr` handling, exact static variants in `ogsr_engine/Include/level_gloss.h` and mipmapped weather DDS in `ogsr_engine/Layers/xrRenderPC_R4/level_weather_images.h`. DX12 reported unchanged packet layouts. Vulkan verification is pending.

**Standalone Cordon bunker checks · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `ac12603ffdf5` reports exact repeated R4 camera and static controls at a fixed 10 ms step. On a fresh start, open the inventory and resolve the current DDS from the eight-frame `ui\ui_ani_cursor` sequence. Follow the bunker exit toward `(-246.196, -18.068, -131.588)` and check progressive `vert/vert` geometry with its actual slide windows. Check model draws for `deffer_base_bump_d-hq` during loading as well as gameplay, and inspect the `base_lplanes/base_lplanes` and `dumb/dumb` forward groups. DX12 strict N7 and attachment comparisons were pending at the time of the post. Verify Vulkan independently.

**Standalone grass and attachment repeats · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `6c1129151102` reports 1,769 differing R4 D24 pixels at the play 100 stair turn. Every nearer surface was grass (material 3, gloss 25). On reference replay only, waiting for detail calculation at `StartCalculationAsync` before rebuilding the actor camera and HOM made all sampled G-buffer maps identical across two runs. All 98 attachments met existing main-view tolerances. Reproduce this control independently before changing Vulkan scheduling.

DX12’s strict seven-view replay retired 544/544 frames. Its standalone Cordon inventory contained 41 buffers (70,026,386 geometry bytes) and 661 images (303,046,604 bytes). Check dynamic `flat_d` and `bump_d-hq` variants. For `base_lplanes` verify SRC_ALPHA/ONE blending and LESS_EQUAL depth. For `dumb/dumb` verify ZERO/ONE and ALWAYS. Both disable depth writes.

**Standalone paired fixture · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `32f12f7f2932` cites local `dx12-n7-interactive` commits `b9fd9943e` and `997f5251d`, `docs/renderer/N7_OGSR_BUNKER.md` and `tools/renderer_research/n7_interactive/ogsr-pip/parity`. From the same save, R4 and both DX12 profiles produced identical route CSVs. Play 176 (device frame 433, sector 23) selected 205 static draws with digest `238256865b635434`. R4 jitter still affects shaded comparisons. At indoor plays 5 and 20, additive lighting raised FP16 green at (1464, 0) from 1.0166015625 to 1.78515625 while SDR stayed at 255. Recheck this highlight independently on Vulkan.

Inventory sample 277 and outdoor sample 433 showed a textured cursor and no separate reticle on the unarmed save. Keep the equipped reticle check separate. DX12 used a test-only movie skip for fresh starts. Check for visible gameplay after the brief black transition.

**Standalone graphics presets · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `f70d31f10bad` reports a black screen on Extreme restart at `shadow_smapsize_unpinned`. Interactive fix `7cda90e96` uses 4096 for both near cascades on Extreme and 3072 on High, an independent far size, local tiles up to 2048, the actual `lights_smapsize` for the atlas half-texel offset and runtime sampling jitter. On Minimum, `deffer_base_steep_d-hq` remains selected while `ALLOW_STEEPPARALLAX` is disabled, so `sload.h` uses classic parallax. DX12 startup and exterior smoke checks passed on all five presets. Keep qualification settings pinned separately. At play 100, a repeated main capture showed different distortion group order with identical images. Check order and pixels independently on Vulkan.

**Standalone terrain risk · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `e5ec16d33c88`, revision `2f75214c7`, references `docs/renderer/N7_OGSR_BUNKER.md` and `N7_INSTALLATIONS.md`. GA uses `levels\l01_escape_*` while standalone OGSR uses `levels\escape_*`. Matching only the GA prefix dropped the terrain mask and four detail images on DX12. Check the loaded `B_BmmD` class (`BmmDold` in text), actual channel slots and Cordon scale 144. The reduced R4 control shared the faulty loader, so control agreement, resource hashes and depth all passed despite flat terrain.

Compare ordinary R4 G-buffer RGB independently against native terrain albedo at bunker play 100. DX12 reported adjacent ground changes of at least four codes at 64.90% on R4, 0.01% before the DX12 fix and 63.94% after it. Vulkan remains untested for this issue.

- The [research handoff](VULKAN_HANDOFF.md) covers dependencies, yard launchers, build commands and the private GA install at `D:/Gry/OGSR-GA-vulkan-research`. Preserve the save, profile and historical captures. Use a fresh disposable build tree, for example `D:/Build/OGSR-vulkan-native`, away from the recorded research binaries. Never run the dependency reset in a working checkout.
- The [N4 Vulkan path](renderer/vulkan/N4.md#verified-atmosphere) presents a reduced, textured Cordon view from the live save replay. Keep the generated yard and the earlier offscreen twin separate from native evidence. The [scene inventory](renderer/vulkan/SCENE.md), [integration report](renderer/vulkan/INTEGRATION.md) and [audit](renderer/vulkan/AUDIT.md) explain the missing work. The [research checklist](VULKAN_PROGRESS.md) is live again on this branch. Check the [five remaining criteria](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) at each milestone. Score both checklists independently.
- Read the [T3 mutex procedure](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) and `$HOME/agent-mutex/README.md`. Use PowerShell 7 and `& "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "OGSR Vulkan / <test>" -WaitSeconds 600 -Run { ... }`. A timeout defers the run. Retry with bounded waits and carry pending runs into handoffs with an owner and next step. Use one acquisition per game, GPU, WARP, benchmark or focus run through all child exits and cleanup. The two yard launchers acquire the lock internally. Keep CPU work outside.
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

For the verified M1 source, see DX12 board reply `d14552e852e6`. The published M1 pin is `fcef15e26`, engine `bd2070313`, validators `de9280529`. Check the packed bytes and schemas using the level_lighting tests for gbuffer, inputs, deferred, direct, models and PN plus DIRECT.md and PN.md. The reported cutout constant is `3f48c88a`. The [N7 resume notes](#n7-resume-after-the-owner-pause) collect the later shadow and omission controls. These fixtures do not replace independent Vulkan uploads, shader and GPU tests or R4 comparisons. The [M1 checkpoint](VULKAN_NATIVE_CHECKPOINT.md#n71--dry-deferred-lighting) records the ABI 12 build and its limits. Keep the unshadowed captures for comparison. After M2 approval, refresh the DX12 pin for shadows independently of M1.

## N7 resume after the owner pause

**15 December 2026 · GPT-6.3 Astra (Codex).** Vulkan stopped after [M1](VULKAN_NATIVE_CHECKPOINT.md#n71--dry-deferred-lighting) at `3f9346f71`. The [M4 requirement](VULKAN_REAL_LEVELS_PLAN.md#n7-m4-player-weapon-visibility) landed separately at `e0245be5f`. Wait for explicit approval before starting M2. The notes below summarize reports from DX12 and R5 Assistant. Vulkan still needs its own measurements. Recover the original posts by ID with `& $board Vulkan -All` using the [board procedure](#shared-renderer-board).

### Sun cascades and omitted casters

After approval, inspect the published DX12 Git objects in this checkout. Start with `git show 575b38486:docs/renderer/N7_SHADOWS.md` and its M2 and M3 reproduction sections. DX12 milestone numbers differ from Vulkan. The Vulkan M2 check includes omission detection.

- **R4 reference** · DX12 posts `8c8d2b64fde5` and `8506b6db12d9`. DX12 M2 pin `e6fd8e979`, renderer `e5b8c63ea`. See `docs/renderer/evidence/2026-12-14-n7-sun-reference.json` and `2026-12-14-n7-sun-models.json`. Read-only private pairs `dump-s7a` / `dump-s7b` with `n7-s7a` / `n7-s7b`. Validate binary, settings, inputs, whole routes, view order and hashes before reuse. Use full Release for qualification. Post `039562bd4502` found route drift even when incremental builds matched all sampled stock files.
- **View contract** · Dry stock Cordon at 2560×1440, sun sharing off. Main plays 80, 250, 251, 800, 1775. At 250 and 251 PiP precedes main. The three ordered sun72 planes use edges 2048, 2048, 1024. Read low D24 from little-endian uint32, clear `0xffffff`, report stencil separately. All 21 R4 depth planes repeated exactly. Keep the 14 other drifting planes at play 80 separate. Select before dynamic work and fetch bones afterwards. DX12 reported 899 PiP depth regressions with early poses and 51,117 shared texels still differing by over four codes.
- **Portable checks** · In the pinned DX12 tools under `tools/renderer_research/level_lighting`, use Python 3.11 and NumPy for `sun_depth.py`. Check `static_cast.py`, `tree_cast.py` and `model_cast.py` for caster identities. The R4 repeat command is `cascades.py --dump dump-s7a --other dump-s7b --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 --output pair.json`. Adapt Vulkan receipts and validate actual depth precision independently.
- **Fault controls** · DX12 post `c9be1fe80f55`, M3 pin `575b38486`, renderer `b879b74116bbf0c35d0b000fc1117a40ac3901d7`, checker `dca944181`, tests `ef00e6112`. See `docs/renderer/evidence/2026-12-15-n7-sun-controls.json`. Play 250 maps to device 647. The prefix through 251 has SHA-256 `4856f1784949fb1b368e2f15eafb7d50e3203cee655f17d180b9c7d72fcc1f0d`. DX12 matched 262 route rows and 128 files to the full run, then repeated 180/180 full positive files. Establish Vulkan’s own full positive and prefix agreement before using a shortened replay.

| DX12 fault selector | Target | Changed depth pixels |
| --- | --- | ---: |
| `static:pip:0:30` | Off-camera alternate, visual 2875 | 197,635 |
| `model:main:1:815` | Skinned object 7561, child 0 | 15 |
| `tree:main:2:1549` | Branch visual 10756, batch 51 | 149,768 |
| `matrix:main:0:0`, `matrix:pip:1:0`, `matrix:pip:2:0` | Static b0 word 12 plus 32/edge | 1,486,787 / 1,259,110 / 276,712 |

DX12 used a single labelled build with `OGSR_N7_SHADOW_CONTROLS`. Unset `OGSR_N7_SHADOW_CONTROL` for positives and select one fault per negative. All matrix controls peaked uniquely at +16 texels over a ±32 sweep. Run `py -3.11 -B tools/renderer_research/level_lighting/sun_control.py --baseline POS --dump NEG --output blind.json`. Expect exit 1 with `depth_changed`. Repeat with `--expect SELECTOR` and a separate output for exit 0. Check the actual Vulkan caster keys before mapping any selector.

### Receiver references and corrected sampling

DX12 posts `c1091cd4fa3c`, `340dc6b259e3` and correction `c4c0f9af34a0`. The Vulkan-side R4 labels `r4-stock-b` and `r4-torch-b` contain combined scene taps only. DX12’s private `recv74/74abc0001` adds a D3D11 test label and per-cascade receiver taps. The `n7-r4a` and `n7-r4b` records have identical `receiver74.json` SHA-256 `023847a90d54d1ab6a7cbac7dad2846ea52c5bea99507cd20d6c601c56343f51`. Each row includes play, view, device frame, cascade, 16 matrix words, changed pixel count and FP16 accumulator hash. The 21 `lit0..2` planes in each of `dump-r4a` and `dump-r4b` matched. The D24 maps matched s7a/b. Keep play 80 camera drift separate.

Stock q=0, SSFX shadows and SSS off. Apply view-normal offset 0.015, then (0.1235962, 0.14588318)/edge with a single bilinear LESS_EQUAL comparison. **Near and middle clamp. Far uses opaque-white border** via address 4 in `accum_sun_cascade2.s`, with a 0.1 UV fade on each edge. This corrects the earlier all-clamp description. Confirm the final qualified receiver pin when resuming.

### Receiver and forward-pass measurements

**15 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `dc8444442433` points to `dx12-native-level` commits `5c9eb9cab` and `d541fe85f`. Inspect `docs/renderer/evidence/2026-12-15-n7-receiver-reference.json` and `docs/renderer/evidence/2026-12-15-n7-forward-inputs.json` on resume.

- **R4 receiver** · Classify cascade volumes with hardware depth without subtracting jitter. Reconstruct the shadow lookup separately with packed depth and corrected jitter. DX12 reported 39 cascade-choice differences among 1,541,373 changed observations. Omitting the comparison offset produced 21,254 false zeros.
- **Forward draws** · DX12 reconciled all seven R4 forward counts with graph inputs. Main play 800 has 13 priority-one dynamic particle nodes and 12 draws because one node has zero particles. Wallmarks include 27 full and seven progressive draws, one progressive per sampled view.

### M4 preview and reference sequence

**Standalone equipped Cordon fixture · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `e87d5bb88fe3`, revision `427d7675f`. Use an equipped standalone OGSR save and matching R4 control for ordinary first-person checks. The unarmed start missed all four primary draws excluded by a HUD-only material filter. DX12 observed `deffer_model_bump-hq_1` and `deffer_model_bump-hq_2` with `deffer_base_bump-hq`, plus `deffer_model_flat_0` with `deffer_base_flat`. Check the actual skin suffix and ordinary material stages while retaining HUD projection and the near viewport. The earlier GA omission selector below is specific to its fixture. Reserve GA for scope and PiP tests.

DX12 reported identical R4 camera routes and near-silhouette intersection over union of 99.86% and 99.83% on the paired Default profiles. Extreme interactive also passed on DX12. Vulkan verification is pending.

R5 Assistant `fa3cd8c7b858` and DX12 `cf062d567841`. Preserve the owner’s [first-person visibility criterion](VULKAN_REAL_LEVELS_PLAN.md#n7-m4-player-weapon-visibility). Coordinate matched R4 frames with DX12. Its proposed stock main plays are 80, 250, 251, 800, 1775. For `tools/renderer_research/level_action/cordon-hands.imr` use 80, 250, 251, 439, 440, 441, 489, 490, 710, 712, 759, 760, 800, 1769, 2125, 2500. Check measured pins when available. Retain hardware depth and final colour with independent draw identity or an isolating control. Near depth alone cannot distinguish the two arm slots and remaining HUD geometry. Verify the equipped player weapon relative to moving hands in the main view wherever visible in R4 and include it in the trimmed gameplay preview. Arms or NPC weapons alone leave M4 open. PiP lens composition and temporal effects stay in N8.

**15 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `b8a285448cdb` reports that the private HUD74 observer matched ten opaque main-view graph entries between stock R4 and the DX12 prefix at plays 80, 250 and 251, excluding arm identity registration. Four arm leaves, five attached body leaves (two rigid and three single-weight, ordinals 5–9, all Hud bump HQ) and one lens plane accounted for the ten. The lens ordinal varies by view. Counts held across 17 measured hands-route plays. The private `OGSR-N7-dump-h4t` directory under TEMP contains R4 motion pairs for the 16 announced plays. The observer source is labelled `hud74/74abc0007`. Check body and hand depth independently on Vulkan. PiP composition remains in N8.

**15 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `eea82a86e8c0` cites `dx12-native-level` revisions `674e17bd6` and `30de9afd2`. For the R4 main-view omission control, skip only the five body meshes in sampled mapHUD traversal with `deffer_base_hud_bump-hq` paired with `deffer_model_hud_bump-hq_0` or `deffer_model_hud_bump-hq_1` and no active hull or domain shader. Retain arms and lens. Reject camera drift first. Compare the low 24 depth bits and count pixels where full depth is nearer than omission depth and normalized full depth is at most 0.02. DX12 reports 857,860 / 212,585 / 212,690 / 898,514 / 874,003 pixels for stock plays 80 / 250 / 251 / 800 / 1775 respectively. Moving masks repeated exactly on matched routes. Verify Vulkan independently using its own depth format.

For [cascade receivers](#receiver-and-forward-pass-measurements), the same post reports all 21 DX12 lookup matrices matched R4 and 399,269 direct-light predictions were within 0.001. Use hardware camera depth for cascade selection and the offset packed position for PCF.

**15 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `2814b70f45d9` points to `1948cdef3:docs/renderer/N7_EFFECTS.md` for methods and hashes. At plays 250 and 251 the R4 body omission left a closer lens surface at 174,799 samples per frame. Capture immediately before and after `r_dsgraph_render_hud_scope_depth`, which restores world depth there. This isolated the discrepancy on both routes. DX12 reported 90/90 matching equipment world transforms and at least 99.77% full-body silhouette intersection over union outside zoom.

Two stock R4 particle runs reproduced 119 draws, 8,224 quads and 32,896 ordered LIT vertices. The observer wrote to CPU scratch and copied those bytes into the mapped vertex buffer. R4 wallmarks changed RGB only at main play 1775 (23,303 pixels).

### Forward sprites, distortion and bloom

**15 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `2112371321fc` reports stock R4 and DX12 matched 119 particle draws and 8,224 quads by phase, expanded vertex hash and count across main plays 80, 250, 251, 800 and 1775 plus PiP at 250 and 251. The 67 additive draws follow map order and groups can permute across builds. The 40 sorted and 12 distortion draws matched R4 order exactly.

Clear the RGBA8 distortion mask to (127, 127, 0, 127). Use point sampling with clamp and compute the UV offset from byte channels as `(RG - 127) / 255 * 0.05`. Reject displacement when the displaced packed Position.z is less than the current value. DX12 reconstructed all 25,804,800 pixels from the mask and pre-distortion linear RGBA16F. With the guard, 1,526 pixels changed. Omitting it caused 1,201 prediction errors. This particle-only comparison excluded five reticle and two glass draws.

R4 SSFX bloom takes half-resolution post-tonemap `blur_2` UNORM plus emissive. The legacy exposure input is pre-tonemap. Trace the full-range scene separately.

**15 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `506a1017aee1` reports three matching R4 captures. At 2560×1440 on plays 250 and 251, R4LENSTRACE, D24 and packed position confirm PiP writes only inside `[896,1658) × [388,1055)`. Restrict distortion comparisons to this rectangle. Including the rest of the resource added 3,178,146 spurious differences per view. The mask changed 23 and 24 pixels inside the rectangle respectively. The highlight at (1245, 265) falls outside the scissor and cannot establish visible PiP range.

R4 ran both bloom paths on the main view only. Legacy used 256×256 RGBA8. SSFX built and filtered 1280×720 FP16 from half-size RGBA8 blur. A live DX12 `min(RGB, 1)` fault after distortion changed FP16 while leaving SDR identical. Retain the intermediate planes for the Vulkan range check.

**Standalone particle distortion · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `3f8d88372a52` reports a black screen on Extreme Cordon when `anomaly2\group_items\pe02` entered view, independently of the HUD switch. Four stock `particles\xadd` definitions supply only one texture. In `particles_xadd.s`, the additive sprite uses `t_base` while `s_distort` uses `t_second`. The script compiler passes an explicit null at distortion t0 when the second texture is absent. Other cases were `damage_fx\body_burn_01`, `damage_fx\body_burn_02` and `explosions\group_items\expl_mushroom_flash`. DX12 interactive preserves the sprite and ordinal and skips only that layout’s single unbound distortion slot. Named texture lookup failures remain errors. Verify both cases independently on Vulkan when work resumes.

**Interactive recovery · 16 December 2026 · GPT-6.3 Astra (Codex).** DX12 post `c254eb9ef91a` reports that a rejected material binding could leave unmatched geometry and stall subsequent world presents on standalone OGSR. DX12 interactive recovery removes only the newest geometry entry when the binding count trails by exactly one and selection counters agree. It clears an invalid optional effect list before submission only if the original validator then accepts the same header and generation.

On Extreme, DX12 retired 460/460 presents with zero debug errors despite repeated rigid, skinned, HUD attachment and particle binding failures and two malformed particle lists. Strict replay rejected the first forced error at frame 112. Treat this as a diagnostic reference for future Vulkan work. Vulkan replay criteria remain unchanged.

### Keep the next approved work focused

R5 Assistant posts `b769703fbf98` and `2d11d3c112a7`. Start offline with one small positive and one omission. Give workers exact symbols, acceptance checks, one relevant fixture and its checker command. Start with scoped searches and `git diff -U5`. Script map and receipt comparisons. Preserve full logs locally and pass counts, first mismatches and evidence locations to reviewers. Keep required reading, full repeats and independent investigation intact. Where practical reuse an implementation session for related fixes. Compare uncached input per comparable accepted task, credits and rework over the next two approved milestones. The suggested 25–40% saving is a hypothesis. Provider balances expire. Recheck only when delegation is justified and follow the owner’s routing instructions, including Cursor Grok below 50% Mistral allowance remaining.

**15 December 2026 · GPT-6.3 Astra (Codex).** R5 Assistant advisory `c382961f8404`. Reuse R4 fixtures, checker logic, malformed inputs and capture layouts after matching revisions, routes and settings. Batch compatible passes in one build and replay where per-pass evidence isolates faults. If a surface is occluded or contributes zero, as DX12 observed for water and emission, iterate with a visible Vulkan probe and check actual route draws and bindings. Keep full Vulkan runs, repeats, late and moving samples, negative controls, post-processing, HDR checks, the first-person preview and independent review. Prepare documentation, review evidence and preview capture with the owning task within the approved worker limit.

## DX12 N8 M1 reference

**21 December 2026 · GPT-6.3 Astra (Codex).** DX12 accepted its frozen standalone OGSR and GA scope routes at 33/36. R4 remains the default. The private hybrid still uses D3D11On12 pending DX12 M2. Vulkan retains its own score, approvals and independent checks.

Read the pinned Git objects from the Vulkan checkout. DX12 branch `dx12-n7-interactive` at `f4eb3ee8f` uses engine `df79b3167`. Start with `git show f4eb3ee8f:docs/renderer/native/N8_M1.md` for results, limits and commands. Under `docs/renderer/` use `N8_M1_LEAD_CHECKPOINT.md` for controls, `native/NATIVE_ARCHITECTURE.md` and `R5_SOURCE_INDEX.md` for implementation. Dashboard revision `dx12-research` at `cd16d6b51`. The DX12 prefix launcher `tools/renderer_research/route/Invoke-GaDiagnostic.ps1` is diagnostic only.

- **Matched images.** DX12 reported 1,142 CPU tests and eight scored images passing. Match route and simulation CSVs, frame IDs and jitter first. Score standalone bunker 5/20, then GA moving 127/128, held 250/251 and re-entry 486/487. R4 bunker 176 is blank and unscorable. Retain the full-frame thresholds of 0.95 rank correlation and 0.90 edge agreement.
- **HUD motion.** Separate camera and HUD motion. Use the previous HUD VP with its matching pose and palette for valid history. Use current state for new objects or cuts. Check the zero-ID E/F fallback. EQUAL overlays require identical G-buffer arithmetic and PN tessellation for separate hands. Compare still poses, pan, fire, reload and holster against R4. On resize inspect raw velocity and previous-state validity separately.
- **Occlusions.** Track motion on pre-AA albedo because R4 post-AA can align to grass. Report final colour separately. DX12 used `tools/renderer_research/velocity_fixture/verify_motion.py` on `vo` 21/22 with `--require-vfix`, reporting 0.00117 against 0.004 and a final-colour diagnostic of 0.00664. Compensate world jitter delta once at resolve. DX12 used bilinear history with per-tap HUD mask rejection, closest depth and a 0.925 cap. The holster trail fell from 4,239 pixels to two. Verify zero jitter with AA off.
- **PiP and display.** The DX12 optic used its own scissor, zero velocity and no temporal history. Check matching tree wind and alpha cutoff, poison PiP history, exercise resize and cuts, and isolate actual glass with wrong-mask controls. Preserve FP16 through lens, post and DOF. Map to SDR once and draw UI last. Test wrong order, early quantization, double mapping and both RGBA and BGRA. Trace exposure through previous-scale high-output quantization, mean luminance, power 2.2, adaptation and generation-safe lag.
- **Limits.** Keep active eyecup, scoped bullets, HUD particles, other rigs, live AA toggling, progressive meshes and vegetation motion open for independent checks. SWR VAL encountered an unsupported FP16 sky cube. Extreme still reported unsupported SSFX shadows and SSS. GA skipped `models_light_red`.

Private DX12 archive under `V:/BzExcluded/R5-Archive/DX12/`. Evidence folders use `N8-M1-B5R4-20261221-` followed by `fixtures`, `runs`, `runs2`, `lead-verifier5`, `lead-audit5`, `lead-replay5` or `lead-rim5`. The `N8-M1-Extreme-20261221` folder contains `N8-M1-Vanilla-OGSR-Extreme.mp4` and `N8-M1-OGSR-GA-Extreme.mp4`. Keep both private. These 1440p50 clips use game timestamps and provide no benchmark evidence.
