# Re-check: phase 3 fix round 8 (last review round before bench + human A/B)

Read-only re-check of the uncommitted diff against `be5936cd4` (`git diff`; ignore `docs/optimization/`). Brief it answers: `docs/optimization/briefs/P3_FIX8.md` (J1-J3, from your re-check 7, `P3_RECHECK7.md`).

Worker summary: J1 eyecup override adds the generic-to-calibration center distance to the expanded radius; the 32-point ring projection is replaced by a conservative sphere envelope (`PipLensEllipseMax`, `PipLensProjectSphere`, near plane -> formula). J2 body triangles skipped (GS drops them with PiP on, `3dss_reticle.gs:20-31`); rim kept conservatively; passthrough bound `passR` cached separately so `K <= 1.001` uses it (tight path now possible there); rejection only when `S > 1 && !triOk`; per-fit log line with triangle class counts. J3 `m_bPipScopeTargetWritten` set at the three scope-target write sites in `phase_combine`; rect and readiness published at the end of the pass only when set. 96 tests. Bench not run yet.

Focus (this is the last review round; report only bugs that can show wrong pixels or break the tight path in normal play, and risks worth a human A/B check; skip theoretical nits):
- J1: is the sphere envelope really conservative (radius units, bone scale, perspective, `w` near zero)? Does it widen the rect so much that the saving is lost?
- J2: is the passthrough bound right at `K <= 1.001` (aim-in scale ramp)? Can the new rejection rule still reject the common GA PSO lens?
- J3: can readiness / the rect be published for a frame whose scope target was not written by this frame's pass, or not published when it was (losing the optimization)?
- Cvar 0 unchanged.

Report: severity (bug / risk / nit), `path:line`, failure scenario, fix. End with a `COVERED:` line. No edits, build, game launch or commit.
