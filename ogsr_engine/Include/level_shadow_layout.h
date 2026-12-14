#pragma once
// N7 M2 portable unbatched tree-shadow singleton layout proof (D). Standalone
// standard C++20 header (C++ standard library + level_catalog.h +
// level_shadow.h only): no D3D/DXGI/Vulkan/engine types appear here. It
// proves the exact observed non-submission signature of the unbatched normal
// item the R4 sun harvest counts as pending: an ordinary static MT_NORMAL
// leaf whose vertex declaration carries the tree vertex inputs but not the
// per-instance rows.
//
// Evidence, read-only, with observed fact kept apart from source
// inference. Observed is the missing issued range for this leaf in both
// captures. Inferred from source is why: the R4 tree shadow vertex stage
// declares v_tree (common_iostructs.h, compiled into
// shadow_direct_tree_aref.vs) with POSITION plus NORMAL, TANGENT, BINORMAL,
// TEXCOORD0 and instance vectors COLOR0..COLOR3, of which only the m0..m2
// transform rows (COLOR0..COLOR2) are certainly live in the optimized VS.
// The observed full-level catalog entry for the pending leaf is an ordinary
// static (type 0, normal geometry valid, alternate invalid, no slide
// windows) with a stride-32 vertex buffer holding exactly six stream-0
// method-0 elements: Float3 POSITION0 at byte 0, Color4x8 NORMAL0 at byte 12,
// Color4x8 TANGENT0 at byte 16, Color4x8 BINORMAL0 at byte 20, Color4x8
// COLOR0 at byte 24 and Short2 TEXCOORD0 at byte 28. With COLOR1..COLOR3
// absent the declaration cannot satisfy the tree VS signature, so per the
// backend source (dx10R_Backend_Runtime.h: ApplyVertexLayout, then the
// `if (vs && !m_pInputLayout) return;` guard after ApplyVertexLayout in both
// indexed Render paths) no input layout builds and Render() returns before
// any indexed submission. No CreateInputLayout HRESULT was directly
// observed; the layout failure is source inference explaining the observed
// missing range. The draw therefore never issues and must be counted, never
// submitted.
//
// isUnbatchedTreeShadowLayout() checks the six-element declaration exactly:
// exact count, order, stream, type, usage, index, method and offset, stride
// 32 and a non-empty buffer. Any deviation (wrong signature, extra
// COLOR/instance input, wrong type, duplicate semantic, truncated layout)
// fails: those draws are NOT proven non-submittable and the caller must
// reject them instead of counting them.
//
// isProvenPendingSingleton() additionally binds the leaf to the catalog and
// the live playback state: the exact shadow_direct_tree_aref VS +
// shadow_direct_base_aref PS pair with no hull/domain stages, agreeing
// catalog/live generations with the live generation nonzero, the binding
// visual/type/shader matching the catalog entry, the actual live visual
// type/shader matching the binding (when the caller can read them), the
// real normal geometry reference matching the catalog entry field for
// field, no alternate set on either side, and the draw range inside its
// containers. Only a fully proven leaf may be counted as pending; every
// other unbatched tree variant is incompatible and must be rejected.
//
// No allocations, no exceptions, no global state.
//
// Author: Muse Spark 1.3 (Meta, T3 Code)

#include <cstdint>
#include <cstring>

#include "level_catalog.h"
#include "level_shadow.h"

namespace level_shadow_layout {

// Ordinary static visual type carrying the pending singleton (MT_NORMAL).
constexpr uint32_t kPendingType = 0u;

// Exact pair selecting the unbatched tree shadow depth pass.
constexpr char kPendingVs[] = "shadow_direct_tree_aref";
constexpr char kPendingPs[] = "shadow_direct_base_aref";

// Exact six-element declaration of the pending leaf, in catalog order:
// (stream, type, usage, index, method, offset).
struct ExpectedElement {
    uint8_t stream;
    uint8_t type;
    uint8_t usage;
    uint8_t usageIndex;
    uint8_t method;
    uint16_t offset;
};

inline constexpr ExpectedElement kPendingElements[6] = {
    {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0},
    {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12},
    {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, level_shadow::kTangentOffset},
    {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, level_shadow::kBinormalOffset},
    {0, level_geometry::Color4x8, level_geometry::Color, 0, 0, level_shadow::kUvOffsetA},
    {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, level_shadow::kUvOffsetB},
};

// The exact observed non-submission declaration: six stream-0 method-0
// elements in catalog order with stride 32 over a non-empty buffer.
// Truncated layouts and any count other than six fail, so extra instance
// inputs and duplicate semantics can never prove non-submission here.
inline bool isUnbatchedTreeShadowLayout(const level_geometry::VertexLayout& layout) noexcept {
    if (layout.truncated || layout.elementCount != 6u)
        return false;
    if (layout.stride != level_shadow::kNormalStride || layout.vertexCount == 0)
        return false;
    for (uint32_t i = 0; i < 6u; ++i) {
        const level_geometry::Element& e = layout.elements[i];
        const ExpectedElement& want = kPendingElements[i];
        if (e.stream != want.stream || e.type != want.type || e.usage != want.usage ||
            e.usageIndex != want.usageIndex || e.method != want.method || e.offset != want.offset)
            return false;
    }
    return true;
}

inline bool refsEqual(const level_geometry::GeometryRef& a, const level_geometry::GeometryRef& b) noexcept {
    return a.valid == b.valid && a.vbId == b.vbId && a.ibId == b.ibId && a.vBase == b.vBase &&
           a.vCount == b.vCount && a.iBase == b.iBase && a.iCount == b.iCount && a.lodCount == b.lodCount;
}

// Full pending-singleton proof. visual is the catalog index under test;
// binding* are the live binding words for the leaf; bindingNormal and
// bindingAlternate are the real live geometry references;
// liveGeneration is the current playback generation; actualType and
// actualShader are the live visual's own type and level shader id when the
// caller can read them (haveActual false skips only that cross-check, never
// the catalog checks); vsn/psn name the selecting pass and hs/ds report
// real hull/domain stages on it. Returns false on any deviation.
inline bool isProvenPendingSingleton(const level_catalog::Catalog& cat, uint32_t visual, uint32_t bindingType,
                                     uint32_t bindingShader, uint32_t bindingGeneration,
                                     const level_geometry::GeometryRef& bindingNormal,
                                     const level_geometry::GeometryRef& bindingAlternate,
                                     uint32_t liveGeneration, uint32_t actualType, uint32_t actualShader,
                                     bool haveActual, const char* vsn, const char* psn, bool hs,
                                     bool ds) noexcept {
    if (vsn == nullptr || psn == nullptr)
        return false;
    if (std::strcmp(vsn, kPendingVs) != 0 || std::strcmp(psn, kPendingPs) != 0)
        return false;
    if (hs || ds)
        return false;
    if (liveGeneration == 0 || bindingGeneration != liveGeneration)
        return false;
    if (!cat.ready)
        return false;
    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (entry == nullptr || entry->levelIndex != visual)
        return false;
    if (entry->type != kPendingType || bindingType != kPendingType)
        return false;
    if (haveActual && actualType != kPendingType)
        return false;
    if (entry->shaderId != bindingShader)
        return false;
    if (haveActual && actualShader != bindingShader)
        return false;
    if (cat.getShader(bindingShader) == nullptr)
        return false;
    // Real normal geometry reference, field for field against the catalog;
    // no alternate set on either side.
    if (!refsEqual(entry->normal.ref, bindingNormal))
        return false;
    if (bindingAlternate.valid || entry->alternate.ref.valid)
        return false;
    const level_geometry::GeometryRef& ref = entry->normal.ref;
    if (!ref.valid || ref.lodCount != 0 || entry->normal.windowCount != 0)
        return false;
    if (ref.vCount == 0 || ref.iCount == 0 || (ref.iCount % 3u) != 0u)
        return false;
    const level_catalog::VertexBufferMeta* vb = cat.getVertexBuffer(false, ref.vbId);
    const level_catalog::IndexBufferMeta* ib = cat.getIndexBuffer(false, ref.ibId);
    if (vb == nullptr || ib == nullptr)
        return false;
    if (!isUnbatchedTreeShadowLayout(vb->layout))
        return false;
    if (static_cast<uint64_t>(vb->layout.vertexCount) * vb->layout.stride > vb->byteSize)
        return false;
    if (static_cast<uint64_t>(ref.vBase) + ref.vCount > vb->layout.vertexCount ||
        static_cast<uint64_t>(ref.iBase) + ref.iCount > ib->indexCount)
        return false;
    if (static_cast<uint64_t>(ib->indexCount) * 2ull > ib->byteSize)
        return false;
    const uint64_t drawEnd = static_cast<uint64_t>(ref.iBase) + ref.iCount;
    if (drawEnd > ib->indexCount || drawEnd * 2ull > ib->byteSize ||
        static_cast<uint64_t>(ref.iCount) * 2ull > ib->byteSize)
        return false;
    return true;
}

} // namespace level_shadow_layout
