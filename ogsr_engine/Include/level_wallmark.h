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
// lod is -1 for full-range (type 0) draws, else the selected slide-window index
// of a progressive (type 2) draw. vb/ib/stride/baseVertex/vertexCount/
// firstIndex/indexCount describe the exact index range of the mark, uvOffset
// records the TEXCOORD0 element byte offset (always 24 or 28) that selects the
// adapter input layout.
//
// select() resolves one draw from the shared catalogs without allocating and
// leaves its output untouched on failure: ordinal must stay below kMaxDraws,
// distance2 must be finite and nonnegative, renderLod must be the finite
// caller word in [0,1] (always required, both types), the level catalog must
// be ready in native mode and the texture catalog ready, visual must exist with
// its own levelIndex, be full range (type 0) or progressive (type 2) with valid
// regular (never alternate) geometry, its shaderId must be nonzero, name an
// existing texture material whose slot 0 is exactly the submitted image, and
// that image must be in range. Progressive draws take the slide window the
// original FProgressive::Render calcLOD picks,
// floor((1-renderLod) * (count-1) + 0.5), never an alternate geometry set.
// Type 0 requires an empty window table (lodCount and windowCount both 0) and
// stores the whole reference range; type 2 requires lodCount == windowCount
// and a nonempty requested window fully inside the reference range. The
// geometry must be the portable 32-byte static layout: Float3 position at byte
// 0, Color4x8 normal/tangent/binormal at 12/16/20 and exactly one Short2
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
// ordinals exactly 0..draws.size()-1 (no gaps or duplicates), nondecreasing
// distance2 (ties allowed) and every other field exactly rederived from the
// stored lod (type 0 demands -1, type 2 the stored window index): visual,
// material, vb, ib, stride, baseVertex, vertexCount, firstIndex, indexCount,
// image and uvOffset. An active stream may carry zero draws, which is how a
// view with no on-screen marks (off-camera decals) is published. No allocation
// and no exceptions in validation.
//
// Wallmark stream by DeepSeek V4.1 Flash Free (OpenCode, T3 Code)

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>
#include <vector>

#include "level_catalog.h"
#include "level_model_surface.h"
#include "level_particles.h"
#include "level_texture.h"

namespace level_wallmark {

// Draw::mode from the pass state (effects_wallmarkblend, mult, set). The values
// are D3D11_BLEND's. 0: a combination N7 refuses.
inline constexpr std::uint32_t passMode(bool blend, bool add, std::uint32_t source, std::uint32_t destination,
    bool depthWrite) noexcept {
    constexpr std::uint32_t sourceColor = 3, sourceAlpha = 5, inverseSourceAlpha = 6, destinationColor = 9;
    if (!blend)
        return depthWrite ? 3u : 0u;
    if (!add || depthWrite)
        return 0;
    if (source == sourceAlpha && destination == inverseSourceAlpha)
        return 1;
    return source == destinationColor && destination == sourceColor ? 2u : 0u;
}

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
    int32_t lod = -1;
    // Blend of the wallmark: 1 alpha, 2 multiply, 3 opaque with depth write. 0: unset.
    uint32_t mode = 0;
};

// The wallmark engine's own marks (bullet holes, blood), one batch per R4
// flush, as triangle lists. vk_collect only; they draw before the level marks.
// Runtime marks: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
inline constexpr uint32_t kRuntimeVertices = 16384u * 3u; // R4's MAX_TRIS per flush
inline constexpr uint32_t kMaxRuntimeBatches = 4096;

// R4 flushes before the mark that would reach the limit.
inline constexpr bool flushBefore(std::size_t held, std::size_t added) noexcept {
    return held + added >= kRuntimeVertices;
}
// mode of a runtime batch from its vertex shader, passMode() and colour write
// mask (D3D bits). 0: a shader N7 refuses.
inline constexpr uint32_t runtimeMode(std::string_view vertexShader, uint32_t pass, uint32_t writeMask) noexcept {
    if (vertexShader == "effects_wallmark")
        return pass == 2u && writeMask == 7u ? 2u : 0u;
    if (vertexShader == "effects_wallmark_blood")
        return pass == 1u && writeMask == 15u ? 4u : 0u;
    return 0;
}

struct RuntimeBatch {
    std::vector<level_particles::Vertex> vertices;
    std::shared_ptr<const level_model_surface::Image> image;
    uint32_t mode = 0; // 2 multiply, 4 blood; 0: refused
    uint32_t cull = 0; // 1 none (skeleton marks), 2 back faces (static marks)
    float blood[2]{};  // ssfx_blood_decals x, y; mode 4 only
};

struct Stream {
    // Filled with or without active; the matrix is R4's shifted one.
    std::vector<RuntimeBatch> runtime;
    float runtimeEye[3]{};
    float runtimeDirection[3]{};
    float runtimeViewProjection[16]{};
    bool active = false;
    uint32_t generation = 0;
    float eye[3]{};
    float direction[3]{};
    float viewProjection[16]{};
    std::vector<Draw> draws;
};

inline constexpr uint32_t kMaxDraws = 4096;

// Full-range (type 0) and progressive (type 2) visuals only, always the
// regular geometry set: the alternate fast-path layout carries no UVs and the
// original progressive path never takes it.
constexpr uint32_t kTypeFull = 0u;
constexpr uint32_t kTypeProgressive = 2u;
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
           a.image == b.image && a.uvOffset == b.uvOffset && a.distance2 == b.distance2 && a.lod == b.lod;
}

// Shared strict resolver used by select() (with a lod derived from renderLod)
// and by validate() (with the stored lod, never inferred from a window).
// Writes out only on success and allocates nothing.
inline bool resolve(const level_catalog::Catalog& cat, const level_texture::Catalog& textures, uint32_t ordinal,
                    uint32_t visual, int32_t lod, uint32_t image, float distance2, Draw& out) noexcept {
    if (ordinal >= kMaxDraws)
        return false;
    if (!std::isfinite(distance2) || distance2 < 0.f)
        return false;
    if (!cat.ready || !cat.nativeMode || !textures.ready)
        return false;

    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (!entry || entry->levelIndex != visual)
        return false;
    if (entry->type != kTypeFull && entry->type != kTypeProgressive)
        return false;
    if (entry->shaderId == 0 || entry->shaderId >= textures.materials.size())
        return false;
    const level_texture::Material& material = textures.materials[entry->shaderId];
    if (material.textures.empty() || material.textures[0] != image)
        return false;
    if (image >= textures.names.size())
        return false;

    const level_catalog::GeometryEntry& geom = entry->normal;
    const level_geometry::GeometryRef& ref = geom.ref;
    if (!ref.valid)
        return false;
    if (!cat.getShader(entry->shaderId))
        return false;

    // Range selection: type 0 is the whole reference, type 2 the requested
    // slide window fully inside the reference.
    uint32_t baseVertex = 0, vertexCount = 0, firstIndex = 0, indexCount = 0;
    int32_t outLod = -1;
    if (entry->type == kTypeFull) {
        if (lod != -1 || ref.lodCount != 0 || geom.windowCount != 0)
            return false;
        baseVertex = ref.vBase;
        vertexCount = ref.vCount;
        firstIndex = ref.iBase;
        indexCount = ref.iCount;
    } else {
        if (lod < 0 || ref.lodCount == 0 || geom.windowCount != ref.lodCount)
            return false;
        uint32_t windowCount = 0;
        const level_catalog::SlideWindow* wins = cat.getWindows(geom, windowCount);
        if (!wins || windowCount != ref.lodCount || static_cast<uint32_t>(lod) >= windowCount)
            return false;
        const level_catalog::SlideWindow& w = wins[lod];
        if (w.num_tris == 0 || w.num_verts == 0)
            return false;
        const uint64_t windowEnd = static_cast<uint64_t>(w.offset) + 3ull * w.num_tris;
        if (windowEnd > ref.iCount || static_cast<uint32_t>(w.num_verts) > ref.vCount)
            return false;
        const uint64_t first = static_cast<uint64_t>(ref.iBase) + w.offset;
        if (first > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
            return false;
        baseVertex = ref.vBase;
        vertexCount = w.num_verts;
        firstIndex = static_cast<uint32_t>(first);
        indexCount = 3u * w.num_tris;
        outLod = lod;
    }
    if (vertexCount == 0 || indexCount == 0 || (indexCount % 3u) != 0u)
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
    if (countSemantic(layout, level_geometry::Float3, level_geometry::Position, 0, found) != 1 ||
        found != kPositionOffset)
        return false;
    if (countSemantic(layout, level_geometry::Color4x8, level_geometry::Normal, 0, found) != 1 ||
        found != kNormalOffset)
        return false;
    if (countSemantic(layout, level_geometry::Color4x8, level_geometry::Tangent, 0, found) != 1 ||
        found != kTangentOffset)
        return false;
    if (countSemantic(layout, level_geometry::Color4x8, level_geometry::Binormal, 0, found) != 1 ||
        found != kBinormalOffset)
        return false;
    if (countSemantic(layout, level_geometry::Short2, level_geometry::TexCoord, 0, found) != 1 ||
        (found != kUvOffsetA && found != kUvOffsetB))
        return false;
    const uint32_t uvOffset = found;

    // Reference range inside its containers, then the declared byte sizes.
    if (static_cast<uint64_t>(ref.vBase) + ref.vCount > layout.vertexCount)
        return false;
    if (static_cast<uint64_t>(ref.iBase) + ref.iCount > ib->indexCount)
        return false;
    if (static_cast<uint64_t>(baseVertex) + vertexCount > layout.vertexCount)
        return false;
    const uint64_t drawEnd = static_cast<uint64_t>(firstIndex) + indexCount;
    if (static_cast<uint64_t>(ib->indexCount) * 2ull > ib->byteSize)
        return false;
    if (drawEnd > ib->indexCount || drawEnd * 2ull > ib->byteSize)
        return false;

    Draw d;
    d.ordinal = ordinal;
    d.visual = visual;
    d.material = entry->shaderId;
    d.vb = ref.vbId;
    d.ib = ref.ibId;
    d.stride = kStride;
    d.baseVertex = baseVertex;
    d.vertexCount = vertexCount;
    d.firstIndex = firstIndex;
    d.indexCount = indexCount;
    d.image = image;
    d.uvOffset = uvOffset;
    d.distance2 = distance2;
    d.lod = outLod;
    out = d;
    return true;
}

} // namespace detail

// One draw: renderLod is the finite caller word in [0,1] the producer derived
// from the original calcLOD input (used only to pick the slide window on
// progressive visuals). On failure returns false with out untouched.
inline bool select(const level_catalog::Catalog& cat, const level_texture::Catalog& textures, uint32_t ordinal,
                   uint32_t visual, uint32_t image, float distance2, float renderLod, Draw& out) noexcept {
    if (ordinal >= kMaxDraws)
        return false;
    if (!std::isfinite(distance2) || distance2 < 0.f)
        return false;
    if (!std::isfinite(renderLod) || renderLod < 0.f || renderLod > 1.f)
        return false;
    if (!cat.ready || !cat.nativeMode || !textures.ready)
        return false;

    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (!entry || entry->levelIndex != visual)
        return false;
    int32_t lod = -1;
    if (entry->type == kTypeProgressive) {
        const level_catalog::GeometryEntry& geom = entry->normal;
        if (!geom.ref.valid || geom.ref.lodCount == 0 || geom.windowCount != geom.ref.lodCount)
            return false;
        uint32_t windowCount = 0;
        const level_catalog::SlideWindow* wins = cat.getWindows(geom, windowCount);
        if (!wins || windowCount != geom.ref.lodCount)
            return false;
        const float count = static_cast<float>(windowCount);
        const float picked = std::floor((1.f - renderLod) * (count - 1.f) + 0.5f);
        if (!std::isfinite(picked) || picked < 0.f || picked >= count)
            return false;
        lod = static_cast<int32_t>(picked);
    } else if (entry->type != kTypeFull) {
        return false;
    }
    return detail::resolve(cat, textures, ordinal, visual, lod, image, distance2, out);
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
        for (float v : s.viewProjection) {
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

    // Validate viewProjection: active stream must have a finite, non-degenerate
    // perspective matrix. The fourth column XYZ (indices 3, 7, 11) must have
    // unit length within tolerance. Element [15] is translated camera depth in
    // row-vector V*P and is only checked for finiteness.
    double colX = 0.0, colY = 0.0, colZ = 0.0;
    for (int i = 0; i < 16; ++i) {
        float v = s.viewProjection[i];
        if (!std::isfinite(v))
            return false;
        if (i == 3) colX = v;
        else if (i == 7) colY = v;
        else if (i == 11) colZ = v;
    }
    double colLen = std::sqrt(colX * colX + colY * colY + colZ * colZ);
    if (!std::isfinite(colLen) || std::fabs(colLen - 1.0) > 0.001)
        return false;

    // Zero draws is legal for an active stream: no mark is on screen.
    if (s.draws.size() > kMaxDraws)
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
        if (!detail::resolve(cat, textures, d.ordinal, d.visual, d.lod, d.image, d.distance2, rederived))
            return false;
        if (!detail::sameDraw(d, rederived))
            return false;
    }
    return true;
}

} // namespace level_wallmark
