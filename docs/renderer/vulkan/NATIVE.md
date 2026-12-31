# Native Vulkan engineering record

**GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026

[Plan](../../VULKAN_REAL_LEVELS_PLAN.md) · [Checkpoints](../../VULKAN_NATIVE_CHECKPOINT.md) · [Decisions](DECISIONS.md) · [N0 controls](N0.md) · [Source index](N0_SOURCES.md) · [Research architecture](ARCHITECTURE.md)

## Architecture and ownership

The delivery target is an ordinary game process that owns a Vulkan surface from startup, loads the real Cordon save, accepts live input and draws the game, UI and scope. R4 remains the default. N0 runs R4 exclusively. There is no Vulkan gameplay claim here. The yard and captured-draw research executables stay separate.

| Boundary | In N0 | Contract for subsequent phases |
| --- | --- | --- |
| Game and filesystem | A normal load of the pinned save resolves packed assets through GA. A replay drives the actor. | Decode through engine readers. Retain owned CPU records after closing streams. Keep animation, skeleton queries, HUD and level lifetime under game control. |
| Visibility | R4 owns the camera sector, graph traversal, LOD choice and submission. Observer hooks record the results. | Reuse the reviewed portal traversal and ordered CPU records with stable identities. Preserve base vertex, index ranges, model transforms, pass keys and per-view ordering. No D3D resource handles or pointer ordering in the exchange format. |
| Renderer | The D3D11 reference owns devices, resources, passes and presentation. Readbacks perturb timing. | Vulkan must own startup, uploads, descriptors, synchronization, retirement, swapchain, resize and teardown. A recording or imported scene cannot satisfy this contract. |
| Temporal state | Main TAA and two old matrix slots can be inspected. Scope velocity is unbound on R4. | Explicit view keys, previous transforms and history images. Test scope entry, exit, reset, resize and re-entry for contamination. A matching main history cannot cover the scope. |
| Validation | Compare route, ordered recording, identities, layouts and attachments separately. | Reject drift before image comparison. Track unsupported passes by draw counts and ownership. Keep timing runs separate from instrumented diagnostics. |

## Reuse and integration

The [independent DX12 N3 checkpoint](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/13cd58eef/docs/DX12_NATIVE_CHECKPOINT.md) identifies tested `ad9dcf4b0`. It demonstrates movement and ordered static geometry through portal 39 without scene import. It does not validate our builds. The [source index](N0_SOURCES.md) maps 55 cherry-picks and two extracted contracts to originals. The bounds prerequisite and 41 reference engine/test changes support measurement. Thirteen offline changes cover the replay and its validators. Two conflicts excluded DX12-specific density and timeline hooks. Preserve the local dashboard changes integrated at `53cdce34b`.

N1 should compare the pinned CPU decoders, hierarchy and material descriptions against these controls before adopting them. N2 needs the game-facing service inventory. N3 needs ordered traversal. Import isolated commits with `git cherry-pick -x` where possible. For mixed commits record source, omitted dependencies and local tests. Keep API-specific pipelines on their respective branches.

## People and models

| Model | Responsibility and evidence |
| --- | --- |
| GPT-6.3 Astra, Codex high | Coordinator. Selected imports, reconciled changes and private inputs, implemented R4 single-view diagnostics, integrated validators and ran builds, live tests and publication. Owns this record and local decisions. |
| GLM 5.3 Flash, Z.ai | CPU-only input audit. Matched content and identified the staged TAA derivation. The integrated PowerShell audit reads the actual profile and loose shaders. |
| Claude Sonnet 5.5 | CPU-only preview validator, ADS and PiP rejection, movement and pair tests. See `ff70fa48b`. |
| MAI Code 2, Copilot | CPU-only attachment profiles and calibration tools. See `63de32989`. |
| Gemini 4 Neon Medium, Antigravity | [Independent N0 review](N0.md#independent-phase-review). Accepted the integrated branch at `b2e93b6bb` with no blocking findings. |
| Original DX12 contributors | [Per-commit bylines](N0_SOURCES.md). Their prior phase reviews remain specific to the source branch. |

The workers returned staged files. The coordinator verified and integrated them. Each new phase requires a fresh Gemini 4 Neon Medium assessment. Record the reviewed range, findings, fixes, reruns and remaining uncertainty in the phase checkpoint.

## Troubleshooting and handoff

- **An input mismatch can be a restore success.** Compare the staged file and its byte-preserving derivation separately from the restored DLAA profile. Preserve line endings. A PowerShell local named `$manifest` collides with a typed `$Manifest` parameter and coerces parsed JSON back to text. The integrated script uses a distinct name.
- **Clean build failure.** Reuse the archived dependency sources in a fresh tree. Clear `NoDefaultCurrentDirectoryInExePath` only in the VS 2022 developer session when the LuaJIT generator cannot find its local executable. Build Release x64 outside the lease.
- **Lease runner failure before launch.** A local `$run` was shadowed by the wrapper's `-Run` script block. Use `$runDir`. Check for stale processes inside the lease, preserve originals before staging and verify restoration in `finally`. Reject an occupied output directory.
- **Incomplete two-view diagnostics.** A real single-view run has no PiP lists. Dummy lists make it impossible to distinguish a disabled scope from missing data. Select the explicit main-only contract at capture and validation. Full remains strict.
- **Historical evidence.** The [research audit](AUDIT.md) and its 27/32 snapshot remain intact. Re-evaluate the [five checks](../../VULKAN_REAL_LEVELS_PLAN.md#research-evidence) on their own workloads. Record failures as well as accepted measurements. No N0 R4-only result closes a Vulkan rendering or performance check.

For each phase add a linked chapter with the ownership changes, invariants, evidence, contributors, rejected alternatives and exact recovery instructions. Keep compact public digests here and private binaries and raw captures in the isolated build root.

## N1 · Owned level data

**GPT-6.3 Astra (Codex)** · The [N1 engineering record](N1.md) tracks source commits and failure cases. Claude Sonnet 5.5 Medium implemented the reader, engine filesystem adapter and lifetime checks. DeepSeek V4.1 Flash Low supplied the corruption and field tests. MAI Code 2 Medium implemented graph and selection validation plus the original C++ catalog comparison. The coordinator integrated, built, tested, documented and published. See [VK-029](DECISIONS.md#vk-029--load-twice-with-no-graphics-device). Both decoded levels are destroyed before the next stage. Only summaries persist in the probe.

**N1.2 · Source agreement.** The [geometry audit](N1.md#n12--source-and-r4-selection-agreement) checks a recorded R4 selection against the source buffer, declaration and progressive window. Keep dynamic, structural and unassigned records separate. Vulkan will need to choose its own visible set and order in N3.

**N1.3 · Spatial identity.** [Two independent loads per map](N1.md#n13--materials-hierarchy-and-spatial-links) bind the graph to sector roots and ordered links. A static graph gives N3 traversal inputs. Confirm camera sectors and per-view portal traversal with the live actor before claiming visibility.

**N1.4 · Regression boundary.** [Control results](N1.md#n14--corruption-and-r4-regression) distinguish strict source and ordered record identity from measured image repeatability within pairs. A second set of R4 launches reproduced the N0 control with the new executable. The opt-in CPU diagnostic is absent from the default path. No R4 loader, rendering or temporal behavior needed to change.

**N1 accepted · 13 December 2026.** Gemini 4 Neon Medium accepted `bc3968b43` with no required changes. The [review record](N1.md#independent-phase-review) distinguishes repeated offline checks from recorded live results and documents the collision and CLI follow-ups. See the [N1 checkpoint](../../VULKAN_NATIVE_CHECKPOINT.md#n1-phase-accepted) and [shared board procedure](../../VULKAN_NATIVE_HANDOFF.md#shared-renderer-board) before resuming.

**N2.1 · Device selection.** At 071634eb3 the engine selected Vulkan before device creation. Missing and conflicting requests failed explicitly. The default R4 smoke passed. [Engineering notes](N2.md) · [Measured evidence](n2-startup.json)

**N2.2 · Loading UI and save.** Two Vulkan save launches presented the loading UI and text and reached Cordon level_Load before spawn. [Engineering notes](N2.md) · [Measured evidence](n2-loading.json)

**N2.3 · Bindings and slot reuse.** Shader reflection rejected seven incompatible layouts. Three validated loading runs each reused two slots across 13 frames. [Engineering notes](N2.md) · [Measured evidence](n2-submissions.json)

**N2.4 · Cancellation and resource lifetime.** Validated handle rejection, resize, two early closes and two fresh launches. Default R4 qualified on 256 samples. The engine stops before actor spawn. [Engineering notes](N2.md) · [Measured evidence](n2-lifetime.json)

**Forward design · display HDR.** [VK-034](DECISIONS.md#vk-034--keep-display-encoding-out-of-scene-lighting) records the [source audit and working conventions](HDR.md). The [two post-parity phases](../../VULKAN_REAL_LEVELS_PLAN.md#post-parity-milestone--native-hdr-display) separate opt-in output from hardware qualification. Neither affects the native or research scores.

**N2 accepted · 13 December 2026.** Gemini 4 Neon Medium accepted `7929e5004` with no required fixes. [Review and dispositions](N2.md#independent-phase-review) · [N3.1 entry point](../../VULKAN_NATIVE_CHECKPOINT.md#n2-phase-accepted). The engine stops at the renderer callback. Exact probe retirement at first slot reuse remains unmeasured.

**N3.1 in progress · 13 December 2026.** [The fixed-camera path](N3.md) consumes the game level stream and the N1 owned buffers. [CPU reference](n3-cpu.json) established. Pending live drawing and teardown evidence.

**N3.1 · 13 December 2026.** [Live outdoor geometry](n3-static.json). Engine `8a78f6dca`, module `f0128b9ff`. Two launches matched all 4,183 draws and every diagnostic pixel. Loading-only passed. The first rejected launch exposed a trailing UI frame. No live actor yet.

**N3.2 · 13 December 2026.** [Three fixed camera pairs](n3-poses.json). Engine `8ee4606ba`, validator `73fa5cdf8`. Six launches, 4,183 indexed draws each. Every R4 and Vulkan pair matched exactly. The float64 vertex projection missed 44 doorway depths on each backend. Modelling the compiled reference order passes all 1,239 original points per backend, with worst error 1.80e−6 or less. All six wrong-depth controls failed as required.

**N3.3 · 13 December 2026.** [Live fault controls](n3-faults.json). Engine `671f7aff9`. Three live launches on the same build. Clean matched R4. Both omissions and transform drift were detected. The fixed-camera projection model has a known edge-coverage limitation on a separate DX12 archive. Keep the original oracle.

**N3.4 · 13 December 2026.** [Live portal and reload checks](n3-live.json). Engine and module `a717eaf4d`, tools `e15712fbd`. The real actor route matched the R4 static diagnostic across all 1,901 frames and ten sampled captures. Camera sector changed 15 → 4 on play 1769. Both cold reloads reproduced each other and rejected the obsolete generation. The original seven-frame clock mismatch and cold versus warm draw differences remain documented.

**N3 accepted · 13 December 2026.** Gemini 4 Neon Medium accepted `09306cd1f` with no blockers. The static diagnostic matched all 1,901 uninterrupted R4 records and ten sampled images per plane. Keep cold renderer reloads separate. [Review and four low-severity findings](N3.md#independent-phase-review) · [Frame and reload decision](DECISIONS.md#vk-035--compare-absolute-engine-frames-and-separate-cold-reloads) · [Phase checkpoint and N4.1 restart](../../VULKAN_NATIVE_CHECKPOINT.md#n3-phase-accepted).

**N4.1 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Texture evidence](N4.md#verified-texture-sampling). Both Vulkan launches matched 398 packed images, 3,736 mips and 12 controlled GPU samples. The static diagnostic matched N3. The next comparison uses rendered surface colour. [Texture decision](DECISIONS.md#vk-036--verify-texture-identity-before-comparing-shading)

**N4.2 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Static materials and paired evidence](N4.md#verified-static-surfaces). The live route matched all 1,901 ordered frames and ten shaded captures after [a device-specific sampler correction](DECISIONS.md#vk-037--pin-the-level-sampler-correction-to-the-measured-configuration). Foliage and atmosphere remain separate gates.

**N4.3 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Verified foliage](N4.md#verified-foliage). Instanced trees, alpha cutouts and 317 progressive instance transitions matched the reduced R4 control. [Rounding decision](DECISIONS.md#vk-038--match-tree-position-rounding-to-measured-fxc-output). Keep the 22 unsupported bindings visible in the atmosphere run.

**N4.4 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Verified atmosphere](N4.md#verified-atmosphere) and [material gaps](n4-material-gaps.json). All ten main-view image sets and 1,901 ordered frames matched the reduced R4 control. [Sky arithmetic and per-view ownership](DECISIONS.md#vk-039--keep-the-live-sky-comparison-exact). Independent phase review pending.

**N4 accepted · 14 December 2026 · GPT-6.3 Astra (Codex).** Gemini 4 Neon Medium [accepted the phase](N4.md#independent-phase-review) at `13c0433c6` with no required fixes. Keep the reduced SDR control for later regression tests. Recheck the sampler correction and tree and sky arithmetic before expanding hardware coverage. [Resume instructions](../../VULKAN_NATIVE_CHECKPOINT.md#n4-phase-accepted).

**N5.1 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Automated foreground input](N5.md#input-controls) verified the OS-to-actor path. The [wall route](N5.md#wall-route-and-occlusion) matched R4 on 2,551 ordered plays and all 75 sampled files. [Why the two tests are separate](DECISIONS.md#vk-040--separate-input-ownership-from-repeatable-collision-evidence).

**N5.2 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Three starts and teardown](N5.md#save-reload-and-retirement) exposed an incorrect UI serial assumption and retained introduction images. [VK-041](DECISIONS.md#vk-041--retire-loading-resources-with-the-level) keeps the presenter's fence and releases level-owned UI references before world destruction. [API dumps and validation](n5-reload.json) record the failures and corrected behavior.

**N5.3 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Suspend the live engine](N5.md#live-window-lifecycle) before simulation when the client has no usable extent. Confirm OS window state and fresh presented frames independently. [Both repeats](n5-window.json) recovered on the suspension frame after the action learned to handle a log tail without a newline.

**N5.4 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Build and launch](N5.md#walkable-preview-revision) at `3ce70b5e4`. [The final wall pair](n5-preview.json) reproduces the N5.1 ordered stream and capture digests. The [updated estimate](N5.md#revised-delivery-estimate) separates delivery from production and follow-up work. [Gemini 4 Neon Medium accepted N5](N5.md#independent-phase-review) at `fa68851f4`. Retain the separate UI boundary audit and the distinction between the N5.1 input test and the final scripted regression.

**N6.1 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Rigid geometry](N6.md#verified-rigid-draws) matched twice on the wall replay. [VK-042](DECISIONS.md#vk-042--match-the-animation-inputs-before-comparing-rigid-draws) records the gameplay frustum and reference simulation controls. Preserve the earlier [failed pose checks](n6-rigid-trace.json) and [motion choice trace](n6-rigid-motion.json). The original opaque observer covers a subset of the structural draws. Skinned actors and the HUD remain open.

**N6.2 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Skinning and attachment checks](N6.md#skinning-contract-and-preflight) cover ABI 9, fenced vertex, index and palette uploads, history and shared geometry. Two wall pairs and [two actor pairs](N6.md#verified-actor-lifetimes) matched, including lifetimes and joint motion under [VK-043](DECISIONS.md#vk-043--test-joint-motion-and-registration-together). [Final regressions](N6.md#wall-regressions-after-the-fog-change) preserve the earlier paths. These are diagnostic colours for one main view. First-person animation, inventory, HUD and paused menus remain open.

**N6.3 · 14 December 2026 · GPT-6.3 Astra (Codex).** [First-person arms](N6.md#qualification-with-a-full-release-link) matched the full-link R4 control on 128 files. [UI composition and inventory](N6.md#verified-gameplay-ui) passed at both target resolutions. The [omission control](N6.md#arm-omission-control) isolates the depth change. [VK-044](DECISIONS.md#vk-044--compare-both-sides-with-one-release-link) records the paired build rule. Keep diagnostic geometry, interaction state and emitted lighting claims separate. The new save slot and thumbnail remain open.

**N6.4 · 14 December 2026 · GPT-6.3 Astra (Codex).** [Two fresh saves](N6.md#verified-fresh-save-and-reload) restored the torch and player position, reproduced the same BC3 thumbnail and passed the independent verifier. [VK-045](DECISIONS.md#vk-045--name-one-continuation-and-retain-one-simulation-clock) limits the replay handoff to one named continuation. The [first failed reload](n6-save-pilot.json) remains a negative control. Whole-phase review is next.

**N6 review and test overlay · 14 December 2026 · GPT-6.3 Astra (Codex).** Gemini 4 Neon Medium [accepted the four milestones](N6.md#independent-phase-review) at `24f451010` and [rechecked the live label](N6.md#live-test-label-and-independent-recheck) at `3335228d6`. The [label evidence](n6-label.json) covers native 720p and 1440p. Use the [live overlay procedure](../../VULKAN_NATIVE_HANDOFF.md#test-build-and-video-labels) for all test launches. Keep colour handling and the direct-launch identifier under review when changing the display format or phase.

**N6 close · 14 December 2026 · GPT-6.3 Astra (Codex).** The [private preview](N6.md#private-preview-after-acceptance) shows the walk, inventory, paused menu and fresh save in four launches. Keep the two original single-swapchain launches for save qualification. The recording recreated its swapchain once. The [checkpoint](../../VULKAN_NATIVE_CHECKPOINT.md#n6-phase-accepted) records the remaining limits.

**N7.1 · 15 December 2026 · GPT-6.3 Astra (Codex).** The [ABI 12 main view](N7.md#first-live-deferred-main-view) uses the [DX12 M1 portable contracts](N7.md#m1-scope-and-source-pin) with native Vulkan resource ownership. [VK-046](DECISIONS.md#vk-046--keep-live-inputs-and-the-display-boundary-separate) separates the ordered input comparison from the ordinary R4 image comparison. Reproduce the [stock and torch pair](N7.md#reproducing-the-pair), [animated controls](N7.md#animated-model-controls) and [BC3 measurement](N7.md#measuring-bc3-interpolation) before attributing a change to lighting. Preserve the [linear scene](N7.md#checking-the-linear-scene) through later passes. Sun shadows await approval.

**N7 V6 cycle 2 preparation · 31 December 2026 · GPT-6.3 Astra (Codex).** Keep the renderer at `51a6b2fac`. The [input record](N7_V6_CYCLE2_INPUTS.md) connects the options and timing evidence to that binary and the corrected checker. A restored script index can refer to the entry after a load. Recompute the label after stepping back, then audit earlier logs against the actual hook. Keep the failed B2 and Release grass controls. The [amended criteria](N7_V6_LIMITS.md#cycle-2-execution-rulings-31-december-2026) separate startup grass suppression from the two reachable controls. Four unscored launcher checks passed. The official references, blind checks and owner result remain separate.

**N7 V6 · Vulkan Options crash · 31 December 2026 · GPT-6.3 Astra (Codex).** Gemini 4 Neon independently reviewed the mode-list change and found no blocker. The owner entered Options on the original player build (6893A4E0). The Lua dialog requested the current value of every group and hit the missing vid_mode token at xrGame/ui/UIOptionsItem.cpp:71. The earlier rehearsal had only checked launch and exit. It never opened Options.

R4 creates the resolution list during DXGI initialization. Interactive Vulkan now enumerates the window monitor at device creation and after successful resets in xr_3da/Device_create.cpp. It owns the strings and sentinel-terminated token array, keeps custom client sizes selectable and releases only its own list. The console and Options share the list. An empty fallback would have left Video unusable. The other active Options controls have registered commands. The renderer selector and eleven old XML entries are inactive. No new support is claimed for a disabled sound device or a noninteractive console.

The production build (77405427) changes only the Vulkan device source against signed cycle 3 (2f7177c25), with the same 2DA80038 renderer DLL. Both day repeats were sealed and matched all 57 R4 and 124 Vulkan capture files at 900, 1050, 1100 and 1150. The Vulkan repeat presented 1573/1573 with clean validation. The separate background input build (88AD04C4) sent clicks and key events through game receivers. Pictures show all four tabs, Advanced Video, Cancel, load and save dialogs, inventory, PDA, dialogue and trade. Apply saved and reversed mouse inversion and resized 2560×1440 to 1600×900 and back. Exit 0, 33376/33376 presents, three swapchains created and destroyed. Interactive validation was off. The test did not use physical desktop input.

Local evidence under D:/BzExcluded/R5/R5-Scratch/Vulkan/n7-1231/options-crash-01 includes incident.md, the retained failure, kitcheck-after.json, clicks-01 and both patches. Run `python -B verify.py` there to verify seals and compare captures. For the owner run `pwsh -NoProfile -File D:\BzExcluded\R5\R5-Scratch\Vulkan\n7-1231\owner-kit-options\Play.ps1 Vulkan`, press Escape and open Options → Video. The next owner session exposed a placement fault.

**N7 V6 · Owner window placement · 31 December 2026 · GPT-6.3 Astra (Codex).** Gemini 4 Neon independently reviewed the change.

The original 640×480 window starts at a Windows-selected position. Interactive Vulkan used to retain that offset when enlarging the client. A desktop-sized window then extended beyond the monitor. Our background tests supplied the monitor origin at startup, hiding the fault. The new interactive path follows R4 placement at startup and after Apply. The standard borderless window uses (0,0) and the requested size. Full screen uses the monitor rectangle. Explicit background positions still take priority. Vulkan renders at client size even with a smaller mode selected in Full screen.

The production executable F2A66475 keeps the 2DA80038 DLL. Two sealed day repeats matched all 57 R4 and 124 Vulkan capture files from cycle 3. The private input build passed the Options menu sequence at 2560×1440, 1600×900, Full screen, windowed and back to 2560×1440. All five rectangles started at (0,0). The owner command loaded Cordon and presented 701/701 frames. All 72 samples showed the client covering the primary display exactly. Windows did not report foreground focus during sampling from the hidden test shell. See the [subsequent owner sign-off](N7_CLOSED.md) for what the player tried.

The current kit is at D:/BzExcluded/R5/R5-Scratch/Vulkan/n7-1231/owner-kit-window. Use its START-HERE.md. The sibling window-01/record.md compares both launch modes and lists the private evidence.
