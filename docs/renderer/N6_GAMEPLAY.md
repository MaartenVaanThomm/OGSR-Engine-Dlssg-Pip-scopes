# N6 · Dynamic geometry and gameplay

**Author — GPT-6.3 Astra (Codex)** · [Plan](../DX12_NATIVE_PLAN.md#n6) · [Tracker](../DX12_NATIVE_PROGRESS.md#n6--actors-and-hud) · [N5 control](N5_WALKABLE.md)

## M1 · What counts as rigid

The pinned Cordon sample at play 250 contains 37 opaque dynamic calls in PiP and 132 in main. All 169 have skeleton geometry types 4 or 5. The type identifies a progressive or static geometry layout. It cannot tell us whether the mesh moves as one part. A filter for type 0 or a guess from a model path would miss the real cases.

Use the decision already made by `CSkeletonX::_Render`. For `RM_SINGLE`, the entire part uses one matrix. Reconstruct it with the same `mul_43(item.Matrix, Parent->LL_GetTransform_R(bone))` as R4. Use the existing CPU position, normal and index copies and the chosen progressive window or full static range. Count other skeletons and other visual types separately. The diagnostic renders opaque, immediate, normal-phase priority-zero pass-zero parts. Multi-bone animation, first-person and UI coverage have separate milestones.

### Ownership and identity

1. Add `-level_rigid` to the [N5 atmosphere route](N5_WALKABLE.md). The native path joins the dynamic worker and walks the dynamic list once before dispatching the view. Control preserves R4 drawing and delays the diagnostic dispatch until the dynamic graph closes. Keep the existing per-view item order.
2. The engine tracks net-ID registration lifetimes per level. Two objects can share buffers and model names. A replacement can reuse both an address and an ID. Only the local registration table uses an object pointer. The portable stream carries the numerical lifetime, object ID, level generation, exact model-name hash including part suffix, child, bone and whole local mesh hash. A different progressive window alone can preserve continuity.
3. [The portable packet](../../ogsr_engine/Include/level_rigid.h) owns its local geometry. Each view retains one accepted device frame of keys and world transforms. Reuse requires the same key and the immediately preceding device frame in that view. Loss of visibility, a skipped PiP view, replacement or a gap starts with previous equal to current and history invalid. Failed validation publishes no history. Unload clears both views.
4. The native adapter uses the fenced slot arena for vertex, index and constant data. The diagnostic control creates its own immutable D3D11 geometry. Both issue after static geometry against the same depth buffer with strict LESS. The 208-byte constants carry view-projection, current world, previous world and ID. Blue-to-white diffuse and a green motion tint exercise the matrices. The tint visualizes world displacement. It supplies neither final material lighting nor temporal motion vectors. Keep it separate from [display colour decisions](decisions/0021-hdr-readiness.md).

### Independent checks

The R4 observer brackets the real leaf, reads the applied world matrix and indexed range at the immediate backend, and requires a confirmed submission. Compare its ordered 26-word call digest (`LEVELRIGIDISSUE`) against `LEVELRIGIDKEY`. This checks current transforms and ranges independently of the diagnostic shader. Both paths still share the model identity and registration source.

The [offline checker](../../tools/renderer_research/level_live/README.md) in `--rigid` mode also compares `LEVELRIGID` rows and per-view `.rigid` receipts. Each issued part contributes 46 little-endian words including the mesh hash, validity, generation and both transforms. The high bit of the pixel ID selects the rigid namespace. Low bits index the receipt. An active view with no parts has a zero-byte receipt. Older static receipts keep their original meaning. Use consecutive **device** frames to check previous transforms. Two neighbouring sample files may be hundreds of frames apart.

### Controls that caught real failures

The private 31×13 D3D12 probe used nine frames and three slots. It alternated PiP, submitted an empty main view on frame 5, then reused an object ID with a new lifetime. Across 14 views the 26 issued rows had the expected histories. Clipped draws still produced receipts. With the camera centred, the closer part won at depth 0.125 over the static triangle at 0.25. Its centre RGB changed from (224, 230, 255) to (207, 232, 239) on valid motion and reset when it reappeared. The invalid-count enqueue was rejected. The isolated debug queue recorded zero faults. This checks slot reuse and packet consumption on synthetic geometry.

The [first game build and its repeats](evidence/2026-12-13-n6-pilot.json) matched all 3,563 staged source entries at `799337c9f`. Its native and full R4 runs exited normally, with the same route, static view records and all 54 sampled ID, depth and colour planes. Two independent problems still disqualified the pair.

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

Use the [N5 wall replay](../../tools/renderer_research/level_walk/cordon-wall.imr) under the same fixed clock, reference inputs and per-launch test lock, with fresh dump roots. For each native/control pairing run `level_live.py --rigid` with `--frames 80,250,251,800,1342,1375,1408,1768,1769,1775,1900,1972,2050,2125,2299,2500 --last 2550`. Keep the route and texture checks. Never substitute the opaque experiment for a full R4 regression run.

The isolated experiment at `c90b0abdc` keeps real D3D11 opaque setup, submission and observation. It joins dynamics before the static draw walk, skips detail, light, shadow and asynchronous weather work, and returns before late passes. It restores the display target and viewport. PiP scissor cleanup and context reset stay with the outer owner. The Release x64 build matched all 3,564 staged entries. A separate CPU harness checked 23 command-line cases through the real header, including duplicates before the requesting switch, wrong renderer, absent reference and a similar-looking token. This establishes build and selection behaviour only.

### Repeatability and independent controls

The [repeat matrix](evidence/2026-12-13-n6-repeat.json) retains all three native runs, all three opaque controls, the full R4 run and both rollback runs on `c90b0abdc`. Each replay covered 2,551 active main plays, with 18 sampled views across 16 plays. All nine combinations of the three native and three opaque runs went through the same strict checker. The rows below identify launches in chronological order within each backend.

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

The [rebuilt rollback pair](evidence/2026-12-13-n6-rollback.json) passed the original N5 checker with 90 exact files per run and no extras. Release x64 matched all 3,564 staged inputs. The 350 existing C++ tests passed. The native live arena peaked at 612,096 bytes in static mode and 2,778,164 with rigid draws enabled. This measures the slot upload cursor, excluding retained resources and padding outside the arena.

The new rigid pair still failed on the six main receipts. Its native run matched all 108 files from `rig12`, and its opaque control matched all 108 from `dup4`. Both cross-revision controls with the corresponding opposite backend passed. The rebuilt full control still disagreed on eight sampled receipts. Keep repeatability open. Cross-revision controls establish that the writer change preserved active output for both variants.

### First divergence during loading

The [private CPU trace](evidence/2026-12-13-n6-physics.json) follows both physics elements of object 7782 in two native and two opaque R4 launches on a shortened replay. In a private build of `a1cd00ea9`, log the device frame, physics step, element, active and enabled flags, quaternion and angular velocity at activation, transform updates, pre-solve, post-solve, post-disable and interpolation. Keep the N5 script through zoom down, hold for 1,500 ms, end the segment, release zoom, wait 100 ms and quit. These traces are supplemental. They are excluded from the stock executable and the parity comparisons.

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

The [rigid evidence](evidence/2026-12-13-n6-rigid.json) covers two fresh native launches (`fix12`, `chk12`) and their two consecutive opaque R4 controls (`fix4`, `chk4`). Release x64 `06b78850d` matched all 3,564 staged entries. The private trace was removed before compiling. Each launch used the full 2,551-play wall route with ten leading flash rows.

- All four launches reproduced the same 3,169 ordered rigid keys, all 108 sampled files and the N5 route. Both R4 controls independently reconciled every key against actual submission. All 12,676 static rows matched the N5 control, including loading. Two passing repeats reduce the risk of a coincidental match. They cannot establish that all possible initial states repeat.
- The combined accounting rows still differ at loading frame 238 in each pair. The two native runs counted 76 multi-bone candidates there while both controls counted 73. Both sides selected 52 single-bone parts with the same history and digest. No active play differed. M2 must observe the multi-bone calls themselves.
- Across all views, 87,687 main and 4,690 PiP rigid draws reached native submission. At play 250 the split was 52 of 132 main and 11 of 37 PiP. With the same 18 sampled views as N5, both pairs reproduced the [depth and history measurements](#repeatability-and-independent-controls) and both passed all 13 walk tests. The six mutations on the first pair failed for the expected reasons.
- For each sampled view, index the 46-word records by generation and words 1–8. Compare words 30–45 with words 14–29 of the preceding device frame only when that view was sampled there. Require invalid history on a new key. In the images, every change from the N5 ID plane must correspond to a bound rigid ordinal. Check for strictly nearer depth at those pixels, and unchanged colour and depth everywhere else. This procedure uses the observed poses and an independently captured static baseline. It does not reconstruct the complete animation from source assets.

**Full R4 and isolation.** The full control (`whole4`) executed 2,919 TAA passes and matched its own actual calls in every view. Its comparison against native still fails on 1,908 key rows and eight rigid files, with no difference in any of the 54 diagnostic image planes. Carry that workload difference into the full scene work. With rigid capture off, `sdr12` and `sdr4` passed the unchanged N5 gate with exactly 90 files each, byte-identical to the N5 archive. Default R4, R5 compatibility and hybrid startup also passed on the 1,901-play Cordon replay with no live diagnostic markers. Each test restored its session and exited successfully.

The slot upload peak was 2,778,164 bytes for rigid capture and 612,096 for static. Each used one arena descriptor. All 2,947 native presents retired in each wall run, with 2,919 direct and 28 blank. The 376-test CPU suite includes 26 permanent rigid cases. The optimized standalone packet harness passed 142 checks. Nine offline suites passed 569 tests. No full-process debug or performance qualification is claimed.

**M1 scope.** The result covers real single-bone geometry, object ownership, motion history and depth under the matched opaque workload. The diagnostic tint visualizes motion. Final materials, skinned characters, HUD, full R4 equivalence and phase review remain open.

### N6 phase review evidence

The [composition criterion](../DX12_NATIVE_PLAN.md#n6-composition) applies at phase review. The M1 ID target and motion tint are diagnostic outputs. Neither establishes the interpretation of authored colour or UI alpha. At the HUD milestone retain a gameplay frame and a menu frame with the pre-UI scene, draw order, texture roles, blend convention, clipping and reticle treatment identified. Follow colour RGB, mask and glyph coverage separately through the shader. Verify overlay brightness remains independent of scene exposure. Deliberately reorder an overlay or apply the wrong alpha convention and show the checker rejects it. Record the revision, commands, results and independent verdict in the phase checkpoint. Keep the SDR reference and existing tolerances.

### Contributors

GPT-6.3 Astra (Codex) coordinated integration, interface decisions and independent checks. DeepSeek V4.1 Flash mapped traversal and implemented the producer, accounting, reference ordering, private physics trace, constructor fix and CPU harness. Muse Spark 1.3 implemented D3D12 issue, the shared diagnostic shader, lifetime tracking, real R4 issue observation and the opaque control. MiMo V2.6 Pro implemented the portable packet and history. Mistral Large 4 implemented the D3D11 diagnostic pass and offline checks. OpenRouter Recursive Flint v1.1 Free drafted the rigid CPU tests. DeepSeek V4.1 Flash corrected the fixture and added lifetime, bone, mesh and range coverage.
