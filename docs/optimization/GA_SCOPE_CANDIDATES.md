# GA scope candidates from Phase 4

Author — OpenAI GPT-6.3 Astra

Both live exports on 2026-12-12 matched SHA-256 `d28980c4b0fd1e308f2097d459d66a3369174d5ca6db4d64969fe6e299d7b288`. Regenerate the inventory for each installation. The table counts distinct configured hosts and predicted runtime hosts per ID after section replacements. A blank config value is recorded as absent. Only `wpn_addon_scope_pso` was observed rendering in Phase 4. See Phase 5 below for the expanded results.

| Section | Kind | Configured hosts | Predicted hosts | `3dss_enabled` |
|---|---|---:|---:|---|
| `hunters_toz` | Built-in | 1 | 1 | absent |
| `wpn_addon_scope` | Detachable | 43 | 43 | absent |
| `wpn_addon_scope_acog` | Detachable | 18 | 2 | true |
| `wpn_addon_scope_detector` | Detachable | 150 | 17 | true |
| `wpn_addon_scope_elcan` | Detachable | 103 | 17 | true |
| `wpn_addon_scope_eotech` | Detachable | 103 | 17 | absent |
| `wpn_addon_scope_kashtan` | Detachable | 150 | 17 | true |
| `wpn_addon_scope_kemper` | Detachable | 18 | 2 | absent |
| `wpn_addon_scope_kobra` | Detachable | 150 | 17 | absent |
| `wpn_addon_scope_leupold` | Detachable | 18 | 2 | true |
| `wpn_addon_scope_night` | Detachable | 150 | 17 | true |
| `wpn_addon_scope_pgo7` | Detachable | 2 | 1 | true |
| `wpn_addon_scope_pka` | Detachable | 150 | 17 | absent |
| `wpn_addon_scope_po4x34` | Detachable | 13 | 2 | true |
| `wpn_addon_scope_pso` | Detachable | 150 | 17 | true |
| `wpn_addon_scope_pso2` | Detachable | 150 | 17 | true |
| `wpn_addon_scope_pu` | Detachable | 4 | 1 | true |
| `wpn_addon_scope_rakurs` | Detachable | 76 | 10 | absent |
| `wpn_addon_scope_susat` | Detachable | 45 | 6 | true |
| `wpn_addon_scope_susat_dusk` | Detachable | 103 | 17 | absent |
| `wpn_addon_scope_susat_night` | Detachable | 99 | 16 | true |
| `wpn_binoc` | Built-in | 1 | 1 | absent |
| `wpn_gauss` | Built-in | 1 | 1 | true |
| `wpn_scope` | Unreferenced | 0 | 0 | absent |

## Phase 5 setup protocol

Author — OpenAI GPT-6.3 Astra

The [fixture generator](../../tools/immersion_test/scope_cases.py) selects one configured source for each referenced or built-in ID. The complete calibration plan retains all 1,698 source combinations, including aliases. The smaller qualification set samples one host per ID and exercises six additional scene or lighting setups with the continuity fixture. All use the same GA `test` save on `l01_escape`. Each replay starts from a fresh load. The [runner](../../tools/immersion_test/run_fixtures.ps1) locks each independent run through cleanup and the [audit](../../tools/immersion_test/fixture_report.py) checks raw evidence against the plan.

The survey in `E:\Gry\OGSR-issue10\phase5\survey\scope_survey\game.log` sampled 8,176 navigation vertices. Static ray lengths in the table are in world units. The survey reads geometry at 1.6 units above each vertex. A distance of 150 means no hit before the query limit. These measurements select positions for visual review. They do not prove which objects, shadows or details appear through the lens.

| Scene | Origin | Geometry or condition |
|---|---|---|
| Calibration | Phase 4 saved pose | Fixed environment clock at noon |
| Interior | Vertex 32538 | Ceiling 1.02 above eye level, side walls 1.24 and 2.66 away, 16.09 toward +Z |
| Village | Vertex 32560 | Open overhead, obstruction 2.08 behind on −Z, 40.51 toward +X |
| Shade candidate | Village at 09:00 | Same camera as noon for a different sun angle |
| Vista | Vertex 167222 | Open overhead with 150 along both Z directions |
| Rain | Calibration at 15:07:30 | Midpoint of two rain keys in `default_swtc_etalon` |
| Night | Calibration at 01:00 | Same camera, dry weather |

The orphan `wpn_scope` has no configured host and no usable visual in the live settings. The survey recorded `scope_fixture: orphan wpn_scope lacks visual`. Keep it listed as unavailable. Never count it as spawned, equipped or rendered. A new inventory or game build requires rechecking this finding.

## Verified calibration sources

The offline audit of 29 off-mode cases and seven on-mode repeats passed. Each row below had 100 counted stationary samples with the requested object active. Controls were zoomed with no PiP pass. Only the listed source was exercised for each ID. The other configured combinations remain unqualified.

| ID | Source section | Active section | Observed path |
|---|---|---|---|
| `hunters_toz` | `hunters_toz` | `hunters_toz` | Control |
| `wpn_addon_scope` | `wpn_ak74` | `wpn_ak74` | Control |
| `wpn_addon_scope_acog` | `wpn_m4_acog` | `wpn_m4_acog` | PiP |
| `wpn_addon_scope_detector` | `wpn_ak74` | `wpn_ak74_detector` | PiP |
| `wpn_addon_scope_elcan` | `wpn_m4_elcan` | `wpn_m4_elcan` | PiP |
| `wpn_addon_scope_eotech` | `wpn_m4_eotech` | `wpn_m4_eotech` | Control |
| `wpn_addon_scope_kashtan` | `wpn_ak74` | `wpn_ak74_kashtan` | PiP |
| `wpn_addon_scope_kemper` | `wpn_m4_kemper` | `wpn_m4_kemper` | Control |
| `wpn_addon_scope_kobra` | `wpn_ak74` | `wpn_ak74_cobra` | Control |
| `wpn_addon_scope_leupold` | `wpn_m4_leupold` | `wpn_m4_leupold` | PiP |
| `wpn_addon_scope_night` | `wpn_ak74` | `wpn_ak74_night` | PiP |
| `wpn_addon_scope_pgo7` | `wpn_rpg7_scope` | `wpn_rpg7_scope` | PiP |
| `wpn_addon_scope_pka` | `wpn_ak74` | `wpn_ak74_pka` | Control |
| `wpn_addon_scope_po4x34` | `wpn_groza_po4x34` | `wpn_groza_po4x34` | PiP |
| `wpn_addon_scope_pso2` | `wpn_ak74` | `wpn_ak74_pso2` | PiP |
| `wpn_addon_scope_pso` | `wpn_ak74` | `wpn_ak74_pso` | PiP |
| `wpn_addon_scope_pu` | `wpn_toz34_full_pu` | `wpn_toz34_full_pu` | PiP |
| `wpn_addon_scope_rakurs` | `wpn_val_rakurs` | `wpn_val_rakurs` | Control |
| `wpn_addon_scope_susat` | `wpn_m4_susat` | `wpn_m4_susat` | PiP |
| `wpn_addon_scope_susat_dusk` | `wpn_m4_susat_dusk` | `wpn_m4_susat_dusk` | Control |
| `wpn_addon_scope_susat_night` | `wpn_m4_susat_night` | `wpn_m4_susat_night` | PiP |
| `wpn_binoc` | `wpn_binoc` | `wpn_binoc` | Control |
| `wpn_gauss` | `wpn_gauss` | `wpn_gauss` | PiP |
