# 0022 · N8 M1 architectural decisions from v15 validation

**Author — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

**Current status — GPT-6.1 Terra (Codex) · 21 December 2026:** [M1 accepted](../native/N8_M1.md) for frozen OGSR-only and OGSR + GA scopes on `df79b3167`. N8 remains open at 33/36. M2 service removal and the coverage audit are next.

**Historical status at v15 — record of verified v15 decisions.** Private `dx12-n7-interactive` checkout at `e67c85aba` with 44 uncommitted engine/test files above base `6b0fcbb13`. M1 OPEN at 32 of 36 milestones across N0–N8. Lead re-verification required. M2 not started. No implementation authorized. See [lead checkpoint](../N8_M1_LEAD_CHECKPOINT.md), [Wonder round 5](../checkpoints/N8_M1_FIXES_CHECKPOINT_WONDER.md#fix-round-5-v14-gated-v15-validated-2026-12-18).

## Six main changes — rationale and limitations

| Change | Rationale | Limitation |
|---|---|---|
| Exposure input parity with R4 | Reproduces R4 per-pixel chain: `tonemap_high` at previous scale → 8-bit quantization → luminance dot ×9 → plain average → pow 2.2. Scale target and lerp use `f_luminance_adapt = 0.9a + 0.1*dt*adapt` with fixed 3-frame lag. | Remaining ~3% difference from native Scene vs R4 input, frame-delta/60 dt model, first-frame snap, fixed 3-frame lag. Lead did not verify exposure exactly. |
| PiP scissor enforcement | Both view recorders rasterize PiP only inside `pipSampling.bounds`. Deferred resolve uses `setScissorOverride` with same rect. Meadow inherits bounds. GA 250: occupied PiP depth outside R4 rect 2,884,115 → 0, inside unchanged 508,254. | Some deferred sub-passes restore deferred scissor but set own state — not yet audited pass by pass. |
| FP16 precision through grade | Under `-level_grade_present` per-view colour hub, PiP scope, lens scratch are `R16G16B16A16_FLOAT` until `recordGrade`. `recordGrade` performs SDR conversion. `copyToOutput` ONLY copies RGBA8. FP16 scene exists independently. Legacy+grade incompatible. | Grade verifier predicts from FP16 post (no quantize). Premature quantization was material banding source. |
| Jitter FFX Halton match and cut semantics | `level_frame` computes FFX FSR3 sequence: phase count `8*(display/render)^2`, Halton(2,3) minus 0.5, indexed by device frame. `Sequencer::cut()` no longer resets phase, history cuts invalidate history but do not restart device-frame jitter sequence. All seven OGSR plays match R4 manifest exactly. | Legacy mode `-level_legacy_n7` zeroes jitter and skips downstream N8 passes for frozen checker compatibility. |
| Velocity overlay depth EQUAL fix | Two sky leak root causes: far-plane ties guarded in overlay PS, alpha-cutout fragments at depth 1.0 admitted by `LESS_EQUAL`. Fix: overlay depth func `EQUAL` in rigid and skin velocity PSOs (identical clip math, winner depth bit-equal). | Hands/equipment lose 4.6%/6.8% coverage at GA 800/1775 falling back to camera field — named limit. Moving rigid truth and palette-only skin proof remain OPEN. No frozen route has qualifying rigid motion. |
| Descriptor heap lifetime and copy transition ordering | Temporal heap 6 descriptors/slot (copy table at +3 inside slot), post heap 5/slot (colour, two scratches, Scene, filler), closing slot-2 overrun and next-slot aliasing. View recorders leave id/color/depth in RT/DEPTH_WRITE, `recordFrame` moves to COPY_SOURCE after all N8 draws. | Hardware debug: 0 errors, 1860 OGSR warnings, 8575 GA warnings. Debug ID695: native half fixed (zero-area UI clips no draw). GA remainder stack-proven to legacy D3D11 side on shared hybrid device |

## Runtime order (v15)

Recorded in `r5_native_live.h` 1520–1595: record all views, then unless `-level_legacy_n7`: exposure reduction from main Scene, main camera velocity then depth EQUAL object overlay, temporal main only, history-free PiP resolve, lens into main, post on main, opt-in grade, final copy barriers. Under `-level_grade_present` FP16 hub/scope/lens scratch, `recordGrade` performs SDR conversion, `copyToOutput` ONLY copies RGBA8. Legacy mode skips downstream N8 passes but final copy barriers still apply to both modes.

## Evidence and limits

Scope gate passes after same-domain comparison (native linear → run's grade scale + Reinhard + sRGB). Final-image gate fails (Spearman 0.821/0.815, edge 0.549/0.543 at 250/251). Pending: rigid medkit verifier self-test (IoU 0.95/0.97), palette-only skin proof, HUD motion. Wrong-mask GPU control (wm5) ran: 48.94% inside vs 7.75% outside. Wrong-order control is CPU stage-vector witness only. D3D11On12 still present until M2. R4 remains default. Independent N8 phase review follows all four milestones.
