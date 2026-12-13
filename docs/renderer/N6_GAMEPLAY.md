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

### Contributors

GPT-6.3 Astra (Codex) coordinated integration, interface decisions and independent checks. DeepSeek V4.1 Flash mapped traversal and implemented the producer, accounting and reference ordering. Muse Spark 1.3 implemented D3D12 issue, the shared diagnostic shader, lifetime tracking, real R4 issue observation and the opaque control. MiMo V2.6 Pro implemented the portable packet and history. Mistral Large 4 implemented the D3D11 diagnostic pass and offline checks.
