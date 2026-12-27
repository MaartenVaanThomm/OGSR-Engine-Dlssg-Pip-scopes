// R4's own draw counts per kind from its render lists, main view, one line per dumped play frame:
// R4DUMP drawcounts play=N forward= wallmarks= emissive= particles= transparent= glass= distortion= water= hud=
// A count is a render-list entry, not a D3D draw call. wallmarks are mapWmark only, not the wallmark
// engine's static and skeleton marks. particles, glass, distortion and hud overlap: a particle in the
// distortion list counts in both, a mapHUDSorted entry counts in hud too.
// R4DUMP hudparts play=N parts= names every mapHUD entry but the lens surfaces (level_scope_lens.h).
// The scope list mapScopeHUD counts like mapHUD and is not named, as Vulkan draws neither.
// R4DUMP volumetric play=N lights=N counts the accum_volumetric calls that draw (bVolumetric lights).
// R4DUMP extra play=N faded_portals= hud_sorted= fluid_volumes= counts the portals
// fade_render draws, the mapHUDSorted entries and the fog volumes that draw.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#pragma once

#include "r4_attachment_dump.h"
#include "level_scope_lens.h"

namespace r4counts
{
enum Kind { forward, wallmarks, emissive, particles, transparent, glass, distortion, water, hud, volumetric, fadedPortals, hudSortedEntries, fluidVolumes, hudEmissive, hudLens, distortLens, kinds };
enum class List { sorted, hudSorted, emissive, hudEmissiveList, wallmarks, hud, scopeHud };

inline unsigned (&counts())[kinds]
{
    static unsigned values[kinds]{};
    return values;
}
inline std::string& hudParts()
{
    static std::string parts;
    return parts;
}
inline bool active() { return r4dump::enabled() && !RImplementation.IsRenderingPipScope(); }
inline void add(Kind kind, unsigned n = 1)
{
    if (active())
        counts()[kind] += n;
}
inline void volumetricLight() { add(volumetric); }

inline bool prefixed(const char* name, const char* prefix) { return name && !std::strncmp(name, prefix, std::strlen(prefix)); }
inline bool isWater(const SPass* pass) { return pass && pass->ps._get() && prefixed(pass->ps->cName.c_str(), "water"); }
inline bool isGlass(const SPass* pass) { return pass && pass->vs._get() && prefixed(pass->vs->cName.c_str(), "model_distort4glass"); }
inline bool isParticle(const dxRender_Visual* v) { return v && (v->Type == MT_PARTICLE_EFFECT || v->Type == MT_PARTICLE_GROUP); }

inline List& current()
{
    static List list{};
    return list;
}
inline void __fastcall entry(u32, const R_dsgraph::mapSorted_T::value_type& item)
{
    const SPass* pass = item.second.se ? item.second.se->passes[0]._get() : nullptr;
    const bool particle = isParticle(item.second.pVisual);
    switch (current())
    {
    case List::wallmarks: ++counts()[wallmarks]; return;
    case List::hud:
        level_hud_parts::add(hudParts(), item);
        [[fallthrough]];
    case List::scopeHud:
        ++counts()[hud];
        counts()[hudLens] += pipdlssg::scopeLens(level_scope_lens::passPs(pass)) == pipdlssg::ScopeLens::hud;
        return;
    case List::hudEmissiveList: ++counts()[hudEmissive]; [[fallthrough]];
    case List::emissive:
        ++counts()[emissive];
        counts()[particles] += particle;
        return;
    case List::hudSorted:
        ++counts()[hudSortedEntries];
        ++counts()[hud];
        counts()[hudLens] += pipdlssg::scopeLens(level_scope_lens::passPs(pass)) == pipdlssg::ScopeLens::hud;
        [[fallthrough]];
    case List::sorted:
        if (particle)
            ++counts()[particles];
        else if (isGlass(pass))
            ++counts()[glass];
        else if (isWater(pass))
            ++counts()[water];
        else
            ++counts()[transparent];
        return;
    }
}
inline void list(List kind, R_dsgraph::mapSorted_T& map, u32 context)
{
    if (!active())
        return;
    current() = kind;
    map.traverse_left_right(context, entry);
}

// The priority-1 graph render_forward draws.
inline void forwardGraph(R_dsgraph_structure& graph)
{
    if (!active())
        return;
    for (u32 pass = 0; pass < SHADER_PASSES_MAX; ++pass)
    {
        for (const auto& [key, value] : graph.mapNormalPasses[1][pass])
            counts()[isWater(key) ? water : forward] += static_cast<unsigned>(value.items->size() + value.trees->size());
        for (const auto& [key, value] : graph.mapMatrixPasses[1][pass])
            counts()[isWater(key) ? water : forward] += static_cast<unsigned>(value.items->size());
    }
}
inline void distortList(R_dsgraph_structure& graph)
{
    if (!active())
        return;
    for (const auto& [key, value] : graph.mapDistort)
        for (const auto& item : *value.items)
        {
            ++counts()[distortion];
            counts()[distortLens] += pipdlssg::scopeLens(level_scope_lens::passPs(key)) == pipdlssg::ScopeLens::distort;
            counts()[particles] += isParticle(item.pVisual);
            counts()[glass] += isGlass(key);
        }
}

// Once per main view, after its last list.
inline void flush()
{
    if (!active())
        return;
    unsigned(&c)[kinds] = counts();
    if (r4dump::selected())
        Msg("R4DUMP drawcounts play=%d forward=%u wallmarks=%u emissive=%u particles=%u transparent=%u "
            "glass=%u distortion=%u water=%u hud=%u", ImmersionReplay::PlayFrameIndex(), c[forward], c[wallmarks],
            c[emissive], c[particles], c[transparent], c[glass], c[distortion], c[water], c[hud]);
    if (r4dump::selected())
        {
        Msg("R4DUMP lens play=%d hud_lens=%u distort_lens=%u", ImmersionReplay::PlayFrameIndex(), c[hudLens],
            c[distortLens]);
        Msg("R4DUMP hudparts play=%d parts=%s", ImmersionReplay::PlayFrameIndex(), pipdlssg::hudPartsField(hudParts()));
        Msg("R4DUMP volumetric play=%d lights=%u", ImmersionReplay::PlayFrameIndex(), c[volumetric]);
        Msg("R4DUMP extra play=%d faded_portals=%u hud_sorted=%u fluid_volumes=%u hud_emissive=%u",
            ImmersionReplay::PlayFrameIndex(), c[fadedPortals], c[hudSortedEntries], c[fluidVolumes], c[hudEmissive]);
    }
    std::memset(c, 0, sizeof(c));
    hudParts().clear();
}
}
