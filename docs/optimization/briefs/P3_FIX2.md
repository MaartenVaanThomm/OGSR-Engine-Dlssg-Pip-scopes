# Phase 3 fix round 2 (from the gpt-6.2-sol re-check)

Read `docs/optimization/briefs/COMMON.md`, `P3_FIX1.md` (round 1, done) and the item briefs. You are the only worker in the checkout this round, so ownership is the files below. Engine builds (Release + Tracy) and 73 tests pass at the start; keep `tests\run_tests.cmd` green. Verify each finding before changing code.

## D1. `sun_frustum`: caster frustum plane overflow (crash risk)

`render_phase_sun.cpp:204` appends the tight-view caster planes to the existing ones. With `share_sun 0` and the tight path active, a side-lit first cascade can produce 2 edge planes + 1 near plane + 4 cuboid planes per run, so both sets together submit 14 planes into a 12-plane `CFrustum` (`r4_R_sun_support.h:183`, `Frustum.cpp:45`): `VERIFY` trips, or writes past the array in Release. Fix: keep the original planes, append only the conservative extruded tight planes, and **skip the extra cull entirely** (today's behavior) if the total would exceed the frustum's capacity (use the real capacity constant, not a literal). Add a pure capacity/selection helper + test if it fits.

## D2. `lens_bounds`: aimed movement outruns previous-frame bounds

The settled flag (`ogsr_engine/xrGame/Weapon.cpp:2541`) is true while zoomed, fully aimed and `eIdle`, but starting a strafe/walk/jump/crouch change while aimed moves the HUD (bobbing / inertia, `player_hud.cpp:1037`) while the weapon stays `eIdle`; on that first frame the gate accepts a zero-motion prediction from the previous disc (`r2_R_calculate.cpp:470`), and the lens can sample past the tight rect. Fix, preferring the first that works:
1. Current-frame lens geometry with the HUD transform before the PiP pass, if obtainable cheaply; or
2. Clear the settled flag when the actor's movement state or velocity is non-trivial, or any HUD motion source (bobbing, inertia, strafe tilt, sprint, landing, HUD animation) is active or changed this frame. Fall back for the next N frames after any such transition (state N).
Explain which sources you covered and how.

## D3. `combine_direct`: retained pixels outside the scissor can be sampled

The direct path (`r4_rendertarget_phase_combine.cpp:233`) keeps the previous scope frame outside the scissor. That is only safe when item 1's tight path was taken this frame (its padded rect bounds the lens samples). On formula frames and engine-zoom scopes the lens can sample outside the scissor (e.g. `3dss_reticle_pso.ps:1043`). Fix: add "item 1 tight path taken this frame" (the same flag `sun_frustum` uses, e.g. `UsePipTightSunFrustum()` or a clearer shared getter) to the direct-path gate; otherwise use the copy path. Keep cvar 0 identical.

## D4. `light_faces`: setup at cvar 0

The scissor-covering frustum (`r2_R_calculate.cpp:688`) is built even with `r_3dss_pip_opt_light_faces 0`. Build it only when the cvar is on (and the lights code must then treat it as unavailable).

## Files

`render_phase_sun.cpp`, `r4_R_sun_support.h` (read; edit only if needed), `r2_R_calculate.cpp`, `r4.h`, `r2_R_lights.cpp`, `r4_rendertarget_phase_combine.cpp` (gate line only), `ogsr_engine/xrGame/Weapon.cpp` and HUD / actor files needed for D2, `pip_dlssg_math.h`, `tests/test_pip_opt_*.cpp`, `.github/PIP_DLSSG.md` if a documented effect changes. No build, no commit. Report per finding: fixed / not fixed (why), files, new A/B risks.
