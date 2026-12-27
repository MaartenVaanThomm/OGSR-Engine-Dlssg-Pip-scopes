// Engine-side helpers of the -vk_collect route (N7 V3a): static draw extras, the
// sun caster capture and the removed-caster control. Standard C++20 only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#pragma once

#include <cstdio>
#include <optional>
#include <string_view>

#include "level_live.h"
#include "level_pip_cutout.h"
#include "vk_frame.h"

namespace vk_collect
{
// StaticExtra::wind: 0 none, 1 trunk, 2 still, 3 branch. level_pip_wind::Variant
// orders these differently.
inline uint32_t windKind(level_pip_wind::Variant variant) noexcept
{
    switch (variant)
    {
    case level_pip_wind::Variant::Trunk: return 1;
    case level_pip_wind::Variant::Still: return 2;
    case level_pip_wind::Variant::Branch: return 3;
    default: return 0;
    }
}

// One record per scene draw (N7_FRAME_FORMAT.md). surface(draw) returns the draw's
// surface binding or null. False rejects the frame.
template <class Surface>
bool staticExtra(const level_view::View& view, Surface&& surface, std::vector<vk_frame::StaticExtra>& out)
{
    out.assign(view.draws.size(), vk_frame::StaticExtra{});
    if (view.staticAref)
    {
        const auto& shaders = view.staticAref->pixelShaders;
        if (shaders.size() != view.draws.size())
            return false;
        for (size_t i = 0; i < out.size(); ++i)
            if (!shaders[i].empty())
                out[i] = {view.staticAref->threshold, 1u, 0u, 0u};
    }
    const bool wind = level_view::treeWindEnabled(view);
    for (const level_view::TreeBatch& tree : view.trees)
    {
        if (tree.ordinal >= out.size())
            return false;
        vk_frame::StaticExtra& extra = out[tree.ordinal];
        if (wind)
            extra.wind = windKind(tree.wind.variant);
        if (!level_view::treeAlphaRef(view))
            continue;
        const level_surface::Binding* binding = surface(view.draws[tree.ordinal]);
        if (!binding || binding->kind != level_surface::Kind::Cutout)
            continue;
        const std::optional<float> alphaRef =
            level_pip_cutout::selectAlphaRef(view, view.draws[tree.ordinal], &tree, *binding);
        if (!alphaRef)
            return false;
        extra.cutout = 1;
        extra.alphaRef = *alphaRef;
    }
    return true;
}

// Sections the module draws. The collector builds, checks and captures the full view;
// submitFrame gets only these. V3 draws none; V4 and V5 add a bit in the commit that draws it.
inline constexpr uint32_t submittedSections = vk_frame::Section::wind | vk_frame::Section::sun | vk_frame::Section::local |
    vk_frame::Section::wallmarks | vk_frame::Section::meadow |
    vk_frame::Section::equipment | vk_frame::Section::emissive | vk_frame::Section::forward |
    vk_frame::Section::blended | vk_frame::Section::display;

inline vk_frame::View submittedView(vk_frame::View view, uint32_t allowed = submittedSections) noexcept
{
    const auto trim = [allowed](uint32_t bit, auto*& pointer) {
        if (!(allowed & bit))
            pointer = nullptr;
    };
    namespace s = vk_frame::Section;
    trim(s::display, view.display);
    trim(s::wind, view.wind);
    trim(s::sun, view.sun);
    trim(s::local, view.local);
    trim(s::wallmarks, view.wallmarks);
    trim(s::meadow, view.meadow);
    trim(s::equipment, view.equipment);
    trim(s::emissive, view.emissive);
    trim(s::forward, view.forward);
    trim(s::blended, view.blended);
    view.sections &= allowed;
    return view;
}

// Static draws (scene ordinals) with alpha test or wind. A tree batch is one draw.
struct StaticCounts
{
    uint32_t cutoutTree = 0, cutoutStatic = 0, wind = 0;
};
inline StaticCounts staticCounts(const level_view::View& view, const std::vector<vk_frame::StaticExtra>& extra)
{
    std::vector<bool> tree(extra.size());
    for (const level_view::TreeBatch& batch : view.trees)
        if (batch.ordinal < tree.size())
            tree[batch.ordinal] = true;
    StaticCounts out;
    for (size_t i = 0; i < extra.size(); ++i)
    {
        if (extra[i].cutout)
            ++(tree[i] ? out.cutoutTree : out.cutoutStatic);
        if (extra[i].wind)
            ++out.wind;
    }
    return out;
}

// The removed-caster control: drops the first static caster of one cascade that
// matches and closes the ordinal gap, so the frame stays valid and only the
// comparison against the reference can find it.
namespace detail
{
inline void closeOrdinalGap(level_shadow::Cascade& cascade, uint32_t gap) noexcept
{
    for (auto& draw : cascade.statics)
        if (draw.ordinal > gap)
            --draw.ordinal;
    for (auto& tree : cascade.trees)
        if (tree.draw.ordinal > gap)
            --tree.draw.ordinal;
    for (auto& model : cascade.models)
        if (model.ordinal > gap)
            --model.ordinal;
}
} // namespace detail

// The same for the first tree record of a visual: all its instances go.
inline bool dropTree(level_shadow::Cascade& cascade, int64_t visual, level_shadow::Static& dropped)
{
    for (size_t at = 0; at < cascade.trees.size(); ++at)
    {
        if (cascade.trees[at].draw.visual != visual)
            continue;
        dropped = cascade.trees[at].draw;
        --cascade.treeBatches;
        cascade.treeInstances -= static_cast<uint32_t>(cascade.trees[at].instances.size());
        cascade.trees.erase(cascade.trees.begin() + at);
        detail::closeOrdinalGap(cascade, dropped.ordinal);
        return true;
    }
    return false;
}

template <class Match>
bool dropCaster(level_shadow::Cascade& cascade, level_shadow::Static& dropped, Match&& match)
{
    size_t at = 0;
    while (at < cascade.statics.size() && !match(cascade.statics[at]))
        ++at;
    if (at == cascade.statics.size())
        return false;
    dropped = cascade.statics[at];
    cascade.statics.erase(cascade.statics.begin() + at);
    detail::closeOrdinalGap(cascade, dropped.ordinal);
    return true;
}

inline bool dropCaster(level_shadow::Cascade& cascade, level_shadow::Static& dropped)
{
    return dropCaster(cascade, dropped, [](const level_shadow::Static&) { return true; });
}

// Which caster the control removes. Offview: a visual the main view does not draw,
// so its shadow can only come from the caster stream. Visual: the one predict_casters.py
// named. Unknown text matches nothing.
enum class DropKind { Any, Offview, Cutout, Visual, Tree, Unknown };
// N of ":visual=N" (a static) or ":tree=N" (a tree record), or -1.
inline int64_t dropVisual(const char* text) noexcept
{
    const char* digits = !std::strncmp(text, ":visual=", 8) ? text + 8
        : !std::strncmp(text, ":tree=", 6) ? text + 6 : nullptr;
    if (!digits || !*digits)
        return -1;
    int64_t visual = 0;
    for (const char* at = digits; *at; ++at)
    {
        if (*at < '0' || *at > '9' || visual > 0xffffff)
            return -1;
        visual = visual * 10 + (*at - '0');
    }
    return visual;
}
inline DropKind dropKind(const char* text) noexcept
{
    if (!*text)
        return DropKind::Any;
    if (!std::strcmp(text, ":offview"))
        return DropKind::Offview;
    if (dropVisual(text) >= 0)
        return text[1] == 't' ? DropKind::Tree : DropKind::Visual;
    return std::strcmp(text, ":cutout") ? DropKind::Unknown : DropKind::Cutout;
}

inline bool dropCaster(
    level_shadow::Cascade& cascade, const level_view::View& view, DropKind kind, level_shadow::Static& dropped,
    int64_t visual = -1)
{
    if (kind == DropKind::Tree)
        return dropTree(cascade, visual, dropped);
    return dropCaster(cascade, dropped, [&](const level_shadow::Static& s) {
        if (kind == DropKind::Offview)
        {
            for (const level_view::Draw& draw : view.draws)
                if (draw.visual == s.visual)
                    return false;
            return true;
        }
        if (kind == DropKind::Cutout)
            return s.mode == level_shadow::Mode::Cutout;
        if (kind == DropKind::Visual)
            return s.visual == visual;
        return kind == DropKind::Any;
    });
}

// Caster records in the word layout of DX12's .issued/.trees/.models receipts,
// which N7-V0 compare.py reads, taken from the packed frame.
struct CasterWords
{
    std::vector<uint32_t> statics, trees, models;
};

namespace detail
{
inline uint32_t bits(float value) noexcept
{
    uint32_t word;
    std::memcpy(&word, &value, 4);
    return word;
}
inline void floats(const float* values, size_t count, std::vector<uint32_t>& out)
{
    for (size_t i = 0; i < count; ++i)
        out.push_back(bits(values[i]));
}
inline void level(const vk_frame::LevelDraw& d, std::vector<uint32_t>& out)
{
    out.insert(out.end(),
        {d.ordinal, d.visual, d.material, d.vb, d.ib, d.stride, d.baseVertex, d.vertexCount, d.firstIndex,
            d.indexCount, static_cast<uint32_t>(d.lod), d.set, d.mode, d.image, bits(d.alphaRef), d.uvOffset});
}
inline void words64(uint64_t value, std::vector<uint32_t>& out)
{
    out.push_back(static_cast<uint32_t>(value));
    out.push_back(static_cast<uint32_t>(value >> 32));
}
} // namespace detail

inline CasterWords casterWords(const vk_frame::Frame& frame, const vk_frame::CasterGraph& graph)
{
    CasterWords out;
    for (uint32_t i = 0; i < graph.staticCount; ++i)
        detail::level(graph.statics[i], out.statics);
    for (uint32_t i = 0; i < graph.treeCount; ++i)
    {
        const vk_frame::TreeDraw& t = graph.trees[i];
        detail::level(t.level, out.trees);
        out.trees.push_back(t.kind);
        out.trees.push_back(t.instanceCount);
        detail::floats(t.instances, size_t{t.instanceCount} * 16u, out.trees);
    }
    for (uint32_t i = 0; i < graph.modelCount; ++i)
    {
        const vk_frame::ModelDraw& d = graph.models[i];
        const vk_frame::Mesh* mesh = d.mesh < frame.meshCount ? &frame.meshes[d.mesh] : nullptr;
        auto& w = out.models;
        w.insert(w.end(), {d.ordinal, d.type, d.object, d.child});
        detail::words64(d.model, w);
        w.insert(w.end(), {detail::bits(d.lod), d.firstIndex, d.indexCount, d.vertexCount,
                              mesh ? mesh->influences : 0u});
        detail::words64(mesh ? mesh->hash : 0u, w);
        detail::words64(d.image < frame.imageCount ? frame.images[d.image].hash : 0u, w);
        w.push_back(detail::bits(d.alphaRef));
        w.push_back(d.boneCount);
        detail::floats(d.objectWorld, 16, w);
        detail::floats(d.world, 16, w);
        detail::floats(d.wvp, 16, w);
        if (d.boneCount)
            detail::floats(d.palette, size_t{d.boneCount} * 12u, w);
    }
    return out;
}

// Writes main.sun{0,1,2}.{issued,trees,models} into an existing directory.
inline bool writeSunCapture(const vk_frame::Frame& frame, const std::wstring& directory)
{
    if (!frame.views || !frame.views[0].sun || directory.empty())
        return false;
    const auto write = [](const std::wstring& path, const std::vector<uint32_t>& words) {
        FILE* file = nullptr;
        if (_wfopen_s(&file, path.c_str(), L"wb") || !file)
            return false;
        const bool ok = words.empty() || std::fwrite(words.data(), 4, words.size(), file) == words.size();
        return std::fclose(file) == 0 && ok;
    };
    for (uint32_t c = 0; c < 3u; ++c)
    {
        const CasterWords words = casterWords(frame, frame.views[0].sun->cascades[c]);
        const std::wstring base = directory + L"\\main.sun" + std::to_wstring(c);
        if (!write(base + L".issued", words.statics) || !write(base + L".trees", words.trees) ||
            !write(base + L".models", words.models))
            return false;
    }
    return true;
}

// Writes main.lights into an existing directory: "R5LT", the light count, the view and projection,
// then the submitted level_lighting::Light rows (view space).
inline bool writeLightCapture(const vk_frame::Frame& frame, const std::wstring& directory)
{
    if (!frame.views || !frame.views[0].deferred || directory.empty())
        return false;
    const vk_game::DeferredPacket& packet = *frame.views[0].deferred;
    FILE* file = nullptr;
    if (_wfopen_s(&file, (directory + L"\\main.lights").c_str(), L"wb") || !file)
        return false;
    const uint32_t header[2]{0x544C3552u, packet.lightCount}; // "R5LT"
    bool ok = std::fwrite(header, 4, 2, file) == 2 && std::fwrite(packet.view, 4, 16, file) == 16 &&
        std::fwrite(packet.projection, 4, 16, file) == 16;
    ok = ok && (!packet.lightCount ||
        std::fwrite(packet.lights, sizeof(level_lighting::Light), packet.lightCount, file) == packet.lightCount);
    return std::fclose(file) == 0 && ok;
}

// The packer takes wind from the shadow stream only; an inactive sun has none.
inline vk_frame::Wind frameWind(const level_shadow::Wind& w) noexcept
{
    vk_frame::Wind out{};
    out.image = w.image, out.direction = w.direction, out.velocity = w.velocity;
    std::memcpy(out.anim, w.anim, sizeof out.anim);
    std::memcpy(out.setup, w.setup, sizeof out.setup);
    return out;
}

// Section bits of the pointers the packer filled.
inline uint32_t armedSections(const vk_frame::View& v) noexcept
{
    const void* pointers[] = {v.wind, v.sun, v.local, v.wallmarks, v.meadow, v.equipment, v.emissive, v.forward, v.blended,
        v.display};
    uint32_t sections = 0;
    for (uint32_t i = 0; i < std::size(pointers); ++i)
        if (pointers[i])
            sections |= 1u << i;
    return sections;
}

// A loading view (no play number) has no frame to judge. With the world shown
// before the route starts the collector arms it like a play frame (M2), but the
// module may still refuse it. Its rejection drops the frame; every other status, and any rejection in play, is fatal.
// A comparison run (reference replay) may drop nothing: its frames before play
// feed the exposure history.
inline bool dropPlay(uint32_t play, bool comparison) noexcept
{
    return !comparison && play == level_live::kUnavailablePlay;
}

// A window resized inside a frame leaves that view at the old size. Outside a comparison
// run it is dropped, in play too; the next frame is calculated at the new size.
inline bool resizeDrop(std::string_view token, bool comparison) noexcept
{
    return !comparison && token.substr(0, 11) == "view_extent";
}

inline bool dropSubmit(uint32_t status, uint32_t play, bool comparison) noexcept
{
    return status == static_cast<uint32_t>(vk_frame::Status::Rejected) && dropPlay(play, comparison);
}
// submitFrame succeeded with Status::Skipped: nothing was presented. Interactive play takes it
// as a late drop (the next view cuts its history); a comparison run has lost a frame if it
// was a play frame, and before play only counts it.
enum class SkippedFrame { lateDrop, preplay, fatal };
inline SkippedFrame skippedFrame(uint32_t play, bool comparison) noexcept
{
    if (!comparison)
        return SkippedFrame::lateDrop;
    return play == level_live::kUnavailablePlay ? SkippedFrame::preplay : SkippedFrame::fatal;
}
} // namespace vk_collect
