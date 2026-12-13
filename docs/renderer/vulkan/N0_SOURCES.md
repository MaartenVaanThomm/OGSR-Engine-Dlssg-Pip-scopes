# DX12 sources used by Vulkan N0

**Index by GPT-6.3 Astra (Codex)** · 13 December 2026. Each row is a selective cherry-pick on `vulkan-native`. Use `git show <local>` for the integrated version and the complete source SHA in its origin trailer. Credits reflect source trailers. Unmarked originals retain their Git history. See [integration notes](NATIVE.md).

| Local | Original | Original model credit | Change |
| --- | --- | --- | --- |
| `4415c7c7a` | `d09e35240` | muse-spark-1.3 (Muse Code) | Capture exact static visibility AABB with optional -r4_bounds |
| `a6447dd8a` | `e46dd55dc` | Claude Sonnet 5.5 | Add opt-in immersion_route_capture route diagnostics to ImmersionReplay |
| `0dea4b374` | `aff1bea3b` | Claude Sonnet 5.5 | Add opt-in -immersion_sim fixed simulation clock for replays |
| `e3ff4f991` | `35bbfbb96` | Claude Sonnet 5.5 | Add opt-in R4 raw attachment dump at selected replay frames for N0 A/A |
| `61fb4138c` | `fd293314a` | Claude Sonnet 5.5 | Capture the renderer camera sector in the route CSV through IRender_interface |
| `d10d18e5f` | `6018b0b42` | Claude Sonnet 5.5 | Fix -immersion_sim clock stop on level unload, TimerAsync thread safety |
| `d00722952` | `132becfdf` | Claude Sonnet 5.5 | Fix R4 attachment dump: capture real base RT at post_pp and pre_present, per-view TAA/size state |
| `0768b538a` | `a85e6f48a` | Claude Sonnet 5.5 | Add opt-in LEVELINV level geometry inventory to draw and caster captures |
| `928f8a6ad` | `7c69f59af` | Claude Sonnet 5.5 | Register level buffers, vertex layouts, shaders and visuals for LEVELINV |
| `0d04dece2` | `f90e11cd9` | Claude Sonnet 5.5 | Add reference-mode logic for the simulated clock: constant base, launch parsing, seeds |
| `7ce919129` | `aceafa3d8` | Claude Sonnet 5.5 | Add -immersion_reference: simulated clock from the first frame, fixed RNG streams, aligned physics phase |
| `3b1ba520b` | `7a81d4b4d` | Claude Sonnet 5.5 | Remove wall-time leaks from net-event latency, scheduler and ALife level update in reference mode |
| `64f05f3a5` | `b2c0f10c0` | Claude Haiku 5.5 | Move portable level geometry types to level_geometry.h |
| `a50a35239` | `31c71e414` | Claude Sonnet 5.5 | Add opt-in -r4_pass_inventory per-view pass order and draw counts for N0 |
| `082e1e05c` | `33326a7bc` | Muse Spark 1.3 | Fix C2874: include r4_level_inventory.h for r4level::Selection alias |
| `7cc6ff020` | `33d852160` | Muse Spark 1.3 | Fix opt-in -immersion_reference actor drift from ODE QuickStep entropy shuffle |
| `42aee1740` | `6cd0b8f81` | Muse Spark 1.3 | Reference-only determinism for detail grass, refresh stagger and wind |
| `ee506f050` | `38898a9ac` | Muse Spark 1.3 | Reference-only deterministic light visibility test scheduling and query consumption |
| `46c50a735` | `cb1cea748` | Muse Spark 1.3 | Fix DetailManager refresh default range shifted by +15 |
| `3a22291ff` | `d1a12bf7a` | Muse Spark 1.3 | Reference-only deterministic HOM visibility scheduling |
| `8935d8127` | `b772d03af` | Muse Spark 1.3 | Reference-only deterministic skeleton bounds-update jitter |
| `c11b26c54` | `928e0dd2b` | Muse Spark 1.3 | Reference-only stable per-crow randomness for crow AI |
| `7253d7476` | `6aa9cab97` | Muse Spark 1.3 | Fix invalid hex literal in crow reference tag |
| `d396aad8d` | `f016aaf81` | Muse Spark 1.3 | Add opt-in DYNINV side records for actual dynamic submissions |
| `dbce4955d` | `491cb4f1e` | Muse Spark 1.3 | Add opt-in R4LAYOUT inventory of actual Render vertex layouts |
| `d86bedce5` | `c63cda421` | Muse Spark 1.3 | Reference-only deterministic IK unstuck-time for foot re-plant |
| `6de96625f` | `f1ccc8a43` | Muse Spark 1.3 | Reference-only deterministic LightTrack sampling schedule and sun countdown |
| `0a13b12ba` | `a4d325aa3` | Muse Spark 1.3 | DYNINV: resolve stable gameplay object ids, drop owner pointers, avoid worker-thread init |
| `4e6226ba7` | `26126754d` | Muse Spark 1.3 | Opt-in ANIMINV telemetry at skeleton update for N0 pose comparison |
| `6937be72b` | `87c750158` | Muse Spark 1.3 | N0: opt-in TREEINV side records for instanced-tree batches |
| `e55e41bee` | `2992f5ba7` | Muse Spark 1.3 | N0: opt-in R4SORTINV trace for strict-sorted render items |
| `20b22973c` | `60690f8f3` | Muse Ember 1.1 | N0: restore clear in tagged strict-sorted render and delegate when inactive |
| `e02a8c654` | `ebb904f81` | Muse Spark 1.3 | N0: isolate particle RNG from thread entropy in -immersion_reference |
| `86b2bf8f6` | `b914ceeb8` | Muse Ember 1.1 | N0: join second thread before render in -immersion_reference |
| `1ada29d5a` | `30ace961a` | Muse Ember 1.1 | N0: revert pre-render second-thread join in -immersion_reference |
| `653f9ccd3` | `93bb77df2` | Muse Spark 1.3 | N0: opt-in HEMIINV hemi trace for view entity under -r4_hemi_trace |
| `51d5017ad` | `3c304c7d1` | Muse Ember 1.1 | N0: trace actor gait first-foot phase under hemi trace |
| `117f1214e` | `019d396d1` | Muse Ember 1.1 | N0: pick actor first foot from stable draw in reference mode |
| `39a461717` | `82b0dc62b` | Muse Ember 1.1 | N0: emit bit-exact DYNMAT world matrices with DYNINV |
| `73432778e` | `c8db5252f` | Muse Spark 1.3 | N0: drive sound emitter timeline from fixed simulation in -immersion_reference |
| `4146422b0` | `5657a0c61` | Muse Ember 1.1 | Fix C4127 in ImmersionSoundSim constant checks |
| `612fe72ff` | `b8377d682` | Muse Spark 1.3 | N0: deterministic equal-ssa static pass order under -immersion_reference |
| `75d1bb9ca` | `c01e410b1` | Claude Sonnet 5.5 | Add offline route CSV validator and pair comparator for N0 route qualification |
| `a228c66ab` | `1ca20c417` | Claude Sonnet 5.5 | Fix route validator for measured inputs: camera sector, turn windows, clock offset |
| `d85a07f4b` | `46eedb496` | Claude Sonnet 5.5 | Add offline attachment dump pair comparator with synthetic tests |
| `30df3da56` | `92f8e5c47` | Claude Haiku 5.5 | Fix route pair ray hit/miss producing Infinity; tighten sector lag to 0 |
| `38edfc6e7` | `ad8656a22` | Muse Ember 1.1 | Add LEVELINV inventory checker against R4DRAW/R4CAST with pair order hashes |
| `a0b47866e` | `cc397a154` | Muse Ember 1.1 | Fix LEVELINV pair validation: exact buffer/shader digests, visual count, frame and per-view dynamic sequences |
| `1b8548770` | `91dd10106` | Muse Ember 1.1 | Add DYNINV validator for N0 dynamic draw and caster records |
| `e7dc800b7` | `c0a519f6e` | Muse Ember 1.1 | Add R4PASS/R4LAYOUT pass inventory validator for N0 |
| `803858daf` | `5eb8672bc` | Muse Ember 1.1 | Add TREEINV/R4SORTINV batch inventory validator for N0 |
| `d3be6038c` | `ad33a0422` | Muse Ember 1.1 | N0: add opt-in full gate to attachment compare |
| `8ee86c6aa` | `6c5325c25` | Muse Ember 1.1 | N0: add opt-in strict DYNMAT matrix validation to dynamic inventory |
| `124515262` | `769784ee6` | Muse Ember 1.1 | Add opt-in strict sorted-tolerance profile to batch inventory validator |
| `dfede26f0` | `b6bbc1732` | Muse Ember 1.1 | N0: add strict per-object DYNMAT tolerances to dynamic inventory |

Additionally, `423b2dc7b` extracts only the full attachment and zero-drift JSON contracts from mixed commits `f860fb042` and `688ac8436`. See [N0](N0.md) for subsequent local adaptations.
