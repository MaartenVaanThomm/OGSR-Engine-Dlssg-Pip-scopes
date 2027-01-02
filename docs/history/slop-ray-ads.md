# Slop-Ray aiming and lens on `slop-ray-optics-transfer`: engineering history

English edition by Claude Opus 5.6 · 2 January 2027. Condensed from the Polish log by GPT-6 (Codex), author of the implementation, tests and original text. Reviews at the time by GPT-6.2 Sol (input, projection, bones, reference code) and GPT-6 Luna (tests).

The branch starts at [`b00c1ec8`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b00c1ec8b9d1485f7619e75172e7518fa9050e61). Newest first. Each heading names the build **after** which the change was made, with its commit. The full Polish text with line references for every build is [pinned at `9043602e`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/9043602e5a20d4f0aee71ec9860d7f90b9075f6b/docs/migracja/01_SLOP_RAY_ADS.md). Current behaviour is in [SLOP_RAY_ADS.md](../SLOP_RAY_ADS.md). Older models below are kept so they are not tried again.

Measurements come from recordings, logs and synthetic tests. None of them replaces an in-game check.

## Review of PR #20 · after [605](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/9043602e5a20d4f0aee71ec9860d7f90b9075f6b)

Code review by Claude Opus 5.6 and Gemini Neon ([comment](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/pull/20#issuecomment-8306687423)). Fixes by Claude Opus 5.6 on top of a merge with `pip-dlssg`. The author agreed to the two behaviour changes: later fire presses are no longer consumed when leaving safe, and the attachment menu raises a lowered weapon and returns it.

- The weapon ray was skewed while the attachment menu closed, because hip motion was recorded inside the menu pose. Git merged this without a conflict. Shots follow that ray only with `hud_crosshair_hard on`.
- Replays from the command line could not start with the log off. They now open the log themselves.
- A crash in quiet mode left no trace. Recent lines now stay in memory and are written on a fatal error.
- In the first version (build 606) the menu pose also faded with the lowered stance on the way back. The player saw a quick drop instead of the closing motion. A simulation of the muzzle path gave 0.64 m of travel against 0.96 m for the approved opening. The return now plays in full and travels 0.93 m. The opening did not change.
- Cost (finding 7). The author measured 46 FPS when aiming with the new optics against 57 with the old ones, from 87 at the hip. DLAA, `legacy` and a scale of 0.8 gave the same 46. The scale did not help because the whole capture was drawn at every scale, and DLAA drew a 2160 × 2160 square for any glass. Objects were collected for the full width of the view in both cases. The crop around the glass replaces this. Its reserve of 0.3 radius comes from a simulation of the eye, stride, recoil and pupil formulas at 30 to 144 FPS: no scenario showed an edge that the full-height square did not show too. At 0.1 radius 63 of 216 did. One small square without the taller walking size would cut the image, because a stride throws it by up to 0.75 radius.
- After the crop (build 610) the author measured 89 FPS from the hip and 60 to 61 when aiming, 117 and 110 with frame generation.
- Check of the crop for missing shadows: 180,000 random casters that shade a drawn pixel, none dropped, while 73% of the objects beside the view were skipped. The one gap found was grass shadows of a lamp just beside the scope view.
- Leaving ADS looked broken on the Groza and SIG 550 and fine on the TRs 301 and Abakan. The SWR clips of the first group carry the gun 8 to 12 cm inside `anm_idle_aim_end` over 0.5 to 0.63 s, while the mount lowers in 0.33 s. At the settling kick 15 to 52% of the way was left. Releasing aim during a shot was worse: the gun moved the wrong way until the shot clip ended. The same clips exist for the SVD, SVU, L85, PKM, AKS-74U and TOZ-34. The code of the exit did not change between builds 605 and 610. The mismatch came with the new mount curve ([`f4340bb29`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/f4340bb29)) and became easier to see with the settling kick ([`79b5716c9`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/79b5716c9)).
- Playing the clip faster did not help, because its arc is sharp. The correction along the mount curve did. In a simulation with the SWR clips, 2 to 7% of the way is left at the kick, and peak acceleration of a full exit fell from 6 to 14 m/s² to 3 to 5.5. Weapons without the clip are at 3.3 to 4.5. The TOZ-34 was not simulated.
- Not in the review, found while fixing it: a scope change that replaces the weapon object dropped safe and the preferred aim; opening the menu reset the Classic view in one frame; B, the first fallback key for safe, also opens the attachment menu.

## Pupil closure, camera modes and NPC checks · 587 to 605

From the pull request text and the commits; the Polish log stops before these builds.

- Build 587 closed the pupil into a thin, dim vertical slit. The two shadows had been mirrored and the sharp edge flattened. [`92291c48c`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/92291c48c) went back to the reference curve, even where it reaches black later. On a uniform 384 × 384 WARP field, sample 21297:

  | Measure | Slop-Ray | 587 | Corrected |
  | :--- | ---: | ---: | ---: |
  | Peak relative to the open field | 42.97% | 4.05% | 44.11% |
  | Width at half peak, centre row | 133 px | 28 px | 136 px |

- The adjusted camera mode was first tried without its turn impulses and with an extra walking oscillator. Removing the impulses changed the feel, and the oscillator doubled the step. The full turn response stayed and the walking head bob is the vanilla one ([`4b01d06b2`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/4b01d06b2)).
- Early input polling exposed a race between asking an item to hide and the start of its hide clip ([`f931f20e1`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/f931f20e1)).
- NPCs accept a lowered weapon ([`0804c1f56`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/0804c1f56)). The ±24° limit of safe felt like a wall, hence `g_safe_turn_cushion` ([`9043602e5`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/9043602e5)).

## Optics, next-aim selection and settling · after 586

- `r_3dss_pip_fov 75` defines the picture at 1×. Example of full-frame angles before and after: zoom value 33.3 (about 1.8×) 24.98° → 46.14°, 30 (2×) 22.50° → 41.98°, 15 (4×) 11.25° → 21.72°.
- In 120 fps recordings the reticle, housing and image start moving in the same short interval. For 40 to 80 px of horizontal mark travel, the housing moved 0.79 of it before and 0.19 in the reference; for 80 to 120 px, 0.63 and 0.33. The projection now uses the reference's two distances, about 84 and 264 mm.
- The pause between the weapon stopping and the settling kick was about 100 ms into canted aim from the hip and 142 ms on the way back. The kick now starts at 92% of the hand pose, about 43 ms before the end of a 250 ms transition.

## Shared camera and hip springs · after [561](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6e2f3825594ea8989d42ec652b8d5adaad96f999)

- Bare hands, tools and safe share one camera history and `g_unarmed_sens`. The gain changes over 90 ms and mouse events are never buffered.
- Hip damping, stiffness, sensitivity and strength became settings. A heavier feel to start from: 1.35, 0.85, 0.8, 0.75.
- Grip and cant use the same phase. Static canted grips of the Groza, AKS-74U, SIG 550 and PKM hold their last frame instead of looping. Elbow corrections survive a second bone update in the same frame.

## Safe controls · after [560](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/984829e11a7e070d31681e5a3f9344724b476df5)

G with empty hands draws into safe. Global and per-weapon height. The lowered pose holds through the hide clip. Groza variants move the sleeve away from the lower edge of the frame.

## Weapon positions · after [554](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/16612809f1d7badb6ac8fc667d7c5d3db0baf541)

`g_safe_on_draw`. Gate for hip springs at about 77°/s. Safe follows the played time of the sprint clip, not the sprint key. Canted aim uses the aimed grip where the HUD has one. The preferred aim is saved per weapon without changing the record length or network data.

## Eye and iron sights · after [543](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/321ccc8382347b2ea0229cc0e2dbf11703a13975)

Five runs compared mouse, camera and weapon. Three gaps of about half a second were excluded. At sensitivity 0.04 and 80° FOV the turn per mouse unit was constant. For three stops on iron sights the model predicts a 90% return in about 0.33 to 0.37 s at `g_iron_center_speed 1.5` and 0.50 to 0.55 s at 1. These are estimates from replayed input.

## Canted aim and hip axes · after [529](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/69d30d49206bf09d08106495e658925e16ae2ece)

Cant of 53.4° with the sights moved 5 cm left (G36 3.55 cm) and 4.22 cm down. Hip axes come from [scope-axis-v2](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/c6662d4544c86fc1130bac24f312b664dd2f7c5c/ogsr_engine/xrGame/ImmersionMotion.cpp#L665-L780). A 9 ms filter removes single mouse spikes from the displayed weapon only.

## Classic for irons, hip and empty hands · after [525](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/97a6608e9f4f19ec6821a2c3a041d1a080c8af35)

Three independent switches. Outside ADS the eye travels up to 25 mm sideways and 13.75 mm vertically. Lowering uses `lowered_hud_offset_pos` / `_rot`, with the Groza's values when a weapon has none.

## Full blackout on levels 1 and 2 · after [522](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/c010dadb9d790199059968fe570d8da9dbee1d05)

The eye travel during a turn is limited to 6 mm by 3.3 mm, too little to close the two most tolerant levels. The demand beyond that limit now moves the stops only. Camera, warp, mark and shot keep their inputs.

## Focus, tunnel and quiet logging · after [519](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d3364dcd1b964acaa1272576daa00d08282ae800)

Separate focus loss for movement and for shots, radii in pixels at 1080 lines. `g_pip_tunnel_time`. `xr_log` with a quiet default.

## Anti-aliasing and colour · after [516](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d04e2831cbbc864c46c263b3a07ec5afa76ac130)

Own DLAA/DLSS for the scope view with its own history, output 2160 × 2160 at a 3840 × 2160 main render. SMAA edge and weight maps are cleared before every pass, because the detector skips pixels without edges and old values survived between cameras. One projection of the lens per frame replaced per-fragment estimates. The green cast is gone.

## Lens · after [511](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6e62a13206f77f4adddb55b8a8b72563b24a4ae6)

At 100% scale one screen pixel is one scene pixel before warping; any extra 3DSS zoom moved into the camera projection. The earlier blur, 16-sample artificial meniscus, zoom-dependent dispersion, lit tube grooves, 3DSS tint and dirt were removed from the active ADS path. The warp follows [Slop-Ray's shader](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/51b9a3a488af86b3817eb2d411562ddd935827de/gamedata/shaders/r3/scope_reference_optics.h) and is checked against 11 sampling points. OGSR works after tone mapping and in one pass, so colour and filtering are approximations.

## Aim correction · after [508](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/5f0b1e677c216b4022f65e0bbd0b9abc0a5e1e8f)

On two weapons at rest the picture pointed about 0.30° below the shot, about 13 cm at 25 m. On a third it was about 0.006°. These are directions from telemetry, without impact points. The cause was the tilt of the lens mesh. The PiP camera now takes the full-ADS fire ray, and the mesh only shapes the view of the glass. Sliders for warp and camera follow.

## Classic · after [496](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b2d7a29425cc8ca08de84cb5e8645c140cb67c00)

The turning point of the branch. The control direction stays untouched, the eye follows it, and both hands and the weapon share one pose. The shoulder hinge, the forced motion on braking and the eye derived from the stock were dropped.

- Small corrections: the direction error halved about 176 ms after a stop.
- Recomputing runs 02 to 06 in Python gave at most 0.008° of direction error and 0.006 mm of eye error. Over 629 samples of run 08 the weapon-to-eye fit had RMS errors of 0.25 mm sideways, 0.42 mm vertically and 0.40 mm along the axis. This data was also used to build the model.
- Gain of a blackout level equivalent to M: (24 + 2.76) / (24 / M + 2.76). The reference has runs at 1×, 3.30× and 6×. 1.82× is calculated.
- Assumptions: 180 mm from ocular to objective, crouching at 62% amplitude and 94% frequency.

## Superseded: shoulder-supported models

These led to Classic and still exist behind `g_pip_ads_classic 0` or lower modes, for comparison.

| After | Idea | Finding |
| :--- | :--- | :--- |
| [495](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/630df625bb055c71e776b4f47c8ec8a5f73e4c2d) | Start and stop response from [`scope-axis` build 258](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L273-L290): 18 ms velocity filter, 19.8 rad/s, damping 0.80 | 495 reacted strongly to small moves and barely differently to large ones, because it normalised by speed from 0.21 rad/s and then flattened the angle. In 539 samples the top of the housing travelled about 94 px sideways and 162 px vertically (at 4K) while the mark stayed within about 2 px. |
| [492](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/48bdbd0e69f717b3af0a08a11bba347acc8a2b3f) | Keep the stock on the shoulder, let the front lead | In frame 1258 the right hand moved −5.07 mm, the left −10.80, the muzzle −17.57, while the eye spring added +2.61 mm the other way. |
| [485](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d1c22641380f279d1b05b232c30f04f7e8882236) | Mark stays on the target point, walking moves image and mark together | The centre still followed the housing by 38% at full ADS. Weight shift now follows the distance walked since the last contact, not separate impulses. |
| [426](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/fb074a7e601dcd9b15b86955ca6b094e6e5cf656) | Front hand leads, mount and tunnel from the [Romeo branch](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/e9323ea8823a69098ac3414a8fcac64d87f88dcc/ogsr_engine/Include/romeo_ads.h#L208-L248) | Two yaw terms of −12.14 and +11.95 mrad nearly cancelled each other. At a base time of 0.25 s: raise 0.69 s, lower 0.48 s, glass closed after about 0.10 s. |
| [420](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b2994a763d902ea751670ef7a3124ea6857927a5) | Rotate the rifle about the shoulder using the HUD bones, arms solved afterwards | The old optical layers were confirmed unreachable in the active ADS path. `LegacyLayersDoNotLeakIntoAds` checks this on WARP. |
| [416](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/ace3120cfbd9d926e119a0c18ca44c9f76b5000b) | One optical path for the generic, PSO and SUSAT shaders | The old vignette, blue rim and brightening layers still ran next to the new pupil, and the PSO/SUSAT funnel could shift the image. |
| [415](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d29fc040af1c857209b07c37aa62ad657a7b27a4) | Arm momentum from the change in mouse speed | At a constant turn rate the grip reached a constant offset, so a stop produced only the return. |
| [414](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/3a472213c4af713371080db47acd19ab7b348aa9) | Steps, stance and landing from the physics controller and step manager | Foot contacts correct the phase without a second kick. A lost lens measurement is bridged for up to three frames and 65 ms; state survives a gap of up to four frames and 90 ms. |
| [412](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d8454953d6bff9a94265ad51b30e3f8f825267f4) | Longer mount, pupil computed from the fitted lens | The raise took about 0.125 s before and about 0.36 s after. The mask used to follow the added model offset instead of the lens. |

## Reference frames

Moments in the reference clip used for the lens: frame 50 (narrow opening), 80 (open field with reticle), 283 to 298 (coloured arc next to a blue light, upper right), 404 to 417 (lower part darkens, opens, darkens again). Single frames show the shape, not the algorithm.
