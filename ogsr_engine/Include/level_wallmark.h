#pragma once
// Portable, API-independent wallmark stream (B). Standalone standard C++20
// header (C++ standard library + level_catalog.h / level_texture.h only): no
// D3D/DXGI/Vulkan/engine types appear here and level_view.h is not included by
// this header. level_view.h includes this header instead and appends one
// level_wallmark::Stream wallmarks{} at the end of level_view::View, so the
// producer, both render adapters and the observer validate the same words.
// Additive only: every earlier mode keeps its exact previous bytes.
//
// One Draw names one submitted wallmark draw in one playback view. ordinal is
// the dense submitted order inside the view (0..draws.size()-1), visual is the
// catalog level index, material is the catalog shaderId, image is the actual
// stage-0 texture index and distance2 is the squared view-space distance the
// producer measured against the stream eye (used only for near-to-far order).
// vb/ib/stride/baseVertex/vertexCount/firstIndex/indexCount describe the exact
// index range of the mark, uvOffset records the TEXCOORD0 element byte offset
// (always 24 or 28) that selects the adapter input layout.
//
// select() resolves one draw from the shared catalogs without allocating and
// leaves its output untouched on failure: ordinal must stay below kMaxDraws,
// distance2 must be finite and nonnegative, the level catalog must be ready in
// native mode and the texture catalog ready, visual must exist with its own
// levelIndex, be full range (type 0) with valid regular (never alternate)
// geometry, its shaderId must be nonzero, name an existing texture material
// whose slot 0 is exactly the submitted image, and that image must be in range.
// The geometry must be the portable 32-byte static layout: Float3 position at
// byte 0, Color4x8 normal/tangent/binormal at 12/16/20 and exactly one Short2
// TEXCOORD0 at 24 or 28; every probed semantic must appear exactly once, so an
// ambiguous duplicate (two UV0s, two normals, a differently typed copy) never
// selects. Reference ranges, buffer vertex counts times stride and index counts
// times 2 must all fit their declared byte sizes.
//
// validate() fail-closes a whole stream: disabled streams are valid exactly
// when active is false, generation is 0, eye and direction are numerically
// zero and draws is empty, without consulting either catalog. Active streams
// need generation > 0, both catalogs ready (the level catalog in native mode),
// a finite eye and a unit direction within 0.001, at most kMaxDraws draws with
// ordinals exactly 0..draws.size()-1 (no gaps or duplicates, never empty),
// nondecreasing distance2 (ties allowed) and every other field exactly
// rederived by select(): visual, material, vb, ib, stride, baseVertex,
// vertexCount, firstIndex, indexCount, image and uvOffset. No allocation and
// no exceptions in validation.
//
// Wallmark stream by DeepSeek V4.1 Flash Free (OpenCode, T3 Code)

#include <cmath>
#include <cstdint>
#include <vector>

#include "level_catalog.h"
#include "level_texture.h"

namespace level_wallmark {

struct Draw {
    uint32_t ordinal = 0;
    uint32_t visual = 0;
    uint32_t material = 0;
    uint32_t vb = 0;
    uint32_t ib = 0;
    uint32_t stride = 0;
    uint32_t baseVertex = 0;
    uint32_t vertexCount = 0;
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
    uint32_t image = 0;
    uint32_t uvOffset = 0;
    float distance2 = 0;
};

struct Stream {
    bool active = false;
    uint32_t generation = 0;
    float eye[3]{};
    float direction[3]{};
    std::vector<Draw> draws;
};

inline constexpr uint32_t kMaxDraws = 4096;

// Full-range (type 0) visual only: a wallmark never takes a slide window and
// never the alternate fast-path set, whose 12-byte layout carries no UVs.
constexpr uint32_t kTypeFull = 0u;
constexpr uint32_t kStride = 32u;
constexpr uint16_t kPositionOffset = 0u;
constexpr uint16_t kNormalOffset = 12u;
constexpr uint16_t kTangentOffset = 16u;
constexpr uint16_t kBinormalOffset = 20u;
constexpr uint16_t kUvOffsetA = 24u;
constexpr uint16_t kUvOffsetB = 28u;
constexpr float kDirectionTolerance = 0.001f;

namespace detail {

// Counts stream-0 method-0 elements with the given type/usage/index at any
// offset (truncated or oversized layouts count zero, hence reject) and returns
// the last exact offset seen. Required semantics must each appear exactly
// once, so any second element with the same usage+index rejects even when its
// type, stream or method differs (a differently typed copy is still an
// ambiguous sampler source). Other indices stay distinct, so a UV1 never
// affects the UV0 count.
inline uint32_t countSemantic(const level_geometry::VertexLayout& layout, uint8_t type, uint8_t usage,
                             uint8_t usageIndex, uint16_t& outOffset) noexcept {
    uint32_t n = 0;
    uint32_t total = 0;
    outOffset = 0;
    if (layout.truncated || layout.elementCount > level_geometry::maxElements)
        return 0;
    for (uint32_t i = 0; i < layout.elementCount; ++i) {
        const level_geometry::Element& e = layout.elements[i];
        if (e.usage == usage && e.usageIndex == usageIndex)
            ++total;
        if (e.stream == 0 && e.type == type && e.usage == usage && e.usageIndex == usageIndex && e.method == 0) {
            ++n;
            outOffset = e.offset;
        }
    }
    if (n == 1 && total > 1)
        return total;
    return n;
}

inline bool sameDraw(const Draw& a, const Draw& b) noexcept {
    return a.ordinal == b.ordinal && a.visual == b.visual && a.material == b.material && a.vb == b.vb &&
           a.ib == b.ib && a.stride == b.stride && a.baseVertex == b.baseVertex &&
           a.vertexCount == b.vertexCount && a.firstIndex == b.firstIndex && a.indexCount == b.indexCount &&
           a.image == b.image && a.uvOffset == b.uvOffset && a.distance2 == b.distance2;
}

} // namespace detail

// One draw: on failure returns false with out untouched.
inline bool select(const level_catalog::Catalog& cat, const level_texture::Catalog& textures, uint32_t ordinal,
                   uint32_t visual, uint32_t image, float distance2, Draw& out) noexcept {
    if (ordinal >= kMaxDraws)
        return false;
    if (!std::isfinite(distance2) || distance2 < 0.f)
        return false;
    if (!cat.ready || !cat.nativeMode || !textures.ready)
        return false;

    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (!entry || entry->levelIndex != visual)
        return false;
    if (entry->type != kTypeFull)
        return false;
    if (entry->shaderId == 0 || entry->shaderId >= textures.materials.size())
        return false;
    const level_texture::Material& material = textures.materials[entry->shaderId];
    if (material.textures.empty() || material.textures[0] != image)
        return false;
    if (image >= textures.names.size())
        return false;

    const level_geometry::GeometryRef& ref = entry->normal.ref;
    if (!ref.valid)
        return false;
    if (ref.vCount == 0 || ref.iCount == 0 || (ref.iCount % 3u) != 0u)
        return false;
    if (!cat.getShader(entry->shaderId))
        return false;

    const level_catalog::VertexBufferMeta* vb = cat.getVertexBuffer(false, ref.vbId);
    const level_catalog::IndexBufferMeta* ib = cat.getIndexBuffer(false, ref.ibId);
    if (!vb || !ib)
        return false;
    const level_geometry::VertexLayout& layout = vb->layout;
    if (layout.truncated || layout.elementCount > level_geometry::maxElements || layout.stride != kStride ||
        layout.vertexCount == 0)
        return false;
    if (static_cast<uint64_t>(layout.vertexCount) * kStride > vb->byteSize)
        return false;

    uint16_t found = 0;
    if (detail::countSemantic(layout, level_geometry::Float3, level_geometry::Position, 0, found) != 1 ||
        found != kPositionOffset)
        return false;
    if (detail::countSemantic(layout, level_geometry::Color4x8, level_geometry::Normal, 0, found) != 1 ||
        found != kNormalOffset)
        return false;
    if (detail::countSemantic(layout, level_geometry::Color4x8, level_geometry::Tangent, 0, found) != 1 ||
        found != kTangentOffset)
        return false;
    if (detail::countSemantic(layout, level_geometry::Color4x8, level_geometry::Binormal, 0, found) != 1 ||
        found != kBinormalOffset)
        return false;
    if (detail::countSemantic(layout, level_geometry::Short2, level_geometry::TexCoord, 0, found) != 1 ||
        (found != kUvOffsetA && found != kUvOffsetB))
        return false;
    const uint32_t uvOffset = found;

    // Reference range inside its containers, then the declared byte sizes.
    if (static_cast<uint64_t>(ref.vBase) + ref.vCount > layout.vertexCount)
        return false;
    if (static_cast<uint64_t>(ref.iBase) + ref.iCount > ib->indexCount)
        return false;
    if (static_cast<uint64_t>(ib->indexCount) * 2ull > ib->byteSize)
        return false;

    Draw d;
    d.ordinal = ordinal;
    d.visual = visual;
    d.material = entry->shaderId;
    d.vb = ref.vbId;
    d.ib = ref.ibId;
    d.stride = kStride;
    d.baseVertex = ref.vBase;
    d.vertexCount = ref.vCount;
    d.firstIndex = ref.iBase;
    d.indexCount = ref.iCount;
    d.image = image;
    d.uvOffset = uvOffset;
    d.distance2 = distance2;
    out = d;
    return true;
}

// Whole stream: on failure returns false; the stream is never modified.
inline bool validate(const Stream& s, const level_catalog::Catalog& cat,
                     const level_texture::Catalog& textures) noexcept {
    if (!s.active) {
        if (s.generation != 0 || !s.draws.empty())
            return false;
        for (float v : s.eye) {
            if (v != 0.f)
                return false;
        }
        for (float v : s.direction) {
            if (v != 0.f)
                return false;
        }
        return true;
    }

    if (s.generation == 0)
        return false;
    if (!cat.ready || !cat.nativeMode || !textures.ready)
        return false;
    for (float v : s.eye) {
        if (!std::isfinite(v))
            return false;
    }
    double length2 = 0.0;
    for (float v : s.direction) {
        if (!std::isfinite(v))
            return false;
        length2 += static_cast<double>(v) * v;
    }
    const double length = std::sqrt(length2);
    if (!std::isfinite(length) || std::fabs(length - 1.0) > static_cast<double>(kDirectionTolerance))
        return false;

    if (s.draws.empty() || s.draws.size() > kMaxDraws)
        return false;

    float previousDistance2 = 0.f;
    bool first = true;
    for (size_t i = 0; i < s.draws.size(); ++i) {
        const Draw& d = s.draws[i];
        if (d.ordinal != static_cast<uint32_t>(i))
            return false;
        if (!first && d.distance2 < previousDistance2)
            return false;
        previousDistance2 = d.distance2;
        first = false;
        Draw rederived;
        if (!select(cat, textures, d.ordinal, d.visual, d.image, d.distance2, rederived))
            return false;
        if (!detail::sameDraw(d, rederived))
            return false;
    }
    return true;
}

} // namespace level_wallmark
