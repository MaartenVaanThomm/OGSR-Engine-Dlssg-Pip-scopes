#pragma once
// N7 meadow grass CPU producer (R4). Included from R4 translation units after
// stdafx.h / r4.h only: by r4_R_render.cpp after the transparent harvest; the
// live bridge end-includes this header for the mesh-cache clear on failure
// and level load/unload. Never include from a backend header.
//
// Scope: on the exact -level_fx arm the same playback view that carries the
// active transparent stream also carries a passive level meadow stream. Main
// and PiP alike. Without the switch nothing in this file runs.
//
// The harvest runs synchronously on the render thread after the transparent
// harvest and before level_live_bridge::commit: this frame's detail
// visibility (m_visibles, already joined off the async calculation) is walked
// in the exact hw_Render order - per object index with empty lists skipped -
// but strictly read-only. No engine render, map or state call occurs here.
// The instance walk mirrors dx10DetailManager_VS.cpp::render_items with
// shadows=false: the same PiP slot test and bend margin, the same per-item
// alpha/scale BREAK, and the same 20-float instance copy, chunked into exact
// GetFloraVbuff-cap (8192) batches. Mesh replicas copy the exact
// CDetail::LoadGeom calculation plus the u16 indices, are fully validated
// once with level_meadow::validateMesh(..., true) and are cached per object
// under the stream generation and the live source identity; clear() releases
// them. The stage-0 base resolves through the shared level_model_images
// cache on the actual live name. The vertex-stage waves binding resolves
// through the gloss name map at exactly CTexture::rstVertex (257 on this
// SDK: D3DVERTEXTEXTURESAMPLER0 is D3DDMAPSAMPLER+1) and must equal the
// caller-supplied wind image, exactly like the shadow Branch check. Stream
// scalars copy the live bindings the grass VS/PS binders read: align from
// ps_ssfx_terrain_grass_align, setup from the real benders_setup word,
// grass from ps_ssfx_wind_grass, benders from the current
// grass_shader_data pos/dir (32x4) only when SSFX_INTER_GRASS is enabled,
// alphaRef from ps_r_alphatest_threshold and gloss from the per-binder lerp
// of ps_ssfx_florafixes_1.x/y by Environment().wetness_factor (rain_params.y).
// Every failure emits one bounded LEVELGRASSREJECT row; the caller poisons
// the run on false. Nothing throws out of the harvest.
//
// Measured live grammar (112 object visits, 108 nonempty): VS and PS both
// named deffer_grass, pixel stage 0 base plus vertex stage 257 waves only,
// no hull/domain stage, align=1, setup 2 1 1 16, wind 9.5 1.4 1.5 .4. The
// pass-0 VS/PS pair must equal deffer_grass exactly on every visit and the
// pass must bind exactly those two stages; texture names stay live-read and
// stage numbers symbolic (pixel 0, CTexture::rstVertex).
//
// Grass harvest producer by Muse Spark 1.3 (Meta, T3 Code).
// Hull/domain empty-wrapper fix by Muse Code powered by muse-ember-1.0 (T3 Code harness).

#include "level_recover_bridge.h"
#include "../../Include/level_peaks.h"
#include "../../Include/level_gloss.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "../../Include/level_meadow.h"
#include "../xrRender/DetailManager.h"
#include "../xrRender/Shader.h"
#include "level_gloss_loader.h"
#include "level_model_images.h"

namespace level_grass_bridge
{

// One precise LEVELGRASSREJECT row. The caller poisons the run on false.
inline void rejectRow(const char* reason, bool pip, std::uint32_t object)
{
    if (level_recover::rowDue(reason))
        Msg("LEVELGRASSREJECT %s %s obj=%u", pip ? "pip" : "main", reason != nullptr ? reason : "unknown",
        static_cast<unsigned>(object));
}

// Immutable mesh cache: one entry per detail object ordinal (dm_max_objects
// is 64, level_meadow::kMaxObjects is 64). A hit needs the stream generation
// plus the live source identity (vertex block and counts); anything else
// rebuilds, revalidates and replaces. clear() drops every entry.
struct MeshEntry
{
    std::uint32_t generation = 0;
    const void* verts = nullptr;
    std::uint32_t nverts = 0;
    std::uint32_t nindices = 0;
    std::shared_ptr<const level_meadow::Mesh> mesh;
};
struct MeshCache
{
    std::array<MeshEntry, level_meadow::kMaxObjects> objects{};
};
inline MeshCache& meshCache()
{
    static MeshCache s;
    return s;
}
inline void clear() noexcept
{
    try
    {
        meshCache() = MeshCache{};
    }
    catch (...)
    {
        level_recover::latch().fatal();
    }
}

// Fence mirroring CDetailManager::Render exactly: wait the pending async
// calculation, mark it consumed. The lock guard guarantees the unlock the
// manual Render block provides.
inline bool join(CDetailManager* manager) noexcept
{
    if (manager == nullptr)
        return false;
    try
    {
        std::lock_guard<SpinLock> guard(manager->check_lock);
        if (manager->awaiter.valid())
            manager->awaiter.wait();
        manager->async_started = false;
        return true;
    }
    catch (...)
    {
        level_recover::latch().fatal();
        return false;
    }
}

namespace detail
{

inline bool finite4(const float v[4]) noexcept
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) && std::isfinite(v[3]);
}

inline void copy4(float dst[4], const Fvector4& src) noexcept
{
    dst[0] = src.x;
    dst[1] = src.y;
    dst[2] = src.z;
    dst[3] = src.w;
}

inline const char* passName(const ref_shader& holder, bool vertex) noexcept
{
    const Shader* shader = holder._get();
    if (shader == nullptr)
        return nullptr;
    const ref_selement& element = shader->E[0];
    if (!element._get())
        return nullptr;
    if (element->passes.empty())
        return nullptr;
    const SPass* pass = element->passes[0]._get();
    if (pass == nullptr)
        return nullptr;
    // ref_vs/ref_ps may be null for FFP: guard before reading the name.
    if (vertex ? pass->vs._get() == nullptr : pass->ps._get() == nullptr)
        return nullptr;
    const shared_str& name = vertex ? pass->vs->cName : pass->ps->cName;
    const char* raw = name.c_str();
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

inline const SPass* pass0(const ref_shader& holder) noexcept
{
    const Shader* shader = holder._get();
    if (shader == nullptr)
        return nullptr;
    const ref_selement& element = shader->E[0];
    if (!element._get() || element->passes.empty())
        return nullptr;
    return element->passes[0]._get();
}

} // namespace detail

// Passive CPU harvest of this frame's grass visibility into stream.batches:
// stream is already active with its generation set and its lods built; only
// batches are owned here. windImage is the caller-side gloss wind image id.
// No grass manager, no level.details or rs_detail off is what R4 draws as no
// grass: the scalars are filled (LOD quads read them), batches stay empty and
// one counted row is logged.
// Returns false after one LEVELGRASSREJECT row on any invalid input, bound
// violation or live mismatch.
// Set when the last harvest threw: that is never a content refusal.
inline bool& threw() noexcept
{
    static bool value = false;
    return value;
}

inline bool harvest(
    CDetailManager* manager, bool pip, std::uint32_t windImage, level_meadow::Stream& stream) noexcept
{
    static_assert(sizeof(FloraVertData) == sizeof(level_meadow::Instance),
        "grass instance copy must stay 20 floats");
    static_assert(GRASS_SHADER_DATA_COUNT * 2 == 32, "grass benders carry 32 current rows");
    static_assert(level_meadow::kMaxBatchInstances == 8192, "batch chunk must match the flora buffer cap");

    try
    {
        if (!stream.active || stream.generation == 0u)
        {
            rejectRow("inactive_stream", pip, 0);
            return false;
        }
        // Real CDetailManager::Render guards: no details, no database, the
        // detail toggle off or a skipped render never harvest.
        if (manager != nullptr && RImplementation.Details != nullptr && RImplementation.Details != manager)
        {
            rejectRow("no_details", pip, 0);
            return false;
        }
        const char* empty = nullptr;
        if (manager == nullptr || RImplementation.Details == nullptr)
            empty = "no_manager";
        else if (manager->dtFS == nullptr)
            empty = "no_level_details";
        else if (!psDeviceFlags.is(rsDetails))
            empty = "details_off";
        if (CRender::ShouldSkipRender())
        {
            rejectRow("skip_render", pip, 0);
            return false;
        }
        if (g_pGamePersistent == nullptr)
        {
            rejectRow("no_persistent", pip, 0);
            return false;
        }
        if (empty == nullptr && (manager->objects.size() > level_meadow::kMaxObjects ||
            manager->m_visibles.size() != manager->objects.size()))
        {
            rejectRow("object_bounds", pip, 0);
            return false;
        }

        // Wait the pending calculation before touching visibility, exactly as
        // Render does. No engine render or map call happens below.
        // A pending calculation is consumed with rs_detail off too.
        if (manager != nullptr && !join(manager))
        {
            rejectRow("join_failed", pip, 0);
            return false;
        }

        // Stream scalars copy the live binder words: align as 0/1, the real
        // benders_setup word, wind, current benders, alphatest threshold and
        // the florafix lerp by wetness (rain_params.y per its binder).
        const float alphaRef = level_gloss::alphaRef(ps_r_alphatest_threshold);
        const float wetness = g_pGamePersistent->Environment().wetness_factor;
        const float gloss =
            ps_ssfx_florafixes_1.x + (ps_ssfx_florafixes_1.y - ps_ssfx_florafixes_1.x) * wetness;
        const float align = ps_ssfx_terrain_grass_align ? 1.f : 0.f;
        const bool interGrass = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_GRASS);
        const float benderWord = interGrass ? ps_ssfx_grass_interactive.y : 0.f;
        float setup[4] = {ps_ssfx_int_grass_params_1.x, ps_ssfx_int_grass_params_1.y,
            ps_ssfx_int_grass_params_1.z, level_meadow::benderCount(benderWord)};
        if (!std::isfinite(alphaRef) || alphaRef < 0.f || alphaRef > 1.f)
        {
            rejectRow("alpharef_range", pip, 0);
            return false;
        }
        if (!std::isfinite(wetness) || !std::isfinite(gloss) || gloss < 0.f || gloss > 1.f)
        {
            rejectRow("gloss_range", pip, 0);
            return false;
        }
        if (align != 0.f && align != 1.f)
        {
            rejectRow("align_range", pip, 0);
            return false;
        }
        float grass[4];
        detail::copy4(grass, ps_ssfx_wind_grass);
        if (!detail::finite4(grass) || !detail::finite4(setup))
        {
            rejectRow("scalar_finite", pip, 0);
            return false;
        }
        if (setup[3] < 0.f || setup[3] > static_cast<float>(level_meadow::kMaxSetupCount))
        {
            rejectRow("setup_count", pip, 0);
            return false;
        }
        float benders[32][4] = {};
        if (interGrass)
        {
            for (std::uint32_t i = 0; i < 16u; ++i)
                detail::copy4(benders[i], grass_shader_data.pos[i]);
            for (std::uint32_t i = 0; i < 16u; ++i)
                detail::copy4(benders[16u + i], grass_shader_data.dir[i]);
            for (const auto& row : benders)
            {
                if (!detail::finite4(row))
                {
                    rejectRow("benders_finite", pip, 0);
                    return false;
                }
            }
        }
        stream.alphaRef = alphaRef;
        stream.gloss = gloss;
        stream.align = align;
        std::memcpy(stream.grass, grass, sizeof(stream.grass));
        std::memcpy(stream.setup, setup, sizeof(stream.setup));
        std::memcpy(stream.benders, benders, sizeof(stream.benders));
        stream.batches.clear();
        if (empty != nullptr)
        {
            static std::uint64_t emptyViews = 0;
            if (std::has_single_bit(++emptyViews))
                Msg("LEVELGRASSEMPTY %s reason=%s count=%llu", pip ? "pip" : "main", empty, emptyViews);
            return true;
        }

        // Same PiP slot test and bend margin as hw_Render: unshadowed normal
        // pass only, slots outside the PiP frustum (plus margin) are dropped.
        const bool pip_cull_slots = pip && ps_r_3dss_pip_opt_details_cull != 0;
        const float bendBase =
            ps_ssfx_int_grass_params_1.y > 1.f ? ps_ssfx_int_grass_params_1.y : 1.f;
        const float pip_bend_margin = pip_cull_slots
            ? ps_ssfx_wind_grass.y + ps_ssfx_wind_grass.z + (2.f * bendBase + 0.5f) * 1.25f
            : 0.f;

        // Pass-0 VS/PS names must equal the measured live grass pair exactly
        // on every visit: a uniform unknown pair is not valid input here.
        std::uint64_t totalInstances = 0;

        std::uint32_t index = 0;
        for (const CDetail& object : manager->objects)
        {
            const std::uint32_t objectId = index++;
            const auto& vis = manager->m_visibles[objectId];
            if (vis.empty())
                continue;

            const size_t batches = stream.batches.size();
            const std::uint64_t instances = totalInstances;
            const char* refused = nullptr;
            const auto one = [&]() -> bool {

            const SPass* pass = detail::pass0(object.shader);
            if (pass == nullptr)
            {
                refused = "null_pass";
                rejectRow("null_pass", pip, objectId);
                return false;
            }
            // No live hull or domain stage belongs on the grass pass.
            // hs/ds wrappers may be non-null empty: only a live ->sh rejects.
            const SHS* hs = pass->hs._get();
            const SDS* ds = pass->ds._get();
            if ((hs != nullptr && hs->present) || (ds != nullptr && ds->present))
            {
                refused = "hull_domain";
                rejectRow("hull_domain", pip, objectId);
                return false;
            }
            const char* vsn = detail::passName(object.shader, true);
            const char* psn = detail::passName(object.shader, false);
            if (vsn == nullptr || psn == nullptr || std::strcmp(vsn, "deffer_grass") != 0 ||
                std::strcmp(psn, "deffer_grass") != 0)
            {
                refused = "shader_names";
                rejectRow("shader_names", pip, objectId);
                return false;
            }

            // Pixel stage 0 carries the base; exactly one vertex-stage entry
            // at CTexture::rstVertex (257 here) carries the waves image, and
            // nothing else may be bound - the measured two-binding grammar.
            const STextureList* textures = pass->T._get();
            if (textures == nullptr || textures->size() != 2u)
            {
                refused = "no_textures";
                rejectRow("no_textures", pip, objectId);
                return false;
            }
            const CTexture* baseTex = nullptr;
            if (level_gloss_loader::detail::findStage(pass, 0, baseTex) !=
                    level_gloss_loader::detail::StageError::None ||
                baseTex == nullptr)
            {
                refused = "base_stage";
                rejectRow("base_stage", pip, objectId);
                return false;
            }
            const char* baseRaw = baseTex->cName.c_str();
            if (baseRaw == nullptr || baseRaw[0] == '\0')
            {
                refused = "base_name";
                rejectRow("base_name", pip, objectId);
                return false;
            }
            std::shared_ptr<const level_meadow::Image> base = level_model_images::resolve(baseRaw);
            if (!base)
            {
                refused = "base_unmapped";
                rejectRow("base_unmapped", pip, objectId);
                return false;
            }
            // Resolved only when an instance survives culling and fade: an object
            // that draws nothing asks for no waves image.
            bool wavesChecked = false;
            auto checkWaves = [&]() -> bool {
                if (wavesChecked)
                    return true;
                std::uint32_t vertexHits = 0;
                for (const auto& entry : *textures)
                {
                    if (entry.first < static_cast<std::uint32_t>(CTexture::rstVertex) ||
                        entry.first >= static_cast<std::uint32_t>(CTexture::rstGeometry))
                        continue;
                    ++vertexHits;
                    if (vertexHits > 1 || entry.first != static_cast<std::uint32_t>(CTexture::rstVertex) ||
                        entry.second._get() == nullptr)
                    {
                        refused = "wind_stage";
                rejectRow("wind_stage", pip, objectId);
                        return false;
                    }
                }
                if (vertexHits != 1)
                {
                    refused = "wind_stage";
                rejectRow("wind_stage", pip, objectId);
                    return false;
                }
                std::uint32_t windId = level_gloss::unused;
                std::uint32_t failStage = 0;
                if (!level_gloss_loader::detail::appendStageImage(pass,
                        static_cast<std::uint32_t>(CTexture::rstVertex), false, failStage, windId) ||
                    windId != windImage)
                {
                    refused = "wind_mismatch";
                rejectRow("wind_mismatch", pip, objectId);
                    return false;
                }
                wavesChecked = true;
                return true;
            };

            // Immutable mesh replica: the exact CDetail::LoadGeom vertex
            // calculation plus the u16 indices, validated fully once and
            // cached per object under generation and source identity.
            if (object.number_vertices == 0u ||
                object.number_vertices > level_meadow::kMaxMeshVertices ||
                object.number_indices < 3u || object.number_indices > level_meadow::kMaxMeshIndices ||
                (object.number_indices % 3u) != 0u || object.vertices == nullptr || object.indices == nullptr)
            {
                refused = "mesh_bounds";
                rejectRow("mesh_bounds", pip, objectId);
                return false;
            }
            MeshEntry& slot = meshCache().objects[objectId];
            const bool hit = slot.mesh != nullptr && slot.generation == stream.generation &&
                slot.verts == static_cast<const void*>(object.vertices) &&
                slot.nverts == object.number_vertices && slot.nindices == object.number_indices;
            if (!hit)
            {
                auto built = std::make_shared<level_meadow::Mesh>();
                built->vertices.resize(object.number_vertices);
                const float height = object.bv_bb.max.y - object.bv_bb.min.y;
                for (std::uint32_t v = 0; v < object.number_vertices; ++v)
                {
                    level_meadow::Vertex& out = built->vertices[v];
                    out.data[0] = object.vertices[v].P.x;
                    out.data[1] = object.vertices[v].P.y;
                    out.data[2] = object.vertices[v].P.z;
                    out.data[3] = object.vertices[v].u;
                    out.data[4] = object.vertices[v].v;
                    out.data[5] = object.vertices[v].P.y / height;
                }
                built->indices.assign(object.indices, object.indices + object.number_indices);
                built->hash = level_meadow::hashMesh(*built);
                if (!level_meadow::validateMesh(*built, true))
                {
                    refused = "mesh_invalid";
                rejectRow("mesh_invalid", pip, objectId);
                    return false;
                }
                slot.generation = stream.generation;
                slot.verts = static_cast<const void*>(object.vertices);
                slot.nverts = object.number_vertices;
                slot.nindices = object.number_indices;
                slot.mesh = built;
            }

            // Instance walk identical to render_items (shadows=false): entry
            // order, per-item alpha/scale BREAK, 20 exact floats per row,
            // chunked at the flora buffer cap with enforced batch totals.
            level_peaks::note(level_peaks::List::grass_batches, stream.batches.size() + 1, level_meadow::kMaxBatches);
            if (stream.batches.size() >= level_meadow::kMaxBatches)
            {
                refused = "batch_limit";
                rejectRow("batch_limit", pip, objectId);
                return false;
            }
            level_meadow::Grass current{};
            current.object = objectId;
            current.mesh = slot.mesh;
            current.base = base;
            auto flush = [&]() -> bool {
                if (current.instances.empty())
                    return true;
                level_peaks::note(level_peaks::List::grass_batches, stream.batches.size() + 1,
                    level_meadow::kMaxBatches);
                if (stream.batches.size() >= level_meadow::kMaxBatches)
                    return false;
                stream.batches.push_back(std::move(current));
                current = level_meadow::Grass{};
                current.object = objectId;
                current.mesh = slot.mesh;
                current.base = base;
                return true;
            };
            for (const auto& entry : vis)
            {
                if (pip_cull_slots &&
                    !RImplementation.ViewBase.testSphere_dirty(
                        entry.sphere.P, entry.sphere.R + pip_bend_margin))
                    continue;
                for (const auto* instance : *entry.items)
                {
                    if (instance == nullptr)
                    {
                        refused = "null_instance";
                rejectRow("null_instance", pip, objectId);
                        return false;
                    }
                    if (instance->alpha <= 0.f || instance->scale_calculated <= 0.f)
                        break;
                    if (!checkWaves())
                        return false;
                    if (current.instances.size() >= level_meadow::kMaxBatchInstances)
                    {
                        if (!flush())
                        {
                            refused = "batch_limit";
                rejectRow("batch_limit", pip, objectId);
                            return false;
                        }
                    }
                    level_meadow::Instance row{};
                    std::memcpy(row.data, instance->data.data, sizeof(row.data));
                    current.instances.push_back(row);
                    if (++totalInstances > level_meadow::kMaxTotalInstances)
                    {
                        refused = "instance_limit";
                rejectRow("instance_limit", pip, objectId);
                        return false;
                    }
                }
            }
            if (!current.instances.empty())
            {
                if (!flush())
                {
                    refused = "batch_limit";
                rejectRow("batch_limit", pip, objectId);
                    return false;
                }
            }
                return true;
            };
            if (!one())
            {
                // M4 1c: this grass object is left out, with whatever it had already appended.
                if (!level_recover::dropDraw("grass", refused))
                    return false;
                stream.batches.resize(batches);
                totalInstances = instances;
            }
        }
        return true;
    }
    catch (...)
    {
        level_recover::latch().fatal();
        threw() = true;
        rejectRow("exception", pip, 0);
        return false;
    }
}

} // namespace level_grass_bridge
