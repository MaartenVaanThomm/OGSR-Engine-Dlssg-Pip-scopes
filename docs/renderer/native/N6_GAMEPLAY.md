# N6 · Dynamic geometry and gameplay

**Author — GPT-6.3 Astra (Codex)** · [Plan](../../DX12_NATIVE_PLAN.md#n6) · [Tracker](../../DX12_NATIVE_PROGRESS.md#n6--actors-and-hud) · [N5 control](N5_WALKABLE.md)

## M1 · What counts as rigid

The pinned Cordon sample at play 250 contains 37 opaque dynamic calls in PiP and 132 in main. All 169 have skeleton geometry types 4 or 5. The type identifies a progressive or static geometry layout. It cannot tell us whether the mesh moves as one part. A filter for type 0 or a guess from a model path would miss the real cases.

Use the decision already made by `CSkeletonX::_Render`. For `RM_SINGLE`, the entire part uses one matrix. Reconstruct it with the same `mul_43(item.Matrix, Parent->LL_GetTransform_R(bone))` as R4. Use the existing CPU position, normal and index copies and the chosen progressive window or full static range. Count other skeletons and other visual types separately. The diagnostic renders opaque, immediate, normal-phase priority-zero pass-zero parts. Multi-bone animation, first-person and UI coverage have separate milestones.

### Ownership and identity

1. Add `-level_rigid` to the [N5 atmosphere route](N5_WALKABLE.md). The native path joins the dynamic worker and walks the dynamic list once before dispatching the view. Control preserves R4 drawing and delays the diagnostic dispatch until the dynamic graph closes. Keep the existing per-view item order.
2. The engine tracks net-ID registration lifetimes per level. Two objects can share buffers and model names. A replacement can reuse both an address and an ID. Only the local registration table uses an object pointer. The portable stream carries the numerical lifetime, object ID, level generation, exact model-name hash including part suffix, child, bone and whole local mesh hash. A different progressive window alone can preserve continuity.
3. [The portable packet](../../../ogsr_engine/Include/level_rigid.h) owns its local geometry. Each view retains one accepted device frame of keys and world transforms. Reuse requires the same key and the immediately preceding device frame in that view. Loss of visibility, a skipped PiP view, replacement or a gap starts with previous equal to current and history invalid. Failed validation publishes no history. Unload clears both views.
4. The native adapter uses the fenced slot arena for vertex, index and constant data. The diagnostic control creates its own immutable D3D11 geometry. Both issue after static geometry against the same depth buffer with strict LESS. The 208-byte constants carry view-projection, current world, previous world and ID. Blue-to-white diffuse and a green motion tint exercise the matrices. The tint visualizes world displacement. It supplies neither final material lighting nor temporal motion vectors. Keep it separate from [display colour decisions](../decisions/0021-hdr-readiness.md).

### Independent checks

The R4 observer brackets the real leaf, reads the applied world matrix and indexed range at the immediate backend, and requires a confirmed submission. Compare its ordered 26-word call digest (`LEVELRIGIDISSUE`) against `LEVELRIGIDKEY`. This checks current transforms and ranges independently of the diagnostic shader. Both paths still share the model identity and registration source.

The [offline checker](../../../tools/renderer_research/level_live/README.md) in `--rigid` mode also compares `LEVELRIGID` rows and per-view `.rigid` receipts. Each issued part contributes 46 little-endian words including the mesh hash, validity, generation and both transforms. The high bit of the pixel ID selects the rigid namespace. Low bits index the receipt. An active view with no parts has a zero-byte receipt. Older static receipts keep their original meaning. Use consecutive **device** frames to check previous transforms. Two neighbouring sample files may be hundreds of frames apart.

### Controls that caught real failures

The private 31×13 D3D12 probe used nine frames and three slots. It alternated PiP, submitted an empty main view on frame 5, then reused an object ID with a new lifetime. Across 14 views the 26 issued rows had the expected histories. Clipped draws still produced receipts. With the camera centred, the closer part won at depth 0.125 over the static triangle at 0.25. Its centre RGB changed from (224, 230, 255) to (207, 232, 239) on valid motion and reset when it reappeared. The invalid-count enqueue was rejected. The isolated debug queue recorded zero faults. This checks slot reuse and packet consumption on synthetic geometry.

The [first game build and its repeats](../evidence/2026-12-13-n6-pilot.json) matched all 3,563 staged source entries at `799337c9f`. Its native and full R4 runs exited normally, with the same route, static view records and all 54 sampled ID, depth and colour planes. Two independent problems still disqualified the pair.

- **Cleared counters.** `prepare` cleared the selection totals before `logAccepted` read them. At device frame 647 the receipts contained 11 PiP and 52 main parts but both rows reported zero selected. The checker rejected this. `da134173d` preserves the totals through logging and checks both the accounting sum and the size of the submitted stream before dispatch.
- **Hidden geometry.** Compare the ordered key digests separately from the broken count field. R4 agreed with its actual calls in all 3,169 views. Across processes, native and R4 differed in 1,967 views and eight of the 18 sampled rigid receipts. The main view at play 250 contained the same identities in different order, plus a transform difference. At play 1342 even the counts differed, 41 against 47. A second native launch reproduced every key digest and all 108 files. A second full R4 launch differed from the first R4 run in ten key digests and two sampled PiP receipts. Matching visible colour alone would have hidden both errors.

The original dynamic map groups passes by resource addresses. Those addresses are process-local. In `fcfc98425` the reference replay with rigid collection visits groups in first-insertion order, preserving order within groups. This affects actual submission on both backends. Sorting saved receipts would conceal a genuine change. Deferred workers test context before touching the immediate producer. A separate concern about priority-one items accumulating across views was checked against `CRender::cleanup_contexts` and `R_dsgraph_structure::reset`. The latter clears both priorities of the static and dynamic maps.

The pilot also shows why history needs both model and lifetime. At play 250 the moving `actors\muzikant:5` part on object 34022 reached 71 PiP pixels and 30 main pixels. Two different owners, 7479 and 7480, used the same equipment case mesh. Three parts on owner 7738 reached different main-view pixels. The sampled ID encodes an ordinal local to one view. It must never become the cross-frame key.

### Isolating differences between workloads

The full R4 control also schedules light and shadow traversal and later passes that the native preview omits. Those jobs can visit objects outside the main frustum. The pilot alone cannot identify which visit or update affected a pose. Keep both controls available.

| Run | Added switches on the corresponding N5 diagnostic | What to check |
| --- | --- | --- |
| Native | `-level_rigid` | `startup.py --mode live --require-path no-import` and the N5 lifetime gate |
| Full R4 | `-level_rigid` | `startup.py --mode r4 --live-control` with positive TAA count |
| Opaque R4 experiment | `-level_rigid -level_opaque_control` | `startup.py --mode r4 --live-control --opaque-control` with one `LEVELOPAQUE control=1` and both AA counts zero |

Use the [N5 wall replay](../../../tools/renderer_research/level_walk/cordon-wall.imr) under the same fixed clock, reference inputs and per-launch test lock, with fresh dump roots. For each native/control pairing run `level_live.py --rigid` with `--frames 80,250,251,800,1342,1375,1408,1768,1769,1775,1900,1972,2050,2125,2299,2500 --last 2550`. Keep the route and texture checks. Never substitute the opaque experiment for a full R4 regression run.

The isolated experiment at `c90b0abdc` keeps real D3D11 opaque setup, submission and observation. It joins dynamics before the static draw walk, skips detail, light, shadow and asynchronous weather work, and returns before late passes. It restores the display target and viewport. PiP scissor cleanup and context reset stay with the outer owner. The Release x64 build matched all 3,564 staged entries. A separate CPU harness checked 23 command-line cases through the real header, including duplicates before the requesting switch, wrong renderer, absent reference and a similar-looking token. This establishes build and selection behaviour only.

### Repeatability and independent controls

The [repeat matrix](../evidence/2026-12-13-n6-repeat.json) retains all three native runs, all three opaque controls, the full R4 run and both rollback runs on `c90b0abdc`. Each replay covered 2,551 active main plays, with 18 sampled views across 16 plays. All nine combinations of the three native and three opaque runs went through the same strict checker. The rows below identify launches in chronological order within each backend.

| Native against opaque R4 | iso4 | rig4 | dup4 |
| --- | --- | --- | --- |
| iso12 | Fail | Fail | Pass |
| rig12 | Pass | Pass | Fail |
| dup12 | Pass | Pass | Fail |

These are six launches, **not nine independent trials**. Of the original consecutive pairs only the middle one passed. Every launch matched all 54 image planes. Both APIs produced both variants of the selected transform stream. Each variant has a matching counterpart on the other API. All three R4 producers matched their own actual ordered issue keys in all 3,169 views.

The four failing comparisons have 1,643 different key rows starting at device frame 185. Six sampled main receipts differ at plays 80, 250, 251, 800, 1342 and 1375. In those samples only the rotation components and their histories on parts 1 and 3 of object 7782 differ. For example, the first off-diagonal float at play 250 is `0x1bdb8000` or `0x1c094000`. The two parts belong to the same radio prop. No sampled translation, object key, order or pixel changes with these values. The unsampled rows contain hashes, so the samples alone cannot attribute all 1,643 differences. Keep the exact float check and investigate the producer of these poses.

Two other differences precede playback. At device frame 238 the middle pair has 76 versus 73 excluded multi-bone draws and the same 52 rigid draws. At device frame 98 the last opaque run differs in static and tree digests. Cross-process playback checks exclude loading by design. Each control still has to reconcile its own actual calls during loading.

**Depth and history.** For the middle pair, compare the 18 views to the archived N5 static run. All 12,676 static log rows and the route agree. Of 329 sampled rigid calls, 24 contribute pixels. All 11,276 changed IDs are high-bit rigid hits strictly closer than the previous static depth. Elsewhere depth and colour are unchanged. Parts with changed valid transforms contribute 229 pixels. All 67 eligible previous matrices reproduce the preceding sampled device frame bit for bit. These observations cover the samples only.

**Corruption tests.** Start with the two adjacent plays 250 and 251. The clean subset passes. The checker rejects swapped rows, an unbound high-bit pixel ID, stale previous transform, changed mesh identity with history still valid, missing R4 issue evidence and a cleared history bit on a continuing key. Apply the same receipt and image mutations to both samples of the pair and recompute the receipt digest and count for history mutations. This tests more than agreement between backends.

**Full R4.** The separate full control ran TAA 2,919 times and agreed with its actual calls on every view. Against `rig12`, 1,908 ordered key rows and eight sampled rigid receipts differ, including 41 versus 47 selected draws at play 1342. The 54 sampled planes still agree. Keep this failure open for full workload parity. The isolated comparison qualifies only submission of the selected rigid geometry under the matched opaque workload.

**Rollback.** Without `-level_rigid`, all 90 N5 files on both backends match the archived originals. The native writer also created 18 empty `.rigid` files. The unchanged N5 gate rejected those extra files. Revision `a1cd00ea9` gates creation and writing on the active flag for each sampled view. Active views with zero draws must still produce a zero-byte receipt.

The [rebuilt rollback pair](../evidence/2026-12-13-n6-rollback.json) passed the original N5 checker with 90 exact files per run and no extras. Release x64 matched all 3,564 staged inputs. The 350 existing C++ tests passed. The native live arena peaked at 612,096 bytes in static mode and 2,778,164 with rigid draws enabled. This measures the slot upload cursor, excluding retained resources and padding outside the arena.

The new rigid pair still failed on the six main receipts. Its native run matched all 108 files from `rig12`, and its opaque control matched all 108 from `dup4`. Both cross-revision controls with the corresponding opposite backend passed. The rebuilt full control still disagreed on eight sampled receipts. Keep repeatability open. Cross-revision controls establish that the writer change preserved active output for both variants.

### First divergence during loading

The [private CPU trace](../evidence/2026-12-13-n6-physics.json) follows both physics elements of object 7782 in two native and two opaque R4 launches on a shortened replay. In a private build of `a1cd00ea9`, log the device frame, physics step, element, active and enabled flags, quaternion and angular velocity at activation, transform updates, pre-solve, post-solve, post-disable and interpolation. Keep the N5 script through zoom down, hold for 1,500 ms, end the segment, release zoom, wait 100 ms and quit. These traces are supplemental. They are excluded from the stock executable and the parity comparisons.

The first 14 rows match through device frame 29, step 224, including both post-solve entries. Only one launch reaches the end of the second element's update that frame. At the start of frame 30 its body is still enabled there and disabled in the other three launches. The root's quaternion component q3 first differs at post-solve frame 184. The first different draw key follows at frame 185. Both outcomes occurred on native, with the same executable. This localizes an observable difference to game state before playback. The trace did not record every force or internal flag.

`CPHElement::PhDataUpdate` in `ogsr_engine/xrGame/PHElement.cpp:504–507` calls `Disabling()` and exits if the body sleeps. In `PHDisabling.h:36–44`, `CheckState` chooses between wake and sleep criteria using `m_disabled`. The constructor and `Reinit` in `PHDisabling.cpp:50–63` previously left this boolean uninitialized. Revision `06b78850d` initializes it to false once at construction. This corrects an indeterminate read in shared gameplay code, including ordinary R4. It does not override later wake or sleep decisions. Neither the solver, the clock, the thresholds nor the recorded transforms are adjusted.

**Constructor check.** Build a CPU harness twice with MSVC x64 `/std:c++17 /Od /W4 /permissive-`, using the actual header and implementation from `5f45aca78` and `06b78850d` respectively. Stub engine and ODE dependencies, derive a concrete test object with empty callbacks and expose `CheckState`. Placement-construct it over aligned storage filled with `00` and again with `FF`. Inspect the latch byte with `memcpy` after construction, then after each of five inputs in order. With both flags clear, the previous state should persist. Follow with disable only, both clear, enable only, both clear.

| Revision | Fill | Constructor | First hold | Disable | Hold | Enable | Hold |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Before | 00 | 00 | 00 | 01 | 01 | 00 | 00 |
| Before | FF | FF | 01 | 01 | 01 | 00 | 00 |
| Fixed | 00 and FF | 00 | 00 | 01 | 01 | 00 | 00 |

The old first decision reads an indeterminate boolean. The observed result is specific to this build. The fixed constructor also kept the expected count of 23 for a world disable count of 3. This test isolates initialization and hysteresis. Only repeated engine runs can establish whether it fixes the replay divergence.

### Post-fix comparison

The [rigid evidence](../evidence/2026-12-13-n6-rigid.json) covers two fresh native launches (`fix12`, `chk12`) and their two consecutive opaque R4 controls (`fix4`, `chk4`). Release x64 `06b78850d` matched all 3,564 staged entries. The private trace was removed before compiling. Each launch used the full 2,551-play wall route with ten leading flash rows.

- All four launches reproduced the same 3,169 ordered rigid keys, all 108 sampled files and the N5 route. Both R4 controls independently reconciled every key against actual submission. All 12,676 static rows matched the N5 control, including loading. Two passing repeats reduce the risk of a coincidental match. They cannot establish that all possible initial states repeat.
- The combined accounting rows still differ at loading frame 238 in each pair. The two native runs counted 76 multi-bone candidates there while both controls counted 73. Both sides selected 52 single-bone parts with the same history and digest. No active play differed. M2 must observe the multi-bone calls themselves.
- Across all views, 87,687 main and 4,690 PiP rigid draws reached native submission. At play 250 the split was 52 of 132 main and 11 of 37 PiP. With the same 18 sampled views as N5, both pairs reproduced the [depth and history measurements](#repeatability-and-independent-controls) and both passed all 13 walk tests. The six mutations on the first pair failed for the expected reasons.
- For each sampled view, index the 46-word records by generation and words 1–8. Compare words 30–45 with words 14–29 of the preceding device frame only when that view was sampled there. Require invalid history on a new key. In the images, every change from the N5 ID plane must correspond to a bound rigid ordinal. Check for strictly nearer depth at those pixels, and unchanged colour and depth everywhere else. This procedure uses the observed poses and an independently captured static baseline. It does not reconstruct the complete animation from source assets.

**Full R4 and isolation.** The full control (`whole4`) executed 2,919 TAA passes and matched its own actual calls in every view. Its comparison against native still fails on 1,908 key rows and eight rigid files, with no difference in any of the 54 diagnostic image planes. Carry that workload difference into the full scene work. With rigid capture off, `sdr12` and `sdr4` passed the unchanged N5 gate with exactly 90 files each, byte-identical to the N5 archive. Default R4, R5 compatibility and hybrid startup also passed on the 1,901-play Cordon replay with no live diagnostic markers. Each test restored its session and exited successfully.

The slot upload peak was 2,778,164 bytes for rigid capture and 612,096 for static. Each used one arena descriptor. All 2,947 native presents retired in each wall run, with 2,919 direct and 28 blank. The 376-test CPU suite includes 26 permanent rigid cases. The optimized standalone packet harness passed 142 checks. Nine offline suites passed 569 tests. No full-process debug or performance qualification is claimed.

**M1 scope.** The result covers real single-bone geometry, object ownership, motion history and depth under the matched opaque workload. The diagnostic tint visualizes motion. Final materials, skinned characters, HUD, full R4 equivalence and phase review remain open.

## M2 · Animated geometry and registration

### The supplemental lifetime route

The stock Cordon route remains the reference. For this separate test, walk towards a known NPC and back out of its online range in the same level. Use a disposable copy of the pinned save and profile. The release executable lacks the debug console command for changing switch distance. From the pinned configuration archive extract `config/system.ltx` privately. Replace only the sole `switch_distance` value 150 with 30. Verify the [configuration hashes and isolated runs](../evidence/2026-12-13-n6-registration.json). Under the exclusive test lock require an absent loose file, install the temporary copy without overwriting anything and verify its hash. Restore the original launch files and remove only the matching temporary file in cleanup. Confirm the save hash, session settings and absence of the override before releasing the lock. Never save the game during this test.

The route has ten flash frames followed by plays 0–2470. With the original M1 executable, the process exited successfully but the last accepted view was play 973. The next view reported `rigid_object_unregistered` and `rigid_prepare_failed`. The no-import output then had 1,525 blank frames. Only four of 16 selected plays were captured. Process exit and a matching CSV alone cannot establish that the scene was rendered.

To isolate the fix, take `06b78850d` and substitute only `xr_3da/xr_object_list.cpp` from `6baa1e3d8` under `ogsr_engine`. All 3,564 staged source files agreed with that combination. Keep the M1 rigid renderer. The additional `-level_skin` option in this isolation build enables the registration trace alone. The traced and untraced runs both produced 3,089 views through play 2470, 2,839 direct frames, 28 loading clears and 2,867 retired presents each. All 108 sampled files agreed. The CSV matched across all three runs, including the failed control.

The trace shows a worker registering object 34022 at device frame 1370 (play 973) and the render thread revoking lifetime 1 at frame 2540 (play 2143). The level remained loaded. The engine can process spawns on a secondary thread after precache. Lock the diagnostic owner table on registration, lookup, unregister and reset. Keep the real spawn schedule intact. Those events establish the lifetime. The separate skin test must still show that the registered actor animates and reaches the output.

### Skinning and depth control

Enable `-level_skin` on top of M1. Collect each hardware-skinned candidate in the original opaque traversal. Preserve the existing static and rigid receipts. The diagnostic draw order is static, rigid, then skinned, with a shared LESS depth test. The original R4 observer reads the actual constant rows from the CPU-side shader constant array at fill time, then checks the applied transform, range and submission. It independently hashes the current pose. Previous poses in the diagnostic come from the preceding accepted view and are checked separately against adjacent sampled frames.

Use 48-byte vertices and three float4 rows per joint. For two influences the stored weight selects slot one. For three and four influences the residual occupies the final slot. Quantize the explicit weights as R4 does. Two source weights of 0.5 each become 128/255 each and leave a slightly negative third weight. Preserve it. Use both current and previous palettes at b1 (12,288 bytes), separate from the 208-byte transform block at b0. More than 128 bones exceeds the paired shader profile. Reject that draw stream without truncation. No shared GPU API type is needed.

An isolated 31 × 13 D3D12 test used a triangle at local Z = 0.875 with weights 0.25 and 0.75. Its first joint stayed fixed. Translating joint two by −0.875 or +1 produced Z = 0.21875 or 1.625. With clip Z = 0.125 and W = Z, the two predicted depths are 4/7 and 1/13. A rigid surface at 0.125 hid the first pose completely. The second pose wrote 55 pixels with ID `0xc0000000` and centre depth 0.07692308. Holding that pose one frame changed the motion tint at unchanged depth. An intermittent PiP view reset its own history. Nine frames exercised all three slots, an active empty frame, replacement and a rejected missing palette. The hardware debug queue reported zero faults. This establishes depth behaviour under controlled overlap. It does not measure general game visibility or final character shading.

### Matched NPC lifetime evidence

Use the [actor replay](../../../tools/renderer_research/level_actor/cordon-actor.imr) with the temporary 30 m setting described above. Add `-level_skin` to both M1 launch lines. Use the opaque R4 control. For both runs, request plays `80,250,251,972,973,974,975,1020,1342,1400,1500,1950,2142,2143,2144,2420`. Run the [live checker](../../../tools/renderer_research/level_live/README.md) with `--skin --last 2470` and that same frame list. Apply the [actor checker](../../../tools/renderer_research/level_actor/README.md) separately to each process for objects 34022 and 8417. Run the existing startup, texture and native lifetime checks. A successful process exit alone is insufficient.

The [four runs](../evidence/2026-12-13-n6-actors.json) used the Release x64 engine at `9a5501463` and the corrected actor checker at `d9845a690`. Both pairs passed all 2,721 active views, including 250 PiP views. The same 126 sampled files and route CSV matched across all four launches. Each R4 observer agreed with its producer on all 3,089 views. The first pair matched all seven ordered streams throughout loading and playback. In the native repeat, pre-play frame 89 changed the static draw and tree digests at equal counts of 1,056 draws, 289 batches and 574 instances. This remains an unexplained loading difference. Both native runs retired all 2,867 presents and peaked at 2,810,368 arena bytes and one descriptor.

| Object | Registration → removal, device frame | First → last sampled main draw, play | Main pixels over samples |
| --- | --- | --- | --- |
| 34022 | 1370 → 2540 | 974 → 2142 | 4 |
| 8417 | 1386 → 2525 | 1020 → 1950 | 521 |

Both were registered and removed within generation 1, at lifetime 1. Samples before registration and after removal excluded those identities. At play 1020 one part of 8417 had 471 pixels and all 44 palette entries changed from the previous pose. In the first pair, 589 sampled skinned draws contributed 149,199 pixels. Of these draws 234 had joint motion and 216 had independently checkable history across consecutive sampled device frames. The hardware route exercised one and two influences. Three and four influences have synthetic coverage. This demonstrates actual online and offline transitions in the same level. It does not establish same-ID reuse during the route.

The initial standalone actor checker included two mesh words in its key and omitted influence and bone counts. Real receipts exposed the error. A distinct-field test now checks the projection independently. Starting with an accepted five-play subset, the live checker rejected all eight corrupted cases recorded in the manifest, including both sides carrying the same stale previous palette with recomputed hashes. The 30 m run exercises registration and removal separately from the stock 150 m route.

### Why the stock comparison failed

Keep the stock distance at 150 m. Add `-level_skin` to both M1 launch lines, retain the original wall route, sample list and `--last 2550`, and use `--skin` in the paired checker. At `9a5501463` the [first pair and its repeat](../evidence/2026-12-13-n6-skin-pilot.json) failed. In the first pair every sampled colour, depth and ID plane agreed. Three of the 126 files differed, all main-view skin receipts, at plays 800, 1342 and 1375. There were 845 active pose mismatches. In the repeat the native stream also changed on 89 skin rows and 69 rigid rows within device frames 1355–1443, with identical sampled files. The two R4 runs agreed across all 22,183 ordered rows. Comparing only the samples would have missed that second problem.

NPC 8596 had identical world transforms at the three differing samples. The root joint’s Y translation differed by exactly 1.49011612 × 10⁻⁷ in both current and previous palettes. The difference also affected the legs. A shorter replay found that NPC in the first differing PiP pose at play 127, device frame 524. Disabling asynchronous bone calculation still produced the difference. Keep the pinned profile for acceptance.

A private diagnostic build traced the NPC’s inverse kinematics controller from registration. The first 1,566 events agreed. At device frame 236, before replay, both processes computed a vertical target of −0.0137722492 on a worker. Between R4’s static and dynamic issue records, its render thread computed the pose a second time at the same clock tick. The second target was −0.0137777925. The pre-shift root agreed. The next frame used different shifts. At device frame 238 the native graph included three more skinned parts. The trace establishes the extra update before the draw-count discrepancy. It does not identify those three parts.

### Matched stock poses

The CPU part of R4 object lighting can change animation. [The update order](NATIVE_ARCHITECTURE.md#object-lighting-can-change-a-pose) now matches at the original dynamic item boundary when skinned rendering is active. The native backend still skips the D3D11 bindings and draws. Release x64 `070a99a90` matched all 3,569 source entries checked against the staged build. The new native output matched the old R4 control across all 22,183 ordered rows and 126 files. The first fresh pair also passed the strict comparison, including the pre-play frame 238 counts. The acceptance check kept the exact float words, original sample list and stock distance.

The [stock comparison](../evidence/2026-12-13-n6-skin.json) covers 2,919 main and 250 PiP views. The reduced D3D11 observer confirmed 144,971 main and 9,434 PiP skinned draws in the original dynamic graph. The isolated diagnostic passes used 18 sampled views with 580 skinned draws. Of these, 333 had numerical joint motion and 117 had previous poses checked against the preceding sampled device frame. Nine NPC identities showed visible joint motion. Compared with M1, every changed ID resolved to a nearer skinned draw. All other depth and colour bytes stayed equal. Skinned draws contributed 49,756 pixels, including 48,584 with changing palettes. The 54 sampled static, tree and rigid receipts matched each backend’s M1 capture.

For the negative controls retain plays 250 and 251 on both sides. Check the original pair first. Change both sides together when testing for an internally inconsistent receipt. Reject reordered rows, an out-of-range pixel ordinal, a stale previous pose, replacement geometry claiming continuity, an omitted observer record, 129 bones, a corrupted current joint and a dropped history flag. Recompute the full digest on the affected history mutations so that history checks must detect them.

The native arena reached 4,959,488 of 8,388,608 bytes in a slot and one descriptor. The mesh cache allows up to 512 entries and 128 MiB of logical vertex and index payload on demand. The CPU comparison copy and allocation overhead are additional. A full reference walk took about two minutes on native and 90 seconds on the reduced control with validation enabled. These are engineering turnaround times. Diagnostic geometry hashing, readback and logging remain enabled. Draw no performance or final memory conclusion from this run.

Both native runs and both reduced R4 runs agreed on the route, all 126 files and all 22,183 ordered rows including loading. The corrected build also repeated the 30 m registration test on both backends. All 21,623 rows, 126 files and both actor reports matched the original pair. With skinning disabled each backend reproduced its own M1 result across all 19,014 ordered rows and 108 files. The one earlier cross-backend difference in the rigid summary remains on that path. The full R4 comparison remains open. The CPU suites passed 405 C++ and 613 Python tests.

## M3 · First-person animation and reversible input

### What the private pilot measured

The main view calls [player_hud::render_hud](../../../ogsr_engine/xrGame/player_hud.cpp) from the dynamic traversal. Two separate animated models supply the arms. The reference save loaded an initial pair and then replaced it. Each pair used the same asset for both slots, with 42 bones per skeleton. Model hashes alone would collapse the slots and a pooled address could survive a reload. Identify the loaded pair, slot and child separately.

The opaque and native paths return before the ordinary HUD pass. The first instrumentation incorrectly treated equal list sizes as zero new entries. [CRender::End](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp) calls [cleanup_contexts](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.h), which calls [reset](../../../ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp) on every context and destroys its HUD map every frame. Measure the complete current list after the dynamic worker joins. The same reset clears the priority-one maps, ruling out suspected accumulation between frames on this path.

The short route kept the stock camera commands and inserted two 20 ms torch presses. They began at plays 440 and 710. In a private instrumented native run, both the spot and auxiliary light changed together at plays 490 and 760. That is 50 simulation ticks or 500 ms after each press. Against the unmodified M2 route, the view matrix first changed at plays 441 and 712 and returned to baseline at 555 and 825. Actor positions stayed identical through play 993. The short pilot released forward early, so comparison ends before that release. These observations distinguish animation onset from the switch event. They establish neither physical input latency nor final light shading.

The [pilot evidence](../evidence/2026-12-14-n6-hands-pilot.json) records eight corrected observations on the short run and nine on the full run. Each main opaque list held ten entries. Four were arm leaves, two per slot. Each slot used three weights per vertex with 40 and 42 palette entries for its two children. Both short runs produced the same route and 84 identical sample files. The private probe classified the arms by their visibility masks. The renderer uses the identities established when the models load.

The full pilot, `n6-in12`, passed the 13 walk checks against its own route. Compared independently with the original `n6-lc12` run, all 2,561 actor positions matched, including the ten initial flash samples. The camera position differed only at plays 443–549 and 713–818. The view matrix differed at 441–554 and 712–824, inclusive. These are native M2 observations with the two inputs and private logging enabled. The first-person pass was still absent.

### Reproduce the main-view comparison

Use the M2 Release x64 setup with the pinned TAA profile, 2560×1440 output, reference clock and [Cordon hands script](../../../tools/renderer_research/level_action/cordon-hands.imr). Keep a fresh short dump path per process to stay within the engine command-line limit. Append `-level_hands` to the native `-level_live -level_live_no_import` run and the R4 `-level_catalog -level_live_control -level_opaque_control` run. Both need `-level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin`. For each comparison use the same script and play list on both sides. Take the shared test mutex for one launch at a time through exit and restoration.

```powershell
$frames = '80,250,251,439,440,441,489,490,710,712,759,760,800,1769,2125,2500'
$tools = 'tools/renderer_research'
py -3.11 -B "$tools/level_live/level_live.py" --hands --log $nativeLog --other-log $controlLog --dump $nativeDump --other-dump $controlDump --frames $frames --last 2550 --output pair.json
py -3.11 -B "$tools/level_action/level_action.py" --log $nativeLog --other-log $controlLog --route $nativeRoute --other-route $controlRoute --output action.json
py -3.11 -B "$tools/level_walk/level_walk.py" --route $nativeRoute --other-route $controlRoute --output walk.json
```

Keep the earlier startup, texture and lifetime gates. Repeat with the same inputs and `-level_hands` omitted, using `--skin` and the walk check. This isolates the arm overlay from camera changes caused by input. Separately keep the overlay and use the original walk without torch actions to check whether the poses respond to input.

`LEVELHANDS` follows `LEVELSKIN` on each main view. The isolated R4 draw and native draw both write `main.hands` with M2 row framing. A separate observer brackets the actual R4 arm submissions and compares the projection, current transforms and joint palettes with the producer. Read hand IDs as `0xe0000000 | ordinal` before decoding world skin IDs. An active empty view has a zero-byte receipt. PiP never has one. The gameplay action, torch state and actual light transitions have separate log records. A moving image cannot establish a changed light state.

### Independent depth check

A private D3D12 hardware test used the real hand path with the debug layer on adapter `10de:2204`. It submitted nine main and five PiP views through the three frame slots. Two slots of the same mesh shared the existing skin shader and cache. Changing which slot was nearer changed the winning centre ID, including frames where the nearer part drew first. The CPU check compared depth with `(1.00001 - 0.00500005 / z) × 0.02` within `1e-7`. All eight nonempty frames passed. Every hand pixel was closer than the same pixel without hands. All unmasked pixels and PiP files matched the M2 hardware control.

The empty sixth main view wrote a zero-byte receipt. History restarted on the next frame. The probe rejected a PiP hand stream, a wrong near plane and a stale generation before issue. The debug layer reported zero faults for this isolated workload. This does not resolve full-process translation warnings.

### First-person geometry results

Release x64 at `4ccb32594` matched all 3,572 staged engine, ODE and solution files. On the full route, `n6-ha12` and `n6-ha4` produced identical route CSVs, all 22,183 ordered world records, 2,919 main hand records and 2,557 interaction records. The R4 observer matched every main submission, including the empty first view. The next view had four new draws. The remaining 2,917 views had four draws with history. Across the two runs all 142 sampled files matched byte for byte. The original 13 walk checks passed.

| Check | Observation |
| --- | --- |
| World geometry and colour | The native world records stayed identical to the M2 pilot with the same actions. Repeating without the arm pass reproduced all 126 pilot files. |
| Main samples | 64 hand draws in 16 views. All 20 adjacent history comparisons reproduced the prior matrix and palette bit for bit. 56 draws changed at least one joint numerically. |
| Depth and visibility | 2,604,408 hand pixels in the combined samples. Every one was closer than the same world pixel without arms. No depth or colour difference outside that mask. At plays 759 and 760 the four submitted draws had no surviving pixels. |
| Separate slots | Slot 1 accounted for 88,420 visible pixels, including 7,008 with joint motion. Slot 2 accounted for 2,515,988 visible pixels, including 2,133,770 with joint motion. |
| PiP | Both sampled PiP views matched the world-only control across all seven files per view. |
| Resources | The peak frame arena rose from 4,959,488 to 5,009,664 bytes, a 50,176-byte delta. The descriptor peak stayed at one. Both native runs retired 2,947 presents with 2,919 direct and 28 blank. No translated colour import or composition. |

The row and image checks cover the reduced opaque path only. The diagnostic material uses motion tint. It does not show production arm shading or illumination from the torch. Full-R4 parity and flat UI composition remain open.

### Independent projection check

I first reconstructed the arm projection using a constant HUD FOV multiplier of 0.65. This failed at a worst absolute matrix error of 0.66356 on device frame 2546. [ActorCameras.cpp](../../../ogsr_engine/xrGame/ActorCameras.cpp) updates the input during play. [device.cpp](../../../ogsr_engine/xr_3da/device.cpp) uses it as a multiplier at or below 1 and as degrees above 1. Device frame 647, for example, used 55 degrees with a 67.5 degree main field of view.

A private trace (`n6-vp12`) recorded the four scalar inputs immediately before the HUD projection was built. For each of 2,551 active main views, take the rotation from the route CSV, zero view translation, and form a left-handed perspective projection using the live vertical FOV rule, height-to-width ratio, near 0.005 and environment far plane. Compare the resulting 16 elements in double precision against each backend's logged matrix. All passed the original absolute bound of 0.00002. Maximum error was 0.000000826 on device frame 2635. The R4 observer also matched every producer matrix bit for bit.

The trace reproduced the route, all 2,919 arm records and all 142 sampled files. It differed from the uninstrumented build on 43 world `LEVELSKIN` rows, devices 1676–1718 (plays 1279–1321). Counts matched. The current-pose key differed for 42 frames, followed by one frame with only the full digest different. No original sample fell inside this interval. Keep this run as a camera measurement only. It fails the full world repeatability test.

### Reversible action and repeat checks

The [results and digests](../evidence/2026-12-14-n6-hands.json) cover the paired runs, no-input and single-press controls. Both paired launches passed all 34 action checks. Actor 0 pressed and released the torch control at plays 440/442 and 710/712. Torch 34246 changed both light flags at 490 and 760, 50 fixed ticks (500 ms of simulation) after each press. The 2,551 state observations tracked those transitions. This measures the pinned animation and gameplay sequence. It does not measure display latency.

| Comparison | First pose difference | First sampled silhouette difference |
| --- | --- | --- |
| Two presses against the original walk with neither press (`n6-wo12`) | Play 440, 80 joint rows across four draws. The preceding sample at 439 matched. | Play 441, 511 pixels |
| Two presses against the same route with only the first press (`n6-so12`) | Play 710, 76 joint rows and four draw transforms. Every earlier pose key matched. The one-press torch stayed on through play 2550. | Play 712, 2,174 pixels |

To reproduce the single-press case, replace the second down, wait and up sequence and the surrounding waits with one 7,200 ms wait between forward down and release. This keeps movement timing unchanged. Use the same samples. Count changed joint rows per submitted draw and compare the binary arm masks from the ID planes. A palette may appear in multiple draws.

Repeat the paired commands with plays `80,250,251,440,441,710,712,1278,1279,1280,1300,1320,1321,1322,1769,2500`. The two uninstrumented launches (`n6-hb12`, `n6-hb4`) agreed on all 142 sampled files, including all 86 shared with the first pair. All active world records matched, including plays 1279–1321. All arm and interaction records matched across both pairs. The native repeat matched every world row. On R4 loading frame 88 the view and tree hashes differed, with the same camera words, 1,056 draws, 289 batches and 574 instances. A third R4 run (`n6-hc4`) matched frame 88 and all 142 expanded samples. It differed only on loading frames 224 and 225. Both had 73 skin draws with history. The current key changed on 224 and matched again on 225, when the full digest still differed. Each R4 repeat fails strict all-frame equality. These differences precede playback. Their causes remain unproven.

The offline checks rejected eight changes to real image and receipt inputs, including a bad near plane, stale palette history and mixed slot lifetimes. Nine interaction changes also failed, including a premature switch, an inactive light, a mismatched item ID and missing state. The first action checker had a regular expression type error and missed timestamped rows. CLI tests now exercise the real prefix and unrelated engine messages. All 428 C++ and 676 Python tests passed.

## M4 · Flat HUD, glyphs and paused menu

### Measure the existing UI

The [pilot manifest](../evidence/2026-12-14-n6-ui-pilot.json) records the existing CPU calls before adding a native display pass. The private builds used the M3 engine, extra logging at primitive and font submission and a test label after readback. The first build attempt tried to call a nonexistent shader pointer accessor. Removing the unneeded address from the probe fixed the build. The first menu run (`n6-um12`) issued console quit in the same replay tick as activation. It ended with 899 presents, before a menu could render. Exclude it from menu evidence.

In the next two runs, request the menu on play 3 and quit after the sixth active menu render. This matters because the simulation clock and replay stop advancing while the menu is paused. Use the same profile at 2560×1440 (`n6-mm12`) and change only `vid_mode` to 1280×720 (`n6-mm720`). The marker followed device frame 399. Six paused UI frames followed with no new world views. Each process retired 405 presents, including 371 direct world frames and 34 blanks, with no imported colour. These counts describe the input to composition. The pilot did not draw the overlays on D3D12.

| Existing submission | 2560×1440 | 1280×720 |
| --- | --- | --- |
| Device 300, before playback | 1 reticle, 31 artwork, 6 shadow and 6 foreground batches | Same 44 batches in the same role order |
| First artwork clip, LTRB | 2250, 1085, 2538, 1123 | 1125, 542, 1269, 562 |
| Device 400, first paused menu | 1 movie, 9 artwork including cursor, 11 shadows and 11 foreground batches | Same 32 batches in the same role order |
| Menu panel clip, LTRB | 617, 0, 1943, 1440 | 308, 0, 971, 720 |
| First menu glyph origin | 1206.5, 671.5 | 566.5, 329.5 |
| First menu glyph width × height, pixels | 12.4 × 22.9 | 12.4 × 22.9 |

The panel scales with the viewport. The font renderer positions the same glyph at different coordinates with a two-pixel shadow offset at both sizes. A uniform half-scale image would fail this check. On device 300 the first draw has five untextured reticle lines. A shadow and foreground batch precede the first artwork. On device 400 the movie precedes the menu panel, labels and link artwork. The cursor is last. Preserve this interleaving. The CPU probe records only the first glyph rectangle or primitive endpoints and selected state per batch. A separate pixel check is needed to verify the rest of the output.

### Reproduce the menu input

Place these lines in a private replay file using the same fixed-clock Cordon setup. Keep the menu exit switch restricted to this diagnostic route.

```text
fixed_dt 0.01
settle 3000
cmd pip_bench replay
cmd immersion_route_capture 1
wait 30
marker ui64_menu
cmd main_menu on
wait 2000
quit
```

The sample lists use different clocks. World plays 1 and 2 correspond to device frames 398 and 399. Device 300 gives a separate HUD observation before playback. Device 400 is the first paused menu, and 405 is its sixth frame. Keep the UI sample directory separate from the M3 world directory.

### Resolve the font shader at issue

The first integrated private build (`n6-pa`) stopped at device 29 with `LEVELUI error ui_font_role`. Treat the run as failed even though the engine returned zero. The exit bypassed normal Windows session restoration. Under the shared test lock, compare the pre-run preferences and live values, restore only the four observed temporary changes and verify equality. The private launcher now checks for that pattern even on a zero exit. No game assets or Windows settings belong in the repository.

A second private build (`n6-fp`) logged the actual pixel shader on the issued font pass, with native UI disabled. All 68 measured batches used [`stub_default`](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/stub_default.ps). There were 12 each on devices 29 and 300, and 22 each on 400 and 405. All 16 common world files and the route matched the 1440p pilot, with two loading skin differences at 284–285. The logical name `font` alone cannot distinguish this case. Multiply atlas RGB by tint and atlas alpha by tint alpha. Keep this case separate from `hud_font`, which ignores atlas RGB, and `font2`, which inverts coverage. Reusing the ordinary artwork calculation still requires a distinct font role in the receipt to validate quads and shadow placement.

### Hardware controls

At device 300 the first build with tinted fonts (`n6-pb`) reached native issue but the translated D3D11 reference rejected an immutable texture with zero bind flags (`0x80070057`). A standalone D3D11On12 reproducer failed at the same creation call. At `442e43264` initialize the reference's default render target directly from the pre-UI bytes. The two API paths share no scene target or upload mapping.

On the RTX 3090 the private hardware test alternates opaque black and code 128 backgrounds on 97×19 surfaces. Use three retired slots over 36 frames. Include an empty frame, over eight changing movie versions per slot, line and triangle switches, scissored artwork, opposite orders of two half-opacity sprites, and glyphs with common coverage but different atlas RGB. Check the original background, complete alpha, issued order and expected sample values. The synthetic ordinary glyphs must stay equal. The tinted font must modulate RGB. An opaque reticle must retain its authored colour on either background. The overlay has no exposure input.

The initial harness produced warning 820 on each clear because the target lacked a matching optimized clear value. Giving each background its own target and matching clear value removed the warnings. All six roles passed the isolated D3D12 test with zero warnings, errors or discarded messages. All 36 D3D11On12 reference results matched the D3D12 bytes and ordered digests. The strict combined debug test **failed**. The D3D12 info queue contained zero messages before the first reference and two 1328 warnings immediately after it, for buffer initial states GENERIC_READ and COPY_DEST. No message was filtered. Keep the existing translated path warning investigation open.

### Independent composition checks

The reference draws the same UI packet on an isolated D3D11 context over the sampled pre-UI image. The full RGBA result must match D3D12 byte for byte. Since both passes compile the same shader, also compare the recorded geometry to the earlier CPU probes and reconstruct selected pixels independently. On devices 300 and 400 compare batch order, role, count, atlas identity and extent, clips where logged, first vertex or glyph rectangle, packed colour and UV. Allow the pilot log's decimal precision for those coordinates only.

For the pixel calculation, sample a five-pixel grid and two deterministic points near each triangle centre. Apply the half-pixel and clip-space W convention, viewport, scissor, barycentric UV and tint interpolation, linear clamp sampling of mip zero, role-specific arithmetic and straight-alpha composition in issue order. Round to eight bits after each draw. Exclude an edge strip of 0.1 pixel and the line bounds from the triangle calculation. The independent CPU check permits four code values per channel for subtexel and rounding differences. This allowance does not apply to the GPU comparison. Check reticle pixels separately. Reverse layer order, interpret straight RGB as premultiplied and apply an erroneous power of 2.2 to glyph coverage as separate controls.

### Native display results

The [display evidence](../evidence/2026-12-14-n6-ui.json) covers Release x64 `442e43264`. All 3,580 checked staging files matched the revision. The path remains partial. D3D11On12 still runs services and the original UI calls. D3D12 rasterizes the submitted CPU data with its own textures and draws. No legacy colour image feeds native presentation. Only sampled frames run the additional isolated D3D11 comparison.

| Observation | 2560×1440 (`n6-ma`) | 1280×720 (`n6-mb`) |
| --- | ---: | ---: |
| Gameplay / paused menu frames with UI | 371 / 6 | 371 / 6 |
| Native draws in recorded order | 17,011 | 17,011 |
| Matching D3D11 sampled RGBA images | 5 / 5 | 5 / 5 |
| Changed gameplay pixels at device 398 | 234,035 | 64,122 |
| New white pixels in the reticle bounds at 398 | 52 | 25 |
| Changed menu pixels at device 400 | 3,644,011 | 911,111 |
| Independent CPU pixel checks, including repeated frames | 326,730 | 84,757 |
| Worst absolute channel difference in CPU calculation | 3 | 2 |

Each launch retired all 405 presents. Each passed all 21 UI checks. At both sizes devices 300 and 400 matched the pilot on all 44 and 32 submitted batches respectively. The two samples during playback (398 and 399) preserved the original main image exactly before composition. The menu started on opaque black. Both sampled menu frames used the same movie hash. The six paused frames establish layout and correct sampling of a real decoded frame. Changing movie content was tested separately with synthetic data. Runs `n6-pc` and `n6-pd` used an operator label after readback and reproduced all 35 UI files and 377 ordered UI records at their respective sizes.

All four short runs matched their respective pilots on the route and 16 sampled world files. The all-frame comparison against the 1440p pilot also found two differing loading skin records in `n6-ma` (284–285) and four in `n6-pc` (148–149, 284–285). The 720p runs matched all rows. Keep the 1440p loading discrepancy open. The lifecycle validator pins 2560×1440. For 720p check the actual launch size, unload, shutdown and retirement logs separately.

### Reproduce the display checks

Use the pinned N5 disposable install, save, TAA profile and fixed reference clock. Use fresh dump paths. Save the [menu input](#reproduce-the-menu-input) as `n6-menu.imr` with CRLF including the last line.

With the same launch and restoration procedure as M3, use the following arguments. Set `<world>` to an absent directory and `<ui>` to an empty directory. The menu exit flag is specific to this probe. It quits on the sixth active render. The validator uses device frames for UI and playback frames for world dumps.

```text
-nodlssg -r5_native -immersion_sim -immersion_reference -level_live -level_live_no_import -level_live_dir <world> -level_live_frames 1,2 -level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin -level_hands -level_ui -level_ui_dir <ui> -level_ui_frames 300,398,399,400,405 -level_ui_exit_menu -immersion_replay immersion_replay\n6-menu.imr -start server(test/single/alife/load) client(localhost)
py -3.11 -B tools/renderer_research/level_ui/level_ui.py --log <log> --dump <ui> --frames 300,398,399,400,405 --size 2560x1440 --require-menu --output <report>
```

Repeat with only the profile resolution and validator size changed to 1280×720. Use the existing startup validator in live mode with `--require-path no-import` and the real exit code. Check for error records even on exit zero. Both failed probes returned zero. The revised launcher verified recovery after `n6-pb`.

For the full interaction route (`n6-mc`), use M3's `cordon-hands.imr`, world plays `80,250,251,440` and UI device frames `477,647,648,837`. Omit `-level_ui_exit_menu` and `--require-menu`. All 2,919 live frames had exactly one flat display pass. The run issued 131,933 UI draws and retired 2,947 presents. All 19 checks passed. The main scene before UI matched its world dump at every sample. The reticle appeared on 477 and 837. PiP was active on 647 and 648, which had one extra artwork batch and no line reticle. The display pass consumed the main scene once. The route, ordered world, hands and interaction logs and 46 common files matched M3 (`n6-ha12`), including loading rows. PiP lens integration and scene lighting remain open.

### Regression and isolation

Omit the UI flags and repeat M3 at its original 16 plays in native mode (`n6-hd12`) and reduced opaque R4 (`n6-hd4`). Both passed the paired texture, wall, action and hands checks. Each matched its own M3 route, all 142 files and 27,659 ordered records (22,183 world, 2,919 hands and 2,557 interaction records). Neither emitted a UI marker. The ordinary R4, compatibility and hybrid controls (`n6-qplain`, `n6-qcompat`, `n6-qhybrid`) passed startup with no UI markers and 1,399, 1,045 and 1,045 TAA frames respectively. Module lists still include overlay DLLs. All 443 C++ tests and 708 Python tests across 12 suites passed, including the disk-backed catalogue cases.

### Composition evidence for independent review

At 1440p device 398 the pre-UI scene is the main RGBA8 UNORM world result with first-person geometry. Device 400 starts with an opaque black display. The first draw on 398 is a white line reticle. Font shadows precede their foregrounds among the clipped artwork. The paused menu starts with the decoded movie, then the panel, text and remaining artwork, ending with the cursor. The [display pass](NATIVE_ARCHITECTURE.md#flat-display-pass-and-backend-ownership) maps packed tint to RGBA and uses stored SDR channels. Straight alpha gives `src.rgb * src.a + dst.rgb * (1 - src.a)` and `src.a + dst.a * (1 - src.a)`. No transfer or exposure adjustment touches alpha, mask values, reticle tint or glyph coverage. Paper-white scaling belongs to the later display mapping step. The diagnostic scene remains SDR.

| Wrong CPU composition | Device 398 pixels beyond four codes | Device 400 pixels beyond four codes |
| --- | ---: | ---: |
| Reverse draw order | 5,105 | 46,482 |
| Treat source RGB as premultiplied | 5,652 | 6,625 |
| Apply power 2.2 to glyph coverage | 226 | 907 |
| Correct order and coverage | 0 / 9,824 | 0 / 148,630 |

For the structural controls, make disposable copies of `n6-ma`. On device 400 swap the first shadow and foreground or swap the first two draws. Renumber ordinals and recompute the receipt and both logged digests. Both copies failed the order checks despite internal hash agreement. Flipping the same alpha bit in both output images also failed despite pixel agreement. The clean copy passed and all 12 changed copies failed. See the [validator](../../../tools/renderer_research/level_ui/README.md) for the packet grammar. All raw captures stay private.

### Independent review

**14 December 2026 · Gemini 4 Neon, Medium · PASS for N6 and N6 composition.** The review covered `48a0e1daa..009684955`. The last engine change was `442e43264`. The reviewer reran all 12 Python suites and representative comparisons using archived inputs. Builds, the 443 C++ tests and device runs are coordinator evidence. No new GPU run was part of the review.

- **Geometry and interaction.** The reduced rigid pair passed and the full R4 pair reproduced eight divergent receipts. The N5 rollback passed. Stock and 30 m skin comparisons passed, including registration checks for objects 8417 and 34022 on both backends. Hands and actions passed on the M3 pair and again on M4 with the UI flag off. The hardware route exercised one and two influences. Three and four have synthetic coverage.
- **Composition.** The reviewer reproduced 21/21 checks at each menu resolution and 19/19 on the long walk. The six active gameplay samples checked against the main world dump matched before UI. Original HUD and menu submissions agreed at both sizes. The [independent calculation](#composition-evidence-for-independent-review) reproduced the correct and deliberately wrong blends. On a private copy Neon swapped the first shadow and foreground at device 400, renumbered draws and repaired all digests. The order check failed. On device 398 changing pixel (0,0) alpha from 255 to 254 in both outputs failed the opacity check even though the images still agreed.
- **Limits.** The two paused samples share a single movie frame. Changing movie versions were exercised by the standalone hardware test. First-person and actor shading remain diagnostic. The light switched state, while its contribution to scene lighting remains N7 work. PiP lens composition remains open.

#### Findings carried forward

| When | Finding and action |
| --- | --- |
| N7 scene integration | Reconcile the full R4 workload difference of 1,908 ordered keys and eight sampled rigid receipts as shadow and lighting passes return. Retain the [loading differences](#matched-npc-lifetime-evidence), [instrumented pose discrepancy](#independent-projection-check) and [UI repeats](#native-display-results) as separate controls. The [actor manifest](../evidence/2026-12-13-n6-actors.json) and original logs place the frame 89 difference in `dr12`. The corrected pair `ae12` and `ae4` matched `ds12` there. |
| Before N8 and HDR qualification | Move the private CPU blend calculation into the permanent UI regression suite. Both backends currently share shader math. The checked-in validator alone cannot detect every shared RGB error or arbitrary reordering of overlapping artwork. Keep the CPU checks alongside exact GPU agreement. |
| N8 acceptance | Eliminate the remaining translated services and original D3D11 UI work. Retain both 1328 warnings as a strict debug failure until the whole-process check is clean. |
| Readback and failure handling | Use an empty written range on UI readback unmaps. Audit native command list closure on UI draw failure before abandoning the frame. Keep the image cache on its current render thread and enforce ownership or synchronize access before introducing asynchronous movie updates. |

### Contributors

GPT-6.3 Astra (Codex) coordinated integration, interface decisions and independent checks. DeepSeek V4.1 Flash mapped traversal and implemented the producer, accounting, reference ordering, private physics trace, constructor fix and CPU harness. Muse Spark 1.3 implemented D3D12 issue, the shared diagnostic shader, lifetime tracking, real R4 issue observation and the opaque control. MiMo V2.6 Pro implemented the portable packet and history. Mistral Large 4 implemented the D3D11 diagnostic pass and offline checks. OpenRouter Recursive Flint v1.1 Free drafted the rigid CPU tests. DeepSeek V4.1 Flash corrected the fixture and added lifetime, bone, mesh and range coverage.

For M2, Muse Spark 1.3 implemented the shared shader, D3D12 pass, registration tracking and R4 observer. DeepSeek V4.1 Flash implemented the producer, CPU tests, cache sizing and object lighting correction and investigated pose differences. MiMo V2.6 Pro implemented the portable mesh, validation and pose history. Mistral Large 4 implemented the D3D11 reference and offline checks. GPT-6.3 Astra (Codex) coordinated the contracts, test routes, builds, hardware probes, comparisons and evidence.

For M3, Muse Spark 1.3 implemented native arm drawing, hand slot lifetimes and independent R4 observations. DeepSeek V4.1 Flash implemented ordered HUD collection. Mistral Large 4 implemented the isolated D3D11 reference, gameplay observations and paired image and pose checks. MiMo V2.6 Pro implemented the portable interface, C++ tests and action validator. GPT-6.3 Astra (Codex) designed the input fixture, integrated the components and verified the builds, depth, camera, interaction and repeat controls.

For the M4 pilot, Muse Spark 1.3 instrumented flat primitives, Mistral Large 4 instrumented glyph batches and GPT-6.3 Astra (Codex) integrated the probes, designed the menu fixture and compared both display sizes.

For M4, MiMo V2.6 Pro implemented the portable UI packet and CPU tests. DeepSeek V4.1 Flash captured the original UI and font batches. Muse Spark 1.3 implemented the shared shader, D3D12 display pass and presentation hooks. Mistral Large 4 implemented the D3D11 reference, DDS and movie handling, offline validation and the tinted glyph correction. GPT-6.3 Astra (Codex) coordinated integration and produced the hardware tests, independent pixel calculations, negative controls and comparisons.
