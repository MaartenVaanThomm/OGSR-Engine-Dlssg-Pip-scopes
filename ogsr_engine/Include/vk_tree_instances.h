#pragma once
// Portable, opt-in reader for the per-visual ST/PM tree-instance payloads (N4 M3).
//
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
//
// Original credits preserved:
//  - Level chunk grammar, strict chunk walking and the little-endian scalar helpers are reused
//    from ogsr_engine/Include/level_reader.h, authored by Claude Sonnet 5.5 (claude-sonnet-5-5,
//    Claude Code), whose own provenance credits remain in that file.
//  - OGF_TREEDEF2's 104-byte layout and the scale/bias order are from
//    ogsr_engine/Layers/xrRender/FTreeVisual.cpp:79-123 (X-Ray/OGSR authors; Simp's five-channel
//    tree data): a 64-byte Fmatrix, then two 20-byte _5color records (rgb, hemi, sun). The hemi
//    words are halved and then multiplied by ps_r__Tree_SBC * 1.3333, and the emitted rows are
//    the matrix columns (translation included) followed by two vertex dequantization scales and
//    the corrected scale/bias hemi pair.
//  - level_view::TreeInstance is the N4 M3 portable payload type from level_view.h / level_foliage.h.
//
// This is a separate std-only opt-in reader: it does not modify level_reader.h, its fixtures or
// the engine integration. It consumes the raw `level` bytes again because level_reader::Level
// deliberately retains no OGF_TREEDEF2 data, and it cross-checks the raw visual table against the
// already decoded Level. The dense result is indexed by visual id; every non-ST/non-PM entry is
// zero. On any failure the output is empty and error carries a short reason. No exception escapes
// where exceptions are enabled; the engine's no-exception build simply calls the same code.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <vector>

#include "level_reader.h"
#include "level_view.h"

namespace vk_trees {
namespace detail {

constexpr uint32_t kOgfTreeDef2 = 12;       // OGF_TREEDEF2 (xr_3da/Fmesh.h)
constexpr size_t kTreeDef2Bytes = 104;      // Fmatrix (64) + two _5color records (20 + 20)
constexpr size_t kTreeDef2Floats = 26;      // 104 / 4

// Exact constants and operation order from FTreeVisual.cpp:79-123.
constexpr float kTreeScaleBiasCorrect = 1.5f;
constexpr float kTreeScaleBiasFactor = kTreeScaleBiasCorrect * 1.3333f;
constexpr float kTreeTile = 16.f;
constexpr float kTreeQuant = 32768.f / kTreeTile;
constexpr float kTreeVertexScale = 1.f / kTreeQuant;

inline bool decodeTreeDef(const level_reader::detail::Span& data, uint32_t visualId,
                          level_view::TreeInstance& out, std::string& error) {
    using level_reader::detail::fail;
    if (data.n != kTreeDef2Bytes)
        return fail(error, "visual %u: OGF_TREEDEF2 is %zu bytes, expected %zu", visualId, data.n, kTreeDef2Bytes);

    float words[kTreeDef2Floats];
    for (size_t i = 0; i < kTreeDef2Floats; ++i)
        words[i] = level_reader::detail::ldf(data.p + i * 4);
    // The whole record is validated, including the unused matrix row and the rgb/sun channels:
    // the engine reads the complete 104 bytes.
    for (size_t i = 0; i < kTreeDef2Floats; ++i)
        if (!std::isfinite(words[i]))
            return fail(error, "visual %u: non-finite OGF_TREEDEF2 float %zu", visualId, i);

    // Fmatrix memory order is _11 _12 _13 _14 _21 ...; FTreeVisual emits columns so the fourth
    // emitted row is the translation (xform._41, _42, _43).
    static const uint8_t kColumn[12] = {0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14};
    for (size_t k = 0; k < 12; ++k)
        out.data[k] = words[kColumn[k]];
    out.data[12] = kTreeVertexScale;
    out.data[13] = kTreeVertexScale;
    // _5color is rgb[3], hemi, sun: hemi words are 19 and 24 in the 26-float record.
    float scaleHemi = words[19];
    scaleHemi *= .5f;
    scaleHemi *= kTreeScaleBiasFactor;
    float biasHemi = words[24];
    biasHemi *= .5f;
    biasHemi *= kTreeScaleBiasFactor;
    out.data[14] = scaleHemi;
    out.data[15] = biasHemi;

    for (size_t k = 0; k < 16; ++k)
        if (!std::isfinite(out.data[k]))
            return fail(error, "visual %u: non-finite tree instance float %zu", visualId, k);
    return true;
}

inline bool decodeImpl(const std::vector<uint8_t>& levelBytes, const level_reader::Level& level,
                       std::vector<level_view::TreeInstance>& instances, std::string& error) {
    using namespace level_reader::detail;
    if (levelBytes.empty()) return fail(error, "level: empty source");

    std::vector<Chunk> top;
    if (!parse_chunks(Span{levelBytes.data(), levelBytes.size()}, top, error, "level")) return false;
    const Chunk* visualsChunk = find(top, level_reader::kFsLVisuals);
    if (!visualsChunk) return fail(error, "level: missing visuals chunk");

    std::vector<Chunk> chunks;
    if (!parse_chunks(visualsChunk->data, chunks, error, "level visuals")) return false;
    const size_t count = chunks.size();
    if (count != level.visuals.size())
        return fail(error, "level: %zu visual chunks but retained Level has %zu visuals", count, level.visuals.size());

    // The engine's visual id is the chunk id; it must be a permutation of 0..count-1.
    std::vector<Span> byId(count);
    std::vector<uint8_t> seen(count, 0);
    for (const Chunk& c : chunks) {
        if (c.id >= count) return fail(error, "level: visual chunk id %u >= count %zu", c.id, count);
        if (seen[c.id]) return fail(error, "level: duplicate visual chunk id %u", c.id);
        seen[c.id] = 1;
        byId[c.id] = c.data;
    }
    for (size_t id = 0; id < count; ++id)
        if (!seen[id]) return fail(error, "level: missing visual chunk id %zu", id);

    std::vector<level_view::TreeInstance> out(count, level_view::TreeInstance{});
    for (size_t id = 0; id < count; ++id) {
        const level_reader::Visual& retained = level.visuals[id];
        if (retained.id != id)
            return fail(error, "visual %zu: retained id %u", id, retained.id);

        std::vector<Chunk> visual;
        std::string visualError;
        if (!parse_chunks(byId[id], visual, visualError, "visual"))
            return fail(error, "visual %zu: %s", id, visualError.c_str());
        const Chunk* header = find(visual, level_reader::kOgfHeader);
        if (!header) return fail(error, "visual %zu: missing OGF_HEADER", id);
        if (header->data.n < 4)
            return fail(error, "visual %zu: OGF_HEADER is %zu bytes", id, header->data.n);
        const uint32_t type = header->data.p[1];
        const uint32_t shader = ld16(header->data.p + 2);
        if (type != retained.type)
            return fail(error, "visual %zu: type %u does not match retained %u", id, type, retained.type);
        if (shader != retained.shaderId)
            return fail(error, "visual %zu: shader %u does not match retained %u", id, shader, retained.shaderId);
        if (type != level_reader::kTypeTreeSt && type != level_reader::kTypeTreePm)
            continue; // dense zero entry; no tree-info restrictions apply to other types

        const Chunk* treeDef = nullptr;
        for (const Chunk& c : visual) {
            if (c.id != kOgfTreeDef2) continue;
            if (treeDef) return fail(error, "visual %zu: duplicate OGF_TREEDEF2", id);
            treeDef = &c;
        }
        if (!treeDef) return fail(error, "visual %zu: tree type %u has no OGF_TREEDEF2", id, type);
        if (!decodeTreeDef(treeDef->data, static_cast<uint32_t>(id), out[id], error)) return false;
    }
    instances.swap(out);
    return true;
}

} // namespace detail

// Decode one tree instance per visual. `instances` is resized to level.visuals.size() and indexed
// by visual id; entries for non-tree visuals are zero. Failure returns false, leaves `instances`
// empty and sets error. The Level is not modified.
inline bool decode(const std::vector<uint8_t>& levelBytes, const level_reader::Level& level,
                   std::vector<level_view::TreeInstance>& instances, std::string& error) {
    instances.clear();
    error.clear();
    bool ok = false;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
        ok = detail::decodeImpl(levelBytes, level, instances, error);
    } catch (const std::exception& e) {
        ok = level_reader::detail::fail(error, "decode exception: %s", e.what());
    } catch (...) {
        ok = level_reader::detail::fail(error, "decode exception");
    }
#else
    ok = detail::decodeImpl(levelBytes, level, instances, error);
#endif
    if (!ok) {
        const std::string keep = error;
        std::vector<level_view::TreeInstance>().swap(instances);
        error = keep;
    }
    return ok;
}

} // namespace vk_trees