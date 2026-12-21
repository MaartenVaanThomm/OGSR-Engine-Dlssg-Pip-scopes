# N8 M1 checkpoint update — remaining-half split

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own
record; Astra's checkpoints are untouched. Base
`6b0fcbb13bc79e90df091aa254202d3a87d2c7cf` (checkout HEAD `e67c85aba`,
docs-only above the base). All M1 changes are uncommitted in the working
tree for owner review; no push, no milestone credit, tracker stays 32 of 36.

## Status correction

M1 has two halves. The first half is done: all nine batches (1A–1I) exist
as portable, CPU-proven contracts, the CPU suite passes 989/989, the
Release x64 build exits 0 (`xrEngine.exe` SHA-256
`c26e02a110d5e6db59cc622762e057a31af55b4166c56b479ffbb7ad801a7a51`), and
that binary's locked strict N7 replay logged 516 presents with
`debug=0 errors=0 warnings=0`. See
[N8_M1_1GHI_CHECKPOINT_WONDER.md](N8_M1_1GHI_CHECKPOINT_WONDER.md).

The second half is open: GPU wiring of those contracts into the native
renderer, plus the paired-profile proof. M1 closes only on both complete
paired profiles with moving histories, transitions and intermediate plus
final image checks ([N8_BATCHES.md:48](../N8_BATCHES.md:48)). By batch topics
the contracts are 9 of 9; by closure effort M1 is roughly half done,
because the remaining half carries the integration and validation risk.

## The split — 11 parts, 13 briefs

In dependency order. Each part carries its own positive check, one
deliberate failure, and a locked replay under
`Invoke-TestLock.ps1 -WaitSeconds 600` where it touches GPU or focus
state; builds and offline analysis stay outside the lock.

1. **1B-GPU — history allocation.** Per-view history targets in the
   native renderer, RTV heap expanded beyond its current 4 descriptors
   (`r5_native_live.h:1313`), fence-based retirement mirroring
   `NativeFrames::publish` into `LevelLive::drain`. No overwrite before
   retirement, no reuse after invalidation, poison the other view.
2. **1C-GPU — velocity output.** Previous-transform producer wiring from
   the live scene plus the GPU velocity target (the forward path binds a
   single render target today, so the velocity MRT is new work).
   Deliberate failure: a swapped previous matrix must fail.
3. **1D-GPU — exposure.** GPU luminance reduction feeding the existing
   `level_exposure::History`; first frame, rescaling and reset checked
   against R4, stale scale rejected, exactly 1.0 recorded when unscaled.
4. **1E-GPU — main temporal resolve.** First consumer of parts 1–2.
   Still, pan, disocclusion and camera cut compared; wrong jitter phase
   and history reuse after a cut rejected; the short test warms history
   first.
5. **1F-GPU — PiP resolve.** Scope copy at equal sizes, bilinear stretch
   otherwise, scissor and sampling bounds enforced, update cadence
   matched, zoom out and re-entry verified. PiP never runs main TAA.
6. **1G-GPU — lens composite.** Lens composited over the main view with
   hands in the scene input; moving zoom, eyecup, reticle, bullets and
   scope depth checked. A wrong mask or a second tone curve on the lens
   alone must fail inside the lens.
7. **1H-GPU — post passes, one pass per brief (3 briefs).** Bloom, blur,
   then the remaining passes (DOF, LUT, SSFX gating), each compared
   before the next is added. A changed FP16 highlight is traced through
   the actual filtering; an injected clamp must be detected; conditional
   skips are accounted for, never invisible.
8. **1I-GPU — presentation.** Grading, single display mapping, encoding
   and UI order at the real swapchain; independent scene and
   presentation format selection demonstrated; the N8 HDR readiness
   check run in SDR.
9. **Fixture freeze.** Repeat the R4 control so repeatability is
   verified (only one archived R4 replay exists today), freeze the
   OGSR + GA scope inputs and scripted route, and rerun the frame-112
   strict fault injection on the integrated candidate. This closes the
   three preparation gaps carried since P2 and can start in parallel
   with part 1.
10. **OGSR paired profile.** Ordinary play with moving histories,
    transitions, intermediate and final image checks.
11. **OGSR + GA paired profile.** The scope route kept separate from
    part 10: repeated zoom, motion, lens, reticle, history isolation
    and return to main. Saves and counts never transfer between the
    two profiles.

Dependencies: part 1 and part 2 precede part 4; part 5 precedes part 6;
part 6 precedes part 7; part 7 precedes part 8; part 9 precedes parts 10
and 11. Parts 10 and 11 are the M1 closure gate, not implementation.

## Rules carried forward

- Workers only from the owner's approved pool (OpenRouter with one named
  free model, never the free router; Modal; Cloudflare Workers; Grok
  within its weekly cap; Muse Spark for harder work). Native Muse
  sub-agents are not used.
- OGSR alone for ordinary tests; OGSR + GA only for scopes/PiP, kept
  separate. R4 stays selectable and default. The `dx12-n7-fix5-drive`
  distribution workflow is never merged into the engine.
- Bulk evidence stays under `V:\BzExcluded\R5-Archive\DX12\<run>` with
  SHA-256 verified before any staging is removed.

## Next

Awaiting owner approval to start part 1 (1B-GPU history allocation).
M2 (remove D3D11On12, account for every submission) follows M1 closure,
not in parallel with it.
