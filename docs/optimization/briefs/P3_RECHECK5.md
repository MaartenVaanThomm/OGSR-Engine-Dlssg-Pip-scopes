# Re-check: phase 3 fix round 5

Read-only re-check of the uncommitted diff against `99a546fc0` (`git diff`; ignore `docs/optimization/CHECKPOINT.md`). Findings it answers: `P3_FIX5.md` (G1-G6, from your review 4). Worker report summary: G1 set validated before the eyecup upgrade, eyecup only upgrades its own visual's disc; G2 clip in screen space, map to RT, expand by the shader footprint (blur, Specter, chroma, thick glass), clamp to RT; G3 worst-vertex residual + rigidity / bones-move-together check; G4 set signature (FNV-1a of count, weapon key, visual pointers) + per-disc projected extents, change -> formula + hold; G5 plots gated; G6 reasons split, 6 new tests (86 total). Bench: PiP cost 1.83 ms (round 4 1.36; the rect grew 0.265 x 0.408 -> 0.359 x 0.503, attributed to the chroma pad from `s3dss.script` defaults: chromatism on, `3d_chroma_power` 0.02 -> ~0.046 per side).

Focus checklist:
- G1-G6: is each actually fixed, with no new hole (cite lines)?
- G2: is the footprint now complete for the reticle shaders (`3dss_reticle.ps`, `_pso.ps`, `_susat.ps`, thermal / `infrared.h`)? Is the chroma pad derived from the same values the shader uses at runtime (per-weapon `3d_chroma_power`, chromatism on/off), not only the script defaults?
- Is the chroma widening (cost 1.36 -> 1.83 ms) necessary, or over-conservative (e.g. chroma applied when chromatism is off, or a bound much looser than the shader's actual max offset)?
- G4: false positives that would keep the tight path off in normal aimed play (signature churn, extent noise thresholds), and false negatives.
- Cvar 0 still identical; no new per-frame work when off.

Report: severity (bug / risk / nit), `path:line`, failure scenario, fix. End with a `COVERED:` line. No edits, build or commit.
