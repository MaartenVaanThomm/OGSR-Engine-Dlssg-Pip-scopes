# Vanilla-Compatible 3D Scope Pack — Feasibility Report

**Verdict: FEASIBLE** — The 3D-scope lens/3dss layer is entirely engine-driven and independent of SWR. Only the HUD/hand models and weapon configs in the reference pack depend on SWR. A vanilla-compatible pack requires replacing SWR's separated-hands HUD models with vanilla combined-hands models that include the lens mesh, and using `visual` (not `item_visual`) in weapon configs.

---

## 1. SWR-Dependency Breakdown

| Component | Depends on SWR? | Evidence |
|-----------|-----------------|----------|
| **(a) HUD/hand models + `actor.ltx`** | **YES** | SWR provides `wpn_hand_*.ogf` separated hands models and `actor_hud_*` sections in `actor.ltx`. Vanilla SoC uses combined hands (weapon+HUD in one model). The reference pack's weapon HUDs are built for SWR's separated hands. |
| **(b) Weapon configs / `unique_items.ltx` scope keys** | **PARTIAL** | The `3dss_enabled` + `3d_*` keys are SWR-independent. But the reference pack's weapon sections use `item_visual = <hud_model>` (triggering separated-hands path) and inherit from SWR base weapons. A vanilla pack must use `visual = <hud_model>` and vanilla base weapons. `unique_items.ltx` scope keys for unique weapons are SWR-specific; vanilla has its own unique items. |
| **(c) 3dss lens meshes / shaders / `pip_scopes.ltx`** | **NO** | Entirely in the fork: `3dss.s` shader (`scopelense(true)` flag on element 0, [3dss.s:5](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss.s#L5)), reticle shaders route by lens texture name (`susat`/`3dss_pso`/generic, [3dss.s:21-28](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss.s#L21)), `pip_scopes.ltx` ([pip_scopes.ltx](../Game/Resources_SoC_1.0006/gamedata/config/pip_scopes.ltx)), eyecup/pupil in `SkeletonX.cpp` (`pec_calibrate` [SkeletonX.cpp:909](../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L909)), PiP render pass in `r2_R_calculate.cpp` (`RenderPipScopePass`). Zero SWR dependency. |

---

## 2. Crash Mechanism (Verified)

**Location:** `ogsr_engine/xrGame/player_hud.cpp:118` (null `final_model->ID_Cycle_Safe()`)

**Call chain:**
1. `attachable_hud_item::load()` [player_hud.cpp:558](../ogsr_engine/xrGame/player_hud.cpp#L558) reads weapon config:
   - `visual` key → `m_has_separated_hands = false` (vanilla combined hands)
   - `item_visual` key → `m_has_separated_hands = true` (SWR/CoP separated hands) [player_hud.cpp:563-572](../ogsr_engine/xrGame/player_hud.cpp#L563)
2. Calls `m_hand_motions.load(m_has_separated_hands, m_parent->Model(), ...)` [player_hud.cpp:583](../ogsr_engine/xrGame/player_hud.cpp#L583)
   - `m_parent->Model()` returns the **hands model** loaded by `player_hud::load()` from `actor_hud_*` sections [player_hud.cpp:753](../ogsr_engine/xrGame/player_hud.cpp#L753)
3. In `player_hud_motion_container::load()` [player_hud.cpp:37](../ogsr_engine/xrGame/player_hud.cpp#L37):
   - When `has_separated_hands == true`, `final_model = model` (the hands model) [player_hud.cpp:103](../ogsr_engine/xrGame/player_hud.cpp#L103)
   - On vanilla SoC without SWR, `actor_hud_*` sections do not exist or lack valid separated-hands models → `m_parent->Model()` is **null**
   - `final_model` is null → crash at `final_model->ID_Cycle_Safe(buff)` [player_hud.cpp:118](../ogsr_engine/xrGame/player_hud.cpp#L118)

**Fix:** Use `visual` (not `item_visual`) in weapon configs → `m_has_separated_hands = false` → code path uses `animatedHudItem` (the weapon HUD model itself) instead of the hands model [player_hud.cpp:105-106](../ogsr_engine/xrGame/player_hud.cpp#L105).

---

## 3. What a Vanilla-Compatible Pack Concretely Needs

### Assets (NEW authoring required)
| Asset | Source | Work |
|-------|--------|------|
| **HUD models (.ogf)** | Vanilla combined-hands models (e.g., `wpn_ak74_hud.ogf` from `gamedata.db*`) | Add a **lens mesh** as a separate surface with shader `models_lense_scope` and `scopelense(true)` on element 0. UVs must map affinely onto the lens disc (UV 0.5,0.5 = center) for eyecup fit [MODDING.md:18-23](MODDING.md#L18). Lens texture name must contain `susat` (SUSAT), `3dss_pso` (PSO), or anything else (generic) for reticle routing [3dss.s:21-28](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss.s#L21). Keep 2D reticle overlay in `u > 1.5` region. |
| **Lens textures** | New or reused | One per scope family (SUSAT/PSO/generic). Name controls shader variant. |

### Configs (EDIT existing vanilla configs)
| File | Changes |
|------|---------|
| **Weapon configs** (`gamedata/config/weapons/wpn_*.ltx`) | • Use `visual = <hud_model_with_lens>` (NOT `item_visual`)<br>• Add `3dss_enabled = true`<br>• Add all `3d_*` parameters (zoom_factor, reticle_size, eye_relief, exit_pupil, ffp, min_zoom, reflection_hue, image_type, reticle_type, dirt_intensity, chroma_power, lens_color, liquid_glass, liquid_glass_width, reticle_offset, nvg_blur, parallax_shadow, see_through, thermal_pixelation, chromatism) [MODDING.md:29-57](MODDING.md#L29)<br>• For attachable scopes (`scope_status = 2`): put `3d_*` keys in the **scope section** (`wpn_addon_scope*`), `s3dss.script` reads from both weapon and scope sections [s3dss.script:101-110](../Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script#L101) |
| **`pip_scopes.ltx`** (optional) | Per-weapon `lens_scale` (1.0–2.5), `body` (0–1, eyecup body for SUSAT/PSO), `z_offset` (-0.15–0.20 m) [pip_scopes.ltx](../Game/Resources_SoC_1.0006/gamedata/config/pip_scopes.ltx) |
| **`bind_stalker.script`** | Already in fork's gamedata; must call `s3dss.update()` every frame [MODDING.md:65-72](MODDING.md#L65) |
| **`s3dss.script`** | Already in fork's gamedata [s3dss.script](../Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script) |

### NO new engine assets needed
- Shaders (`3dss.s`, `3dss_reticle*.ps/.gs`, `pip_eyecup.h`, `pip_optics_config.h`) — already in fork
- PiP render path, eyecup calibration, exit pupil — already in engine
- Console commands (`g_3d_scopes`, `r_3dss_pip*`, `r_3dss_pip_pupil*`) — already in engine

---

## 4. Effort Estimate

| Task | Effort | Notes |
|------|--------|-------|
| **Extract vanilla HUD models** | ~1 day | Unpack `gamedata.db*` (7-Zip), locate `meshes/weapons/*_hud.ogf` |
| **Author lens meshes per weapon** | ~2–4 hrs/weapon | Blender/3ds Max: add lens disc as separate surface, assign `models_lense_scope` shader, set `scopelense` flag, affine UV layout. ~15–20 weapons = 30–80 hrs. |
| **Create lens textures** | ~1 hr/scope family | SUSAT, PSO, generic reticles + dirt/reflection maps. |
| **Write weapon configs** | ~30 min/weapon | Copy vanilla base, add `3dss_enabled` + `3d_*` keys. Use SWR pack as reference for values. |
| **Write `pip_scopes.ltx` entries** | ~10 min/weapon | Optional; tune in-game with `r_3dss_pip_cfg_save`. |
| **Test & iterate** | ~2 days | Spawn each weapon, verify PiP renders, eyecup grows, reticle correct, no crashes. |

**Total: ~2–3 weeks for a full weapon roster (1 person, part-time).** A minimal demo (AK-74 + PSO, SVD + SUSAT) can be done in **2–3 days**.

---

## 5. Risks

| Risk | Likelihood | Mitigation |
|------|------------|------------|
| Vanilla HUD models lack suitable scope glass geometry | Medium | Some vanilla models have scope glass as part of the main mesh; may need to split it out or remodel the lens area. |
| Lens UVs not affine → eyecup calibration fails | Low | Log shows `! [PiP eyecup] ...` with RMS error; fix UVs. |
| Animation mismatch (separated vs combined hands) | None if using `visual` | Combined-hands models include weapon+hands animations; `m_has_separated_hands = false` uses the weapon model's animations directly [player_hud.cpp:105](../ogsr_engine/xrGame/player_hud.cpp#L105). |
| `scope_status = 2` weapons need scope-section `3d_*` keys | Medium | Follow `s3dss.script` logic: it reads from weapon section first, then scope section [s3dss.script:58-68](../Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script#L58). Put keys in scope section for attachable scopes. |
| Unique weapons (e.g., `wpn_svd_nimble`) | Low | Vanilla has its own unique items; add configs for them separately. |

---

## 6. Test Plan (No SWR Required)

Use the **OGSR GA install** (vanilla SoC 1.0006 + this fork):

```powershell
# 1. Build the engine (bin_x64\xrEngine.exe)
msbuild Engine.sln -m -nologo -v:m -p:Configuration=Release -p:Platform=x64

# 2. Prepare test install (vanilla SoC + fork gamedata + your pack)
pwsh tools\prepare_scope_test.ps1 -Install <path> -SocDir <vanilla SoC 1.0006> -Launch

# 3. In game console:
cfg_load pip_test
# Spawns wpn_ak74, wpn_addon_scope_pso, ammo. Attach scope.

# 4. Verify with log checker:
pwsh tools\check_scope_test_log.ps1
```

**What `prepare_scope_test.ps1` does** [prepare_scope_test.ps1:7-11](../tools/prepare_scope_test.ps1#L7):
- Copies built exe + shaders to install
- Clears shader cache
- Forces `g_3d_scopes 1`, `r_3dss_pip 1`, `r_3dss_pip_3d_body 1`, `r_3dss_pip_cfg 1`
- Writes `_appdata_\pip_test.ltx` with spawn kit

**What `check_scope_test_log.ps1` flags** [SCOPE_TEST_PLAN.md:45-50](SCOPE_TEST_PLAN.md#L45):
- `FATAL`, `!![DLSS-G`, fence failures, eyecup calibration failures, missing spawn sections
- Exit code = number of failed checks

**Manual scenarios** [SCOPE_TEST_PLAN.md:25-40](SCOPE_TEST_PLAN.md#L25):
1. PiP basic (AK-74 + PSO): `r_3dss_pip 0` → `1`, verify second render in glass
2. Eyecup/pupil: needs `susat` or `3dss_pso` lens texture
3. Per-weapon config: `r_3dss_pip_cfg_info`, adjust, `r_3dss_pip_cfg_save`, `r_3dss_pip_cfg_reload`
4. Fixed-zoom scope behavior (SWR pack covers this; vanilla pack uses same `s3dss.script` path)

---

## 7. Summary

| Question | Answer |
|----------|--------|
| Can we make a scopes pack version that doesn't depend on SWR? | **Yes** |
| What exactly depends on SWR? | Only (a) HUD/hand models + `actor.ltx` (separated hands). The 3dss lens layer (shaders, PiP render, eyecup, `pip_scopes.ltx`) is **fully independent**. |
| What must be authored? | Vanilla combined-hands HUD models with added lens meshes (`models_lense_scope` + `scopelense`), weapon configs using `visual` (not `item_visual`) + `3dss_enabled` + `3d_*` keys. |
| Effort? | **Feasible, moderate** — ~2–3 weeks for full roster; 2–3 days for minimal demo. |
| How to test? | `tools/prepare_scope_test.ps1` (vanilla install) + `cfg_load pip_test` + `tools/check_scope_test_log.ps1`. No SWR needed. |

**Recommendation:** Start with a minimal pack (AK-74 + PSO, SVD + SUSAT) to validate the pipeline, then expand. The engine side is solid and SWR-independent.

---

*Investigation performed by: **Nemotron 3 Ultra 550B A55B (free)** (`openrouter/nvidia/nemotron-3-ultra-550b-a55b:free`), max reasoning.*