# Re-check: phase 3 fix round 6 (shader-side clamp)

Read-only re-check of the uncommitted diff against `ba378ed61` (`git diff` plus the new `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_lens_clamp.h`; ignore `docs/optimization/`). Brief it answers: `docs/optimization/briefs/P3_FIX6.md` (from your re-check 5, `P3_RECHECK5.md`).

Worker summary: the actual scissor rect (tight, or the formula rect on formula frames and at cvar 0) is published every frame as `pip_lens_clamp_rect` (half-texel inset CPU-side, `PipLensClampInset`); all 23 `s_prev_frame` samples in the three reticle PS files go through `pip_sample_uv()`; `infrared.h` has no PiP sample. Chroma pad = exact shader formula with the power-0 FOV term (~0.0023 RT UV at the test settings). R1 rigidity now compares translation; R2 unmatched eyecup -> `EyecupMismatch` -> formula; R3 set signature and extents matched by visual identity (sorted ids); R4 GS bezel overshoot judged within the 0.04 pad; R5 weapon-key store gated; R6 `PipLensFrameResolve` pure + tests (89 total). Bench: PiP cost 1.36 ms (round 5 1.83), rect 0.272 x 0.416, fallback 0.0066.

Focus checklist:
- Is the clamp rect the one actually rendered this frame (same frame, same RT space, res scale, formula vs tight frames)? Can the main-view lens draw sample with a rect from a different PiP frame (ordering, DLSS-G frame generation, `combine_direct` keeping old pixels)?
- Any PiP-target read not routed through the helper (other shaders, other texture names bound to the PiP RT, `Load` instead of `Sample`)?
- Cvar 0: is output identical to before, or does the half-texel inset or the formula rect change edge pixels? Any new per-frame work at cvar 0 beyond the constant?
- Chroma pad: same inputs as the shader at runtime (per-weapon power, chromatism on/off, `Device.fFOV` vs `ogse_c_screen.x`)?
- R1-R5: each fixed with no new hole (cite lines). R4: is the 0.04 pad really enough for the GS bezel extent?
- Visible change in steady aimed play: which effects can still hit the clamp on tight frames?

Report: severity (bug / risk / nit), `path:line`, failure scenario, fix. End with a `COVERED:` line. No edits, build or commit.
