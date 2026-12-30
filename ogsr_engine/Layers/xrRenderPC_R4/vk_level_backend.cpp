// Vulkan implementation of Include/level_backend.h (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "stdafx.h"
#include "vk_level_backend.h"
#include "level_scope_lens.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "vk_flat_bridge.h"
#include "r4_rendertarget.h"
#include "../xrRender/light.h"
#include "../xrRender/xrRender_console.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../../xr_3da/Environment.h"
#include "../../xr_3da/Render.h"

#include "../../Include/level_backend.h"
#include "../../Include/level_catalog.h"
#include "../../Include/level_live.h"
#include "../../Include/level_surface.h"
#include "../../Include/vk_collect_frame.h"
#include "../../Include/vk_rigid.h"
#include "../../Include/vk_skin.h"
#include "../../Include/vk_game_api.h"
#include "../../Include/vk_surface_draws.h"
#include "../../xr_3da/CustomHUD.h"
#include "../../xr_3da/thunderbolt.h"
#include "level_interactive.h"
#include "level_flare_bridge.h"
#include "../../Include/vk_refused_settings.h"
#include "../../Include/vk_not_drawn.h"
#include "../../xrGame/ImmersionReplay.h"

extern ENGINE_API bool g_level_collect;

namespace
{
class VkLevelBackend final : public level_backend::Backend
{
    struct Set
    {
        std::vector<std::vector<uint8_t>> vertexBytes, indexBytes;
        std::vector<vk_game::VertexSource> vertices;
        std::vector<vk_game::IndexSource> indices;
    };
    Set sets[2];
    vk_frame::LevelBuffers buffers{};
    uint32_t generation = 0, textureCount = 0, textureUploaded = 0;
    // The sampler of the last textureBegin (vk_not_drawn::filterStale).
    uint32_t filterAniso = 0;
    float filterBias = 0.f;
    // False while the module declines uploadLevel (V3a: drawing is left out).
    // The engine then keeps counts and strides for the frame check and makes no
    // texture or surface call, which would fail a renderer with no world.
    bool moduleHasLevel = false;

    // The frame of this device frame, from submit() until flush(). scene and
    // packed borrow from the other members.
    struct Pending
    {
        level_view::View view{};
        std::vector<level_hemi::Binding> hemi;
        std::vector<vk_frame::StaticExtra> extra;
        std::vector<vk_game::TreeBatch> batches;
        std::vector<vk_game::RigidDraw> rigid;
        std::vector<vk_game::SkinDraw> skin, hands;
        vk_game::FlatScene scene{};
        vk_frame::Frame frame{};
        vk_frame::View packed{};
        vk_frame::Wind wind{};
    } pending;
    vk_frame::Storage storage;
    bool hasPending = false, loggedPass = false, loggedDeclined = false, loggedSkip = false,
         loggedDropped = false; // once per level
    // Loading views (no play number) since the level began, reported once at
    // the first play frame.
    uint32_t preplaySubmitted = 0, preplayDropped = 0;
    std::map<std::string, uint32_t> preplayTokens;
    bool loggedPreplay = false;
    std::string rejected = "none";
    int rejectedOrdinal = -1;

    // Run-time conditions the interactive preview draws without: frames it happened in, last of them.
    std::map<std::string, std::pair<uint32_t, uint32_t>> notDrawn;

    vk_refused::Gate gate;
    bool droppedView = false, lateDrop = false;
    uint32_t droppedMainFrame = UINT32_MAX; // device frame whose main view the preview dropped
    vk_refused::ChangeLog dropRows, filterRow;

    // A name that is on: true refuses the view (replay). The interactive preview goes on;
    // drops marks a view it must not draw.
    bool refuseCondition(const char* name, bool drops = false)
    {
        if (gate.refuse(name, drops))
            return true;
        auto& [frames, last] = notDrawn[name];
        if (!frames || last != Device.dwFrame)
        {
            ++frames;
            last = Device.dwFrame;
        }
        return false;
    }

    // R4 effects N7 does not draw (N7_DISPLAY_FORMAT.md), each tested where R4 tests it.
    // nullptr: none is on.
    // play: the view's play number, for the scope line of a replay.
    const char* refusedSetting(bool pip, uint32_t play)
    {
        const auto ext = [](auto flag) { return ps_r2_ls_flags_ext.test(flag) != 0; };
        const auto on = [](auto flag) { return ps_r2_ls_flags.test(flag) != 0; };
        if (g_pGamePersistent && !fis_zero(g_pGamePersistent->Environment().wetness_factor) && refuseCondition("wetness"))
            return "wetness";
        // HUD rain drops dry off after the rain stops; the Vulkan HUD materials draw dry only.
        if (ps_ssfx_hud_drops_1.y > 0.f && refuseCondition("hud_rain_drops"))
            return "hud_rain_drops";
        const auto& dof = shader_exports.get_dof_params();
        if ((!fis_zero(dof.x) || !fis_zero(dof.y) || !fis_zero(dof.z) || !fis_zero(dof.w)) && refuseCondition("depth_of_field"))
            return "depth_of_field";
        if ((!fis_zero(ps_ssfx_lut.x)) && refuseCondition("ssfx_lut"))
            return "ssfx_lut";
        if ((ext(R2FLAGEXT_VISOR_REFL_CONTROL) && ext(R2FLAGEXT_VISOR_REFL)) && refuseCondition("visor"))
            return "visor";
        if ((ext(R2FLAGEXT_MASK_CONTROL) && ext(R2FLAGEXT_MASK)) && refuseCondition("gas_mask"))
            return "gas_mask";
        if ((ps_pnv_mode == 1) && refuseCondition("night_vision"))
            return "night_vision";
        if ((ps_pnv_mode == 2 || ps_pnv_mode == 3) && refuseCondition("heat_vision"))
            return "heat_vision";
        // The preview reports it only when R4 would draw it (both bits).
        if (ext(R2FLAGEXT_RAIN_DROPS) && (!level_interactive::enabled() || ext(R2FLAGEXT_RAIN_DROPS_CONTROL)) &&
            refuseCondition("rain_drops"))
            return "rain_drops";
        if ((ext(R2FLAGEXT_MOTION_BLUR)) && refuseCondition("motion_blur"))
            return "motion_blur";
        if ((on(R2FLAG_SSFX_SKY_DEBANDING)) && refuseCondition("sky_debanding"))
            return "sky_debanding";
        if ((on(R2FLAG_SSFX_INDIRECT_LIGHT)) && refuseCondition("indirect_light"))
            return "indirect_light";
        if (const char* name = vk_refused::terrainRefusal(ext(R2FLAGEXT_TERRAIN_PARALLAX),
                vk_refused::terrainHighLoaded, [&](const char* n, bool drops) { return refuseCondition(n, drops); }))
            return name;
        const CRenderTarget* target = RImplementation.Target;
        if (target && target->u_need_CM() && refuseCondition("color_map"))
            return "color_map";
        if ((ext(R2FLAGEXT_LENS_FLARE) && r_lens_flare_mode == old_style_flare) && refuseCondition("old_style_flare"))
            return "old_style_flare";
        // accum_spot draws a lamp flare for each of these.
        if (ext(R2FLAGEXT_LENS_FLARE))
        {
            bool lampFlare = false;
            const light_Package& lights = RImplementation.Lights.package;
            for (const auto* list : {&lights.v_spot, &lights.v_shadowed})
                for (const light* L : *list)
                    lampFlare = lampFlare || (L->flags.bFlare && L->flags.type != IRender_Light::POINT);
            if (lampFlare && refuseCondition("lamp_flares"))
                return "lamp_flares";
        }
        // render_phase_sun.cpp:373: grass in the sun shadow maps, which the collector does not read.
        if ((on(R2FLAG_SUN_DETAILS) && !Device.dwPrecacheFrame) && refuseCondition("sun_details"))
            return "sun_details";
        // accum_volumetric: each shadowed light that is marked volumetric.
        if (on(R2FLAG_VOLUMETRIC_LIGHTS))
        {
            for (const light* L : RImplementation.Lights.package.v_shadowed)
                if (L->flags.bVolumetric)
                {
                    if (refuseCondition("volumetric_lights"))
                        return "volumetric_lights";
                    break;
                }
        }
        // phase_combine draws the 3D item UI for the main view.
        if (!pip && g_hud && g_hud->RenderActiveItemUIQuery() && refuseCondition("item_ui"))
            return "item_ui";
        // accum_direct_volumetric: the volumetric sun shafts.
        if ((!pip && ps_r_sun_shafts && (ps_r_sunshafts_mode & SS_VOLUMETRIC)) && refuseCondition("sunshafts_volumetric"))
            return "sunshafts_volumetric";
        if (g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv)
        {
            CEnvironment& environment = g_pGamePersistent->Environment();
            const float density = environment.CurrentEnv->rain_density;
            if (density > 0.f && refuseCondition("rain"))
                return "rain";
            if (environment.eff_Thunderbolt && environment.eff_Thunderbolt->Active() && refuseCondition("thunderbolt"))
                return "thunderbolt";
            // render_rain::init()'s test.
            const float rain = ps_ssfx_gloss_method == 0 ? density : environment.wetness_factor;
            if (on(R3FLAG_DYN_WET_SURF) && !fis_zero(rain, EPS_L) && refuseCondition("wet_surfaces"))
                return "wet_surfaces";
        }
        if (g_pGameLevel && g_pGameLevel->Draws3DPda() && refuseCondition("pda_3d"))
            return "pda_3d";
        // The preview draws without the lens: one NOT DRAWN name for it.
        if (!pip && level_interactive::enabled() && (level_scope_lens::hud || level_scope_lens::distort))
            refuseCondition("scope_lens");
        if (!pip)
        {
            R_dsgraph_structure& graph = RImplementation.get_imm_context();
            if (graph.PortalTraverser.faded_count() && refuseCondition("faded_portals"))
                return "faded_portals";
            // Scopes are outside N7. A replay goes on: the scorer refuses the
            // log only if a scored frame has this line.
            if (!graph.mapScopeHUDSorted.empty())
            {
                if (level_interactive::enabled())
                    refuseCondition("scope");
                else if (play != level_live::kUnavailablePlay)
                    Msg("R5VK collect NOT DRAWN scope play=%u", play);
            }
        }
        if (ps_r_pp_aa_mode && refuseCondition("anti_aliasing"))
            return "anti_aliasing";
        if ((ps_r_ao_quality) && refuseCondition("ambient_occlusion"))
            return "ambient_occlusion";
        if ((on(R2FLAGEXT_SSFX_SHADOWS)) && refuseCondition("ssfx_shadows"))
            return "ssfx_shadows";
        if ((on(R2FLAGEXT_SSFX_SSS)) && refuseCondition("ssfx_sss"))
            return "ssfx_sss";
        if ((RImplementation.levelFogVolumes && on(R3FLAG_VOLUMETRIC_SMOKE)) && refuseCondition("volumetric_smoke"))
            return "volumetric_smoke";
        // The only shafts N7 has are the OGSE ones.
        if ((!pip && ps_r_sun_shafts && (ps_r_sunshafts_mode & SS_SS_MASK) == SS_SS_MANOWAR) && refuseCondition("sunshafts_manowar"))
            return "sunshafts_manowar";
        // Not refused: the frame is drawn with the old filtering until the level is reloaded.
        // Its own memory: the 64 distinct names of the other lines cannot silence it.
        std::string filterLine;
        if (vk_not_drawn::filterWarning(
                filterRow, filterAniso, filterBias, ps_r__tf_Anisotropic, ps_r__tf_Mipbias, filterLine))
            Msg("%s", filterLine.c_str());
        // The module resolves submitFrame frames with R4's height fog and does
        // not read View::heightFog yet.
        if (!on(R2FLAG_SSFX_HEIGHT_FOG) && refuseCondition("height_fog_off"))
            return "height_fog_off";
        return nullptr;
    }

    // Priority-1 dynamic meshes: R4 draws them in render_forward, the module only the particle
    // effects of pass 0. A log line, not a refusal: on a change, and on every capture frame.
    using DynamicForward = std::map<std::string, uint32_t>; // shader -> meshes
    DynamicForward dynamicForward, dynamicForwardPass;

    void reportDynamicForward(bool captured, uint32_t play)
    {
        R_dsgraph_structure& graph = RImplementation.get_imm_context();
        DynamicForward first, above;
        for (u32 pass = 0; pass < SHADER_PASSES_MAX; ++pass)
            for (const auto& [key, value] : graph.mapMatrixPasses[1][pass])
            {
                if (!value.items)
                    continue;
                uint32_t count = 0;
                for (const auto& item : *value.items)
                    count += pass || (item.pVisual && item.pVisual->Type != MT_PARTICLE_EFFECT);
                if (!count)
                    continue;
                (pass ? above : first)[key && key->ps ? key->ps->cName.c_str() : "-"] += count;
            }
        const auto report = [&](const char* name, DynamicForward& now, DynamicForward& last) {
            if (captured || now != last)
                for (const auto& [shader, count] : now)
                    Msg("R5VK collect NOT DRAWN %s play=%u count=%u shader=%.64s", name, play, count, shader.c_str());
            last.swap(now);
        };
        report("dynamic_forward", first, dynamicForward);
        report("dynamic_forward_pass", above, dynamicForwardPass);
    }

    void reportNotDrawn()
    {
        for (const auto& [name, count] : notDrawn)
            Msg("R5VK collect NOT DRAWN %s frames=%u", name.c_str(), count.first);
        notDrawn.clear();
    }

    bool reject(const std::string& token, int ordinal = -1)
    {
        rejected = token;
        rejectedOrdinal = ordinal;
        // A view before play has no frame to judge; outside a comparison run it is dropped, not fatal.
        const bool comparison = ImmersionReplay::ReferenceActive();
        const bool fatal = !vk_collect::dropPlay(pending.view.play, comparison) && !vk_collect::resizeDrop(token, comparison);
        if (fatal || !level_interactive::enabled() || dropRows.changed(token))
            Msg("R5VK collect validate result=FAIL dev=%u play=%u token=%s ordinal=%d fatal=%u", pending.view.frame,
                pending.view.play, token.c_str(), ordinal, fatal ? 1u : 0u);
        if (!fatal)
            noteDroppedView();
        if (!fatal && pending.view.play == level_live::kUnavailablePlay)
            dropPreplay(token);
        droppedView = !fatal;
        releaseView();
        return !fatal;
    }

    // The preview's own drop: no picture for this view, and the game goes on.
    bool dropView(const std::string& token)
    {
        rejected = token;
        rejectedOrdinal = -1;
        if (dropRows.changed(token))
            Msg("R5VK collect validate result=FAIL dev=%u play=%u token=%s ordinal=-1 fatal=0", pending.view.frame,
                pending.view.play, token.c_str());
        noteDroppedView();
        if (pending.view.play == level_live::kUnavailablePlay)
            dropPreplay(token);
        droppedView = true;
        releaseView();
        return true;
    }

    // The borrowed data of a view that is done: the weather images it holds would
    // otherwise count against the cache until the next view replaces it.
    void releaseView()
    {
        storage.reset();
        pending.view.weather = {};
    }

    void noteDroppedView()
    {
        if (!pending.view.pip)
            droppedMainFrame = pending.view.frame;
    }

    // Interactive play: a dropped view still shows the game UI, over black, so the player
    // can open the menu and undo the setting. The module draws it as a menu frame.
    void presentUiOverBlack(const vk_flat::CollectedUi& ui)
    {
        if (!level_interactive::enabled() || ImmersionReplay::ReferenceActive() || !vk_game::api->flatFrame)
            return;
        vk_game::FlatFrame frame = ui.flat;
        frame.menu = true;
        vk_game::FlatResult result{};
        if (!vk_game::api->flatFrame(nullptr, &frame, &result))
        {
            Msg("! R5VK collect dropped view UI failed dev=%u", frame.deviceFrame);
            vk_game::failed = true;
        }
    }

    void noteSkippedFrame(const std::string& token)
    {
        const bool comparison = ImmersionReplay::ReferenceActive();
        const vk_collect::SkippedFrame kind = vk_collect::skippedFrame(pending.view.play, comparison);
        if (kind == vk_collect::SkippedFrame::lateDrop)
        {
            noteLateDrop();
            if (!level_interactive::enabled() || dropRows.changed(token))
                Msg("R5VK collect submit skipped dev=%u play=%u token=%.64s", pending.view.frame, pending.view.play,
                    token.c_str());
            return;
        }
        Msg("R5VK collect submit skipped dev=%u play=%u token=%.64s", pending.view.frame, pending.view.play,
            token.c_str());
        if (kind == vk_collect::SkippedFrame::preplay)
            dropPreplay(token);
        else
        {
            // The reference replay has lost a frame it cannot make up: end it, as a failed harvest does.
            Msg("! R5VK collect submit result=FAIL play=%u token=skipped_play_frame fatal=1", pending.view.play);
            TerminateProcess(GetCurrentProcess(), 3);
        }
    }

    // A view taken by submit() and then not presented. A replay keeps its history as before.
    void noteLateDrop()
    {
        if (!ImmersionReplay::ReferenceActive())
            lateDrop = true;
    }

    bool dropped() const override { return droppedView; }
    bool takeLateDrop() override { return std::exchange(lateDrop, false); }

    void dropPreplay(const std::string& token)
    {
        ++preplayDropped;
        ++preplayTokens[token];
    }

    void reportPreplay()
    {
        Msg("R5VK collect preplay submitted=%u dropped=%u tokens=%zu", preplaySubmitted, preplayDropped,
            preplayTokens.size());
        for (const auto& [token, count] : preplayTokens)
            Msg("R5VK collect preplay token=%s count=%u", token.c_str(), count);
        loggedPreplay = true;
    }

    bool validate(uint32_t& ordinal, std::string& token) const
    {
        vk_frame::Result result{};
        result.bytes = sizeof(result);
        if (vk_frame::validate(pending.frame, resident(), result))
            return true;
        ordinal = result.ordinal;
        token = std::string(result.token) + " view=" + std::to_string(result.view) +
            " section=" + std::to_string(result.section);
        return false;
    }

    // OGSR_VK_DROP_CASTER=<0-2>: the removed-caster control, on captured views only.
    // An environment variable, because the command line is close to its 511 byte limit.
    void applyControl()
    {
        // <cascade>[:offview|:cutout|:visual=<n>|:tree=<visual>]
        char value[16]{};
        const DWORD length = GetEnvironmentVariableA("OGSR_VK_DROP_CASTER", value, sizeof(value));
        if (!length || length >= sizeof(value) || pending.view.directory.empty() || !pending.view.shadows.active)
            return;
        const uint32_t cascade = static_cast<uint32_t>(value[0] - '0');
        level_shadow::Static dropped{};
        const bool ok = cascade < 3u && vk_collect::dropCaster(
            pending.view.shadows.cascades[cascade], pending.view, vk_collect::dropKind(value + 1), dropped,
            vk_collect::dropVisual(value + 1));
        Msg("R5VK collect control drop_caster cascade=%u kind=%s applied=%u ordinal=%u visual=%u", cascade,
            value + 1, ok ? 1u : 0u, dropped.ordinal, dropped.visual);
    }

    bool buildScene()
    {
        const level_view::View& view = pending.view;
        pending.batches.clear();
        pending.rigid.clear();
        pending.skin.clear();
        pending.hands.clear();
        if ((view.rigid.active && !vk_rigid::marshal(view.rigid, pending.rigid)) ||
            (view.skin.active && !vk_skin::marshal(view.skin, pending.skin)) ||
            (view.hands.active && !vk_skin::marshal(view.hands, pending.hands)))
            return false;
        for (const level_view::TreeBatch& tree : view.trees)
            pending.batches.push_back(
                {tree.ordinal, tree.lod, tree.instances.data(), static_cast<uint32_t>(tree.instances.size())});

        vk_game::FlatScene& scene = pending.scene;
        scene = {};
        scene.generation = view.lighting.generation;
        scene.vp = view.viewProjection;
        scene.draws = view.draws.data();
        scene.count = static_cast<uint32_t>(view.draws.size());
        // A captured view sends its play number: the module samples it.
        scene.capturePlay = view.directory.empty() ? -1 : static_cast<int32_t>(view.play);
        scene.batches = pending.batches.data();
        scene.batchCount = static_cast<uint32_t>(pending.batches.size());
        scene.atmosphere = &view.atmosphere;
        if (view.rigid.active)
        {
            scene.rigid = vk_rigid::rigidPointer(pending.rigid);
            scene.rigidCount = static_cast<uint32_t>(pending.rigid.size());
        }
        if (view.skin.active)
        {
            scene.skin = vk_skin::skinPointer(pending.skin);
            scene.skinCount = static_cast<uint32_t>(pending.skin.size());
        }
        if (view.hands.active)
        {
            scene.hands = vk_skin::skinPointer(pending.hands);
            scene.handCount = static_cast<uint32_t>(pending.hands.size());
            scene.handsProjection = view.handsProjection;
        }
        return true;
    }

    void report(const vk_game::FlatFrame* ui)
    {
        const vk_frame::SunShadows* sun = pending.packed.sun;
        uint32_t casters[3]{};
        for (uint32_t c = 0; sun && c < 3u; ++c)
        {
            const vk_frame::CasterGraph& g = sun->cascades[c];
            casters[c] = g.staticCount + g.treeCount + g.modelCount;
        }
        Msg("R5VK collect validate result=PASS dev=%u play=%u draws=%u sun_casters=%u/%u/%u sections=0x%x ui_draws=%d",
            pending.view.frame, pending.view.play, pending.scene.count, casters[0], casters[1], casters[2],
            pending.packed.sections, ui ? static_cast<int>(ui->count) : -1);
        Msg("R5VK collect no_device d3d11_device=%u d3d12core_loaded=%u no_legacy=%u", HW.pDevice ? 1u : 0u,
            GetModuleHandleW(L"d3d12core.dll") ? 1u : 0u, HW.noLegacy ? 1u : 0u);
        const vk_collect::StaticCounts counts = vk_collect::staticCounts(pending.view, pending.extra);
        Msg("R5VK collect static play=%u cutout_tree=%u cutout_static=%u wind=%u", pending.view.play, counts.cutoutTree,
            counts.cutoutStatic, counts.wind);
        loggedPass = true;
    }

    void clear()
    {
        reportNotDrawn();
        hasPending = false;
        releaseView();
        for (auto& set : sets)
            set = {};
        buffers = {};
        textureCount = textureUploaded = 0;
        filterAniso = 0;
        moduleHasLevel = false;
        loggedDropped = false;
        preplaySubmitted = preplayDropped = 0;
        preplayTokens.clear();
        dynamicForward.clear(); // the next level reports again
        dynamicForwardPass.clear();
        loggedPreplay = false;
    }

public:
    vk_frame::Resident resident() const
    {
        return {buffers.worldGeneration, textureCount, Device.dwWidth, Device.dwHeight, buffers.bytes ? &buffers : nullptr};
    }

    bool collecting() const override { return g_level_collect; }
    bool catalogUploads() const override { return g_level_collect; }

    bool levelBegin() override
    {
        vk_refused::terrainHighLoaded = false;
        filterRow.clear();
        level_flare_bridge::detail::lookups().forgetFailures();
        clear();
        ++generation;
        return true;
    }

    bool levelBuffer(bool alternate, bool index, uint32_t id, const void* data, uint32_t bytes, uint64_t& verifiedHash) override
    {
        Set& set = sets[alternate];
        auto& list = index ? set.indexBytes : set.vertexBytes;
        if (id != list.size() || (bytes && !data) || (index && bytes % 2u))
            return false;
        const auto* begin = static_cast<const uint8_t*>(data);
        list.emplace_back(begin, begin + bytes);
        verifiedHash = level_catalog::Fnv1a64::hashBytes(list.back().data(), bytes);
        return true;
    }

    bool levelEnd() override
    {
        const auto& cat = level_catalog::instance();
        for (uint32_t s = 0; s < 2; ++s)
        {
            Set& set = sets[s];
            const auto& metas = s ? cat.alternateVBs : cat.normalVBs;
            if (metas.size() != set.vertexBytes.size())
                return false;
            for (size_t i = 0; i < metas.size(); ++i)
                set.vertices.push_back({set.vertexBytes[i].data(), metas[i].layout.vertexCount, metas[i].layout.stride});
            for (const auto& bytes : set.indexBytes)
                set.indices.push_back({reinterpret_cast<const uint16_t*>(bytes.data()), static_cast<uint32_t>(bytes.size() / 2u)});
            buffers.sets[s] = {set.vertices.data(), set.indices.data(), static_cast<uint32_t>(set.vertices.size()),
                static_cast<uint32_t>(set.indices.size())};
        }
        buffers.bytes = sizeof(buffers);
        buffers.worldGeneration = generation;
        if (!vk_game::api || !vk_game::api->uploadLevel)
            return false;
        moduleHasLevel = vk_game::api->uploadLevel(&buffers);
        Msg("R5VK collect level generation=%u vb=%u+%u ib=%u+%u module=%u", generation, buffers.sets[0].vbCount,
            buffers.sets[1].vbCount, buffers.sets[0].ibCount, buffers.sets[1].ibCount, moduleHasLevel ? 1u : 0u);
        // The module copies on upload and the frame check reads no data.
        for (auto& set : sets)
        {
            for (auto& source : set.vertices)
                source.data = nullptr;
            for (auto& source : set.indices)
                source.data = nullptr;
            set.vertexBytes = {};
            set.indexBytes = {};
        }
        return true;
    }

    bool levelUnload() override
    {
        const bool ok = !moduleHasLevel || (vk_game::api && vk_game::api->unloadWorld(generation));
        vk_refused::terrainHighLoaded = false;
        filterRow.clear();
        clear();
        return ok;
    }

    bool textureBegin(uint32_t count, const level_texture::Sampler& sampler) override
    {
        textureCount = count;
        textureUploaded = 0;
        filterAniso = sampler.anisotropy;
        filterBias = sampler.mipBias;
        return !moduleHasLevel || vk_game::api->textureBegin(generation, count, sampler.anisotropy, sampler.mipBias);
    }

    // verifiedHash stays 0 when nothing was uploaded.
    bool textureUpload(const level_texture::Image& image, uint64_t& verifiedHash) override
    {
        verifiedHash = 0;
        if (image.id >= textureCount)
            return false;
        if (moduleHasLevel && !vk_game::api->textureUpload(generation, image.id, image.width, image.height,
                static_cast<uint32_t>(image.format), image.mips.data(), static_cast<uint32_t>(image.mips.size()), &verifiedHash))
            return false;
        ++textureUploaded;
        return true;
    }

    bool textureEnd() override
    {
        if (textureUploaded != textureCount)
            return false;
        if (!moduleHasLevel)
            return true;
        if (!vk_game::api->textureEnd(generation))
            return false;
        const auto& bindings = level_surface::instance().materials;
        if (bindings.empty())
            return true;
        std::vector<uint32_t> uvOffsets;
        for (const auto& meta : level_catalog::instance().normalVBs)
            uvOffsets.push_back(vk_surface::canonicalTreeLayout(meta.layout) ? vk_game::treeLayout : vk_surface::canonicalUvOffset(meta.layout));
        return vk_game::api->surfaceBegin(generation, bindings.data(), static_cast<uint32_t>(bindings.size()),
            uvOffsets.data(), static_cast<uint32_t>(uvOffsets.size()));
    }

    void finishSettings(bool pip, bool terrainOnly = false)
    {
        gate.finish(pip, [](const char* name, bool appeared) {
            Msg("R5VK collect %s %s", appeared ? "NOT DRAWN" : "DRAWN AGAIN", name);
            if (appeared && std::string_view(name) == "terrain_parallax_reload")
                Msg("R5VK collect reload the level: its terrain shaders are still built for parallax");
        }, terrainOnly);
    }

    // No scene packet exists yet. The ordinary drop path records the device
    // frame so flush can still draw the HUD and the player can use the menu.
    void refuseLoadedTerrain(bool pip, uint32_t play)
    {
        hasPending = false;
        droppedView = false;
        pending.view.frame = Device.dwFrame;
        pending.view.pip = pip;
        pending.view.play = play;
        if (play == level_live::kUnavailablePlay)
            ++preplaySubmitted;
        const char* name = vk_refused::terrainSetting(ps_r2_ls_flags_ext.test(R2FLAGEXT_TERRAIN_PARALLAX) != 0, true);
        gate.begin(level_interactive::enabled() && !ImmersionReplay::ReferenceActive());
        if (refuseCondition(name, true))
        {
            if (reject(name))
                Msg("! R5VK strict terrain refusal before play, stopping: %s", name);
            vk_game::failed = true;
            return;
        }
        finishSettings(pip, true);
        dropView(name);
    }

    // Packs and checks the view now, so a bad view is rejected in the collector;
    // flush() adds the UI and submits.
    bool submit(const level_view::View& source) override
    {
        hasPending = false;
        droppedView = false;
        if (!source.deferred)
        {
            // The boot view carries no deferred packet.
            if (!loggedSkip)
                Msg("R5VK collect skip_not_deferred dev=%u", source.frame);
            loggedSkip = true;
            return true;
        }
        pending.view = source;
        if (source.play == level_live::kUnavailablePlay)
            ++preplaySubmitted;
        else if (!loggedPreplay)
            reportPreplay();
        if (!source.pip)
            reportDynamicForward(!source.directory.empty(), source.play);
        gate.begin(level_interactive::enabled());
        if (const char* setting = refusedSetting(source.pip, source.play))
            return reject(setting);
        finishSettings(source.pip);
        if (const char* drop = gate.dropName())
            return dropView(drop);
        applyControl();
        if (!buildScene())
            return reject("marshal_failed");
        const char* hemiError = nullptr;
        if (!vk_deferred::resolveHemi(pending.scene, textureCount, pending.hemi, hemiError))
            return reject(hemiError ? hemiError : "hemi_failed");
        const auto surface = [](const level_view::Draw& draw) -> const level_surface::Binding* {
            const level_surface::Binding* binding = nullptr;
            uint32_t uvOffset = 0;
            return level_surface::resolve(draw, binding, uvOffset) ? binding : nullptr;
        };
        if (!vk_collect::staticExtra(pending.view, surface, pending.extra))
            return reject("static_extra_failed");
        // After the per-material resolves above, which know only the level's own materials.
        level_surface_anim::select(level_surface::instance().animated, Device.dwTimeContinual, pending.view.draws,
            pending.hemi, pending.view.staticGloss);

        const vk_frame::Input input{pending.view, pending.hemi, pending.extra, pending.scene,
            {level_catalog::instance(), level_texture::instance()}, 0, buffers.worldGeneration, textureCount,
            pending.view.frame, nullptr, &vk_frame::checkSources, Device.dwTimeContinual};
        std::string error;
        const vk_frame::Frame* frame = storage.pack(input, error);
        if (!frame)
            return reject(error);
        pending.frame = *frame;
        pending.packed = frame->views[0];
        if (pending.view.inactiveSunWind)
        {
            pending.wind = vk_collect::frameWind(*pending.view.inactiveSunWind);
            pending.packed.wind = &pending.wind;
        }
        pending.packed.sections = vk_collect::armedSections(pending.packed);
        pending.frame.views = &pending.packed;
        uint32_t ordinal = 0;
        std::string token;
        if (!validate(ordinal, token))
            return reject(token, static_cast<int>(ordinal));
        hasPending = true;
        return true;
    }

    void rejectInfo(const char** guard, int* ordinal, long* hr) override
    {
        *guard = rejected.c_str();
        *ordinal = rejectedOrdinal;
        *hr = 0;
    }

    void flush()
    {
        // The game UI capture of this device frame closes here even without a
        // view, or the next frame finds it still open.
        vk_flat::CollectedUi ui;
        const bool hasUi = vk_flat::takeCollected(ui);
        if (!hasPending || vk_game::failed)
        {
            hasPending = false;
            releaseView();
            if (hasUi && !vk_game::failed && droppedMainFrame == Device.dwFrame)
                presentUiOverBlack(ui);
            return;
        }
        hasPending = false;
        if (pending.view.frame != Device.dwFrame)
        {
            noteLateDrop();
            releaseView();
            return;
        }
        pending.frame.ui = hasUi ? &ui.flat : nullptr;
        uint32_t ordinal = 0;
        std::string token;
        if (!validate(ordinal, token))
        {
            if (!reject(token, static_cast<int>(ordinal)))
                vk_game::failed = true;
            noteLateDrop();
            if (hasUi && !vk_game::failed)
                presentUiOverBlack(ui);
            return;
        }
        // The full frame is checked and captured; the module gets what it draws.
        const uint32_t dropped = pending.packed.sections & ~vk_collect::submittedSections;
        if (dropped && !loggedDropped)
        {
            Msg("R5VK collect submit dropped_sections=0x%x", dropped);
            loggedDropped = true;
        }
        // Evidence for comparison runs: which sections each frame before play carries.
        if (pending.view.play == level_live::kUnavailablePlay && ImmersionReplay::ReferenceActive())
            Msg("R5VK collect preplay view dev=%u precache=%u sections=0x%x", pending.view.frame, Device.dwPrecacheFrame,
                pending.packed.sections);
        const bool captured = !pending.view.directory.empty();
        if (captured || !loggedPass)
            report(pending.frame.ui);
        if (captured)
        {
            const bool written = vk_collect::writeSunCapture(pending.frame, pending.view.directory);
            // The camera the module rasterizes with; the V3 scorer compares it with R4's.
            FILE* matrix = nullptr;
            if (!_wfopen_s(&matrix, (pending.view.directory + L"\\main.vp").c_str(), L"wb") && matrix)
            {
                std::fwrite(pending.view.viewProjection, sizeof(float), 16, matrix);
                std::fclose(matrix);
            }
            // The wind the module gets; the V4 launcher compares it with R4's.
            if (const vk_frame::Wind* w = pending.packed.wind)
                Msg("R5VK collect wind play=%u v=%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g", pending.view.play,
                    w->direction, w->velocity, w->anim[0], w->anim[1], w->anim[2], w->setup[0], w->setup[1],
                    w->setup[2], w->setup[3]);
            const bool lights = vk_collect::writeLightCapture(pending.frame, pending.view.directory);
            Msg("R5VK collect capture play=%u sun=%u written=%u lights=%u dropped_sections=0x%x", pending.view.play,
                pending.packed.sun ? 1u : 0u, written ? 1u : 0u, lights ? 1u : 0u, dropped);
            Msg("R5VK lens play=%u hud_lens=%u distort_lens=%u", pending.view.play, level_scope_lens::hud,
                level_scope_lens::distort);
            Msg("R5VK hudparts play=%u parts=%s", pending.view.play, pipdlssg::hudPartsField(level_hud_parts::collected));
        }

        const vk_frame::View drawn = vk_collect::submittedView(pending.packed);
        // What the module is given; its "R5VK sections recorded" line follows from submitFrame.
        if (captured)
            Msg("R5VK collect sent play=%u wallmarks=%u emissive=%u equipment=%u grass=%u lods=%u", pending.view.play,
                drawn.wallmarks ? drawn.wallmarks->count : 0u, drawn.emissive ? drawn.emissive->count : 0u,
                drawn.equipment ? drawn.equipment->count : 0u, drawn.meadow ? drawn.meadow->grassCount : 0u,
                drawn.meadow ? drawn.meadow->lodCount : 0u);
        // Which wallmarks those are, by texture.
        if (captured && drawn.wallmarks)
        {
            std::map<std::string, uint32_t> names;
            const auto& catalog = level_texture::instance().names;
            for (uint32_t i = 0; i < drawn.wallmarks->count; ++i)
            {
                const uint32_t image = drawn.wallmarks->draws[i].image;
                ++names[image < catalog.size() ? catalog[image] : std::string("?")];
            }
            for (const auto& [name, count] : names)
                Msg("R5VK collect wallmark play=%u name=%s draws=%u", pending.view.play, name.c_str(), count);
        }
        vk_frame::Frame submitted = pending.frame;
        submitted.views = &drawn;
        vk_frame::Result result{};
        result.bytes = sizeof(result);
        if (!vk_game::api->submitFrame(&submitted, &result))
        {
            noteLateDrop();
            // Without the module's level upload (V3a) nothing can be drawn.
            if (moduleHasLevel && vk_collect::dropSubmit(result.status, pending.view.play, ImmersionReplay::ReferenceActive()))
            {
                const std::string token(result.token, strnlen(result.token, sizeof(result.token)));
                dropPreplay(token);
                if (!level_interactive::enabled() || dropRows.changed(token))
                    Msg("R5VK collect submit dropped dev=%u play=%u token=%.64s fatal=0", pending.view.frame,
                        pending.view.play, result.token);
                if (hasUi)
                    presentUiOverBlack(ui);
            }
            else if (moduleHasLevel && result.status == static_cast<uint32_t>(vk_frame::Status::Rejected) &&
                vk_collect::resizeDrop({result.token, strnlen(result.token, sizeof(result.token))},
                    ImmersionReplay::ReferenceActive()))
            {
                Msg("R5VK collect submit dropped dev=%u play=%u token=%.64s fatal=0", pending.view.frame,
                    pending.view.play, result.token);
                if (hasUi)
                    presentUiOverBlack(ui);
            }
            else if (moduleHasLevel)
            {
                Msg("! R5VK collect submit failed dev=%u token=%.64s", pending.view.frame, result.token);
                vk_game::failed = true;
            }
            else if (!loggedDeclined)
            {
                Msg("R5VK collect submit declined drawing=off token=%.64s", result.token);
                loggedDeclined = true;
            }
        }
        else if (result.status == static_cast<uint32_t>(vk_frame::Status::Skipped))
            noteSkippedFrame({result.token, strnlen(result.token, sizeof(result.token))});
        else
            dropRows.clear();
        releaseView();
    }
};

VkLevelBackend backend;
} // namespace

void VkFlushCollectFrame()
{
    backend.flush();
    RImplementation.EndCollectFrame(); // every collect frame, also one without a view
}

void VkInstallLevelBackend() { level_backend::select(backend); }
void VkRefuseLoadedTerrain(bool pip, uint32_t play) { backend.refuseLoadedTerrain(pip, play); }
vk_frame::Resident VkLevelResident() { return backend.resident(); }
