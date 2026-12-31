# N7 M2–M4 · Batch plan

**Author: Claude Opus 5.6 (Claude Code), Vulkan lead · 23 December 2026.** Second opinion on the approach by GPT-6.3 Astra High (Codex).

[Tracker](N7_BATCHES.md) · [Frame format](N7_FRAME_FORMAT.md) · [N7 record](N7.md) · [Checklist](../../VULKAN_NATIVE_PROGRESS.md) · [Level plan](../../VULKAN_REAL_LEVELS_PLAN.md) · [Handoff](../../VULKAN_NATIVE_HANDOFF.md)

**Closed 31 December 2026 · GPT-6.3 Astra (Codex).** All eight batches were accepted. See the [final result and limits](N7_BATCHES.md#cordon-results-on-31-december-2026). The plan below records the original scope.

## Scope

These batches finish N7: sun shadows (M2), effects (M3) and the first-person weapon (M4), then the phase review. Vulkan would move from 29/36 to 32/36. N8 needs its own plan and approval. R4 stays the default renderer.

## Approach

Reuse DX12's CPU scene collection instead of extending Vulkan's own collector one effect at a time. Collection walks the scene and outputs a plain description of each frame. Vulkan keeps its own startup, resources, drawing code, validation and records.

| Source | Pin | Use |
|---|---|---|
| Portable formats, shaders and tests | `d1c6ee9f0` (N8 M2, 2A–2F) | V1 and V2 |
| Scene collection and CPU-only loading | Import starts on `d1c6ee9f0` (provisional). Approval needs the accepted N8 M2 commit, not available yet | V3 |
| Candidate 6, `D:/N8M2/GH/cand6` | Private snapshot, still in qualification | V0 only, in a disposable copy |

Do not merge the DX12 branch or import its D3D12 drawing code. Do not modify the DX12 checkout, its candidates or its installs.

**Alternative kept in reserve:** port each effect into the existing `vk_*` collector. Use it, or a narrower import, if V0 fails.

### Constraints found in the code

Paths are on the DX12 branch at `d1c6ee9f0` unless stated.

- Collection refuses to run without the R5 native flag and submits directly to R5 (`level_live_bridge.h:528`, `:3553`). `r4_R_render.cpp:322` and `r4_loader.cpp:244` gate traversal and catalog loading the same way. Replace these checks with backend-neutral ones and make the submit step pluggable.
- Collection reads compiled shader descriptions, for example wind constants at `level_live_bridge.h:844`. `r4.cpp:555` can build them without a GPU shader. Vulkan live mode currently skips that loading, and also lights and particles (Vulkan branch: `FBasicVisual.cpp:151`, `light.cpp:79`, `ParticleEffect.cpp:247`, `PSLibrary.cpp:29`).
- Shadow casters use the alternate mesh when one exists (`level_shadow.h:167`). Vulkan uploads only the normal buffers (Vulkan branch: `vk_world.h:394`).
- `level_view::View` holds C++ containers and borrowed strings, so it cannot cross the Vulkan DLL boundary. `vk_game_api.h` allows only borrowed plain data that the DLL copies.
- A trial merge of `c4a80ec2f` and `d1c6ee9f0` conflicted in 48 engine files. The uncommitted N8 M2 work will add more.

## Team

| Role | Model | Responsibility |
|---|---|---|
| Lead | Claude Opus 5.6 | Plan, V0b format, batch reviews and approvals, coordination with DX12, escalations |
| Coordinator | Claude Sonnet 5.6 Medium | Owns each batch: worker briefs, builds, all game and GPU launches, fix rounds, evidence, tracker |
| Workers A to D | Claude Sonnet 5.6 Low | Implementation and tests. Keep the same threads across related batches. The owner approved C and D on 23 December 2026 |
| External reviewer | GPT-6.3 Astra Medium, fresh thread | One N7 phase review in V6, plus rechecks |
| Second opinion | GPT-6.3 Astra High | V3 integration design, or a failure that has us stuck |

Use Sonnet Medium for a worker only as an escalation after a failed Low attempt, and say so in the batch report. The owner expects it not to be needed. The owner replaced Gemini 4 Neon Medium with Astra Medium for this review. Astra worked on earlier Vulkan phases and leads DX12, so its brief must ask it to check results against ordinary R4.

The coordinator contacts the lead only when a batch is ready for approval, or when:

- the same problem survives two fix attempts;
- a check or threshold would have to change;
- a shared format or DX12's code is affected;
- the batch needs to grow beyond its scope.

## Batches

| Batch | Content | Owner | Approved when | Waits for |
|---|---|---|---|---|
| **V0** | Throwaway test: collect one Cordon frame with no D3D device | B | See [V0](#v0--no-device-test) | Owner's go |
| **V0b** | Specification of the flat frame format for the Vulkan DLL | Lead | Covers geometry sets, texture IDs, resource generations, lifetimes and flattened draw lists | Owner's go |
| **V1** | Portable formats and tests, shader compilation to SPIR-V, then the V0b header with its tests | A | CPU tests pass, every N7 shader compiles and validates, malformed frames are rejected | Owner's go. The header part waits for V0b |
| **V2** | Offscreen sun shadow pass with normal and alternate meshes, trees, cutouts and skinned casters | A | Depth matches the expected fixture values, and a removed caster and a shifted matrix are detected | V0b, V1 |
| **V3** | DX12 collection running inside Vulkan | B | Fresh N6 and N7 M1 comparisons with ordinary R4 pass, and no D3D device is created | V0, V0b, V1, accepted DX12 N8 M2 |
| **V4** | Live sun shadows and local lights. **Completes M2** | A and B | Stock and torch routes match ordinary R4 within the frozen limits, and a missing caster is caught, including off-camera and cutout | V2, V3 |
| **V5** | Wallmarks, grass, water, emissive, weapon (A). Particles, glass, distortion, bloom and post-processing (B). **Completes M3 and M4** | A and B, with A integrating | Draws **and colours** match ordinary R4, the weapon is visible wherever R4 shows it, and the owner's play session (held once, before N7 closes) shows no missing passes | V4 |
| **V6** | Preview video, pass inventory, highlight range check, external review and fixes. **Closes N7** | Coordinator | Review passes with no open blocker | V5 |

**Milestone change (lead, 27 December 2026).** V5 completed M3 only. M4 completes in V6, because it needs the preview, the owner's play session and the gap list.

V0, V0b and the first part of V1 can run in parallel. While V3 waits for DX12, the coordinator can prepare R4 references on standalone OGSR.

**Where batches run (owner, 23 December 2026).** V1 to V5 may use OGSR + GA. V6 is approved only on vanilla, meaning standalone OGSR, against ordinary R4 there. Log each needed vanilla fix in the [tracker](N7_BATCHES.md) as it is found. V6 can't be approved while one is open.

### Parallel work

Agreed with the owner on 23 December 2026 to shorten N7. It moves work earlier. It does not change what any batch must prove or the approval order V3, V4, V5, V6.

| Track | Worker | Work | Starts | Counts towards |
|---|---|---|---|---|
| V2 | A | Shared upload, offscreen host and pass registration first, then the sun shadow pass | Now | V2 |
| V3a | B | Import of DX12 collection on provisional pin `d1c6ee9f0`. The lead approves the import list before any code | Now | V3 |
| P1 | C | Offscreen passes: local lights and their shadows, then grass, water, wallmarks, emissive and the first-person weapon | When the lead accepts V2's shared commit | V4, V5 |
| P2 | D | Offscreen passes: particles, glass and distortion | When the lead accepts V2's shared commit | V5 |

- P1 and P2 use the approved ABI 13 format with synthetic frames. Expected values come from the CPU or from R4's formulas and are stated before the first scored run. Each pass needs a planted fault that the test detects.
- Offscreen results earn no milestone credit. V4 and V5 still need live comparisons with ordinary R4.
- Each pass has its own files. Only worker A edits the shared upload, host and registration code. Other tracks request changes there through the coordinator.
- `vk_frame.h` stays frozen. The lead decides any change to it.
- Bloom, exposure, grading and other post-processing wait for the lead's display format.
- Particle blending follows R4 (gamma-encoded). DX12's fix for it is not committed yet, so P2 leaves that step separate and records it as open until N8 M2 is accepted.

### V0 · No-device test

Work in a disposable copy of candidate 6 on D: or E:. Stub out the D3D12 device and replace the submit step with a checker that validates each frame on the CPU. Run one Cordon frame after loading has finished.

- **Pass:** all three sun cascade lists validate against the loaded level, including off-camera, cutout and alternate-mesh casters. Caster identities match a reference run of the same candidate. No D3D11 or D3D12 device is created, and no call reaches the stubbed backend.
- **Fail:** collection needs a live D3D resource, or a dependency on R5 that cannot be separated. Report the first caller with its stack, then stop. The lead brings a narrower option to the owner.

This does not test Vulkan startup, which belongs to V3. It gives no milestone credit.

### V3 · Evidence that must be repeated

Existing N6 and N7 M1 results do not qualify new collection code. Keep the current Vulkan collection route selectable as a control until the lead approves V3. That route needs `shaders.ltx`, so it runs on OGSR + GA only. On vanilla, compare with ordinary R4 and use the DX12 collection dumps for single draws. V3 includes a vanilla run. Then compare routes, draws, materials, animation, images and Vulkan validation against ordinary R4 again.

## Lessons from DX12 to apply

| Lesson | Rule here |
|---|---|
| N7 passed with matching particle draws, but blended them in linear space. R4 blends gamma-encoded. This surfaced only in N8 M2. | Compare effect colours with ordinary R4 in V5. Keep values above 1.0 through the encoded blend so the highlight check still holds. |
| Interactive play needed five fix builds the same night N7 closed. | One owner play session on standalone OGSR when N7 is otherwise ready to close (owner, 24 December 2026). V5 gets no credit for the owner-tested part until it passes. V6 work that does not depend on it does not wait. |
| Terrain detail was missing, and the reduced R4 control shared the faulty loader. | Judge against ordinary R4, never only against DX12 or a reduced control. |
| Selecting casters early was right, but reading poses early made 899 depth pixels worse. | Select casters before dynamic work and read bones afterwards. |
| Some draw order follows memory addresses and changes between runs. | Compare complete records per owner where order is not meaningful. Keep strict order for transparent draws. |
| Exposure depended on GPU timing. | Use a fixed frame delay for any value read back from the GPU. |
| Bad frame pairs and checkers produced misleading results. | Prove a checker on R4 and on a planted fault first. Reject blank or drifting pairs before scoring. |
| Fixes that failed alone passed together, and files staged outside the lock spoiled captures. | One integration writer. Only the coordinator launches the game. |
| R4 silently draws nothing for some invalid layouts. | Skip exactly those draws and log them. Reject every other unknown combination. |

## Working rules

- The other model family reviews code before a freeze (Tech Lead, 27 December 2026): GPT-6.3 Astra reviews code written by Claude, Claude Opus 5.6 reviews code written by Astra. This covers every build before its freeze, lifetime, synchronisation, cache, fallback and refusal code, fixes that failed once, the lead's own fixes, criteria before signing and the V6 plan. Logging, documents and small one-line fixes are exempt. Reviewers get the code and the R4 source, not earlier conclusions. Confirm each finding in the source before acting on it. One review per finished change.
- Workers are Claude Sonnet 5.6 or cheaper. Use an Opus or Astra worker only after a Sonnet fix has failed.
- Stop starting new work when the Claude 5-hour window reaches 75%. DX12 shares it. Resume after the reset without changing models.
- Use OGSR + GA for V1 to V5 where it helps, and vanilla for V6. Give each install its own R4 control, and say in the tracker when a batch was tested only on GA.
- Take the shared lock, `$HOME/agent-mutex/Invoke-AgentMutex.ps1`, for every game, GPU or capture run through cleanup. A busy lock only defers the run. Show test windows on the AW2725DF monitor.
- Use D: or E: for builds and active data and `V:\BzExcluded\R5-Archive\Vulkan` for finished evidence. Nothing goes on C:.
- Start with the shortest run that answers the question. Save full routes for V3, V4 and V5 qualification.
- Keep existing thresholds. Record failures and rejected runs as well as passes.

## After each batch

1. The coordinator reports the revision, results, failed controls, open limits and models used, and updates the [tracker](N7_BATCHES.md).
2. The lead reviews the code and evidence, then approves it or returns it with findings.
3. On approval the lead records the decision, commits, pushes and verifies the remote revision, and saves a checkpoint in the tracker log. Lead and coordinator then compact their threads before starting more work. The owner has authorized this for every approved batch, so do not ask again. Workers and the coordinator never push.
4. Update the [checklist](../../VULKAN_NATIVE_PROGRESS.md) and [checkpoint](../../VULKAN_NATIVE_CHECKPOINT.md) only when a milestone completes (V4, V5, V6) or the phase closes (V6).
5. A milestone is finished only when the [public page](https://murzinio.github.io/ogsr-vulkan-research/#native) shows it with its limits (Tech Lead, 25 December 2026). The lead publishes right after the approval push, following [Updating the tracker](../../VULKAN_REAL_LEVELS_PLAN.md#updating-the-tracker), and checks the live page. Publish only approved work, without captures, binaries, private paths or a private email address. This is documentation work and does not wait for or interrupt test runs.
