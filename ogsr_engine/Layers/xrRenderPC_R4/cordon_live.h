// Ordered static candidates after R4 portal, frustum, HOM and SSA tests.
// GPT-6.3 Astra (Codex). Pointers only identify nodes within one CPU graph.
// N4.2 surface progressive guards and absolute IB range by Amazon Ergo 1.0
// (Bedrock US), model ID us.amazon.ergo-1.0, provider amazon-bedrock,
// December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).
#pragma once
#include "../../Include/level_live.h"
#include "../../xrGame/ImmersionReplay.h"
#include <unordered_map>

extern float ps_r__LOD_k;

namespace cordon_live
{
struct Window { u32 offset, vertices, triangles; };
struct Mesh
{
    level_view::Draw draw{};
    std::vector<Window> windows;
    bool progressive = false; // N4.2: type 2 must never fall back to the full range
};
struct Sample
{
    std::vector<level_view::Draw> draws;
    level_catalog::Fnv1a64 lod, candidates, traversal;
    u32 count{}, progressive{}, empty{}, skipped{}, sectors{};
    bool invalid{};
    int play = -1;
    Fmatrix vp{};
};
struct Scene
{
    std::unordered_map<const dxRender_Visual*, u32> ids;
    std::vector<Mesh> meshes;
    std::vector<u32> ibCounts; // normal IB container sizes, surface mode only
    Sample sample;
    bool native{};
    bool surface{};
};
inline Scene scene;
// Only the job inside main_pass_static collects. Shadow and secondary contexts
// on other threads must never append to a main-view record.
inline thread_local Scene* collecting = nullptr;

inline int capturePlay(int play)
{
    switch (play)
    {
    case 50: case 250: case 800: case 1600: case 1760:
    case 1768: case 1769: case 1770: case 1775: case 1900: return play;
    default: return -1;
    }
}

inline void begin()
{
    if (scene.meshes.empty()) return;
    auto& s = scene.sample;
    auto draws = std::move(s.draws);
    draws.clear();
    s = {};
    s.draws = std::move(draws);
    s.play = ImmersionReplay::Recording() ? ImmersionReplay::PlayFrameIndex() : -1;
    s.vp = Device.mFullTransform;
    collecting = &scene;
}

inline void word(level_catalog::Fnv1a64& hash, u32 value) { hash.updateBytes(&value, sizeof(value)); }
inline void visit(u32 sector, u32 frustums)
{
    if (!collecting) return;
    auto& s = collecting->sample;
    ++s.sectors;
    word(s.traversal, sector);
    word(s.traversal, frustums);
}

inline bool observe(const dxRender_Visual* visual, float ssa)
{
    auto& s = collecting->sample;
    const auto found = collecting->ids.find(visual);
    if (found == collecting->ids.end())
    {
        s.invalid = true;
        return collecting->native;
    }
    const auto& mesh = collecting->meshes[found->second];
    ++s.count;
    word(s.candidates, found->second);
    if (!mesh.draw.indexCount)
    {
        ++s.skipped;
        return collecting->native;
    }
    auto d = mesh.draw;
    if (collecting->surface)
    {
        if (d.ib >= collecting->ibCounts.size() ||
            static_cast<uint64_t>(d.firstIndex) + d.indexCount > collecting->ibCounts[d.ib])
        {
            s.invalid = true;
            return collecting->native;
        }
    }
    if (mesh.progressive && mesh.windows.empty())
    {
        s.invalid = true;
        return collecting->native;
    }
    if (!mesh.windows.empty())
    {
        const float lod = level_live::progressiveRenderLod(
            level_live::lodFromScreenArea(ssa, r_ssaGLOD_start, r_ssaGLOD_end), ps_r__LOD_k);
        u32 index{};
        std::string error;
        if (!level_live::progressiveWindowIndex(lod, static_cast<u32>(mesh.windows.size()), index, error))
        {
            s.invalid = true;
            return collecting->native;
        }
        const auto& w = mesh.windows[index];
        ++s.progressive;
        for (u32 v : {d.visual, index, w.offset, w.vertices, w.triangles}) word(s.lod, v);
        if (!w.triangles)
        {
            ++s.empty;
            return collecting->native;
        }
        if (w.vertices == 0)
        {
            s.invalid = true;
            return collecting->native;
        }
        const uint64_t relativeEnd = static_cast<uint64_t>(w.offset) + static_cast<uint64_t>(w.triangles) * 3u;
        if (w.vertices > d.vertexCount || relativeEnd > d.indexCount)
        {
            s.invalid = true;
            return collecting->native;
        }
        if (collecting->surface &&
            (d.ib >= collecting->ibCounts.size() ||
             static_cast<uint64_t>(d.firstIndex) + relativeEnd > collecting->ibCounts[d.ib]))
        {
            s.invalid = true;
            return collecting->native;
        }
        d.vertexCount = w.vertices;
        d.firstIndex += w.offset;
        d.indexCount = w.triangles * 3;
    }
    d.ordinal = static_cast<u32>(s.draws.size());
    s.draws.push_back(d);
    return collecting->native;
}

inline void finish(u32 sector)
{
    if (!collecting) return;
    collecting = nullptr;
    auto& s = scene.sample;
    if (s.play < 0 && !s.invalid) return;
    Msg("CORDONLIVE play=%d dev=%u sector=%u sectors=%u traversal=%016llx candidates=%u visible=%016llx skipped=%u progressive=%u empty=%u lod=%016llx draws=%zu issued=%016llx invalid=%u",
        s.play, Device.dwFrame, sector, s.sectors, s.traversal.state, s.count, s.candidates.state, s.skipped, s.progressive,
        s.empty, s.lod.state, s.draws.size(), level_live::hashDraws(s.draws.data(), s.draws.size()), unsigned(s.invalid));
}
void referenceFrame();
}
