# Phase 3 fix round 3 (from re-check 2, gpt-6.2-sol)

Read `docs/optimization/briefs/COMMON.md`, `P3_FIX2.md` (round 2, done; your D2 work is the base) and `P3_01_lens_bounds.md`. You are the only worker in the checkout. Release + Tracy builds and 77 tests pass at the start; keep `tests\run_tests.cmd` green. Verify the finding before changing code.

## E1. `lens_bounds`: bone-driven lens motion escapes the HUD motion detector

The detector (`ogsr_engine/xrGame/player_hud.cpp:1224-1255`) compares the HUD root `m_transform` relative to the camera between frames. For items with separated hands (or a script anim item), the weapon is placed by `calc_transform` (`player_hud.cpp:1455`) as `m_transform * LL_GetTransform(anchor bone) * offset`, so an aimed-idle (or other) animation can move the attachment bone, and the lens, while the root stays still. The tight path then accepts the previous frame's lens disc (`PipLensPrevDisc`, `SkeletonX.cpp:1718`) while the current lens sits elsewhere.

Fix, preferring the first that works:
1. Measure the final attachment transform instead of (or in addition to) the root: use the same `calc_transform(0, <item hud offset>, result)` result the weapon is drawn with (after bone updates for this frame), relative to the camera, with the existing `PipHudMotionExceeds` thresholds. Make sure the bone matrices are current at the point you read them (check where `m_model` is animated/`CalculateBones` runs relative to `update`); if they are only current later in the frame, move the check to a point where they are, still before the render's PiP pass reads `g_3dss_pip_weapon_settled`.
2. If (1) is not reliable, compare the registered lens disc itself: the steady gate in `r2_R_calculate.cpp` (`PipTryTightLensBounds`) already compares consecutive observations; tighten it so any lens-center or axis change above a pixel-scale threshold between the last two registrations forces the formula path for `kPipHudHoldFrames` frames (pure helper in `pip_dlssg_math.h` + tests).

Explain which you did and why it covers separated-hands, script-anim and plain HUD items. Cvar 0 must stay identical (no new work when `r_3dss_pip_opt_lens_bounds 0`, beyond what round 2 already does).

## Files

`ogsr_engine/xrGame/player_hud.cpp/.h`, `ogsr_engine/xrGame/Weapon.cpp`, `r2_R_calculate.cpp`, `pip_dlssg_math.h`, `tests/test_pip_opt_lens_bounds.cpp`, `.github/PIP_DLSSG.md` only if the documented effect changes. No build, no commit. Report: fixed / not fixed (why), files changed, new A/B risks.
