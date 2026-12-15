// Native level lifetime and N3 diagnostic camera. GPT-6.3 Astra (Codex).
// N4.2 reduced static surfaces by Amazon Ergo 1.0 (Bedrock US),
// model ID us.amazon.ergo-1.0, provider amazon-bedrock, December 2026.
// N4.3 instanced foliage by Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0;
// provider: amazon-bedrock), 14 December 2026.
// N4.4 lit atmosphere submission by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0; amazon-bedrock).
// N5.2 in-process save reload lifecycle by Gemini 4 Hydrogen (Medium) (Antigravity), 14 December 2026.
// N6.1 -vk_rigid dynamic rigid submission by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.2 -vk_skin skinned submission after rigid (ABI 9 skinFrame) by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 -level_hands first-person submission after skin (ABI 10 handsFrame) by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 -level_ui flat game submission (ABI 11 flatFrame through vk_flat::submitNative) by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N7 M1 -level_light_inputs view cancel after the commit by Mistral Vibe (mistral-large-4-0), 14 December 2026;
// N7 M1 native CLight_DB load/unload and per-view package clear + sun update by Gemini 4 Hydrogen (Medium), 14 December 2026.
// N7.1 unload() no longer unloads CLight_DB a second time after a successful unloadVisibility() (partial-load cleanup kept)
// by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N7.1 fail-closed static gate check on missing catalog by Gemini 4 Hydrogen (Medium), 14 December 2026.
// N71StaticDraw scoped Vulkan r_dtex_paralax_range right after g_fSCREEN in frame() by Mistral Vibe (mistral-large-4-0), 14 December 2026.
// N71StaticDraw2 by Gemini 4 Hydrogen (Medium) (Google Antigravity), 14 December 2026: scope r_dtex_paralax_range to staticArmed() and fail closed via failStatic.
// N71Submit -level_deferred deferredFrame submission on all armed views (one receipt-gated handsFrame boot) by Mistral Vibe (mistral-large-4-0), 15 December 2026.
#pragma once
#include <limits>
#include <vector>

#include "../../Include/vk_static_draws.h"
#include "../../Include/vk_surface_draws.h"
#include "../../Include/level_foliage.h"
#include "../../Include/level_reader_catalog.h"
#include "../../Include/level_texture.h"
#include "../../Include/level_surface.h"
#include "../../Include/vk_tree_instances.h"
// A supplies this header; accept either the R4 directory or Include layout.
#if __has_include("vk_level_textures.h")
#include "vk_level_textures.h"
#else
#include "../../Include/vk_level_textures.h"
#endif
#include "../../xr_3da/vk_startup.h"
#include "../../Include/cordon_camera.h"
#include "../xrRender/FLOD.h"
#include "cordon_live.h"
#include "cordon_rigid.h"
#include "cordon_skin.h"
#include "cordon_hands.h"
#include "cordon_model.h" // [N71Submit] committed model/weather/Direct for the deferred packet
#include "vk_flat_bridge.h"
#include "vk_lighting_bridge.h"
#include "../../Include/vk_deferred_packet.h" // [N71Submit] ABI 12 packet + PacketStorage owner
#include "../../xr_3da/x_ray.h"
#include "../../xr_3da/IGame_Persistent.h"

// N4.1 engine-side sink for the opted-in -vk_textures stream. The DLL sees
// only generation-checked primitives and borrowed Mip data; no STL container
// crosses the module boundary. Amazon Ergo 1.0 (Bedrock US), December 2026.
namespace vk_world_texture
{
class Sink
{
    uint32_t generation;
    uint32_t expected = 0;
    uint32_t uploaded = 0;
    bool begun = false;
    bool ended = false;

public:
    static constexpr bool nativePath = true;

    explicit Sink(uint32_t generation_) : generation(generation_) {}

    bool begin(uint32_t count, const level_texture::Sampler& sampler)
    {
        if (begun || ended || !vk_game::api || !vk_game::api->textureBegin) return false;
        begun = true;
        expected = count;
        return vk_game::api->textureBegin(generation, count, sampler.anisotropy, sampler.mipBias);
    }

    bool upload(const level_texture::Image& image, uint64_t& verifiedHash)
    {
        verifiedHash = 0;
        if (!begun || ended || !vk_game::api || !vk_game::api->textureUpload) return false;
        if (image.id >= expected || image.mips.empty() || image.mips.size() > 16u) return false;
        uint64_t sourceBytes = 0, sourceHash = 0;
        if (!level_texture::inspect(image, sourceBytes, sourceHash) || !sourceBytes) return false;
        uint64_t verified = 0;
        if (!vk_game::api->textureUpload(generation, image.id, image.width, image.height,
            static_cast<uint32_t>(image.format), image.mips.data(),
            static_cast<uint32_t>(image.mips.size()), &verified))
            return false;
        if (verified != sourceHash) return false;
        verifiedHash = verified;
        ++uploaded;
        return true;
    }

    bool end()
    {
        if (!begun || ended || uploaded != expected || !vk_game::api || !vk_game::api->textureEnd) return false;
        if (!vk_game::api->textureEnd(generation)) return false;
        ended = true;
        return true;
    }

    bool complete() const { return begun && ended && uploaded == expected; }

    // Native textures are owned by the DLL; failure/unload cleanup goes
    // through vk_level_textures::unload() and the generation-checked world.
    void reset() {}
};
}

class VkLevelWorld
{
    uint32_t lastGeneration = 0;
    uint32_t resident = 0;
    level_reader::Level level;
    // N4.3 dense per-visual tree payloads from the original packed `level`
    // bytes. Kept outside cordon_live::scene so visibility setup/reload cannot
    // invalidate the borrowed instances used by treeFrame.
    std::vector<level_view::TreeInstance> treeInstances;
    bool visibilityLoaded = false;
    bool reloading = false;
    bool catalogLoaded = false;
    bool surfaceBegun = false;
    // [N71Submit] reusable owner of the one packed deferred packet. It is
    // reset after ANY submission attempt, before the borrowed vectors of the
    // frame go out of scope, so no stale borrow survives a frame.
    vk_deferred::PacketStorage deferredPacket;
    bool submittingDeferred = false; // [N71Submit] engine reentrancy guard

    // Keep the normal five level progress stages and refresh between long
    // CPU operations. The loading UI advances the engine clock used by HOM.
    void progress(const char* title = nullptr) const
    {
        if (!vk_game::live || reloading) return;
        if (title) g_pGamePersistent->LoadTitle(title);
        else pApp->LoadDraw();
    }

    // Let the existing CPU visibility graph consume N1 bounds and ordered
    // references. None of these nodes owns a shader, VB, IB or command list.
    // In surface mode the selected list is the reduced static/progressive set;
    // otherwise the exact N3 normal-only path is unchanged.
    bool loadVisibility(IReader& stream, const vk_static::Selection& selected,
                        const vk_surface::Selection* surface)
    {
        auto& renderer = RImplementation;
        auto& scene = cordon_live::scene;
        if (!renderer.Visuals.empty() || !scene.meshes.empty()) return false;
        progress("st_loading_spatial_db");
        scene.native = true;
        scene.surface = surface != nullptr;
        scene.foliage = vk_startup::options.foliage;
        scene.atmosphere = vk_startup::options.atmosphere;
        scene.ibCounts.clear();
        scene.ibCounts.reserve(level.normalIbs.size());
        for (const auto& ib : level.normalIbs)
            scene.ibCounts.push_back(ib.indexCount);
        scene.meshes.resize(level.visuals.size());

        if (surface)
        {
            for (const auto& entry : surface->entries)
            {
                if (entry.draw.visual >= scene.meshes.size()) return false;
                const level_reader::Visual& visual = level.visuals[entry.draw.visual];
                auto& m = scene.meshes[entry.draw.visual];
                m.draw = entry.draw;
                m.type = visual.type;
                if (visual.type == level_reader::kTypeTreeSt || visual.type == level_reader::kTypeTreePm)
                {
                    if (!scene.foliage || entry.draw.visual >= treeInstances.size()) return false;
                    m.tree = true;
                    m.treePm = visual.type == level_reader::kTypeTreePm;
                    m.progressive = m.treePm;
                    m.treeInstance = treeInstances[entry.draw.visual];
                }
                else
                {
                    m.progressive = visual.type == level_reader::kTypeProgressive;
                }
                if (m.progressive && entry.windows.empty()) return false;
                for (const auto& w : entry.windows)
                    m.windows.push_back({w.offset, w.vertices, w.triangles});
            }
        }
        else
        {
            for (const auto& d : selected.draws) scene.meshes[d.visual].draw = d;
        }

        for (const auto& visual : level.visuals)
        {
            dxRender_Visual* node;
            if (visual.type == MT_HIERRARHY || visual.type == MT_LOD)
            {
                auto* group = visual.type == MT_LOD ? xr_new<FLOD>() : xr_new<FHierrarhyVisual>();
                for (u32 child : visual.children) group->children.push_back(renderer.Visuals.at(child));
                node = group;
            }
            else
                node = xr_new<dxRender_Visual>();
            node->is_level_static = true;
            node->Type = visual.type;
            auto& vis = node->getVisData();
            vis.box.set(visual.boxMin[0], visual.boxMin[1], visual.boxMin[2], visual.boxMax[0], visual.boxMax[1], visual.boxMax[2]);
            vis.sphere.P.set(visual.sphereCenter[0], visual.sphereCenter[1], visual.sphereCenter[2]);
            vis.sphere.R = visual.sphereRadius;
            if (visual.type == MT_LOD)
            {
                // Same projected area correction as FLOD::Load, without billboard resources.
                Fvector3 size;
                vis.box.getradius(size);
                std::sort(&size.x, &size.x + 3);
                const float a = size.y, r = vis.sphere.R;
                const float area = 4.f * (0.5f * (r * r * asin(a / r) + a * _sqrt(r * r - a * a)));
                static_cast<FLOD*>(node)->lod_factor = area / (M_PI * r * r);
            }
            if (!surface && visual.type == MT_PROGRESSIVE)
            {
                const auto& g = visual.normal;
                const auto& ref = g.ref;
                const auto& vb = level.normalVbs.at(ref.vbId);
                if (vk_static::detail::hasFloat3Position0(vb))
                {
                    auto& m = scene.meshes[visual.id];
                    m.draw = {0, visual.id, visual.shaderId, ref.vbId, ref.ibId, vb.stride,
                        ref.vBase, ref.vCount, ref.iBase, ref.iCount};
                    for (const auto& w : g.windows) m.windows.push_back({w.offset, w.numVerts, w.numTris});
                }
            }
            renderer.Visuals.push_back(node);
            scene.ids.emplace(node, visual.id);
        }
        progress("st_loading_sectors_portals");
        renderer.LoadSectors(&stream);
        extern bool RESET_SECTORS_HACK;
        // [N7.2] An armed -level_light_inputs first load does not force the sector lookup
        // here: stock R4 LoadSectors leaves last_sector_id invalid and requests the lookup
        // only from CGamePersistent::OnFrame after precache, so both backends must share the
        // invalid-sector loading view. A reload (no precache request) and every unarmed mode
        // keep the forced lookup. Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
        if (vk_lighting::forceSectorLookupAtLoad(vk_lighting_bridge::armed(), reloading))
            RESET_SECTORS_HACK = true;
        progress();
        renderer.HOM.Load();
        if (vk_lighting_bridge::armed())
            renderer.LoadLights(&stream);
        visibilityLoaded = true;
        cordon_rigid::onLevelLoad(); // [N6.1] new generation, no continuity across levels
        return true;
    }

    void unloadVisibility()
    {
        auto& renderer = RImplementation;
        cordon_rigid::onLevelUnload(); // [N6.1] drop history, mesh cache and any open view
        if (vk_lighting_bridge::armed())
            renderer.Lights.Unload();
        renderer.HOM.Unload();
        xr_delete(renderer.rmPortals);
        renderer.last_sector_id = renderer.largest_sector_id = IRender_Sector::INVALID_SECTOR_ID;
        Device.vCameraPositionSaved.set(0, 0, 0);
        renderer.cleanup_contexts();
        for (auto& graph : renderer.contexts_pool) graph.unload();
        renderer.sector_portals_structure.unload();
        cordon_live::scene = {};
        for (auto*& node : renderer.Visuals)
        {
            // Children are non-owning links into the same flat table.
            if (node->Type == MT_HIERRARHY || node->Type == MT_LOD)
                static_cast<FHierrarhyVisual*>(node)->children.clear();
            xr_delete(node);
        }
        renderer.Visuals.clear();
        visibilityLoaded = false;
    }


    static bool readGeometry(const char* name, std::vector<uint8_t>& bytes)
    {
        IReader* reader = FS.r_open(fsgame::level, name);
        if (!reader)
            return false;
        const auto* data = static_cast<const uint8_t*>(reader->begin());
        if (data && reader->length())
            bytes.assign(data, data + reader->length());
        FS.r_close(reader);
        return !bytes.empty();
    }

    bool decode(IReader& stream, std::string& error)
    {
        const auto* data = static_cast<const uint8_t*>(stream.begin());
        std::vector<uint8_t> geom, geomx;
        treeInstances.clear();
        if (!data || !readGeometry("level.geom", geom) || !readGeometry("level.geomx", geomx))
        {
            error = "missing packed geometry";
            return false;
        }
        // The engine has already consumed the header. Borrow the complete level
        // without moving its cursor or closing the caller's reader.
        if (!level_reader::decode({data, data + stream.length()}, geom, geomx, level, error))
        {
            treeInstances.clear();
            return false;
        }
        if (vk_startup::options.foliage)
        {
            std::string treeError;
            if (!vk_trees::decode({data, data + stream.length()}, level, treeInstances, treeError))
            {
                error = "tree instances: " + treeError;
                treeInstances.clear();
                return false;
            }
            if (treeInstances.size() != level.visuals.size())
            {
                error = "tree instances: dense visual count mismatch";
                treeInstances.clear();
                return false;
            }
        }
        return true;
    }

public:
    bool load(IReader& stream, const char* name)
    {
        std::string error;
        vk_static::Selection selected;
        if (resident || lastGeneration == UINT32_MAX || !name || strcmp(name, "l01_escape") != 0)
        {
            Msg("! R5VK world invalid load or no diagnostic camera for level");
            return false;
        }
        progress("st_loading_geometry");
        if (!decode(stream, error))
        {
            Msg("! R5VK world decode failed: %s", error.c_str());
            return false;
        }
        progress();
        const bool surface = vk_startup::options.surface;
        const bool foliage = vk_startup::options.foliage;
        const bool atmosphere = vk_startup::options.atmosphere;
        if (foliage && !surface)
        {
            Msg("! R5VK world foliage requested without surface mode");
            return false;
        }
        if (atmosphere && !foliage)
        {
            Msg("! R5VK world atmosphere requested without foliage mode");
            return false;
        }
        progress("st_loading_shaders");
        if (!level_reader::verify_retained(level, error) ||
            !vk_static::select(level, selected, error))
        {
            Msg("! R5VK world decode or selection failed: %s", error.c_str());
            return false;
        }
        if (surface)
        {
            // The N1 decode is also the material/geometry catalog source for
            // level_surface::resolve. The caller has just verified every
            // retained byte, so native mode may carry verified source hashes.
            if (!level_reader_catalog::populate(level, true, level_catalog::instance(), error))
            {
                Msg("! R5VK world level catalog failed: %s", error.c_str());
                return false;
            }
            catalogLoaded = true;
        }
        const auto clearLoadedCatalog = [&]()
        {
            if (catalogLoaded)
            {
                level_catalog::instance().clear();
                catalogLoaded = false;
            }
        };
        Msg("R5VK world source geometry=%016llx materials=%016llx graph=%016llx retained=%llu warnings=%u",
            level.geometryHash, level.materialsHash, level.graphHash, level.retainedBytes, level.warnings);
        Msg("R5VK world selection visuals=%zu draws=%zu terrain=%u default=%u structural=%u unsupported=%u",
            level.visuals.size(), selected.draws.size(), selected.terrain, selected.buildings, selected.structural, selected.unsupported);
        if (!surface && (!selected.terrain || !selected.buildings || selected.draws.empty()))
            return false;

        progress("st_loading_details");
        std::vector<vk_game::VertexSource> vertices;
        std::vector<vk_game::IndexSource> indices;
        for (const auto& vb : level.normalVbs)
            vertices.push_back({vb.bytes.data(), vb.vertexCount, vb.stride});
        for (const auto& ib : level.normalIbs)
            indices.push_back({ib.indices.data(), ib.indexCount});
        const vk_game::WorldBuffers buffers{++lastGeneration, vertices.data(), static_cast<uint32_t>(vertices.size()),
            indices.data(), static_cast<uint32_t>(indices.size())};
        if (!vk_game::api->uploadWorld(&buffers))
        {
            clearLoadedCatalog();
            return false;
        }
        resident = lastGeneration;
        if (surface)
        {
            vk_world_texture::Sink sink(resident);
            const bool loaded = foliage
                ? vk_level_textures::load(level, true, true, sink, vk_startup::options.staticInputs, vk_startup::options.modelInputs)
                : vk_level_textures::load(level, true, false, sink, vk_startup::options.staticInputs, vk_startup::options.modelInputs);
            if (!loaded || !sink.complete())
            {
                vk_level_textures::unload();
                clearLoadedCatalog();
                Msg("! R5VK world surface texture load failed generation=%u", resident);
                return false;
            }
        }
        else if (vk_startup::options.textures)
        {
            vk_world_texture::Sink sink(resident);
            if (!vk_level_textures::load(level, false, false, sink, vk_startup::options.staticInputs, vk_startup::options.modelInputs) || !sink.complete())
            {
                vk_level_textures::unload();
                clearLoadedCatalog();
                Msg("! R5VK world texture load failed generation=%u", resident);
                return false;
            }
        }
        if (vk_startup::options.staticInputs && !vk_static_material::ready())
        {
            vk_level_textures::unload();
            clearLoadedCatalog();
            cordon_live::failStatic("missing_catalog");
            return false;
        }
        if (vk_startup::options.modelInputs && !vk_model_material::ready())
        {
            vk_level_textures::unload();
            clearLoadedCatalog();
            cordon_model::fail("model_material_not_ready");
            return false;
        }
        if (surface)
        {
            vk_surface::Selection surfaceSelection;
            if (!vk_surface::select(level, surfaceSelection, error))
            {
                Msg("! R5VK world surface selection failed: %s", error.c_str());
                vk_level_textures::unload();
                clearLoadedCatalog();
                return false;
            }
            if (surfaceSelection.entries.empty())
            {
                Msg("! R5VK world surface selection has no eligible draws");
                vk_level_textures::unload();
                clearLoadedCatalog();
                return false;
            }
            std::vector<uint32_t> uvOffsets;
            if (!vk_surface::normalUvOffsets(level, uvOffsets, error))
            {
                Msg("! R5VK world surface UV table failed: %s", error.c_str());
                vk_level_textures::unload();
                clearLoadedCatalog();
                return false;
            }
            const auto& bindings = level_surface::instance().materials;
            if (bindings.size() != level.shaders.size() || uvOffsets.size() != level.normalVbs.size() ||
                bindings.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()) ||
                uvOffsets.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
            {
                Msg("! R5VK world surface ABI table size mismatch");
                vk_level_textures::unload();
                clearLoadedCatalog();
                return false;
            }
            if (surfaceBegun || !vk_game::api || !vk_game::api->surfaceBegin ||
                !vk_game::api->surfaceBegin(resident, bindings.data(), static_cast<uint32_t>(bindings.size()),
                    uvOffsets.data(), static_cast<uint32_t>(uvOffsets.size())))
            {
                Msg("! R5VK world surface ABI upload failed generation=%u", resident);
                vk_level_textures::unload();
                clearLoadedCatalog();
                return false;
            }
            surfaceBegun = true;
            Msg("R5VK surface generation=%u bindings=%zu uv=%zu entries=%zu terrain=%u base=%u cutout=%u diagnostic=%u structural=%u unsupported=%u",
                resident, bindings.size(), uvOffsets.size(), surfaceSelection.entries.size(),
                surfaceSelection.terrain, surfaceSelection.buildings, surfaceSelection.cutouts,
                surfaceSelection.diagnostic, surfaceSelection.structural, surfaceSelection.unsupported);
            const bool visibility = loadVisibility(stream, selected, &surfaceSelection);
            if (!visibility)
            {
                vk_level_textures::unload();
                clearLoadedCatalog();
                return false;
            }
            Msg("R5VK world loaded level=%s generation=%u", name, resident);
            return true;
        }
        if (vk_game::live)
        {
            if (!loadVisibility(stream, selected, nullptr))
                return false;
            Msg("R5VK world loaded level=%s generation=%u", name, resident);
            return true;
        }

        const auto& camera = cordon_camera::poses[vk_startup::options.pose];
        Msg("R5VK world camera pose=%s play=%u", camera.name, camera.play);
        float vp[16];
        std::memcpy(vp, camera.vp, sizeof(vp));
        if (vk_startup::options.omitDraw)
        {
            // Fixed independently by projection from the N0 camera and N1 geometry.
            constexpr uint32_t omitted = 2700;
            auto& draws = selected.draws;
            const auto it = std::find_if(draws.begin(), draws.end(),
                [](const level_view::Draw& draw) { return draw.visual == omitted; });
            if (it == draws.end()) return false;
            Msg("R5VK world injected omit visual=%u ordinal=%u", it->visual, it->ordinal);
            draws.erase(it);
            for (uint32_t i = 0; i < draws.size(); ++i)
                draws[i].ordinal = i;
        }
        else if (vk_startup::options.shiftTransform)
        {
            // Add 1/8 W to clip X, preserving identity, draw order and depth math.
            for (size_t i = 0; i < 16; i += 4) vp[i] += vp[i + 3] * 0.125f;
            Msg("R5VK world injected shift clipX=0.125W");
        }
        return vk_game::api->worldFrame(resident, vp, selected.draws.data(), static_cast<uint32_t>(selected.draws.size()), -2);
    }

    bool frame()
    {
        if (!resident || !vk_game::api || !visibilityLoaded) return false;
        // [N6.3] -level_ui: a paused flat menu frame never reaches the world pass.
        if (vk_flat::menuOpen()) return false;
        auto& renderer = RImplementation;
        // Separate control run. Discard all level-side ownership, then reopen
        // the archive while the actor and collision space stay alive.
        if (vk_startup::options.reloadWorld && resident == 1 && ImmersionReplay::Recording() &&
            ImmersionReplay::PlayFrameIndex() == 10)
        {
            unload();
            if (vk_game::failed) return false;
            IReader* source = FS.r_open(fsgame::level, "level");
            if (!source) return false;
            reloading = true;
            const bool ok = load(*source, g_pGameLevel->name().c_str());
            reloading = false;
            FS.r_close(source);
            if (!ok || resident != 2) return false;
            Msg("R5VK world reloaded play=10 generation=%u", resident);
        }
        // [N7 M1] -level_light_inputs: VkLoadingRenderer never calls CRender::Calculate,
        // so clear Lights.package and update the adapted sun once per native view here.
        if (vk_lighting_bridge::armed())
        {
            renderer.Lights.package.clear();
            vk_lighting_bridge::updateSun(renderer, true, false);
        }
        auto& graph = renderer.get_imm_context();
        graph.lstLODs.clear();
        graph.main_pass = true;
        graph.phase = CRender::PHASE_NORMAL;
        ++graph.marker;
        // Mirror CalculateInternal's native-extent SSA constants. No RCache.
        extern float g_fSCREEN, r_ssaLOD_A, r_ssaLOD_B;
        extern float r_dtex_paralax_range, ps_r2_df_parallax_range;
        g_fSCREEN = float(Device.dwWidth * Device.dwHeight) * _sqr(90.f / Device.fFOV) * (EPS_S + ps_r__LOD);
        // [N71StaticDraw] scoped Vulkan r_dtex_paralax_range immediately after
        // g_fSCREEN from CalculateInternal, same formula as r2_R_calculate.cpp,
        // so the armed static selection sees the real parallax range.
        if (cordon_live::staticArmed())
            r_dtex_paralax_range = ps_r2_df_parallax_range * g_fSCREEN / (1024.f * 768.f);
        r_ssaDISCARD = _sqr(ps_r__ssaDISCARD) / g_fSCREEN;
        r_ssaLOD_A = _sqr(ps_r2_ssaLOD_A / 3) / g_fSCREEN;
        r_ssaLOD_B = _sqr(ps_r2_ssaLOD_B / 3) / g_fSCREEN;
        r_ssaGLOD_start = _sqr(ps_r__GLOD_ssa_start / 3) / g_fSCREEN;
        r_ssaGLOD_end = _sqr(ps_r__GLOD_ssa_end / 3) / g_fSCREEN;
        renderer.ViewBase.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
        renderer.HOM.DispatchRender();
        renderer.main_pass_static(graph);
        const auto& s = cordon_live::scene.sample;
        if (s.invalid)
        {
            if (cordon_live::staticArmed())
                cordon_live::failStatic(s.staticError ? s.staticError : "invalid_sample");
            return false;
        }
        const bool lit = vk_startup::options.atmosphere;
        // [N6.1] -vk_rigid: the CPU-only dynamic walk of the same device frame.
        // The harvest sits between the static pass (CORDONLIVE) and submission,
        // fails the frame closed on any producer error, and hands the committed
        // canonical stream to rigidFrame as borrowed ABI 8 rows.
        std::vector<vk_game::RigidDraw> rigidDraws;
        // [N6.2] -vk_skin: the skin half of the same view (opened and committed by
        // the rigid scope below), submitted after the rigid draws through skinFrame.
        std::vector<vk_game::SkinDraw> skinDraws;
        // [N6.3] -level_hands: the first-person arm half of the same view, committed
        // right after skin (own history, HUD projection) and submitted after the skin
        // draws through handsFrame. Active empty is a valid hidden-HUD view.
        std::vector<vk_game::SkinDraw> handsDraws;
        const bool rigid = vk_startup::options.rigid;
        const bool skin = vk_startup::options.skin;
        const bool hands = vk_startup::options.hands;
        if (rigid)
        {
            if (!lit || !vk_game::api->rigidFrame || !cordon_rigid::vulkan()) return false;
            cordon_rigid::DynamicScope scope(true);
            if (!scope.on()) return false;
            const bool walked = renderer.main_pass_dynamic_cpu(graph);
            scope.end();
            if (!walked)
            {
                cordon_rigid::fail("rigid_dynamic_walk_failed");
                return false;
            }
            if (cordon_rigid::commit() != cordon_rigid::Commit::Ok) return false;
            // [N7 M1] -level_light_inputs: close the lighting half of this view
            // (a no-op when prepare() inside the commit already closed it).
            vk_lighting_bridge::cancel();
            if (!vk_rigid::marshal(cordon_rigid::g.committed.stream, rigidDraws))
            {
                cordon_rigid::fail("rigid_marshal_failed");
                return false;
            }
            if (skin)
            {
                // cordon_rigid::commit() closed the skin half too and logged LEVELSKIN.
                if (!vk_game::api->skinFrame || !cordon_skin::armed() || !cordon_skin::g.committed.valid ||
                    cordon_skin::g.committed.dev != cordon_rigid::g.committed.dev)
                {
                    cordon_skin::fail("skin_stream_unavailable");
                    return false;
                }
                if (!vk_skin::marshal(cordon_skin::g.committed.stream, skinDraws))
                {
                    cordon_skin::fail("skin_marshal_failed");
                    return false;
                }
            }
            if (hands)
            {
                // cordon_rigid::commit() closed the hand half too and logged LEVELHANDS.
                if (!vk_game::api->handsFrame || !cordon_hands::armed() || !cordon_hands::g.committed.valid ||
                    cordon_hands::g.committed.dev != cordon_rigid::g.committed.dev ||
                    cordon_hands::g.committed.stream.generation != cordon_skin::g.committed.stream.generation)
                {
                    cordon_hands::fail("hands_stream_unavailable");
                    return false;
                }
                if (!vk_skin::marshal(cordon_hands::g.committed.stream, handsDraws))
                {
                    cordon_hands::fail("hands_marshal_failed");
                    return false;
                }
            }
        }
        else if (skin)
        {
            cordon_skin::fail("skin_requires_rigid");
            return false;
        }
        if (hands && !(rigid && skin))
        {
            cordon_hands::fail("hands_requires_skin");
            return false;
        }
        if (lit || vk_startup::options.foliage)
        {
            if (lit && (!vk_startup::options.foliage || !cordon_live::scene.atmosphere || !s.atmosphereValid))
                return false;
            if (lit ? !vk_game::api->litFrame : !vk_game::api->treeFrame)
                return false;
            if (s.trees.size() > 0xFFFFFFFFull)
                return false;
            // Validate the exact portable view first. The ABI batch array is a
            // borrowed POD side table: its instance pointers refer to the
            // sample's vectors and are only valid for this callback.
            level_view::View view{};
            view.pip = false;
            view.frame = Device.dwFrame;
            view.play = s.play < 0 ? 0u : static_cast<uint32_t>(s.play);
            view.width = Device.dwWidth;
            view.height = Device.dwHeight;
            std::memcpy(view.viewProjection, &s.vp._11, sizeof(view.viewProjection));
            view.draws = s.draws;
            view.trees = s.trees;
            view.foliage = true;
            if (lit)
            {
                view.lit = true;
                view.atmosphere = s.atmosphere;
                std::string atmosphereError;
                if (!level_atmosphere::validate(s.atmosphere, atmosphereError))
                {
                    Msg("! R5VK atmosphere validation failed: %s", atmosphereError.c_str());
                    return false;
                }
                std::string projectionError;
                if (!vk_atmosphere::finiteViewProjection(&s.vp._11, projectionError))
                {
                    Msg("! R5VK atmosphere view rejected: %s", projectionError.c_str());
                    return false;
                }
                std::vector<vk_atmosphere::Diagnostic> diagnosticRows;
                std::string diagnosticError;
                if (!vk_atmosphere::collectDiagnostics(s.draws.data(), s.draws.size(),
                    level_surface::instance(), level_catalog::instance(), diagnosticRows, diagnosticError))
                {
                    Msg("! R5VK atmosphere diagnostics failed: %s", diagnosticError.c_str());
                    return false;
                }
            }
            std::string error;
            if (!level_foliage::validate(view, error))
            {
                Msg("! R5VK foliage validation failed: %s", error.c_str());
                return false;
            }
            std::vector<vk_game::TreeBatch> batches;
            batches.reserve(s.trees.size());
            for (const level_view::TreeBatch& tree : s.trees)
            {
                if (tree.instances.empty() || tree.instances.size() > 0xFFFFFFFFull)
                    return false;
                batches.push_back({tree.ordinal, tree.lod, tree.instances.data(),
                    static_cast<uint32_t>(tree.instances.size())});
            }
            // [N71Submit] one real FlatScene construction shared by the flat UI
            // path and the deferred path on lit+rigid+skin+hands. The N6 sentinel
            // rules stay in vk_rigid::rigidPointer / vk_skin::skinPointer: an
            // active empty stream is a non-null pointer with count 0, never a
            // null .data() of a zero-count vector.
            const bool fullView = lit && rigid && skin && hands;
            vk_game::FlatScene flatScene{};
            if (fullView)
            {
                flatScene.generation = resident;
                flatScene.vp = &s.vp._11;
                flatScene.draws = s.draws.data();
                flatScene.count = static_cast<uint32_t>(s.draws.size());
                flatScene.capturePlay = cordon_live::capturePlay(s.play);
                flatScene.batches = batches.data();
                flatScene.batchCount = static_cast<uint32_t>(batches.size());
                flatScene.atmosphere = &s.atmosphere;
                flatScene.rigid = vk_rigid::rigidPointer(rigidDraws);
                flatScene.rigidCount = static_cast<uint32_t>(rigidDraws.size());
                flatScene.skin = vk_skin::skinPointer(skinDraws);
                flatScene.skinCount = static_cast<uint32_t>(skinDraws.size());
                flatScene.hands = vk_skin::skinPointer(handsDraws);
                flatScene.handCount = static_cast<uint32_t>(handsDraws.size());
                flatScene.handsProjection = cordon_hands::g.committed.projection;
            }
            if (vk_startup::options.flat)
            {
                // [N6.3] -level_ui: the flat game frame replaces handsFrame. It is the exact hands
                // pairing (Select guarantees it) and submits once, while every borrowed pointer
                // in flatScene (view, rows, batches, atmosphere, committed hands projection) is valid.
                if (!fullView) return false;
                return vk_flat::submitNative(&flatScene);
            }
            if (fullView)
            {
                // [N71Submit] -level_deferred: deferredFrame is called synchronously
                // exactly once instead of handsFrame on every armed view, regular
                // pre-play views included. The only deferred-route exception is the
                // real validated loading boot: one handsFrame with the one-use
                // successful-boot receipt (dev+generation must match) and no model
                // packet. A pending but stale receipt, a metadata mismatch or a
                // failed pack invokes the existing fail-closed orderly disconnect
                // (vk_game::failed); there is never a legacy fallback.
                if (vk_startup::options.deferred)
                {
                    if (submittingDeferred) return false; // reentrancy guard
                    submittingDeferred = true;
                    const uint32_t dev = Device.dwFrame;
                    bool submitted = false;
                    if (vk_lighting_bridge::hasBootReceipt())
                    {
                        if (!vk_lighting_bridge::takeBootReceipt(dev, resident))
                        {
                            Msg("! R5VK deferred boot receipt mismatch dev=%u generation=%u", dev, resident);
                            vk_game::failed = true;
                        }
                        else
                        {
                            // The sole boot handsFrame: no model packet on boot.
                            submitted = vk_game::api->handsFrame(resident, &s.vp._11, s.draws.data(),
                                static_cast<uint32_t>(s.draws.size()), cordon_live::capturePlay(s.play),
                                batches.data(), static_cast<uint32_t>(batches.size()), &s.atmosphere,
                                flatScene.rigid, flatScene.rigidCount,
                                flatScene.skin, flatScene.skinCount,
                                flatScene.hands, flatScene.handCount,
                                flatScene.handsProjection);
                        }
                    }
                    else if (!vk_game::api->deferredFrame)
                    {
                        Msg("! R5VK deferred frame entry point unavailable");
                        vk_game::failed = true;
                    }
                    else
                    {
                        // Require matching per-device-frame and generation plus
                        // valid committed lighting, model, weather, Direct and
                        // static metadata, validated over the actual arrays (not
                        // retained owners), before any submission.
                        level_lighting::Stream lighting;
                        const cordon_model::Committed* model = cordon_model::attach(dev, resident);
                        if (!vk_lighting_bridge::attach(lighting, dev) || !model ||
                            s.staticMaterial.size() != s.draws.size() ||
                            s.staticGloss.size() != s.draws.size() ||
                            s.staticHemi.size() != s.draws.size() ||
                            level_texture::instance().names.size() > 0xFFFFFFFFull)
                        {
                            Msg("! R5VK deferred metadata unavailable dev=%u generation=%u", dev, resident);
                            vk_game::failed = true;
                        }
                        else
                        {
                            // Unmodified PacketStorage::pack with s.staticHemi and
                            // the actual texture catalog size; every narrowing is
                            // guarded above and inside pack.
                            std::string packError;
                            const vk_game::DeferredPacket* packet = deferredPacket.pack(lighting,
                                s.staticMaterial, s.staticGloss, s.staticHemi,
                                model->weather, model->direct, model->model, flatScene,
                                static_cast<uint32_t>(level_texture::instance().names.size()),
                                packError);
                            if (!packet)
                            {
                                Msg("! R5VK deferred packet rejected: %s", packError.c_str());
                                vk_game::failed = true;
                            }
                            else
                                submitted = vk_game::api->deferredFrame(&flatScene, packet);
                        }
                    }
                    // The reusable owner is reset after ANY submission attempt,
                    // prior to clearing the borrowed vectors of this frame.
                    deferredPacket.reset();
                    submittingDeferred = false;
                    return submitted;
                }
                // ABI 10: handsFrame is skinFrame plus a trailing hand list and the HUD
                // projection; the same non-null sentinel rule applies to both lists
                // (active empty = sentinel, count 0). The projection pointer is the
                // committed per-view copy, never the live Device matrix.
                return vk_game::api->handsFrame(resident, &s.vp._11, s.draws.data(),
                    static_cast<uint32_t>(s.draws.size()), cordon_live::capturePlay(s.play),
                    batches.data(), static_cast<uint32_t>(batches.size()), &s.atmosphere,
                    vk_rigid::rigidPointer(rigidDraws), static_cast<uint32_t>(rigidDraws.size()),
                    vk_skin::skinPointer(skinDraws), static_cast<uint32_t>(skinDraws.size()),
                    vk_skin::skinPointer(handsDraws), static_cast<uint32_t>(handsDraws.size()),
                    cordon_hands::g.committed.projection);
            }
            if (lit && rigid && skin)
            {
                // ABI 9: skinFrame is rigidFrame plus a trailing skin list; the same
                // non-null sentinel rule applies (active empty = sentinel, count 0).
                return vk_game::api->skinFrame(resident, &s.vp._11, s.draws.data(),
                    static_cast<uint32_t>(s.draws.size()), cordon_live::capturePlay(s.play),
                    batches.data(), static_cast<uint32_t>(batches.size()), &s.atmosphere,
                    vk_rigid::rigidPointer(rigidDraws), static_cast<uint32_t>(rigidDraws.size()),
                    vk_skin::skinPointer(skinDraws), static_cast<uint32_t>(skinDraws.size()));
            }
            if (lit && rigid)
            {
                // ABI 8: an active view with zero draws needs a non-null pointer
                // and count 0 (null means inactive), see vk_rigid::rigidPointer.
                return vk_game::api->rigidFrame(resident, &s.vp._11, s.draws.data(),
                    static_cast<uint32_t>(s.draws.size()), cordon_live::capturePlay(s.play),
                    batches.data(), static_cast<uint32_t>(batches.size()), &s.atmosphere,
                    vk_rigid::rigidPointer(rigidDraws), static_cast<uint32_t>(rigidDraws.size()));
            }
            if (lit)
            {
                return vk_game::api->litFrame(resident, &s.vp._11, s.draws.data(),
                    static_cast<uint32_t>(s.draws.size()), cordon_live::capturePlay(s.play),
                    batches.data(), static_cast<uint32_t>(batches.size()), &s.atmosphere);
            }
            return vk_game::api->treeFrame(resident, &s.vp._11, s.draws.data(),
                static_cast<uint32_t>(s.draws.size()), cordon_live::capturePlay(s.play),
                batches.data(), static_cast<uint32_t>(batches.size()));
        }
        return vk_game::api->worldFrame(resident, &s.vp._11, s.draws.data(),
            static_cast<uint32_t>(s.draws.size()), cordon_live::capturePlay(s.play));
    }

    void unload()
    {
        if (resident && (!vk_game::api || !vk_game::api->unloadWorld(resident)))
            vk_game::failed = true;
        if (vk_startup::options.textures || vk_startup::options.surface)
            vk_level_textures::unload();
        if (catalogLoaded)
        {
            level_catalog::instance().clear();
            catalogLoaded = false;
        }
        if (visibilityLoaded)
            unloadVisibility(); // already unloads CLight_DB when -level_light_inputs is armed
        else if (vk_lighting_bridge::armed())
            RImplementation.Lights.Unload(); // partial load: lights may exist without visibility
        resident = 0;
        surfaceBegun = false;
        deferredPacket.reset(); // [N71Submit] drop any packed packet with the level
        submittingDeferred = false;
        treeInstances.clear();
        level = {};
    }
};
