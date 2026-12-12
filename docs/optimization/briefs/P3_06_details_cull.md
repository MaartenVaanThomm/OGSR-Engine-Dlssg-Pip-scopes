# Item 6: `r_3dss_pip_opt_details_cull` (default 1)

Read `docs/optimization/briefs/COMMON.md` first. BOARD.md entries: R2 gemini-4-neon "New ideas" (`pip_details_cull`), R3 row 6.

## Claim to verify first

Gemini claims that grass (detail objects) in the PiP pass is selected against the **main** view frustum (or a full-FOV one), not the narrow PiP `ViewBase`, so the PiP pass draws grass slots the narrow scope view cannot see. Verify in `ogsr_engine/Layers/xrRender/DetailManager*.cpp` (visibility build into `m_visibles`, `UpdateVisibleM`, `hw_Render`, and how / when it runs for the PiP pass vs the main pass; also check if details already reuse PiP `ViewBase` or the main frustum, and whether the details update runs on a worker thread / once per frame).

**If the claim is false** (PiP already culls against its own frustum), stop: change nothing and report what you found, with `path:line`.

## Change (if the claim holds)

When the cvar is 1 and the PiP pass renders details in the normal (non-shadow) pass, cull detail slots/visibles against the PiP `ViewBase` (`RImplementation.ViewBase` during the PiP pass; confirm the name) before drawing. Shadow passes keep today's behavior. The main view must keep today's culling and must not see PiP-culled lists (if `m_visibles` is shared between passes, use a separate list or filter at draw time).

## Tracy

Plot `pip_details_slots` (slots / batches drawn in the PiP pass) if a cheap count exists.

## Ownership

`ogsr_engine/Layers/xrRender/DetailManager*.cpp/.h`, plus the shared files per COMMON rule 4. Others are editing `r2_R_calculate.cpp`, lens code, `r4_rendertarget*.cpp`, `r4_R_render.cpp` at the same time: do not touch them. If you need a hook in those files, report it instead of editing.
