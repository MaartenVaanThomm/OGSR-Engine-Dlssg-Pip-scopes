# Slop-Ray aiming, lens and stances: how it works

By Claude Opus 5.6 · 2 January 2027. Based on the Polish documentation of the branch by GPT-6 (Codex), who also wrote the implementation, and on the code.

This is the specification of the aiming, lens and weapon-handling work from PR [#20](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/pull/20). Values and behaviours listed here are intended. A review that wants to change one needs the author's agreement first ([PR_TESTING.md](PR_TESTING.md), rule 1).

- Commands, ranges and defaults: [PIP_DLSSG.md](../.github/PIP_DLSSG.md#aiming-stances-and-lens).
- What was tried, measured and replaced: [history/slop-ray-ads.md](history/slop-ray-ads.md).
- Reference: [Slop-Ray at `51b9a3a4`](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/tree/51b9a3a488af86b3817eb2d411562ddd935827de), its Classic follow, as played in the GAMMA Romeo profile.

The pure maths is in `ogsr_engine/Include/pip_ads_*.h`, `classic_handling.h` and `pip_dlssg_math.h`, shared with the unit tests. The engine side is in `xrGame/ImmersionMotion.cpp` (view and motion state), `xrGame/player_hud.cpp` (hands and weapon) and `xrGame/HudItem.cpp` (mount). The lens is in `shaders/r3/pip_ads_rig.h`, used by all three reticle shaders.

## 1. Three directions

| Direction | Owner | Rule |
| :--- | :--- | :--- |
| Control | the actor camera | Moved by the mouse at once. Never filtered, never delayed. |
| Displayed eye | `FollowView` (`ogsr_engine/Include/pip_ads_follow.h:44`) | Follows the control direction. The view the player sees. |
| Weapon and hands | `ClassicRig`, `HipTurn` (`ogsr_engine/Include/pip_ads_classic.h:21`) | Animated grip plus visual motion. |

What looks like muzzle lead is mostly the gap between where the player already aims and where the eye still looks. There is no second spring on the aim axis and no pivot at the trigger hand: both were tried and made the rear of the rifle seem to drag the target.

`FollowView` runs once per simulation step. Its `k*dt` steps and the 0.033333 s limit are the reference's own filters (Unreal's `FInterpTo`) and stay as they are (`ogsr_engine/Include/pip_ads_follow.h:98`). Camera changes made by the engine, including recoil, are carried through the filter history instead of being filtered.

## 2. Shots

- With a scope in Classic mode, the PiP camera takes the position and direction of the full-ADS fire ray. The scene under the mark is the scene the shot goes to, on every model (`ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:937`).
- Recoil, bullet drop and dispersion are OGSR's own. Blur and lens motion add nothing to them.
- From the hip, shots go along the camera direction, or along the weapon with `hud_crosshair_hard on` (`ogsr_engine/xrGame/Actor_Weapon.cpp:100`). The near-wall check and the laser use the weapon ray.
- Every visual motion of the weapon is recorded and removed from that weapon ray. The order is fixed: item = D · Q · W · clean, where W is the ImmersionMotion sway, Q the attachment menu pose and D everything Classic handling adds (safe, hip turn, settling, mount, follow). Apply a new outer motion through `pipdlssg::TagOuterMotion` (`ogsr_engine/Include/pip_dlssg_math.h:2168`), which keeps both tags valid. Storing D in the sway tag alone skews the ray while the menu closes.

## 3. Raising and lowering a sight

The mount crosses low, rises and seats (`ogsr_engine/Include/pip_ads_mount.h:38`). Apparent size, tunnel, hands and game zoom have separate timing. With the default scales the raise takes 0.69 to 0.84 s and the lowering 0.48 to 0.60 s, depending on the weapon's own `zoom_rotate_time` (`ogsr_engine/Include/pip_ads_mount.h:62`).

- Lowering goes straight to the hip. It must not dip below it and come back up.
- The gun and both hands follow the same curve as the HUD offset, whatever clip the hands play. SWR rifles with their own `anm_idle_aim_end` carry the gun 8 to 12 cm inside that clip, later than the mount and on an arc. `GripReturn` (`ogsr_engine/Include/pip_ads_grip.h:100`) reads both ends of the clip and moves the animated hands and gun as one rigid body, so the hands stay on the gun. A shot keeps its kick, and only the grip under it is replaced. Reloads and other actions release the correction within 0.2 s.
- The correction applies to weapons whose own slot is the rifle slot, with separate hands and such a clip (`ogsr_engine/xrGame/player_hud.cpp:1296`). Rifles without the clip, pistols and grenade launcher mode are unchanged.
- A short tap reverses from the current pose. The last valid magnification is kept until the glass has closed.
- A small settling kick is tied to the moment the hands land, at 92% of the target pose (`ogsr_engine/Include/classic_handling.h:175`). Changing direction before that cancels it. The change from a sight into canted aim keeps its own, earlier timing.

## 4. Walking

Gait comes from the actual velocity and the foot contacts (`ogsr_engine/Include/pip_ads_stride.h:12`). The shared body step moves the eye, the weapon and the shoulders by the same amount and is applied once. Only the differences between them open or close the pupil.

With `g_pip_ads_walk_image 1`, walking forward or back moves the image **and** the reticle together inside the glass. The target for this one component is 75%, 55% and 35% of the lens radius standing, crouched and low crouched. Strafing and leaning do not use it.

## 5. Glass

| Effect | Source | Must not do |
| :--- | :--- | :--- |
| Blackout | Eye offset from the optical axis during a turn. A soft shadow comes in on the turn side, a sharp crescent on the other, then a second soft one. Two RGB profiles are multiplied. | Close because of walking alone. Darken twice where shadows overlap. Keep the reticle lit at full black. |
| Blackout level 1 to 4 | Tolerance only: 1×, 1.82×, 3.30× and 6× of the reference sight. Full black is reachable at every level. | Change magnification, mouse gain or reticle size. |
| Field of view | `r_3dss_pip_fov` is the full vertical angle at 1×. The tangent of its half is divided by the magnification. | Change the main view, HUD size, mouse gain or anti-aliasing. |
| Warp and coloured rim | Sampling around the sight axis. The glow comes from bright parts of the current image. | Move the image under the centre of the mark. Add dirt or a fixed coloured ring. |
| Focus loss | A turn, strafe, lift or lean, and separately a shot. The stronger one wins. | Blur the reticle. Trigger on walking forward or back, or on tiny corrections. |

Screens, night vision, thermal optics and `g_pip_ads_optics 0` keep their earlier paths.

The lens is fitted from the animated mesh once per frame. If the fit is lost, the last one is carried for at most three frames and 65 ms, without updating the calibration (`ogsr_engine/Include/pip_ads_pupil.h:20`).

### Anti-aliasing and cost

The scope view has its own DLAA/DLSS feature, history, jitter, depth and motion vectors. The history resets on a change of weapon, scale or mode and on a camera jump. If NGX fails, SMAA takes over from the next frame.

The earlier tight lens bounds follow the glass itself and are off in the Classic rig (`ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:903`), because this lens reads the scene around the **mark**, which moves away from the glass. The rig has its own crop (`ogsr_engine/Include/pip_dlssg_math.h:157`):

- **Small square** around the mark while the glass sits still: glass diameter × 1.3. The reserve is `r_3dss_pip_ads_margin`. Turning stays within it, because the eye moves at most 6 mm sideways and the pupil closes before the glass leaves the square.
- **Taller rectangle** during a stride, a kick, the approach, or when the glass cannot be measured. A stride throws the image by up to 0.75 of the radius, mostly up and down. The switch happens well before the image reaches the edge and lasts at least 0.6 s.
- The rectangle is also the size of the DLAA/DLSS pass. It stays the same while aiming, because a new size empties the history. Weapons with a similar glass share it. An unknown scope starts from an estimate and can change the size once. A glass that cannot be measured at all keeps the full-height square.
- `r_3dss_pip_opt_ads_cull` limits objects, grass and sun shadow casters to the drawn area (`ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:870`).
- Outside the drawn area the lens repeats the last pixel. It never shows an older frame.

`r_3dss_pip_res_scale` reduces the number of drawn pixels only with the crop on. Without it the whole capture is drawn at every scale.

Lamps are culled by their own volume. Grass shadows had a shortcut that tested only 60% of a lamp's range, which the narrow scope view would have shown as a missing shadow, so that pass tests the whole range (`ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp:6`).

Measured by the author in game:

| Build | Settings | Frame generation | Hip | Aiming | Cost of aiming |
| :--- | :--- | :--- | ---: | ---: | ---: |
| 606, before the crop | `dlaa`, `legacy`, and `legacy` at scale 0.8 | off | 87 | 46 | 10.2 ms |
| 606, before the crop | `legacy` at scale 0.8 with `g_pip_ads_mode 0` | off | 87 | 57 | 6.0 ms |
| 610, with the crop | defaults | off | 89 | 60 to 61 | 5.3 ms |
| 606, before the crop | defaults | 2× | 117 | 91 | |
| 610, with the crop | defaults | 2× | 117 | 110 | |

## 6. Hip, iron sights and empty hands

- **Hip.** Slow corrections stay quiet. Extra motion starts above about 77°/s of filtered turn rate, the gate is fully open at about 143°/s, and it rings down once after the stop. It acts on the displayed weapon only.
- **Iron sights.** The front sight may move against the rear one during a turn. A perfectly rigid picture would hide the effect. `g_iron_center_speed` sets only the return.
- **Empty hands, knife, bolt, grenade, binoculars.** One shared follow and `g_unarmed_sens`. The item follows the torso, not the eye. With `g_unarmed_classic 0` neither applies.
- **Two camera modes**, one active at a time. `camera_slopray_direct_implementation` is the default. `camera_adjusted_to_dx11dlssg` polls input before the actor camera and restores the coupled eye and head response in loose views. Vanilla walking head bob stays in both.

The view history belongs to the actor, not to the weapon, so drawing or changing an item during a turn does not restart the camera.

## 7. Safe stance

`LowReady` (`ogsr_engine/Include/classic_handling.h:415`) holds the player's choice per weapon.

- **Firing.** The press that ends safe raises the weapon and is consumed with its release. Every later press fires, also while the pose is still on its way up and after going straight into ADS. *Changed after the review of PR #20: presses used to be lost until the pose had blended out, about 0.5 s on a long gun.*
- **Speed.** The pose follows one curve at every frame rate, equal to the earlier one at 60 FPS (`ogsr_engine/Include/classic_handling.h:408`). `weapon_lower_speed` sets it per weapon (default 0.2 for slot 2 weapons, 0.3 for the rest).
- **Holstering** keeps the current lowered pose through the hide animation. `g_safe_remember` decides whether the stance survives it.
- **Sprint** blends to the authored clip and back to safe without showing the hip pose.
- **Fast turns.** The weapon lags behind the view by up to ±24°. `g_safe_turn_cushion` softens the outer part of that range over time. Small corrections stay direct.
- **NPCs.** Only the inherited `xr_meet.isWeapon` check treats a lowered active weapon as put away. Scripts with their own check still see a drawn weapon.
- **G with empty hands** draws the slot 3 weapon into safe once. Scripts, menus and explicit bindings come first.
- **Attachment menu.** Opening the menu lifts the weapon, closing it goes back to safe. The choice does not change, so NPCs still treat the weapon as lowered. A scope change that replaces the weapon object (`scope_respawn`) hands safe and the preferred aim to the new one (`ogsr_engine/xrGame/Weapon.cpp:844`).

## 8. Canted aim

- Available for zoomable long guns in slot 3. Not for shotguns, the RPG-7 or grenade-launcher mode.
- At the hip or in safe, `canted_aim` only selects the **next** aim. While aiming it switches at once. The choice belongs to the individual weapon and is saved with the game in bit `0x80` of the local add-on byte, which is stripped on load (`ogsr_engine/Include/classic_handling.h:248`).
- The rifle leans 53.4° to the left, anchored to its iron-sight grip, with framing per model. No magnification and no PiP.
- One dot marks the fire direction before spread. `g_canted_dot 1` shows it even with the crosshair off.
- Actor dispersion covers 60% of the way from hip to ADS: 10 and 1 give 4.6. Ammunition and condition factors stay.
- The attachment menu cannot open during canted aim. If a script opens it anyway, the cant is released.

## 9. Attachment menu pose

The inspect pose gives way to gameplay zoom, the visible sight mount and the cant (`ogsr_engine/Include/pip_dlssg_math.h:2104`). From safe, the pose grows as the weapon comes up. On the way back the whole closing motion plays, as from the hip: the weapon swings back, falls and is caught, and it goes down into safe over the last part of that motion (`ogsr_engine/Include/pip_dlssg_math.h:1098`). Do not fade the pose by the lowered stance while closing; that cut the return down to a quick drop. The Classic view and hip motion keep running while the menu is open. Other dialogs reset them.

## 10. Logging

The engine is quiet by default (`xr_log 0`): nothing in the console and no file. The recent lines stay in memory, and every fatal path calls `XrLogFatal` first (`ogsr_engine/xrCore/log.cpp:116`), so the log file exists after a crash, with the error and the stack trace. `-nolog` still writes nothing. See [Logging](../.github/PIP_DLSSG.md#logging).

For a motion trace use `xr_log 2`, then `g_pip_ads_log 1`. Lines share the frame number `f`:

| Line | Content |
| :--- | :--- |
| `[pip_gate]` | Aiming, but the pose was skipped, and why |
| `[pip_classic]`, `[pip_profile]` | Classic state, blackout level, step, eye error |
| `[pip_objective]`, `[pip_basis]`, `[pip_camera]` | Lens fit (`fitted=0` is the fallback geometry), HUD axes, PiP camera |
| `[pip_mark]`, `[pip_lens]` | Predicted mark position on the CPU, lens measurement (`held=1` carried over, `fallback=1` estimated) |
| `[pip_mount]`, `[pip_path]`, `[pip_pose]` | Mount phase and axes, arm correction (`ik=1,1` is both arms) |
| `[pip_point]` | Hands, joints and fire point, with the share of the visual motion |

Turn the trace off for timing runs.

## 11. What is not covered

- Unit tests check the maths, the switches and, on D3D11 WARP, the pixels of the three reticle shaders on synthetic scenes. They do not check feel, real models or point of impact.
- Exact frame-by-frame agreement with the reference has not been established.
- Reflections of the world behind the player are outside this work.
- The detector slot is a placeholder for the Call of Pripyat port.
- A bright rectangle seen once during a fast turn in build #587 was never explained. Watch for it.
