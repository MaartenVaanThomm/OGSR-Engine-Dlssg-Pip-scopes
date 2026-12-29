#pragma once
// N7 M4 meadow CPU producer (D). Included from R4 translation units after
// stdafx.h / r4.h only: by r4_R_render.cpp right after the transparent
// harvest; the live bridge end-includes nothing from here. Never include
// from a backend header.
//
// Scope: on the exact -level_fx arm (accepted only on top of -level_sun, see
// level_lighting_bridge.h) the same playback view that carries the active
// transparent stream also carries a passive level meadow stream. Main and
// PiP alike; a loading preplay view never arms the sun consume and therefore
// never enters here. Without the switch nothing in this file runs and no
// unarmed mode, byte, draw order or validator changes.
//
// The harvest runs synchronously on the render thread in the immediate
// context, after the transparent harvest and before level_live_bridge::commit:
// it sets the stream active with the transparent generation, builds the LOD
// groups from the live dsgraph.lstLODs and then calls the sibling grass
// harvest, which captures the grass batches and fills every scalar word.
// The dsgraph lists are only read: lstLODs and lstLODgroups are never
// cleared, never rendered and never mutated here, so the later
// r_dsgraph_render_lods pass keeps its original bytes. The walk is guarded
// by a catch-all that poisons instead of propagating. Visits are bounded by
// the level_meadow caps before any payload scan.
//
// LOD grouping, order, math, packing and lod sorting mirror
// r__dsgraph_render_lods.cpp exactly: same SE_R1_LMODELS element runs, same
// ssaRange, same per-item alpha (uA/uF), same Ldir/shift, same 8-facet
// selector with the same ascending sort, same best/next planes and the same
// {3, 0, 2, 1} vertex order into level_meadow::LodVertex words from the same
// FLOD facet FIFOs. Batching (including the outer-increment step) is
// mirrored with bounded local copies; no group ever crosses the meadow caps.
// Per group (like the per-group render gate): the single selected pass, no
// active hull or domain stage and the actual lod/lod VS/PS pair; the two
// bound pixel stages resolve through the shared level_model_images cache
// with validateImage(*image, false) and no per-draw rehash. Stage bindings
// are verified, never name-matched: whatever the element binds at stages 0
// (base) and 1 (hemi) is what the group carries. A null list visual keeps
// the render redundancy skip; empty, stale and overbound inputs fail closed.
// No simulation update, no D3D11 call and no state mutation occur here.
// Every failure emits one bounded LEVELMEADOWREJECT row plus the run poison
// through level_live_bridge::fail; nothing throws out of the harvest.
//
// Sampled views log one LEVELMEADOW row after their LEVELTRANSDRAW rows
// (dev, play, main|pip, lod group and grass batch counts, the raw
// alphaRef/gloss/align bits as lowercase hex8) followed by one LEVELMLOD row
// per lod group and one LEVELMGRASS row per grass batch; see the live bridge
// log block. No paths appear in any row.
//
// Sibling grass API (level_grass_bridge.h): namespace level_grass_bridge
// with bool harvest(CDetailManager*, bool, std::uint32_t,
// level_meadow::Stream&) noexcept, void clear() noexcept and bool
// join(CDetailManager*) noexcept.
//
// Meadow producer by Muse Spark 1.3 (Meta, T3 Code).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "level_recover_bridge.h"
#include "../../Include/level_peaks.h"
#include "../../Include/level_meadow.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/FLOD.h"
#include "../xrRender/Shader.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "level_lighting_bridge.h"
#include "level_live_bridge.h"
#include "level_model_images.h"

#include "level_grass_bridge.h"

class CDetailManager;

extern float r_ssaLOD_A;
extern float r_ssaLOD_B;

namespace level_meadow_bridge
{

// One precise LEVELMEADOW error row, then the run-wide poison through the
// live bridge, exactly like the transparent producer's failure shape.
inline void failRow(const char* token)
{
    Msg("LEVELMEADOW error %s", token ? token : "unknown");
    level_live_bridge::fail("meadow_harvest_failed");
}

// One bounded LEVELMEADOWREJECT row for one failed LOD item (or none), then
// the run-wide poison. Names are truncated, the reason is a literal.
inline void rejectRow(uint32_t dev, uint32_t play, bool pip, const char* vsn,
    const char* psn, uint32_t item, const char* reason)
{
    if (level_recover::rowDue(reason))
        Msg("LEVELMEADOWREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
        vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null", item,
        reason != nullptr ? reason : "unknown");
    level_live_bridge::refuseView("meadow_harvest_failed");
}

namespace detail
{

inline const char* vsName(const SPass* pass) noexcept
{
    const SVS* vs = (pass != nullptr) ? pass->vs._get() : nullptr;
    const char* raw = (vs != nullptr) ? vs->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

inline const char* psName(const SPass* pass) noexcept
{
    const SPS* ps = (pass != nullptr) ? pass->ps._get() : nullptr;
    const char* raw = (ps != nullptr) ? ps->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

} // namespace detail

// Validate one LOD group's shared ShaderElement and resolve its two stage
// images: exactly one selected pass, the actual lod/lod pair, no hull or
// domain stage and exactly the two bound pixel stages, resolved through the
// shared model image cache. Stage indices, counts and duplicates are gated;
// names are never matched.
inline bool resolveGroupImages(ShaderElement* se,
    std::shared_ptr<const level_model_surface::Image>& base,
    std::shared_ptr<const level_model_surface::Image>& hemi,
    uint32_t dev, uint32_t play, bool pip, uint32_t item)
{
    if (se == nullptr)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, item, "null_shader_element");
        return false;
    }
    if (se->passes.size() != 1u)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, item, "pass_count_invalid");
        return false;
    }
    const SPass* pass = se->passes[0]._get();
    if (pass == nullptr)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, item, "null_pass");
        return false;
    }
    const char* vsn = detail::vsName(pass);
    const char* psn = detail::psName(pass);
    if (vsn == nullptr || psn == nullptr)
    {
        rejectRow(dev, play, pip, vsn, psn, item, "pass_shader_missing");
        return false;
    }
    if (std::strcmp(vsn, "lod") != 0 || std::strcmp(psn, "lod") != 0)
    {
        rejectRow(dev, play, pip, vsn, psn, item, "unknown_pair");
        return false;
    }
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    if ((hs != nullptr && hs->present) || (ds != nullptr && ds->present))
    {
        rejectRow(dev, play, pip, vsn, psn, item, "hsds_present");
        return false;
    }
    const STextureList* list = pass->T._get();
    if (list == nullptr || list->size() != 2u)
    {
        rejectRow(dev, play, pip, vsn, psn, item, "stage_count_invalid");
        return false;
    }
    const CTexture* stages[2] = {};
    for (const auto& entry : *list)
    {
        if (entry.first >= 2u)
        {
            rejectRow(dev, play, pip, vsn, psn, item, "stage_unexpected");
            return false;
        }
        if (stages[entry.first] != nullptr)
        {
            rejectRow(dev, play, pip, vsn, psn, item, "stage_duplicate");
            return false;
        }
        stages[entry.first] = entry.second._get();
        if (stages[entry.first] == nullptr)
        {
            rejectRow(dev, play, pip, vsn, psn, item, "stage_null");
            return false;
        }
    }
    if (stages[0] == nullptr || stages[1] == nullptr)
    {
        rejectRow(dev, play, pip, vsn, psn, item, "stage_missing");
        return false;
    }
    const char* baseName = stages[0]->cName.c_str();
    const char* hemiName = stages[1]->cName.c_str();
    if (baseName == nullptr || baseName[0] == '\0' || hemiName == nullptr || hemiName[0] == '\0')
    {
        rejectRow(dev, play, pip, vsn, psn, item, "stage_bad_name");
        return false;
    }
    base = level_model_images::resolve(baseName);
    if (base == nullptr)
    {
        rejectRow(dev, play, pip, vsn, psn, item, "stage_image_missing");
        return false;
    }
    if (!level_model_surface::validateImage(*base, false))
    {
        rejectRow(dev, play, pip, vsn, psn, item, "stage_image_invalid");
        return false;
    }
    hemi = level_model_images::resolve(hemiName);
    if (hemi == nullptr)
    {
        rejectRow(dev, play, pip, vsn, psn, item, "stage_image_missing");
        return false;
    }
    if (!level_model_surface::validateImage(*hemi, false))
    {
        rejectRow(dev, play, pip, vsn, psn, item, "stage_image_invalid");
        return false;
    }
    return true;
}

// Complete one LOD group into the output list. An empty pending group is the
// render no-op (an all-skipped batch) and stays out, since an empty Lod can
// never validate.
inline bool finalizeGroup(std::vector<level_meadow::Lod>& groups,
    std::vector<level_meadow::LodVertex>& pending,
    const std::shared_ptr<const level_model_surface::Image>& base,
    const std::shared_ptr<const level_model_surface::Image>& hemi,
    uint32_t dev, uint32_t play, bool pip, uint32_t item)
{
    if (pending.empty())
        return true;
    level_peaks::note(level_peaks::List::lod_groups, groups.size() + 1, level_meadow::kMaxLods);
    if (groups.size() >= level_meadow::kMaxLods)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, item, "lod_group_overflow");
        return false;
    }
    const std::uint64_t quads = static_cast<std::uint64_t>(pending.size()) / 4u;
    if (quads < 1u || quads > level_meadow::kMaxLodQuads)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, item, "lod_group_range");
        return false;
    }
    level_meadow::Lod lod{};
    lod.base = base;
    lod.hemi = hemi;
    lod.vertices = std::move(pending);
    pending.clear();
    groups.push_back(std::move(lod));
    return true;
}

// Build the LOD groups of an armed stream from the live lstLODs, read-only.
// Order, grouping, math, packing and lod sorting mirror
// r__dsgraph_render_lods.cpp exactly; counts are bounded before any payload
// scan and every bad input fails closed.
inline bool buildLods(const R_dsgraph_structure& dsgraph, level_meadow::Stream& stream,
    uint32_t dev, uint32_t play, bool pip)
{
    if (dsgraph.lstLODs.empty())
        return true;
    if (dsgraph.lstLODs.size() > static_cast<size_t>(level_meadow::kMaxTotalQuads))
    {
        rejectRow(dev, play, pip, nullptr, nullptr, 0, "lod_item_overflow");
        return false;
    }
    FLOD* firstV = smart_cast<FLOD*>(dsgraph.lstLODs[0].pVisual);
    if (firstV == nullptr)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, 0, "lod_first_invalid");
        return false;
    }
    if (firstV->shader._get() == nullptr)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, 0, "lod_shader_missing");
        return false;
    }
    ref_selement cur_S = firstV->shader->E[SE_R1_LMODELS];
    if (cur_S._get() == nullptr)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, 0, "lod_shader_missing");
        return false;
    }
    if (firstV->geom._get() == nullptr)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, 0, "lod_geom_missing");
        return false;
    }
    const u32 stride = firstV->geom->vb_stride;
    if (stride != static_cast<u32>(sizeof(FLOD::_hw)))
    {
        rejectRow(dev, play, pip, nullptr, nullptr, 0, "stride_mismatch");
        return false;
    }
    float ssaRange = r_ssaLOD_A - r_ssaLOD_B;
    if (ssaRange < EPS_S)
        ssaRange = EPS_S;
    const u32 uiVertexPerImposter = 4;
    const u32 uiImpostersFit =
        RImplementation.Vertex.GetSize() / (stride * uiVertexPerImposter);
    if (uiImpostersFit == 0u)
    {
        rejectRow(dev, play, pip, nullptr, nullptr, 0, "lod_batch_empty");
        return false;
    }

    std::vector<level_meadow::Lod> groups{};
    std::vector<level_meadow::LodVertex> pending{};
    std::shared_ptr<const level_model_surface::Image> pendingBase;
    std::shared_ptr<const level_model_surface::Image> pendingHemi;
    std::uint64_t totalQuads = 0;
    std::uint32_t skipped = 0;
    const size_t n = dsgraph.lstLODs.size();
    // Same batch shape as the render: the outer increment past a consumed
    // batch is kept, so group splits land exactly where the render splits.
    for (size_t i = 0; i < n; i++)
    {
        const size_t iBatchSize = (n - i < uiImpostersFit) ? (n - i) : uiImpostersFit;
        for (size_t j = 0; j < iBatchSize; ++j, ++i)
        {
            const uint32_t ordinal = static_cast<uint32_t>(i);
            const R_dsgraph::_LodItem& P = dsgraph.lstLODs[i];
            // Render redundancy skip: a null visual consumes its slot with
            // no group and no vertices.
            if (P.pVisual == nullptr)
                continue;
            // R4 draws nothing for it either, so no omission row.
            if (!level_meadow::lodDraws(P.ssa))
            {
                ++skipped;
                continue;
            }
            if (P.pVisual->shader._get() == nullptr)
            {
                if (level_recover::dropDraw("meadow", "lod_shader_missing"))
                    continue;
                rejectRow(dev, play, pip, nullptr, nullptr, ordinal, "lod_shader_missing");
                return false;
            }
            ref_selement elem = P.pVisual->shader->E[SE_R1_LMODELS];
            if (elem._get() == nullptr)
            {
                if (level_recover::dropDraw("meadow", "lod_shader_missing"))
                    continue;
                rejectRow(dev, play, pip, nullptr, nullptr, ordinal, "lod_shader_missing");
                return false;
            }
            if (!(elem == cur_S))
            {
                if (!finalizeGroup(groups, pending, pendingBase, pendingHemi,
                        dev, play, pip, ordinal))
                    return false;
                cur_S = elem;
            }
            std::shared_ptr<const level_model_surface::Image> base;
            std::shared_ptr<const level_model_surface::Image> hemi;
            if (!resolveGroupImages(elem._get(), base, hemi, dev, play, pip, ordinal))
                return false;
            if (pending.size() / 4u + 1u > level_meadow::kMaxLodQuads)
            {
                rejectRow(dev, play, pip, nullptr, nullptr, ordinal, "lod_group_overflow");
                return false;
            }
            if (totalQuads + 1u > level_meadow::kMaxTotalQuads)
            {
                rejectRow(dev, play, pip, nullptr, nullptr, ordinal, "lod_total_overflow");
                return false;
            }
            FLOD* lodV = smart_cast<FLOD*>(P.pVisual);
            if (lodV == nullptr)
            {
                if (level_recover::dropDraw("meadow", "lod_cast_failed"))
                    continue;
                rejectRow(dev, play, pip, nullptr, nullptr, ordinal, "lod_cast_failed");
                return false;
            }
            // Bitwise the render math below: same alpha, direction, shift,
            // facet contest and packing, from the same facet FIFOs.
            const float ssaDiff = P.ssa - r_ssaLOD_B;
            const float scale = ssaDiff / ssaRange;
            int iA = iFloor((1 - scale) * 255.f);
            const u32 uA = u32(clampr(iA, 0, 255));
            Fvector Ldir, shift;
            Ldir.sub(lodV->getVisData().sphere.P, Device.vCameraPosition).normalize();
            shift.mul(Ldir, -.5f * lodV->getVisData().sphere.R);
            FLOD::_face* facets = lodV->facets;
            std::pair<float, u32> selector[8];
            for (u32 s = 0; s < 8; s++)
                selector[s] = std::make_pair(Ldir.dotproduct(facets[s].N), s);
            std::sort(selector, selector + 8,
                [](const std::pair<float, u32>& a, const std::pair<float, u32>& b) {
                    return a.first < b.first;
                });
            const float dot_best = selector[7].first;
            const float dot_next = selector[6].first;
            const float dot_next_2 = selector[5].first;
            const u32 id_best = selector[7].second;
            const u32 id_next = selector[6].second;
            float fA = dot_best, fB = dot_next, fC = dot_next_2;
            const float alpha = 0.5f + 0.5f * (1 - (fB - fC) / (fA - fC));
            int iF = iFloor(alpha * 255.5f);
            const u32 uF = u32(clampr(iF, 0, 255));
            FLOD::_face& FA = facets[id_best];
            FLOD::_face& FB = facets[id_next];
            constexpr int vid[4] = {3, 0, 2, 1};
            for (int id : vid)
            {
                level_meadow::LodVertex v{};
                v.p0[0] = FB.v[id].v.x + shift.x;
                v.p0[1] = FB.v[id].v.y + shift.y;
                v.p0[2] = FB.v[id].v.z + shift.z;
                v.p1[0] = FA.v[id].v.x + shift.x;
                v.p1[1] = FA.v[id].v.y + shift.y;
                v.p1[2] = FA.v[id].v.z + shift.z;
                v.n0[0] = FB.N.x;
                v.n0[1] = FB.N.y;
                v.n0[2] = FB.N.z;
                v.n1[0] = FA.N.x;
                v.n1[1] = FA.N.y;
                v.n1[2] = FA.N.z;
                v.sunAf = color_rgba(FB.v[id].c_sun, FA.v[id].c_sun, uA, uF);
                v.t0[0] = FB.v[id].t.x;
                v.t0[1] = FB.v[id].t.y;
                v.t1[0] = FA.v[id].t.x;
                v.t1[1] = FA.v[id].t.y;
                v.rgbh0 = FB.v[id].c_rgb_hemi;
                v.rgbh1 = FA.v[id].c_rgb_hemi;
                pending.push_back(v);
            }
            pendingBase = base;
            pendingHemi = hemi;
            ++totalQuads;
        }
        if (!finalizeGroup(groups, pending, pendingBase, pendingHemi,
                dev, play, pip, static_cast<uint32_t>(i)))
            return false;
    }
    static level_meadow::LodSkips skips{};
    if (skips.note(stream.generation, skipped))
        Msg("LEVELMEADOWSKIP %u %u %s nonfinite_ssa=%u", dev, play, pip ? "pip" : "main", skipped);
    stream.lods = std::move(groups);
    return true;
}

// One armed meadow harvest: active with the transparent generation, LOD
// groups from the live lstLODs, then the sibling grass harvest for the
// batches and every scalar. Armed exactly with the transparent stream;
// unarmed runs return before touching anything. Fail closed, no D3D11.
inline void harvest(R_dsgraph_structure& dsgraph, level_live_bridge::SunInput& out,
    CDetailManager* details, uint32_t dev, uint32_t play, bool pip)
{
    if (!level_lighting_bridge::fx() || !level_lighting_bridge::active())
        return;
    if (level_live_bridge::state().failed || !out.stream.active || !out.forward.active ||
        !out.transparent.active)
        return;
    if (!level_live_bridge::collecting())
    {
        failRow("meadow_not_collecting");
        return;
    }
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        failRow("meadow_non_immediate_context");
        return;
    }
    if (out.transparent.generation == 0 || out.transparent.generation != out.stream.generation)
    {
        failRow("meadow_generation_mismatch");
        return;
    }
    out.meadow = level_meadow::Stream{};
    out.meadow.active = true;
    out.meadow.generation = out.transparent.generation;
    try
    {
        if (!buildLods(dsgraph, out.meadow, dev, play, pip))
            return;
        // Fail fast on the lod half while its reject row is still precise;
        // zeros stay legal on an active stream until the sibling fills them.
        // Interactive recovery by GPT-6.3 Astra (Codex). Grass has not
        // been collected yet and remains independent of the LOD payload.
        if (!level_live_bridge::checkEffect("meadow_lod", [&] {
                return level_meadow::validate(out.meadow, false);
            }, out.meadow.lods))
        {
            failRow("meadow_lod_invalid");
            return;
        }
        if (level_live_bridge::state().failed)
            return;
        level_grass_bridge::threw() = false;
        if (!level_grass_bridge::harvest(details, pip, out.stream.wind.image, out.meadow))
        {
            if (level_grass_bridge::threw())
                failRow("meadow_grass_rejected");
            else
                level_live_bridge::refuseView("meadow_harvest_failed");
            return;
        }
    }
    catch (...)
    {
        level_recover::latch().fatal();
        failRow("meadow_harvest_exception");
    }
}

} // namespace level_meadow_bridge
