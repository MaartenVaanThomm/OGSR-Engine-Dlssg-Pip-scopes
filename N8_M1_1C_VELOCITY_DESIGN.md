# N8 M1 Part 2 — 1C-GPU Velocity Output: Native Integration Design

**Original design by NVIDIA Nemotron 3 Ultra (OpenRouter). Historical note by GPT-6.3 Astra (Codex).** See [accepted M1](docs/renderer/native/N8_M1.md) for the delivered implementation.

**Repo**: `E:\Programming Projects\OGSR-dx12-native-level`
**Base**: `6b0fcbb13` | **HEAD**: `e67c85aba`
**Read-only audit — no edits, no builds**

---

## 1. Velocity Format, Size, Ownership & Relation to 1B History Targets

| Aspect | Specification |
|--------|---------------|
| **Format** | `DXGI_FORMAT_R16G16_FLOAT` (matches R4 `rt_Velocity` at `r4_rendertarget.cpp:285`) |
| **Encoding** | NDC-space velocity: `currentNDC.xy - previousNDC.xy` per `level_motion::computeVelocityNdc` (`level_motion.h:160-222`) |
| **Resolution** | Full scene resolution (same as G-buffer: `view.width × view.height`) |
| **Ownership** | Per-view, per-retired-slot owned texture in `LevelLive::Target` (parallel to `LightTargets` planes) |
| **Lifetime** | Created in `ensureTargets` (same scope as `LightTargets::ensure`), reused across frames, released on `reset()`/`drain()` |
| **Readback** | Sampled views only: `Readback` struct like other planes (for validation) |
| **Relation to 1B history** | **Separate resource**. History targets (`rt_Generic_0` / `rt_Generic_0_prev` — `level_temporal.h:4-9`) are RGBA16F color history. Velocity target feeds `level_temporal::Input.velocity` (NDC xy per pixel) for reprojection in `level_temporal::resolve` (`level_temporal.h:22-26`). No format or layout overlap. |

---

## 2. Previous-Transform Sources Per Draw Family

| Family | Previous Transform Source | History Flag | Portable Contract |
|--------|---------------------------|--------------|-------------------|
| **Camera-only** | `view.motion.prevViewProjection` (16 floats) | `view.motion.hasPrevious` (bool) | `level_motion::ViewMotion` (`level_motion.h:50-57`) |
| **Rigid** | `draw.previous[16]` per `level_rigid::Draw` | `draw.history` (bool) | `level_rigid::Draw::previous` + `history` (`level_rigid.h:65`) — set by `History::resolve` (`level_rigid.h:254-312`) |
| **Skinned** | `draw.previous[16]` + `draw.previousPalette[boneCount×12]` per `level_skin::Draw` | `draw.history` (bool) | `level_skin::Draw::previous` + `previousPalette` + `history` (`level_skin.h:116`) — set by `History::resolve` (`level_skin.h:508-573`) |
| **Foliage (static trees)** | `TreeInstance.data[16]` (per-instance world matrix) — **no previous in contract** | None in `level_foliage`/`level_view` | `level_view::TreeInstance::data[16]` (`level_view.h:171`) — producer must supply previous-frame instance data if velocity needed |
| **Meadow (grass)** | `Instance.data[20]` (per-instance payload) — **no previous in contract** | None in `level_meadow` | `level_meadow::Instance::data[20]` (`level_meadow.h:37-40`) — producer must supply previous-frame instance data if velocity needed |
| **First-person (hands)** | `draw.previous[16]` + `draw.previousPalette` per `level_skin::Draw` (hands stream) | `draw.history` (bool) | Same as skinned, separate stream (`level_view.h:180` `hands{}`) — `SkinPass::recordHands` (`r5_native_skin.h:283-301`) |
| **First-person (equipment)** | `draw.previous[16]` + `draw.previousPalette` per `level_skin::Draw` (equipment stream) | `draw.history` (bool) | Same as skinned, separate stream (`level_view.h:180` `equipment{}`) — `SkinPass::recordEquipment` (`r5_native_skin.h:306-336`) |

> **Note**: Foliage and Meadow contracts currently carry **no previous-frame data**. The producer (level_live_bridge) must extend the instance payloads or add parallel previous-instance buffers if GPU velocity for vegetation is required. This design assumes **camera + rigid + skinned + hands/equipment** for the first increment; vegetation velocity is a follow-up.

---

## 3. Exact Files/Functions to Change (path:line)

### 3.1 New Velocity Target in `LevelLive::Target`

| File | Location | Change |
|------|----------|--------|
| `r5_native_live.h` | `struct Target` (~line 672-770) | Add `Microsoft::WRL::ComPtr<ID3D12Resource> velocity;` + `Readback velocityReadback;` + `D3D12_SUBRESOURCE_FOOTPRINT velocityFootprint{};` + `UINT64 velocityReadbackBytes = 0;` + `bool velocitySampled = false;` |
| `r5_native_live.h` | `Target::count()` (~line 584-651) | Add velocity resource + readback to count |
| `r5_native_live.h` | `resetTargets()` / `drain()` / `reset()` | Release velocity resources on idle |

### 3.2 Velocity Target Creation in `ensureTargets`

| File | Location | Change |
|------|----------|--------|
| `r5_native_live.h` | `ensureTargets` (search for `ensureTargets` — ~line 1178+) | Create `velocity` texture: `DXGI_FORMAT_R16G16_FLOAT`, `D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET`, same extent as `id`/`color`/`depth`. Create RTV in `rtvHeap` (new slot after depth). Create SRV in `srvHeap` (new slot after `kSrvCount`). Create readback buffer when `sampled`. |

### 3.3 Forward Pass — Add Velocity as 2nd Render Target

| File | Location | Change |
|------|----------|--------|
| `r5_native_forward.h` | `ForwardPass::record` (~line 895) | `OMSetRenderTargets(2, rtvs, FALSE, &cameraDsv)` where `rtvs[0] = sceneRtv`, `rtvs[1] = velocityRtv` |
| `r5_native_forward.h` | PSO creation (`createPso` ~line 1642) | `desc.NumRenderTargets = 2; desc.RTVFormats[1] = DXGI_FORMAT_R16G16_FLOAT;` |
| `r5_native_forward.h` | `ForwardPass::record` signature | Add `D3D12_CPU_DESCRIPTOR_HANDLE velocityRtv` parameter |
| `r5_native_forward.h` | Vertex/Water/LightPlane/SelfLight PSOs | All share the same PSO desc — update all four (`pso_`, `plane_`, `preserve_`, water pipeline) |

### 3.4 Deferred G-buffer — Add Velocity as 4th Render Target

| File | Location | Change |
|------|----------|--------|
| `r5_native_live.h` | `recordDeferredView` (~line 2123) | Expand `geometryRtvs[4] = { rtv, albedoRtv, positionRtv, velocityRtv };` |
| `r5_native_live.h` | `recordDeferredView` clears (~line 2060-2065) | Add `list->ClearRenderTargetView(velocityRtv, zero, 0, nullptr);` |
| `r5_native_live.h` | `gbufferSurface_.prepare` / `gbufferRigid_` / `gbufferSkin_` / `meadow_` / `wallmark_` | All subsequent draws that bind the G-buffer MRT must use the 4-target array. Restore calls (`gbufferSurface_.prepare`) must rebind 4 targets. |
| `r5_native_light_targets.h` | `LightTargets` class | **No change** — velocity is separate from the 4 LightTargets planes (Albedo/Position/Accum/Scene). Velocity lives in `LevelLive::Target` alongside `id`/`color`/`depth`. |

### 3.5 Shader Changes — Output Velocity in Pixel Shaders

| File | Location | Change |
|------|----------|--------|
| `level_forward_shader.h` | `PSMain` (~line 90-96) | Add `SV_Target1` output: compute NDC velocity using `viewProjection` (current) and a previous-view-projection constant. Requires new b0 constant: `float4x4 prevViewProjection;` |
| `level_forward_shader.h` | `Constants` struct (~line 13-23) | Add `float prevViewProjection[16];` (176 → 240 bytes, still ≤ 60 words) |
| `level_rigid_shader.h` / `level_skin_shader.h` / `level_meadow_shader.h` | Deferred pixel shaders (`PSMain` / `PSGrass` / `PSLod`) | Add `SV_Target3` output (velocity). Need `prevViewProjection` in b0 (deferred constants) and per-draw `previous` matrix (already in b0 for rigid/skin). Meadow needs per-instance previous transform — **deferred to follow-up**. |
| `level_gbuffer_shader.h` | No change — packing helpers only |

### 3.6 Constant Buffer Updates — Previous View-Projection

| File | Location | Change |
|------|----------|--------|
| `r5_native_forward.h` | `buildConstants` (~line 421-462) | Copy `view.motion.prevViewProjection` into constants |
| `r5_native_deferred.h` | `fillUpload` / `record` | Copy `view.motion.prevViewProjection` into `DeferredConstants` (extend struct by 16 floats) |
| `r5_native_rigid.h` / `r5_native_skin.h` | `drawOnce` | Per-draw `previous` matrix already uploaded in b0 (`DeferredConstants::previous` at `level_rigid_shader.h` / `level_skin_shader.h`). Vertex shader must compute previous-frame clip position using `previous` matrix. |

### 3.7 PiP Velocity Preservation (Explicitly Unbound)

| File | Location | Change |
|------|----------|--------|
| `r5_native_live.h` | `recordDeferredView` (~line 2123) | **For PiP view (`view.pip == true`)**: do NOT bind velocity RTV. Use `geometryRtvs[3]` without velocity. Clear skipped. |
| `r5_native_forward.h` | `ForwardPass::record` | **For PiP view**: bind only 1 RT (scene), leave velocity unbound. Matches R4 `r4_rendertarget_phase_scene.cpp:38-44`. |
| `r5_native_live.h` | `ensureTargets` | Velocity target still allocated for PiP (shared extent), but never bound for PiP draws. |

---

## 4. Swapped-Previous-Matrix Deliberate-Failure Test Plan Per Family

| Family | Test | Expected Failure |
|--------|------|------------------|
| **Camera-only** | Swap `view.motion.prevViewProjection` with a different view's (e.g. PiP's) | `level_motion::validateMotion` passes (finite, well-formed), but `computeVelocityNdc` produces wrong velocity → TAA reprojection fails (history clamp rejects or ghosting). Unit test: feed swapped matrix, verify velocity ≠ expected. |
| **Rigid** | In `level_rigid::History::resolve`, inject wrong previous matrix (from different object) while keeping `history=true` | `validateMotion` passes (bitwise-different but finite/affine). GPU velocity shader computes wrong per-pixel velocity → vertex test: draw known rigid object, capture velocity RT, compare against CPU `computeVelocityNdc` with correct previous. Mismatch = detection. |
| **Skinned** | Swap `draw.previous` + `draw.previousPalette` with another draw's | Same as rigid — `validate` passes, velocity wrong. Test: skinned draw with known animation, swap palette, verify velocity RT differs. |
| **Hands/Equipment** | Swap hands `previous` matrix with world skin's | Same pattern. Test on main view only (hands never in PiP). |
| **Foliage/Meadow** | **Not in first increment** — no previous data in contract. When added: swap instance previous transforms. | N/A for M1. |

**Test Harness**: Add a debug-only "velocity validation" pass in `LevelLive::recordFrame` (behind `OGSR_N8_VELOCITY_VALIDATE`): after velocity RT is written, copy to readback, run CPU `level_motion::computeVelocityNdc` on a grid of known world positions (from issued draws), compare. Fail closed on mismatch.

---

## 5. Smallest First Increment

**Scope**: Camera + Rigid + Skinned + Hands/Equipment velocity output. **Excludes**: Foliage, Meadow, Water, Forward LightPlane/SelfLight.

### Steps (each independently verifiable):

1. **Add velocity target to `LevelLive::Target`**
   - `r5_native_live.h:Target` — add resource, readback, footprint, count.
   - `ensureTargets` — create texture (R16G16_FLOAT), RTV, SRV, readback.
   - `resetTargets`/`drain`/`reset` — release.

2. **Forward pass: 2-target MRT + velocity PS output**
   - `r5_native_forward.h` — `Constants` + `prevViewProjection` (240 bytes).
   - `buildConstants` — copy `view.motion.prevViewProjection`.
   - PSO `NumRenderTargets=2`, `RTVFormats[1]=R16G16_FLOAT`.
   - `record` — bind `velocityRtv` (skip for PiP).
   - `level_forward_shader.h` — `PSMain` outputs `float2 velocity : SV_Target1` using current/previous VP.

3. **Deferred G-buffer: 4-target MRT + velocity PS output**
   - `r5_native_live.h:recordDeferredView` — `geometryRtvs[4]` with `velocityRtv` (skip for PiP).
   - Clear velocity RT.
   - `gbufferSurface_`/`gbufferRigid_`/`gbufferSkin_` — all subsequent draws bind 4 targets.
   - `level_rigid_shader.h` / `level_skin_shader.h` — vertex shader computes previous clip position from `previous` matrix; pixel shader outputs `SV_Target3` velocity (NDC xy diff).
   - `DeferredConstants` extended with `prevViewProjection` (already have per-draw `previous`).

4. **PiP preservation**
   - Forward: `view.pip ? 1 RT : 2 RTs`.
   - Deferred: `view.pip ? 3 RTs : 4 RTs`.
   - No clear, no bind for PiP velocity.

5. **Validation test hook** (debug only)
   - After frame, sample velocity RT on main view, CPU-verify against `level_motion::computeVelocityNdc` for issued rigid/skin draws.

---

## 6. Blockers

| # | Blocker | Impact | Resolution Path |
|---|---------|--------|-----------------|
| 1 | **Foliage/Meadow have no previous-frame data in portable contracts** | Vegetation velocity cannot be computed on GPU without producer changes. | Defer to N8 M2. First increment covers camera/rigid/skinned/hands/equipment only. |
| 2 | **`level_forward_shader.h` Constants would grow to 240 bytes (60 words)** — at the 60-word root constant limit (`r5_native_forward.h:69-70`). | Cannot add `prevViewProjection` (16 floats = 64 bytes) without exceeding 60 words. | Option A: Move forward constants to a CBV (like water) instead of root constants. Option B: Pack `prevViewProjection` into existing padding (flags[4] + fogPlane[4] + fogColor[4] + flags[4] = 64 bytes — repurpose). **Decision needed**. |
| 3 | **Deferred `DeferredConstants` (288 bytes) + `prevViewProjection` (64 bytes) = 352 bytes** — fits in 1024-byte upload (`r5_native_deferred.h:146`), no issue. | None. | — |
| 4 | **Meadow grass instances use per-instance 3×4 frame (not a full matrix)** — previous-frame velocity would need previous frame data per instance. | Meadow velocity blocked until producer supplies previous-instance buffer. | Defer to N8 M2. |
| 5 | **Water forward pass** — uses separate `WaterPipeline` with its own constants (`level_water_shader.h:Constants` 368 bytes). Adding velocity requires water PS changes. | Water velocity blocked. | Defer to N8 M2. |
| 6 | **PiP hands/equipment never draw** (enforced by `view.hands.active == view.pip` check at `r5_native_live.h:171-172`). | No PiP velocity for hands — correct, matches R4. | — |
| 7 | **RTV heap stride** — `LevelLive::Target` uses `slot.rtvHeap` with `slot.rtvStride`. Adding velocity RTV requires new descriptor slot. | Must extend `rtvHeap` NumDescriptors and stride math in `ensureTargets`. | Straightforward: allocate +1 descriptor per target in `ensureTargets`. |

---

## 7. Summary of Key Citations

| Item | Path:Line |
|------|-----------|
| Velocity format (R4) | `r4_rendertarget.cpp:285` |
| PiP velocity unbound | `r4_rendertarget_phase_scene.cpp:38-44` |
| `level_motion::ViewMotion` / `ObjectMotion` | `level_motion.h:50-64` |
| `computeVelocityNdc` (NDC diff) | `level_motion.h:160-222` |
| `level_temporal::resolve` consumes velocity | `level_temporal.h:22-26, 67-70` |
| Rigid `previous` + `history` | `level_rigid.h:65, 178-183, 294-300` |
| Skin `previous` + `previousPalette` + `history` | `level_skin.h:116, 333-343, 554-562` |
| Forward pass single RT bind | `r5_native_forward.h:895` |
| Forward PSO `NumRenderTargets=1` | `r5_native_forward.h:1642` |
| Deferred MRT bind (3 targets) | `r5_native_live.h:2123-2126` |
| Meadow shader G-buffer outputs | `level_meadow_shader.h:216-221, 230-249, 299-321` |
| Forward shader constants (44 words) | `level_forward_shader.h:13-27` |
| Water pipeline separate constants | `level_water_shader.h` (not shown, 368 bytes) |
| Deferred constants (288 bytes) | `level_deferred_shader.h:120-142` |

---

**Next step**: Resolve Blocker #2 (forward constants limit) with the user, then implement Increment 1 (velocity target + forward/deferred MRT + PiP preservation).
