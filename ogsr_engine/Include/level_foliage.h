#pragma once
// N4 M3 portable static-tree foliage contract. Self-contained (C++ standard
// library + level_view.h only); suitable to include independent of any
// adapter, and shared verbatim by the producer, both render adapters and the
// R4 issue observer so every side hashes and validates the exact same bytes.
//
// hash() is FNV-1a 64 over the batches in order: per batch the uint32 LE
// ordinal, the lod bit pattern (-1 = 0xffffffff), the instance count, then the
// uint32 LE IEEE bit patterns of instance floats 0..15 in order. No
// whole-buffer count prefix; an empty list hashes to the offset basis. The
// adapter .trees receipts concatenate exactly these words, little endian,
// with no header.
//
// count() totals instances over batches with a saturating uint32 guard.
//
// validate() fail-closed checks a foliage view against
// level_catalog::instance(): dense draw ordinals, strictly increasing unique
// batch ordinals that biject the view's tree draws, only tree visuals
// (original fmesh.h types 7 MT_TREE_ST / 11 MT_TREE_PM) own a batch, nonempty
// instance counts with a uint32 sum guard, finite 16-float payloads and every
// draw range against the catalog normal reference and the original slide
// windows: ST draws the full range, PM draws the window vertex count from the
// absolute start iBase + window offset with the window index count. Zero-index,
// zero-vertex and non-triangle tree draws are rejected explicitly (a
// zero-triangle decision is counted separately by the producer and carries no
// draw and no batch), and the widened vertex bounds baseVertex + vertexCount
// must stay inside the referenced vertex buffer next to the existing index
// end guard. Dimensions and the view projection are checked with the live
// header limits, but the output directory is never required (unsampled live
// views legitimately carry none). Any missing batch, invalid type/lod pairing
// or malformed input
// fails without reading past the catalog or draw buffers. validate(view,
// error) is the same check reporting a short failure token (empty on
// success); the frozen one-argument form runs the identical strict check.
// Author: GLM-5.3-flash (T3 Code)

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "level_view.h"

namespace level_foliage {

// Original fmesh.h visual types this contract covers.
constexpr uint32_t kTreeTypeST = 7u;  // MT_TREE_ST
constexpr uint32_t kTreeTypePM = 11u; // MT_TREE_PM
// ST batch: full geometry range, no slide window.
constexpr int32_t kNoWindowLod = -1;
constexpr uint32_t kInstanceFloats = 16;
// Original FTreeVisual vertex declaration stride.
constexpr uint32_t kTreeVertexStride = 32u;

// FNV-1a 64 over explicit little-endian uint32 words; host-endianness
// independent.
class Fnv1a64 {
public:
    static constexpr uint64_t kOffsetBasis = 14695981039346656037ULL;
    static constexpr uint64_t kPrime = 1099511628211ULL;

    void updateByte(uint8_t b) {
        state ^= static_cast<uint64_t>(b);
        state *= kPrime;
    }

    void updateU32(uint32_t v) {
        updateByte(static_cast<uint8_t>(v & 0xFFu));
        updateByte(static_cast<uint8_t>((v >> 8) & 0xFFu));
        updateByte(static_cast<uint8_t>((v >> 16) & 0xFFu));
        updateByte(static_cast<uint8_t>((v >> 24) & 0xFFu));
    }

    uint64_t state = kOffsetBasis;
};

// Total instance count over all batches; saturates at the uint32 maximum so a
// malformed oversized input can never wrap into a plausible count (validate
// rejects such input regardless).
inline uint32_t count(const std::vector<level_view::TreeBatch>& trees) {
    uint64_t total = 0;
    for (const level_view::TreeBatch& batch : trees) {
        total += batch.instances.size();
        if (total > 0xFFFFFFFFull)
            return 0xFFFFFFFFu;
    }
    return static_cast<uint32_t>(total);
}

inline uint64_t hash(const std::vector<level_view::TreeBatch>& trees) {
    Fnv1a64 h;
    for (const level_view::TreeBatch& batch : trees) {
        h.updateU32(batch.ordinal);
        h.updateU32(static_cast<uint32_t>(batch.lod)); // bit pattern; -1 = 0xffffffff
        h.updateU32(static_cast<uint32_t>(batch.instances.size()));
        for (const level_view::TreeInstance& instance : batch.instances) {
            for (uint32_t i = 0; i < kInstanceFloats; ++i) {
                uint32_t bits = 0;
                std::memcpy(&bits, &instance.data[i], sizeof(bits));
                h.updateU32(bits);
            }
        }
    }
    return h.state;
}

namespace detail {
// Shared strict body; error receives a short failure token when non-null and
// stays untouched on the no-foliage fast path (callers clear it on success).
inline bool validateImpl(const level_view::View& view, std::string* error) {
    const auto fail = [error](const char* token) {
        if (error)
            *error = token;
        return false;
    };
    if (!view.foliage)
        return view.trees.empty() ? true : fail("trees_without_foliage");
    // Same limits as the live header check, but the output directory is never
    // required: unsampled live views legitimately carry none.
    if (view.width == 0 || view.height == 0)
        return fail("non_positive_dimensions");
    if (view.width > level_view::kMaxRenderWidth || view.height > level_view::kMaxRenderHeight)
        return fail("dimensions_exceed_limit");
    for (float v : view.viewProjection) {
        if (!std::isfinite(v))
            return fail("non_finite_view_projection");
    }
    const level_catalog::Catalog& cat = level_catalog::instance();
    if (!cat.ready)
        return fail("catalog_not_ready");
    if (view.draws.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)()))
        return fail("too_many_draws");

    // Pass 1: dense draw ordinals and the exact tree-draw count. A
    // zero-triangle tree decision is counted separately by the producer and
    // contributes no draw and no batch, so any tree draw present here must be
    // a real triangle batch.
    size_t treeDraws = 0;
    for (size_t i = 0; i < view.draws.size(); ++i) {
        const level_view::Draw& draw = view.draws[i];
        if (draw.ordinal != i)
            return fail("draw_ordinal_not_dense");
        const level_catalog::VisualEntry* entry = cat.findVisual(draw.visual);
        if (!entry)
            return fail("visual_not_in_catalog");
        if (entry->type == kTreeTypeST || entry->type == kTreeTypePM)
            ++treeDraws;
    }
    // Exactly the tree draws own batches, one each, in draw order.
    if (treeDraws != view.trees.size())
        return fail("tree_batch_count_mismatch");

    // Pass 2: one advancing tree cursor, no temporary containers.
    size_t cursor = 0;
    uint64_t totalInstances = 0;
    for (const level_view::TreeBatch& batch : view.trees) {
        for (;;) {
            if (cursor >= view.draws.size())
                return fail("missing_tree_draw");
            const level_catalog::VisualEntry* entry = cat.findVisual(view.draws[cursor].visual);
            if (!entry)
                return fail("visual_not_in_catalog");
            if (entry->type == kTreeTypeST || entry->type == kTreeTypePM)
                break;
            ++cursor;
        }
        // Sorted unique and complete: the batch names exactly this tree draw,
        // which also bounds every index below before any access.
        if (batch.ordinal != cursor)
            return fail("batch_ordinal_mismatch");
        const level_view::Draw& draw = view.draws[cursor];
        ++cursor;
        const level_catalog::VisualEntry* entry = cat.findVisual(draw.visual);
        if (!entry)
            return fail("visual_not_in_catalog");
        if (entry->shaderId != draw.material)
            return fail("shader_mismatch");
        const level_catalog::GeometryEntry& geom = entry->normal;
        if (!geom.ref.valid)
            return fail("invalid_tree_geometry");
        if (draw.vb != geom.ref.vbId || draw.ib != geom.ref.ibId ||
            draw.baseVertex != geom.ref.vBase || draw.stride != kTreeVertexStride)
            return fail("geometry_ref_mismatch");
        if (draw.vertexCount == 0 || draw.indexCount == 0 || (draw.indexCount % 3u) != 0u)
            return fail("invalid_tree_triangle_count");
        const level_catalog::VertexBufferMeta* vb = cat.getVertexBuffer(false, geom.ref.vbId);
        const level_catalog::IndexBufferMeta* ib = cat.getIndexBuffer(false, geom.ref.ibId);
        if (!vb)
            return fail("vb_not_in_catalog");
        if (!ib)
            return fail("ib_not_in_catalog");
        if (vb->layout.stride != kTreeVertexStride)
            return fail("vb_stride_mismatch");
        if (static_cast<uint64_t>(draw.baseVertex) + draw.vertexCount >
            static_cast<uint64_t>(vb->layout.vertexCount))
            return fail("vertex_bounds_exceeded");
        if (batch.lod == kNoWindowLod) {
            // ST: the full normal range, no slide windows.
            if (entry->type != kTreeTypeST)
                return fail("tree_type_lod_mismatch");
            if (geom.ref.lodCount != 0 || geom.windowCount != 0)
                return fail("tree_window_count_mismatch");
            if (draw.vertexCount != geom.ref.vCount ||
                draw.firstIndex != geom.ref.iBase ||
                draw.indexCount != geom.ref.iCount)
                return fail("st_range_mismatch");
        } else {
            // PM: the selected original slide window, absolute start.
            if (entry->type != kTreeTypePM || batch.lod < 0)
                return fail("tree_type_lod_mismatch");
            const uint32_t windowIndex = static_cast<uint32_t>(batch.lod);
            if (geom.ref.lodCount == 0 || geom.windowCount != geom.ref.lodCount)
                return fail("tree_window_count_mismatch");
            if (windowIndex >= geom.windowCount)
                return fail("window_index_out_of_range");
            const level_catalog::SlideWindow* window = cat.getWindow(geom, windowIndex);
            if (!window)
                return fail("window_not_in_catalog");
            const uint64_t windowEnd =
                static_cast<uint64_t>(window->offset) + 3ull * window->num_tris;
            if (windowEnd > geom.ref.iCount || static_cast<uint32_t>(window->num_verts) > geom.ref.vCount)
                return fail("window_range_exceeded");
            if (draw.vertexCount != window->num_verts ||
                draw.firstIndex != static_cast<uint64_t>(geom.ref.iBase) + window->offset ||
                draw.indexCount != 3u * window->num_tris)
                return fail("pm_range_mismatch");
        }
        const uint64_t drawEndIndex =
            static_cast<uint64_t>(draw.firstIndex) + static_cast<uint64_t>(draw.indexCount);
        if (drawEndIndex > ib->indexCount)
            return fail("index_bounds_exceeded");

        if (batch.instances.empty())
            return fail("empty_tree_batch");
        totalInstances += batch.instances.size();
        if (totalInstances > 0xFFFFFFFFull)
            return fail("instance_count_overflow");
        for (const level_view::TreeInstance& instance : batch.instances) {
            for (uint32_t f = 0; f < kInstanceFloats; ++f) {
                if (!std::isfinite(instance.data[f]))
                    return fail("non_finite_instance_data");
            }
        }
    }
    return true;
}
} // namespace detail

inline bool validate(const level_view::View& view) {
    return detail::validateImpl(view, nullptr);
}

// Same strict check, reporting a short failure token; clears the string on
// success.
inline bool validate(const level_view::View& view, std::string& error) {
    error.clear();
    return detail::validateImpl(view, &error);
}

} // namespace level_foliage
