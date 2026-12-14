// Ordered static candidates after R4 portal, frustum, HOM and SSA tests.
// GPT-6.3 Astra (Codex). Pointers only identify nodes within one CPU graph.
// N4.2 surface progressive guards and absolute IB range by Amazon Ergo 1.0
// (Bedrock US), model ID us.amazon.ergo-1.0, provider amazon-bedrock,
// December 2026.
// N4.3 instanced ST/PM grouping and LEVELTREE receipts by Amazon Ergo 1.0
// (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0; amazon-bedrock).
#pragma once
#include "../../Include/level_foliage.h"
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
    // N4.3: stable source identity and one per-visual tree payload. type is the
    // original fmesh.h visual type; treePm selects the slide-window path.
    u32 type = 0;
    bool tree = false;
    bool treePm = false;
    level_view::TreeInstance treeInstance{};
};
struct TreeGroup
{
    u32 type = 0;
    u32 material = 0;
    level_view::Draw geometry{}; // full source range, before the selected PM window
    std::vector<Window> windows; // full source window table
    int32_t lod = -1;            // selected PM window, or -1 for ST
    u32 batch = 0;
};
struct Sample
{
    std::vector<level_view::Draw> draws;
    std::vector<level_view::TreeBatch> trees;
    std::vector<TreeGroup> treeGroups;
    level_catalog::Fnv1a64 lod, candidates, traversal;
    u32 count{}, progressive{}, empty{}, skipped{}, sectors{}, treeZero{};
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
    bool foliage{};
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
    auto trees = std::move(s.trees);
    trees.clear();
    auto groups = std::move(s.treeGroups);
    groups.clear();
    s = {};
    s.draws = std::move(draws);
    s.trees = std::move(trees);
    s.treeGroups = std::move(groups);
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

inline bool sameTreeGroup(const TreeGroup& group, const Mesh& mesh, int32_t lod)
{
    const level_view::Draw& a = group.geometry;
    const level_view::Draw& b = mesh.draw;
    if (group.type != mesh.type || group.material != mesh.draw.material || group.lod != lod ||
        a.material != b.material || a.vb != b.vb || a.ib != b.ib || a.stride != b.stride ||
        a.baseVertex != b.baseVertex || a.vertexCount != b.vertexCount ||
        a.firstIndex != b.firstIndex || a.indexCount != b.indexCount)
        return false;
    if (group.windows.size() != mesh.windows.size())
        return false;
    for (size_t i = 0; i < group.windows.size(); ++i)
    {
        if (group.windows[i].offset != mesh.windows[i].offset ||
            group.windows[i].vertices != mesh.windows[i].vertices ||
            group.windows[i].triangles != mesh.windows[i].triangles)
            return false;
    }
    return true;
}

// N4.3 tree candidate. Grouping is deliberately on the full source identity
// (type, shader, geometry/base spans, all windows and selected LOD), never on
// the renderer's CRC alone. The first compatible candidate owns the draw and
// batch; later instances append in encounter order and count as skipped.
inline bool observeTree(const Mesh& mesh, float ssa, level_view::Draw d)
{
    auto& s = collecting->sample;
    if (!collecting->surface || !collecting->foliage)
    {
        s.invalid = true;
        return collecting->native;
    }

    int32_t selectedLod = -1;
    if (mesh.treePm)
    {
        if (mesh.windows.empty())
        {
            s.invalid = true;
            return collecting->native;
        }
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
        for (u32 v : {d.visual, index, w.offset, w.vertices, w.triangles}) word(s.lod, v);
        if (!w.triangles)
        {
            // A zero-triangle PM selection is an empty progressive decision,
            // never a drawn batch. It contributes to treeZero only here.
            ++s.progressive;
            ++s.empty;
            ++s.treeZero;
            return collecting->native;
        }
        if (!w.vertices)
        {
            s.invalid = true;
            return collecting->native;
        }
        const uint64_t relativeEnd = static_cast<uint64_t>(w.offset) + static_cast<uint64_t>(w.triangles) * 3u;
        const uint64_t absoluteEnd = static_cast<uint64_t>(d.firstIndex) + relativeEnd;
        if (w.vertices > d.vertexCount || relativeEnd > d.indexCount ||
            d.ib >= collecting->ibCounts.size() || absoluteEnd > collecting->ibCounts[d.ib])
        {
            s.invalid = true;
            return collecting->native;
        }
        d.vertexCount = w.vertices;
        d.firstIndex += w.offset;
        d.indexCount = w.triangles * 3u;
        selectedLod = static_cast<int32_t>(index);
    }
    else
    {
        if (mesh.type != level_foliage::kTreeTypeST || !mesh.windows.empty() ||
            d.vertexCount == 0 || d.indexCount == 0 || (d.indexCount % 3u) != 0u)
        {
            s.invalid = true;
            return collecting->native;
        }
    }

    for (const TreeGroup& group : s.treeGroups)
    {
        if (!sameTreeGroup(group, mesh, selectedLod))
            continue;
        ++s.skipped;
        level_view::TreeBatch& batch = s.trees[group.batch];
        if (batch.instances.size() >= 0xFFFFFFFFull)
        {
            s.invalid = true;
            return collecting->native;
        }
        batch.instances.push_back(mesh.treeInstance);
        return collecting->native;
    }

    if (s.draws.size() >= 0xFFFFFFFFull || s.trees.size() >= 0xFFFFFFFFull)
    {
        s.invalid = true;
        return collecting->native;
    }
    d.ordinal = static_cast<u32>(s.draws.size());
    s.draws.push_back(d);

    level_view::TreeBatch batch{};
    batch.ordinal = d.ordinal;
    batch.lod = selectedLod;
    batch.instances.push_back(mesh.treeInstance);
    const u32 batchIndex = static_cast<u32>(s.trees.size());
    s.trees.push_back(std::move(batch));

    TreeGroup group{};
    group.type = mesh.type;
    group.material = mesh.draw.material;
    group.geometry = mesh.draw;
    group.windows = mesh.windows;
    group.lod = selectedLod;
    group.batch = batchIndex;
    s.treeGroups.push_back(std::move(group));
    // progressive counts issued PM batches only; merged PM candidates were
    // already accounted as skipped above.
    if (mesh.treePm)
        ++s.progressive;
    return collecting->native;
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
    if (!mesh.tree && !mesh.draw.indexCount)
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
    if (mesh.tree)
        return observeTree(mesh, ssa, d);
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
    if (s.treeZero > s.empty || (!scene.foliage && !s.trees.empty()))
        s.invalid = true;
    if (s.play < 0 && !s.invalid) return;
    Msg("CORDONLIVE play=%d dev=%u sector=%u sectors=%u traversal=%016llx candidates=%u visible=%016llx skipped=%u progressive=%u empty=%u lod=%016llx draws=%zu issued=%016llx invalid=%u",
        s.play, Device.dwFrame, sector, s.sectors, s.traversal.state, s.count, s.candidates.state, s.skipped, s.progressive,
        s.empty, s.lod.state, s.draws.size(), level_live::hashDraws(s.draws.data(), s.draws.size()), unsigned(s.invalid));
    if (scene.foliage && s.play >= 0)
    {
        const uint32_t instances = level_foliage::count(s.trees);
        Msg("LEVELTREE %u main %u %u %016llx %u", Device.dwFrame,
            static_cast<unsigned>(s.trees.size()), instances,
            static_cast<unsigned long long>(level_foliage::hash(s.trees)), s.treeZero);
    }
}
void referenceFrame();
}
