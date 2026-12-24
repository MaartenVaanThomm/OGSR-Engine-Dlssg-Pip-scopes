// Level-load hooks of the shared CPU collection (N7 V3). The catalog entry code
// is DX12's (r4_loader.cpp at d1c6ee9f0).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "stdafx.h"
#include "r4.h"

#include "../xrRender/FBasicVisual.h"
#include "../xrRender/FVisual.h"
#include "../../xr_3da/fmesh.h"
#include "../../xr_3da/xrLevel.h"
#include "../../xr_3da/vk_startup.h"
#include "../../Include/level_backend.h"
#include "../../Include/level_catalog.h"
#include "level_live_bridge.h"
#include "level_texture_loader.h"
#include "level_gloss_loader.h"
#include "level_ui_images.h"
#include "level_collect_load.h"

#include <limits>

namespace level_collect_load
{
namespace
{
void readSlideWindows(IReader* reader, u32 visualIndex, const char* tag, std::vector<level_catalog::SlideWindow>& out)
{
    if (!reader)
        FATAL("level_catalog: failed to open %s SWI chunk for visual %u", tag, visualIndex);
    if (reader->length() < 20)
        FATAL("level_catalog: truncated %s SWI header for visual %u", tag, visualIndex);
    reader->advance(16);
    const u32 swCount = reader->r_u32();
    const u64 expectedBytes = static_cast<u64>(swCount) * sizeof(FSlideWindow);
    if (expectedBytes > (std::numeric_limits<u32>::max)() || expectedBytes != static_cast<u64>(reader->elapsed()))
        FATAL("level_catalog: invalid %s SWI count %u for visual %u", tag, swCount, visualIndex);
    out.resize(swCount);
    for (u32 i = 0; i < swCount; ++i)
    {
        FSlideWindow sw{};
        reader->r(&sw, sizeof(FSlideWindow));
        out[i] = {sw.offset, sw.num_tris, sw.num_verts};
    }
}

void registerCatalogVisual(dxRender_Visual* V, u32 index, const ogf_header& H, IReader* chunk)
{
    auto& cat = level_catalog::instance();
    if (V->Type != H.type || V->getLevelShaderId() != H.shader_id)
        FATAL("level_catalog: header mismatch at visual %u (type %u vs %u, shader %u vs %u)",
              index, unsigned(V->Type), unsigned(H.type), unsigned(V->getLevelShaderId()), unsigned(H.shader_id));

    level_catalog::VisualEntry entry{};
    entry.levelIndex = index;
    entry.type = H.type;
    entry.shaderId = H.shader_id;

    std::vector<level_catalog::SlideWindow> normalWins;
    std::vector<level_catalog::SlideWindow> altWins;

    chunk->seek(0);
    const u32 gSize = chunk->find_chunk(OGF_GCONTAINER);
    if (gSize != 0)
    {
        if (gSize != 24)
            FATAL("level_catalog: invalid OGF_GCONTAINER size %u at visual %u", gSize, index);
        entry.normal.ref.valid = true;
        entry.normal.ref.vbId = chunk->r_u32();
        entry.normal.ref.vBase = chunk->r_u32();
        entry.normal.ref.vCount = chunk->r_u32();
        entry.normal.ref.ibId = chunk->r_u32();
        entry.normal.ref.iBase = chunk->r_u32();
        entry.normal.ref.iCount = chunk->r_u32();

        chunk->seek(0);
        const bool hasInlineSWI = chunk->find_chunk(OGF_SWIDATA) != 0;
        chunk->seek(0);
        const u32 globalSWISize = chunk->find_chunk(OGF_SWICONTAINER);
        if (hasInlineSWI && globalSWISize != 0)
            FATAL("level_catalog: visual %u has both OGF_SWIDATA and OGF_SWICONTAINER", index);

        if (hasInlineSWI)
        {
            chunk->seek(0);
            IReader* lods = chunk->open_chunk(OGF_SWIDATA);
            readSlideWindows(lods, index, "normal", normalWins);
            lods->close();
            entry.normal.ref.lodCount = static_cast<u32>(normalWins.size());
        }
        else if (globalSWISize != 0)
        {
            if (globalSWISize != 4)
                FATAL("level_catalog: invalid OGF_SWICONTAINER size %u at visual %u", globalSWISize, index);
            const u32 swiId = chunk->r_u32();
            if (swiId >= cat.globalSWIs.size())
                FATAL("level_catalog: OGF_SWICONTAINER id %u out of bounds (%zu) at visual %u", swiId, cat.globalSWIs.size(), index);
            normalWins = cat.globalSWIs[swiId];
            entry.normal.ref.lodCount = static_cast<u32>(normalWins.size());
        }

        chunk->seek(0);
        if (chunk->find_chunk(OGF_FASTPATH) != 0)
        {
            chunk->seek(0);
            IReader* fast = chunk->open_chunk(OGF_FASTPATH);
            if (!fast)
                FATAL("level_catalog: failed to open OGF_FASTPATH at visual %u", index);
            const u32 fastGSize = fast->find_chunk(OGF_GCONTAINER);
            if (fastGSize != 24)
                FATAL("level_catalog: invalid OGF_FASTPATH OGF_GCONTAINER size %u at visual %u", fastGSize, index);
            entry.alternate.ref.valid = true;
            entry.alternate.ref.vbId = fast->r_u32();
            entry.alternate.ref.vBase = fast->r_u32();
            entry.alternate.ref.vCount = fast->r_u32();
            entry.alternate.ref.ibId = fast->r_u32();
            entry.alternate.ref.iBase = fast->r_u32();
            entry.alternate.ref.iCount = fast->r_u32();

            fast->seek(0);
            if (fast->find_chunk(OGF_SWIDATA) != 0)
            {
                fast->seek(0);
                IReader* def = fast->open_chunk(OGF_SWIDATA);
                readSlideWindows(def, index, "alternate", altWins);
                def->close();
                entry.alternate.ref.lodCount = static_cast<u32>(altWins.size());
            }
            fast->close();
        }
    }
    else
    {
        chunk->seek(0);
        if (chunk->find_chunk(OGF_FASTPATH) != 0)
            FATAL("level_catalog: visual %u has OGF_FASTPATH without OGF_GCONTAINER", index);
    }

    if (const auto* f = smart_cast<const Fvisual*>(V))
    {
        auto checkRef = [&](const char* tag, const level_geometry::GeometryRef& a, const level_geometry::GeometryRef& b) {
            if (a.valid != b.valid || (a.valid && (a.vbId != b.vbId || a.vBase != b.vBase || a.vCount != b.vCount ||
                a.ibId != b.ibId || a.iBase != b.iBase || a.iCount != b.iCount || a.lodCount != b.lodCount)))
            {
                FATAL("level_catalog: Fvisual %s mismatch at visual %u", tag, index);
            }
        };
        checkRef("normal", entry.normal.ref, f->lv_normal);
        checkRef("alternate", entry.alternate.ref, f->lv_fast);
    }

    if (!cat.addVisual(entry, normalWins.data(), static_cast<u32>(normalWins.size()), altWins.data(), static_cast<u32>(altWins.size())))
        FATAL("level_catalog: %s", cat.lastError.c_str());
}
} // namespace

void begin()
{
    auto& cat = level_catalog::instance();
    if (!cat.begin(true))
        FATAL("level_catalog: %s", cat.lastError.c_str());
    if (!level_backend::levelBegin())
        FATAL("level_backend::levelBegin failed");
    level_live_bridge::onLevelLoad();
}

void visual(dxRender_Visual* V, u32 index, const ogf_header& H, IReader* chunk)
{
    registerCatalogVisual(V, index, H, chunk);
    if (!level_live_bridge::enabled())
        return;
    level_geometry::GeometryRef liveNormal{}, liveAlternate{};
    if (const auto* mesh = smart_cast<const Fvisual*>(V))
    {
        liveNormal = mesh->lv_normal;
        liveAlternate = mesh->lv_fast;
    }
    level_live_bridge::noteVisual(V, index, V->Type, V->getLevelShaderId(), liveNormal, liveAlternate);
}

void finish(const xr_vector<ref_shader>& shaders)
{
    auto& cat = level_catalog::instance();
    if (!cat.finalize())
        FATAL("level_catalog: %s", cat.lastError.c_str());
    if (!level_backend::levelEnd())
        FATAL("level_backend::levelEnd failed");
    Msg("LEVELCAT ready shaders=%zu visuals=%zu", cat.shaders.size(), cat.visuals.size());
    level_texture_loader::load(shaders);
}

void unload()
{
    auto& cat = level_catalog::instance();
    if (!cat.active)
        return;
    Msg("LEVELCAT unload");
    level_live_bridge::onLevelUnload();
    if (!level_backend::levelUnload())
        FATAL("level_backend::levelUnload failed");
    cat.clear();
    level_texture_loader::unload();
    level_gloss_loader::unload();
    level_ui_images::clear(); // the shared sample-image cache goes with the level
}
} // namespace level_collect_load
