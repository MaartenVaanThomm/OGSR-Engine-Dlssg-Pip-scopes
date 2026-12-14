#pragma once
// N7 M2 portable shadow caster stream (B). Standalone standard C++20 header
// (C++ standard library + level_catalog.h only): no D3D/DXGI/Vulkan/engine
// types appear here and neither level_view.h nor level_live.h is included by
// this header. level_view.h includes this header instead and appends one
// level_shadow::Stream shadows{} at the end of level_view::View, so the
// producer, both render adapters and the observer validate the same words.
// Additive only: every earlier mode keeps its exact previous bytes.
//
// One Static names one submitted static depth draw inside one cascade of one
// playback view. material is the catalog shaderId. ordinal is the global
// submitted order inside the cascade including intervening tree draws, NOT
// the static array offset. lod is -1 for full-range (type 0) draws, else the
// selected slide-window index (type 2). alternate names the fast-path
// position-only geometry, always taken when valid on this no-HS profile;
// normal (regular) geometry carries the UVs a Cutout draw samples, so Cutout
// only selects on visuals without valid alternate geometry. Cutout requires
// the regular set with stride 32, exactly one UV0 Short2 at byte 24 or 28
// (uvOffset records which, 0 on Opaque) and exactly one tangent/binormal
// Color4x8 each at bytes 16/20; ambiguous duplicates never select. image is
// the real stage-0 texture index for Cutout, UINT32_MAX on Opaque; alphaRef
// is the actual ps_r_alphatest_threshold word in [0,1] for Cutout, 0 on
// Opaque. Winding and raster state are validated by the backend, not here,
// and unsupported visual types never select (the producer handles tree and
// dynamic draws separately).
//
// select() resolves one draw from the catalog without allocating and leaves
// its output untouched on failure. validate() fail-closes a whole stream:
// disabled streams are valid exactly when empty with generation 0 and
// numerically zero transforms; active streams need generation > 0, a ready
// catalog, finite row-major orthographic transforms ([3,7,11,15] = 0,0,0,1)
// whose column 0 (words 0/4/8) and column 1 (words 1/5/9) lengths match
// 2/span for the 25/60/160 m cascades within 1e-5 relative with a
// nondegenerate upper 3x3, at most 65536 submitted static + tree + dynamic
// draws per cascade and 1048576 tree instances, treeInstances >= treeBatches
// (zero iff zero), at least one static per cascade, strictly increasing
// ordinals below static count + treeBatches (dynamics widen only the cap),
// and every static exactly rederiving from its stored lod. No per-draw long
// catalog scans and no exceptions.
// Author: Muse Spark 1.3 (Meta, T3 Code)

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "level_catalog.h"

namespace level_shadow {

enum class Mode : uint32_t { Opaque = 1, Cutout = 2 };

struct Static {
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
    int32_t lod = -1;
    bool alternate = false;
    Mode mode = Mode::Opaque;
    uint32_t image = UINT32_MAX;
    float alphaRef = 0;
    uint32_t uvOffset = 0;
};

struct Cascade {
    float transform[16]{};
    uint32_t treeBatches = 0;
    uint32_t treeInstances = 0;
    uint32_t dynamic = 0;
    std::vector<Static> statics{};
};

struct Stream {
    bool active = false;
    uint32_t generation = 0;
    Cascade cascades[3]{};
};

constexpr float kCascadeSpans[3] = {25.f, 60.f, 160.f};
constexpr float kMinRenderLod = 0.01f;
constexpr float kMaxRenderLod = 1.f;
constexpr float kColumnLengthTolerance = 1e-5f;
constexpr uint32_t kMaxDrawsPerCascade = 65536u;
constexpr uint32_t kMaxTreeInstances = 1048576u;
constexpr uint32_t kStaticTypeFull = 0u;
constexpr uint32_t kStaticTypeProgressive = 2u;
constexpr uint32_t kAlternateStride = 12u;
constexpr uint32_t kNormalStride = 32u;
constexpr uint32_t kTangentOffset = 16u;
constexpr uint32_t kBinormalOffset = 20u;
constexpr uint32_t kUvOffsetA = 24u;
constexpr uint32_t kUvOffsetB = 28u;

namespace detail {

// Chosen geometry for one draw: R4 always takes the fast (alternate) path
// when valid on this no-HS profile, so a Cutout visual with valid alternate
// geometry never selects; the Cutout rejection below is explicit and never
// relies on the 12-byte alternate layout lacking UV words.
inline const level_catalog::GeometryEntry* chooseGeom(const level_catalog::VisualEntry& entry,
                                                      bool& outAlternate) noexcept {
    if (entry.alternate.ref.valid) {
        outAlternate = true;
        return &entry.alternate;
    }
    if (!entry.normal.ref.valid)
        return nullptr;
    outAlternate = false;
    return &entry.normal;
}

// Counts stream-0 method-0 elements with the given type/usage/index at any
// offset (truncated or oversized layouts count zero, hence reject); records
// the last exact offset seen. Required semantics must each appear exactly
// once, so ambiguous duplicates (two UV0s, two positions, ...) can never
// select: any second element with the same usage+index rejects even when its
// type, stream or method differs (a differently typed copy is still an
// ambiguous sampler source). Other indices stay distinct, so a UV1 never
// affects the UV0 count; callers only probe semantics the current path
// consumes (opaque: position; cutout adds tangent/binormal/UV0).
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

// Shared strict resolver used by select() (with a lod derived from renderLod)
// and by validate() (with the stored lod, never inferred from a window).
// Writes out only on success and allocates nothing.
inline bool resolveStatic(const level_catalog::Catalog& cat, uint32_t visual, int32_t lod, Mode mode,
                           uint32_t image, float alphaRef, uint32_t imageCount, uint32_t ordinal,
                           Static& out) noexcept {
    if (mode != Mode::Opaque && mode != Mode::Cutout)
        return false;
    if (mode == Mode::Opaque) {
        if (image != UINT32_MAX || alphaRef != 0.f)
            return false;
    } else {
        if (image >= imageCount || !std::isfinite(alphaRef) || alphaRef < 0.f || alphaRef > 1.f)
            return false;
    }
    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (!entry || entry->levelIndex != visual)
        return false;
    if (entry->type != kStaticTypeFull && entry->type != kStaticTypeProgressive)
        return false;
    bool useAlternate = false;
    const level_catalog::GeometryEntry* geom = chooseGeom(*entry, useAlternate);
    if (!geom)
        return false;
    // Explicit fast-path rule: Cutout samples UVs the 12-byte alternate set
    // never carries, so Cutout on alternate geometry rejects even when the
    // alternate layout is forged to carry Cutout-like words.
    if (useAlternate && mode == Mode::Cutout)
        return false;
    const level_geometry::GeometryRef& ref = geom->ref;

    uint32_t baseVertex = 0, vertexCount = 0, firstIndex = 0, indexCount = 0;
    int32_t outLod = -1;
    if (entry->type == kStaticTypeFull) {
        if (lod != -1 || ref.lodCount != 0 || geom->windowCount != 0)
            return false;
        baseVertex = ref.vBase;
        vertexCount = ref.vCount;
        firstIndex = ref.iBase;
        indexCount = ref.iCount;
    } else {
        if (lod < 0 || ref.lodCount == 0 || geom->windowCount != ref.lodCount)
            return false;
        uint32_t windowCount = 0;
        const level_catalog::SlideWindow* wins = cat.getWindows(*geom, windowCount);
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
    if (!cat.getShader(entry->shaderId))
        return false;

    const level_catalog::VertexBufferMeta* vb = cat.getVertexBuffer(useAlternate, ref.vbId);
    const level_catalog::IndexBufferMeta* ib = cat.getIndexBuffer(useAlternate, ref.ibId);
    if (!vb || !ib)
        return false;
    const uint32_t wantStride = useAlternate ? kAlternateStride : kNormalStride;
    if (vb->layout.stride != wantStride || vb->layout.vertexCount == 0)
        return false;
    if (static_cast<uint64_t>(vb->layout.vertexCount) * vb->layout.stride > vb->byteSize)
        return false;
    uint16_t found = 0;
    if (countSemantic(vb->layout, level_geometry::Float3, level_geometry::Position, 0, found) != 1 || found != 0)
        return false;
    uint32_t uvOffset = 0;
    if (mode == Mode::Cutout) {
        if (countSemantic(vb->layout, level_geometry::Color4x8, level_geometry::Tangent, 0, found) != 1 ||
            found != kTangentOffset)
            return false;
        if (countSemantic(vb->layout, level_geometry::Color4x8, level_geometry::Binormal, 0, found) != 1 ||
            found != kBinormalOffset)
            return false;
        if (countSemantic(vb->layout, level_geometry::Short2, level_geometry::TexCoord, 0, found) != 1 ||
            (found != kUvOffsetA && found != kUvOffsetB))
            return false;
        uvOffset = found;
    }

    // Ref range inside its containers, then the draw range inside the ref.
    if (static_cast<uint64_t>(ref.vBase) + ref.vCount > vb->layout.vertexCount ||
        static_cast<uint64_t>(ref.iBase) + ref.iCount > ib->indexCount)
        return false;
    if (static_cast<uint64_t>(baseVertex) + vertexCount >
        static_cast<uint64_t>(vb->layout.vertexCount))
        return false;
    const uint64_t drawEnd = static_cast<uint64_t>(firstIndex) + indexCount;
    if (static_cast<uint64_t>(ib->indexCount) * 2ull > ib->byteSize)
        return false;
    if (drawEnd > ib->indexCount || drawEnd * 2ull > ib->byteSize ||
        static_cast<uint64_t>(indexCount) * 2ull > ib->byteSize)
        return false;

    Static s;
    s.ordinal = ordinal;
    s.visual = visual;
    s.material = entry->shaderId;
    s.vb = ref.vbId;
    s.ib = ref.ibId;
    s.stride = wantStride;
    s.baseVertex = baseVertex;
    s.vertexCount = vertexCount;
    s.firstIndex = firstIndex;
    s.indexCount = indexCount;
    s.lod = outLod;
    s.alternate = useAlternate;
    s.mode = mode;
    s.image = image;
    s.alphaRef = alphaRef;
    s.uvOffset = uvOffset;
    out = s;
    return true;
}

inline bool sameStatic(const Static& a, const Static& b) noexcept {
    return a.ordinal == b.ordinal && a.visual == b.visual && a.material == b.material && a.vb == b.vb &&
           a.ib == b.ib && a.stride == b.stride && a.baseVertex == b.baseVertex &&
           a.vertexCount == b.vertexCount && a.firstIndex == b.firstIndex && a.indexCount == b.indexCount &&
           a.lod == b.lod && a.alternate == b.alternate && a.mode == b.mode && a.image == b.image &&
           a.alphaRef == b.alphaRef && a.uvOffset == b.uvOffset;
}

inline bool validTransform(const float t[16], float span) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(t[i]))
            return false;
    }
    if (t[3] != 0.f || t[7] != 0.f || t[11] != 0.f || t[15] != 1.f)
        return false;
    const double want = 2.0 / static_cast<double>(span);
    const double l0 =
        std::sqrt(static_cast<double>(t[0]) * t[0] + static_cast<double>(t[4]) * t[4] + static_cast<double>(t[8]) * t[8]);
    const double l1 =
        std::sqrt(static_cast<double>(t[1]) * t[1] + static_cast<double>(t[5]) * t[5] + static_cast<double>(t[9]) * t[9]);
    const double tol = static_cast<double>(kColumnLengthTolerance) * want;
    if (std::fabs(l0 - want) > tol || std::fabs(l1 - want) > tol)
        return false;
    const double det = static_cast<double>(t[0]) * (static_cast<double>(t[5]) * t[10] - static_cast<double>(t[6]) * t[9]) -
                       static_cast<double>(t[1]) * (static_cast<double>(t[4]) * t[10] - static_cast<double>(t[6]) * t[8]) +
                       static_cast<double>(t[2]) * (static_cast<double>(t[4]) * t[9] - static_cast<double>(t[5]) * t[8]);
    if (!std::isfinite(det) || det == 0.0)
        return false;
    return true;
}

} // namespace detail

// One draw: renderLod is the producer's computed finite word in [0.01,1]
// (used only to pick the slide window on progressive visuals). On failure
// returns false with out untouched.
inline bool select(const level_catalog::Catalog& cat, uint32_t visual, float renderLod, Mode mode, uint32_t image,
                   float alphaRef, uint32_t imageCount, uint32_t ordinal, Static& out) noexcept {
    if (!std::isfinite(renderLod) || renderLod < kMinRenderLod || renderLod > kMaxRenderLod)
        return false;
    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (!entry || entry->levelIndex != visual)
        return false;
    int32_t lod = -1;
    if (entry->type == kStaticTypeProgressive) {
        bool useAlternate = false;
        const level_catalog::GeometryEntry* geom = detail::chooseGeom(*entry, useAlternate);
        if (!geom || geom->ref.lodCount == 0)
            return false;
        const float count = static_cast<float>(geom->ref.lodCount);
        const float picked = std::floor((1.f - renderLod) * (count - 1.f) + 0.5f);
        if (!std::isfinite(picked) || picked < 0.f || picked >= count)
            return false;
        lod = static_cast<int32_t>(picked);
    } else if (entry->type != kStaticTypeFull) {
        return false;
    }
    Static s;
    if (!detail::resolveStatic(cat, visual, lod, mode, image, alphaRef, imageCount, ordinal, s))
        return false;
    out = s;
    return true;
}

inline bool validate(const Stream& s, const level_catalog::Catalog& cat, uint32_t imageCount) noexcept {
    if (!s.active) {
        if (s.generation != 0)
            return false;
        for (const Cascade& c : s.cascades) {
            if (c.treeBatches != 0 || c.treeInstances != 0 || c.dynamic != 0 || !c.statics.empty())
                return false;
            for (float w : c.transform) {
                if (w != 0.f)
                    return false;
            }
        }
        return true;
    }
    if (s.generation == 0 || !cat.ready)
        return false;
    for (uint32_t ci = 0; ci < 3u; ++ci) {
        const Cascade& c = s.cascades[ci];
        if (!detail::validTransform(c.transform, kCascadeSpans[ci]))
            return false;
        if (c.treeInstances > kMaxTreeInstances || c.treeInstances < c.treeBatches)
            return false;
        if ((c.treeBatches == 0) != (c.treeInstances == 0))
            return false;
        const uint64_t submitted =
            static_cast<uint64_t>(c.statics.size()) + c.treeBatches + c.dynamic;
        if (submitted > kMaxDrawsPerCascade || c.statics.empty())
            return false;
        const uint64_t ordinalCeiling = static_cast<uint64_t>(c.statics.size()) + c.treeBatches;
        int64_t prev = -1;
        for (const Static& st : c.statics) {
            if (static_cast<uint64_t>(st.ordinal) >= ordinalCeiling || static_cast<int64_t>(st.ordinal) <= prev)
                return false;
            prev = static_cast<int64_t>(st.ordinal);
            Static rederived;
            if (!detail::resolveStatic(cat, st.visual, st.lod, st.mode, st.image, st.alphaRef, imageCount,
                                       st.ordinal, rederived) ||
                !detail::sameStatic(st, rederived))
                return false;
        }
    }
    return true;
}

} // namespace level_shadow
