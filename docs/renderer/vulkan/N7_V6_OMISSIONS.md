# N7 V6: notes on the outside omission review

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.

IDs are those of the review (`OMISSIONS_ASTRA.md`, outside this repository). Companion to `N7_V6_LIMITS.md` and the V6 pass table. Nothing here changes a signed criterion.

## Named differences

| ID | Difference |
|---|---|
| S01 | Fixed in the deferred resolve. The frozen M1 resolve has no `N7_SELF_LIT` term (it draws no emissive) |
| S04 | Installs with mipmapped sky cubes get different ambient and reflections: native samples mip 0. Fix is N8, shared with DX12's M4. Log: `N7LIMIT env_cube_mips`, once per cube. The plain vanilla `#small` cubes have one mip |
| S10-S15, S17, S19, L01 | No work in N7. They are differences from R4, not matches |

## Lines added for silent omissions

Each makes `score_v5.py` refuse the run (any `NOT DRAWN` line). Logged once per distinct text.

| ID | Line (`R5VK collect NOT DRAWN ...`) | When |
|---|---|---|
| S05 | `spot_cookie_unshadowed` | A lit spot without shadows. Whiteness of its texture is not detected |
| S08 | `priority0_pass_static`, `priority0_pass_dynamic` | A priority-0 group in a pass above 0 |
| S09 | `forward_trees` | A priority-1 group with instanced trees |
| S22 | `local_soft_shadow` | Sun quality above low and a shadowed local light |
| L02 | `nonskeletal_leaf type=<visual type> <name>` | A dynamic opaque leaf that is no skeleton part |

## Filtering changed in play (S21)

R4 applies `r__tf_aniso` and `r__tf_mipbias` every frame. Vulkan keeps the sampler the level's textures were begun with, and logs `R5VK collect NOT DRAWN texture_filter_change aniso=<n> bias=<v>, level has <n> <v>; reload the level`. The frame is not refused.

Option test: in a Vulkan run, change `r__tf_aniso` (16 to 4) and then `r__tf_mipbias` (-0.5 to -1) during play; each change must log one such line. Not run.

## Refused or logged rows of the review that the V6 pass table does not list

| ID | What Vulkan leaves out or refuses |
|---|---|
| L02 | Non-skeletal dynamic leaves (line above) |
| L03 | HUD equipment parts outside the accepted set (`N7OMIT equipment`) |
| L04 | Unlisted model shader variants (`N7OMIT model`, `hands`) |
| L05 | Emissive pairs outside the accepted VS/PS and influence set |
| L06 | Sorted and distortion pairs outside the accepted families and weights |
| L07 | Particle effects with another stage, blend or depth layout |
| L08 | Interactive preview only: local lights past 80 volumes lose their shadows (`N7LIGHTBUDGET`) |
| L14 / S03 | Non-particle dynamic forward items and their later passes |
| L15 | Unsupported static wallmark entries |
| L16 | Unsupported forward visuals or shader families |
| L17 | Unknown UI shader (`VKUI NOT DRAWN`) |
| R03 | Local shadow maps with detail objects (`light_details_enabled`) |
| R04 | A third distinct shadowed light texture (`cookie_mismatch`) |
| R06 | A single-bone part under a hand mesh (`hands_single_bone_part`) |
| R07 | Priority-1 static group above pass 0 (`forward_later_pass_nonempty`) |
| R08 | Shadow caster above pass 0 (`shadow_later_pass_nonempty`) |
| R09 | Runtime wallmark with another slot shader or no image |
| R10 | Another tracer shader (`display_tracer_shader`) |
| R11 | Changed local shadow depth scale or bias (`depth_scale_unpinned`, `depth_bias_unpinned`) |

The pass table's near-terrain parallax row still says no refusal exists; the code refuses it (`terrain_parallax`, `terrain_parallax_reload`).

## Not covered by the task

S18 (sky and cloud textures keep one level) and S20 (flat overlay sampler) are not addressed here. S16 (sun source) is absent from this branch's base and present in the C5 branch.

## C5 delta review (`C5_DELTA_REVIEW.md`, outside this repository)

| ID | State |
|---|---|
| C5-01, C5-02, C5-06, C5-08, C5-09 | Changed on this branch; offscreen cases not run |
| C5-04 | The S21 line covers the particle, transparent and water samplers too: they take the bias at texture begin |
| C5-03 | Named deviation: the disc is not clipped against the previous position image, so it can add over sky where R4 discards |
| C5-05 | N8 cleanup: `level_flare_bridge::detail::Access` downcasts a `CLensFlare` (undefined behaviour) |
| C5-07 | N8 cleanup: the flare image cache lives as long as the process |
| S-01 | Upstream bug for the owner: `CLensFlare::bRender` is not initialised (`xr_efflensflare.h:91`) |

C5-01, moon blend: tested offscreen only, not in the game; vanilla defines a moon but no weather uses it; mods may.

C5-02: with neither the sun texture nor R4's placeholder the disc or gradient is left out with `NOT DRAWN sun_disc_texture` / `sun_gradient_texture`; the session goes on.

S06, S07: the Vulkan route packs model normals, tangents and binormals to bytes as R4 does (`level_r4_pack.h`); a degenerate tangent pair is packed the same way, each vector by itself (a zero component reads -1/255). Whether this shrinks the torch scope highlight is not measured: the torch 1200 rerun decides, and the commit is dropped if it does not.
