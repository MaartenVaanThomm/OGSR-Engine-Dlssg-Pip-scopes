# Re-check: phase 3 fix round 7

Read-only re-check of the uncommitted diff against `721c1c8bf` (`git diff`; ignore `docs/optimization/`). Brief it answers: `docs/optimization/briefs/P3_FIX7.md` (H1-H6, from your re-check 6, `P3_RECHECK6.md`).

Worker summary: H1 clamped reads use `smp_rtlinear` (clamp, linear, no mip) with `SampleLevel(...,0)` only when the clamp is active, old `smp_base` call otherwise (`pip_prev_sample` / `pip_prev_sample0` in `pip_lens_clamp.h`, sampler declared in `3dss.s`). H2 sentinel rect `(0,0,-1,-1)` = off, set at pass start, init and whenever the tight path does not run; real rect only on completed tight passes. H3 tight path off when `r_3dss_pip_scissor 0` or the scope target size differs from `rt_Generic_0` (resolve path); GA bench is same-size. H4 no code change: weapon switches are caught pre-pass via the weapon key; same-weapon visibility flips are decided after the PiP pass, worst case one frame of edge-clamped pixels. H5 fit-time CPU replication of all GS branches (`PipGsMeshScale`, `PipGsLensCenter`, weight cap 4, passthrough below 1e-8), radius folded into `disc.expMul`. H6 chroma bound uses `|2*power + zoomMul|`, non-finite -> formula. 91 tests. Bench not run yet (GPU busy).

Focus checklist:
- H1: is `smp_rtlinear` actually bound for these passes (sampler slot, `3dss.s` syntax, all three reticle shaders and both legacy/PiP elements)? Does the inactive branch compile to exactly the old sampling? Any dynamic-branch / gradient issue from mixing `Sample` and `SampleLevel` under a non-uniform condition?
- H2: can the clamp be active on any frame where the tight path did not feed this frame's lens draw (skipped pass, early returns, legacy lens after PiP, cvar 0, formula frames, `combine_direct` off)?
- H3: is the size check the right condition for every resolve / upscale path (DLSS, FSR, `r_3dss_scale_factor`, res scale)? Any other path where the lens reads something other than the scissored RT?
- H5: does the CPU replication match the GS for each branch (cite GS lines)? Can it reject the common GA lens (tight path never runs again)? Is the per-fit cost acceptable (fit time only, not per frame)?
- H6 and cvar 0: identical to pre-round-6 output, no new per-frame work at cvar 0.

Report: severity (bug / risk / nit), `path:line`, failure scenario, fix. End with a `COVERED:` line. No edits, build or commit.
