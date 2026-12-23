#pragma once
// Portable N3 live-view selection, identity and LEVELIVE digest rules.
// M2 adds the progressive LOD window choice and LEVELLOD digest. The screen-area
// factor matches calcLOD (sqrt of the GLOD ratio clamped to [0.01, 1]), the
// value passed into FProgressive::Render is that factor clamped again with
// ps_r__LOD_k, and the window index is iFloor((1-lod)*(count-1)+0.5) on the
// catalog normal table. Zero-triangle windows stay in the digest.
// N4 M2 surface mode: classify() takes a surface flag that lifts the default/
// shader restriction (all materials, still type 0 pass 0 normal set non-LOD),
// ProgressiveDraw carries the chosen window's actual num_verts (never hashed
// into the six-word LEVELLOD digest), and a nonempty window resolves to a
// unique vertex count even when several windows share its index span, so an
// independent observer can reproduce the row from the actual call alone.
// Surface mode also cordons the one known undrawable conflict: a
// flora\leaf_wave/ tree shader on the non-instanced 32-byte static layout
// (Color4x8 COLOR0 at 24, Short2 TEXCOORD0 at 28, no COLOR1..3). The v_tree
// signature reads per-instance rows at COLOR1..3, so stock R4
// CreateInputLayout returns null and CBackend::Render returns before the
// indexed call; classify() excludes exactly that layout conflict after its
// usual validation, a leaf_wave visual with the instance colors stays
// selected, and everything else (valid type 0, progressive 2, N3 default/
// scope) is unchanged.
// Standard library + level_view.h only. No D3D/DXGI/Vulkan/engine types.
// Authors: Grok 4.7 (Cursor); surface additions by GLM 5.3 Flash (Z.ai)

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "level_view.h"

namespace level_live {

constexpr uint32_t kMaxSampleFrames = 16u;
constexpr uint32_t kUnavailablePlay = 0xFFFFFFFFu;
constexpr int64_t kUnknownSector = -1;

// Static world draws use the identity world matrix. The published camera is
// the view-projection already composed by the frame; no per-object matrix
// is applied. object is the level visual index. generation is the nonzero
// load generation. submesh and pass stay 0 for this normal family.
enum class World : uint8_t { StaticIdentity = 0 };

struct Identity {
    World world = World::StaticIdentity;
    uint32_t object = 0;
    uint32_t generation = 0;
    uint32_t submesh = 0;
    uint32_t pass = 0;
    level_geometry::GeomSet set = level_geometry::GeomSet::normal;
};

struct Candidate {
    bool hasBinding = false;
    bool levelStatic = false;
    uint32_t object = 0;
    uint32_t generation = 0;
    uint32_t type = 0;
    uint32_t boundType = 0;
    uint32_t shaderId = 0;
    uint32_t boundShader = 0;
    level_geometry::GeometryRef boundNormal{};
    level_geometry::GeomSet set = level_geometry::GeomSet::unknown;
    int32_t lodId = -1;
    uint32_t pass = 0;
    bool triangleList = false;
    uint32_t stride = 0;
    uint32_t baseVertex = 0;
    uint32_t vertexCount = 0;
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
};

enum class Outcome : uint8_t { Selected, Excluded, Error };

// Level visual type 2. Same numeric value as the engine MT_PROGRESSIVE tag.
constexpr uint32_t kProgressiveType = 2u;

// Six little-endian words hashed for one chosen progressive draw, in order:
// visual, material, vb, ib, startIndex, indexCount. indexCount may be 0.
// numVerts is the chosen window's actual num_verts; the LEVELLOD digest never
// hashes it, and surface mode copies it into the interleaved selected row.
struct ProgressiveDraw {
    uint32_t visual = 0;
    uint32_t material = 0;
    uint32_t vb = 0;
    uint32_t ib = 0;
    uint32_t startIndex = 0;
    uint32_t indexCount = 0;
    uint32_t numVerts = 0;
};

// Inputs for one pass-0 normal static item. glodStart/glodEnd are the frame's
// r_ssaGLOD thresholds; lodK is ps_r__LOD_k. indexBase is the mesh iBase.
struct ProgressiveQuery {
    float ssa = 0.f;
    float glodStart = 0.f;
    float glodEnd = 0.f;
    float lodK = 1.f;
    bool hasBinding = false;
    uint32_t object = 0;
    uint32_t generation = 0;
    uint32_t type = 0;
    uint32_t boundType = 0;
    uint32_t shaderId = 0;
    uint32_t boundShader = 0;
    level_geometry::GeometryRef boundNormal{};
    bool hasMesh = false;
    uint32_t stride = 0;
    uint32_t baseVertex = 0;
    uint32_t indexBase = 0;
};

// calcLOD: sqrt(clamp((ssa-end)/(start-end), 0.01, 1)). clamp matches std::clamp,
// including its NaN result, so the window agrees with the engine call.
inline float lodFromScreenArea(float ssa, float glodStart, float glodEnd) {
    const float ratio = (ssa - glodEnd) / (glodStart - glodEnd);
    return std::sqrt(std::clamp(ratio, 0.01f, 1.f));
}

// Argument of FProgressive::Render for a normal static item.
inline float progressiveRenderLod(float lod, float lodK) {
    return std::clamp(1.f - (1.f - lod) * lodK, 0.01f, 1.f);
}

// FProgressive::Render window index on a non-empty normal table.
// iFloor is a cast of std::floor, the same rounding as the engine macro.
inline bool progressiveWindowIndex(float renderLod, uint32_t windowCount, uint32_t& lodId, std::string& error) {
    lodId = 0;
    if (windowCount == 0) {
        error = "progressive_without_windows";
        return false;
    }
    const float clamped = std::clamp(renderLod, 0.f, 1.f);
    const float scaled = (1.f - clamped) * static_cast<float>(windowCount - 1u) + 0.5f;
    const float floored = std::floor(scaled);
    if (!(floored >= 0.f) || floored >= static_cast<float>(windowCount)) {
        error = "lod_out_of_range";
        return false;
    }
    lodId = static_cast<uint32_t>(floored);
    return true;
}

inline bool parseSampleFrames(const char* text, uint32_t* out, uint32_t capacity, uint32_t& count, std::string& error) {
    count = 0;
    error = "invalid_level_live_frames";
    if (!text || !text[0] || !out || capacity == 0) return false;

    const char* p = text;
    while (*p != '\0') {
        if (*p < '0' || *p > '9') return false;
        if (*p == '0' && p[1] >= '0' && p[1] <= '9') return false;

        uint32_t value = 0;
        while (*p >= '0' && *p <= '9') {
            const uint32_t digit = static_cast<uint32_t>(*p - '0');
            if (value > (UINT32_MAX - digit) / 10u) return false;
            value = value * 10u + digit;
            ++p;
        }
        if (value == kUnavailablePlay) return false;
        if (count >= capacity) return false;
        for (uint32_t i = 0; i < count; ++i) {
            if (out[i] == value) return false;
        }
        out[count++] = value;
        if (*p == '\0') break;
        if (*p != ',') return false;
        ++p;
        if (*p == '\0') return false;
    }
    if (count == 0) return false;
    error.clear();
    return true;
}

inline bool containsFrame(const uint32_t* frames, uint32_t count, uint32_t play) {
    if (!frames) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (frames[i] == play) return true;
    }
    return false;
}

inline uint64_t hashDraws(const level_view::Draw* draws, size_t count) {
    level_catalog::Fnv1a64 hash;
    if (!draws) return hash.state;
    for (size_t i = 0; i < count; ++i) {
        const level_view::Draw& d = draws[i];
        hash.updateU32(d.ordinal);
        hash.updateU32(d.visual);
        hash.updateU32(d.material);
        hash.updateU32(d.vb);
        hash.updateU32(d.ib);
        hash.updateU32(d.stride);
        hash.updateU32(d.baseVertex);
        hash.updateU32(d.vertexCount);
        hash.updateU32(d.firstIndex);
        hash.updateU32(d.indexCount);
    }
    return hash.state;
}

inline void appendU32(std::string& out, uint32_t value) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%u", value);
    out += buf;
}

inline void appendI64(std::string& out, int64_t value) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(value));
    out += buf;
}

inline void appendDigest(std::string& out, uint64_t digest) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(digest));
    out += buf;
}

inline void appendVp(std::string& out, const float viewProjection[16]) {
    uint32_t bits[16]{};
    if (viewProjection) std::memcpy(bits, viewProjection, sizeof(bits));
    char hex[9];
    for (int i = 0; i < 16; ++i) {
        if (i != 0) out.push_back(' ');
        std::snprintf(hex, sizeof(hex), "%08x", bits[i]);
        out += hex;
    }
}

inline std::string formatViewLine(
    uint32_t dev,
    uint32_t play,
    bool pip,
    int64_t sector,
    uint32_t generation,
    uint32_t width,
    uint32_t height,
    const level_view::Draw* draws,
    size_t drawCount,
    const float viewProjection[16]) {
    std::string line = "LEVELIVE view ";
    appendU32(line, dev);
    line.push_back(' ');
    appendU32(line, play);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    appendI64(line, sector);
    line.push_back(' ');
    appendU32(line, generation);
    line.push_back(' ');
    appendU32(line, width);
    line.push_back(' ');
    appendU32(line, height);
    line.push_back(' ');
    appendU32(line, static_cast<uint32_t>(drawCount));
    line.push_back(' ');
    appendDigest(line, hashDraws(draws, drawCount));
    line.push_back(' ');
    appendVp(line, viewProjection);
    return line;
}

inline bool validateLiveHeader(const level_view::View& view, bool sampled, std::string& error) {
    if (view.width == 0 || view.height == 0) {
        error = "non_positive_dimensions";
        return false;
    }
    if (view.width > level_view::kMaxRenderWidth || view.height > level_view::kMaxRenderHeight) {
        error = "dimensions_exceed_limit";
        return false;
    }
    for (float v : view.viewProjection) {
        if (!std::isfinite(v)) {
            error = "non_finite_view_projection";
            return false;
        }
    }
    if (sampled) {
        if (view.directory.empty()) {
            error = "empty_sample_directory";
            return false;
        }
    } else if (!view.directory.empty()) {
        error = "unexpected_sample_directory";
        return false;
    }
    return true;
}

// Exact case-sensitive catalog prefix of the tree-family flora shaders whose
// vertex signature (v_tree) reads per-instance tree rows.
constexpr char kTreeWaveShaderPrefix[] = "flora\\leaf_wave/";

// The one known incompatible layout, matched structurally: the 32-byte
// non-instanced static vertex block with Color4x8 COLOR0 at 24 and Short2
// TEXCOORD0 at 28, and none of the per-instance tree rows the v_tree
// signature reads (Color usage indices 1..3). Truncated or oversized element
// tables never match; those stay with the regular validation.
inline bool isKnownTreeWaveConflictLayout(const level_geometry::VertexLayout& layout) {
    if (layout.truncated || layout.elementCount > level_geometry::maxElements) return false;
    if (layout.stride != 32u) return false;
    bool color0 = false, shortUv = false;
    for (uint32_t i = 0; i < layout.elementCount; ++i) {
        const level_geometry::Element& e = layout.elements[i];
        if (e.usage == level_geometry::Color && e.usageIndex >= 1u && e.usageIndex <= 3u) return false;
        if (e.type == level_geometry::Color4x8 && e.usage == level_geometry::Color &&
            e.usageIndex == 0u && e.offset == 24u) color0 = true;
        if (e.type == level_geometry::Short2 && e.usage == level_geometry::TexCoord &&
            e.usageIndex == 0u && e.offset == 28u) shortUv = true;
    }
    return color0 && shortUv;
}

// Same visible static family as N2 (type 0, pass 0, normal set, non-LOD,
// default/ shader in N3, all materials in surface mode, triangle list) without
// a capture record. Ordinal is left for the caller so selected draws stay
// dense in visit order.
inline Outcome classify(
    const level_catalog::Catalog& catalog,
    const Candidate& in,
    Identity& identity,
    level_view::Draw& draw,
    std::string& error,
    bool surfaceMode = false) {
    identity = Identity{};
    draw = level_view::Draw{};

    if (!in.hasBinding) {
        if (in.levelStatic) {
            error = "unmapped_level_visual";
            return Outcome::Error;
        }
        return Outcome::Excluded;
    }
    if (in.generation == 0) {
        error = "invalid_generation";
        return Outcome::Error;
    }
    if (in.type != in.boundType || in.shaderId != in.boundShader) {
        error = "visual_meta_mismatch";
        return Outcome::Error;
    }
    if (in.type != level_view::kStaticNormalType) return Outcome::Excluded;
    if (in.set != level_geometry::GeomSet::normal) return Outcome::Excluded;
    if (in.lodId >= 0) return Outcome::Excluded;
    if (in.pass != 0) return Outcome::Excluded;

    if (!catalog.ready) {
        error = "catalog_not_ready";
        return Outcome::Error;
    }

    const level_catalog::VisualEntry* entry = catalog.findVisual(in.object);
    if (!entry) {
        error = "visual_not_in_catalog";
        return Outcome::Error;
    }
    if (entry->levelIndex != in.object || entry->type != in.type || entry->shaderId != in.shaderId) {
        error = "visual_meta_mismatch";
        return Outcome::Error;
    }

    const std::string* shaderName = catalog.getShader(entry->shaderId);
    if (!shaderName) {
        error = "shader_not_in_catalog";
        return Outcome::Error;
    }
    constexpr size_t kPrefixLen = sizeof(level_view::kDefaultShaderPrefix) - 1;
    // Surface mode selects every material; N3 keeps the default/ family only.
    if (!surfaceMode && shaderName->compare(0, kPrefixLen, level_view::kDefaultShaderPrefix) != 0) {
        return Outcome::Excluded;
    }

    if (in.lodId != -1) {
        error = "invalid_non_lod_id";
        return Outcome::Error;
    }
    if (!in.triangleList) {
        error = "unsupported_topology";
        return Outcome::Error;
    }
    if (in.indexCount == 0 || (in.indexCount % 3u) != 0u) {
        error = "invalid_triangle_index_count";
        return Outcome::Error;
    }
    if (!in.boundNormal.valid || !entry->normal.ref.valid) {
        error = "invalid_normal_geometry_ref";
        return Outcome::Error;
    }
    if (!level_view::geometryRefsMatch(entry->normal.ref, in.boundNormal)) {
        error = "normal_geometry_ref_mismatch";
        return Outcome::Error;
    }
    if (in.baseVertex != in.boundNormal.vBase ||
        in.vertexCount != in.boundNormal.vCount ||
        in.firstIndex != in.boundNormal.iBase ||
        in.indexCount != in.boundNormal.iCount) {
        error = "live_range_mismatch_binding";
        return Outcome::Error;
    }
    if (entry->normal.ref.lodCount != 0) {
        error = "unexpected_lod_count_on_non_lod";
        return Outcome::Error;
    }
    if (entry->normal.ref.vbId == level_geometry::unknown ||
        entry->normal.ref.ibId == level_geometry::unknown ||
        entry->normal.ref.vCount == 0) {
        error = "incomplete_geometry_ids_or_verts";
        return Outcome::Error;
    }
    if (in.baseVertex != entry->normal.ref.vBase ||
        in.firstIndex != entry->normal.ref.iBase ||
        in.indexCount != entry->normal.ref.iCount ||
        in.vertexCount != entry->normal.ref.vCount) {
        error = "draw_range_mismatch_catalog_ref";
        return Outcome::Error;
    }

    const uint64_t drawEndIndex = static_cast<uint64_t>(in.firstIndex) + static_cast<uint64_t>(in.indexCount);
    const level_catalog::VertexBufferMeta* vbMeta = catalog.getVertexBuffer(false, entry->normal.ref.vbId);
    if (!vbMeta) {
        error = "vb_not_in_catalog";
        return Outcome::Error;
    }
    if (vbMeta->layout.stride < 12u || in.stride != vbMeta->layout.stride) {
        error = "vb_stride_mismatch";
        return Outcome::Error;
    }
    const uint64_t refEndVertex = static_cast<uint64_t>(entry->normal.ref.vBase) + static_cast<uint64_t>(entry->normal.ref.vCount);
    if (refEndVertex > static_cast<uint64_t>(vbMeta->layout.vertexCount) ||
        static_cast<uint64_t>(vbMeta->layout.vertexCount) * static_cast<uint64_t>(vbMeta->layout.stride) > static_cast<uint64_t>(vbMeta->byteSize)) {
        error = "vb_vertex_bounds_exceeded";
        return Outcome::Error;
    }
    if (!level_view::hasPositionFloat3Stream0Offset0(vbMeta->layout)) {
        error = "vb_missing_f3_pos0_stream0_offset0";
        return Outcome::Error;
    }

    const level_catalog::IndexBufferMeta* ibMeta = catalog.getIndexBuffer(false, entry->normal.ref.ibId);
    if (!ibMeta) {
        error = "ib_not_in_catalog";
        return Outcome::Error;
    }
    if (drawEndIndex > static_cast<uint64_t>(ibMeta->indexCount) ||
        static_cast<uint64_t>(ibMeta->indexCount) * sizeof(uint16_t) > static_cast<uint64_t>(ibMeta->byteSize)) {
        error = "ib_index_bounds_exceeded";
        return Outcome::Error;
    }

    // M2 surface cordon, evaluated after the usual validation so malformed
    // ranges and buffers keep their honest errors: tree-family leaf_wave
    // shaders run the v_tree signature, which reads per-instance tree rows at
    // COLOR1..3. The known static layout above provides only COLOR0 and the
    // short UV pair, so stock R4 CreateInputLayout returns null and
    // CBackend::Render returns before any indexed call; exclude exactly this
    // proven conflict from the surface selection. A leaf_wave visual whose
    // layout provides the instance colors stays selected.
    if (surfaceMode && shaderName->compare(0, sizeof(kTreeWaveShaderPrefix) - 1, kTreeWaveShaderPrefix) == 0 &&
        isKnownTreeWaveConflictLayout(vbMeta->layout)) {
        return Outcome::Excluded;
    }

    identity.world = World::StaticIdentity;
    identity.object = entry->levelIndex;
    identity.generation = in.generation;
    identity.submesh = 0;
    identity.pass = 0;
    identity.set = level_geometry::GeomSet::normal;

    draw.visual = identity.object;
    draw.material = entry->shaderId;
    draw.vb = entry->normal.ref.vbId;
    draw.ib = entry->normal.ref.ibId;
    draw.stride = in.stride;
    draw.baseVertex = in.baseVertex;
    draw.vertexCount = entry->normal.ref.vCount;
    draw.firstIndex = in.firstIndex;
    draw.indexCount = in.indexCount;
    return Outcome::Selected;
}

inline void hashProgressiveDraw(level_catalog::Fnv1a64& hash, const ProgressiveDraw& draw) {
    hash.updateU32(draw.visual);
    hash.updateU32(draw.material);
    hash.updateU32(draw.vb);
    hash.updateU32(draw.ib);
    hash.updateU32(draw.startIndex);
    hash.updateU32(draw.indexCount);
}

inline uint64_t hashProgressive(const ProgressiveDraw* draws, size_t count) {
    level_catalog::Fnv1a64 hash;
    if (!draws) return hash.state;
    for (size_t i = 0; i < count; ++i)
        hashProgressiveDraw(hash, draws[i]);
    return hash.state;
}

inline std::string formatLodLine(uint32_t dev, bool pip, uint32_t count, uint64_t digest) {
    std::string line = "LEVELLOD ";
    appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    appendU32(line, count);
    line.push_back(' ');
    appendDigest(line, digest);
    return line;
}

// The actual vertex count behind one drawn type 2 span. Windows may share a
// span (same relative offset and triangle count); every window matching the
// span must agree on num_verts, otherwise the actual call is ambiguous and
// the draw fails closed. Relative to the mesh iBase, like the observer.
inline bool windowVertsForSpan(
    const level_catalog::SlideWindow* wins,
    uint32_t winCount,
    uint32_t relOffset,
    uint32_t indexCount,
    uint32_t& verts,
    std::string& error) {
    verts = 0;
    error.clear();
    bool found = false;
    for (uint32_t i = 0; i < winCount; ++i) {
        const level_catalog::SlideWindow& w = wins[i];
        if (w.offset != relOffset || static_cast<uint32_t>(w.num_tris) * 3u != indexCount) continue;
        if (found && verts != w.num_verts) {
            error = "window_span_vert_conflict";
            return false;
        }
        verts = w.num_verts;
        found = true;
    }
    if (!found) {
        error = "window_mismatch";
        return false;
    }
    return true;
}

// Surface-mode selected row for one nonempty chosen window. Zero-triangle
// windows stay LEVELLOD-only; the caller checks indexCount before calling.
// ordinal stays 0: the producer assigns it dense in visit order.
inline level_view::Draw progressiveSurfaceDraw(const ProgressiveQuery& in, const ProgressiveDraw& chosen) {
    level_view::Draw draw{};
    draw.visual = chosen.visual;
    draw.material = chosen.material;
    draw.vb = chosen.vb;
    draw.ib = chosen.ib;
    draw.stride = in.stride;
    draw.baseVertex = in.baseVertex;
    draw.vertexCount = chosen.numVerts;
    draw.firstIndex = chosen.startIndex;
    draw.indexCount = chosen.indexCount;
    return draw;
}

// Catalog-verified type 2, pass 0, normal-set slide window. All shaders.
// The chosen window is the catalog normal entry at the Render index. A window
// with num_tris == 0 is kept. Fails closed; does not draw.
inline bool selectProgressive(
    const level_catalog::Catalog& catalog,
    const ProgressiveQuery& in,
    ProgressiveDraw& draw,
    std::string& error,
    bool surfaceMode = false) {
    draw = ProgressiveDraw{};
    error.clear();

    if (in.type != kProgressiveType) {
        error = "not_progressive";
        return false;
    }
    if (!in.hasBinding) {
        error = "visual_not_in_map";
        return false;
    }
    if (in.generation == 0) {
        error = "invalid_generation";
        return false;
    }
    if (in.type != in.boundType || in.shaderId != in.boundShader) {
        error = "visual_meta_mismatch";
        return false;
    }
    if (!in.hasMesh) {
        error = "progressive_missing_geom";
        return false;
    }
    if (!catalog.ready) {
        error = "catalog_not_ready";
        return false;
    }

    const level_catalog::VisualEntry* entry = catalog.findVisual(in.object);
    if (!entry) {
        error = "visual_not_in_catalog";
        return false;
    }
    if (entry->levelIndex != in.object || entry->type != in.type || entry->shaderId != in.shaderId) {
        error = "visual_meta_mismatch";
        return false;
    }
    if (!catalog.getShader(entry->shaderId)) {
        error = "shader_not_in_catalog";
        return false;
    }

    const level_geometry::GeometryRef& ref = entry->normal.ref;
    if (!ref.valid) {
        error = "invalid_normal_geometry_ref";
        return false;
    }
    if (!level_view::geometryRefsMatch(ref, in.boundNormal)) {
        error = "normal_geometry_ref_mismatch";
        return false;
    }
    if (ref.lodCount == 0) {
        error = "progressive_without_windows";
        return false;
    }
    if (ref.vbId == level_geometry::unknown || ref.ibId == level_geometry::unknown || ref.vCount == 0) {
        error = "incomplete_geometry_ids_or_verts";
        return false;
    }

    uint32_t winCount = 0;
    const level_catalog::SlideWindow* wins = catalog.getWindows(entry->normal, winCount);
    if (!wins || winCount == 0) {
        error = "windows_missing";
        return false;
    }
    if (winCount != ref.lodCount) {
        error = "lod_count_mismatch";
        return false;
    }

    const float lod = lodFromScreenArea(in.ssa, in.glodStart, in.glodEnd);
    const float renderLod = progressiveRenderLod(lod, in.lodK);
    uint32_t lodId = 0;
    if (!progressiveWindowIndex(renderLod, winCount, lodId, error))
        return false;
    const level_catalog::SlideWindow& window = wins[lodId];

    if (in.baseVertex != ref.vBase) {
        error = "base_vertex_mismatch";
        return false;
    }
    if (in.indexBase != ref.iBase) {
        error = "index_base_mismatch";
        return false;
    }
    const uint64_t start64 = static_cast<uint64_t>(ref.iBase) + static_cast<uint64_t>(window.offset);
    const uint64_t indexCount64 = static_cast<uint64_t>(window.num_tris) * 3u;
    if (start64 > UINT32_MAX || indexCount64 > UINT32_MAX) {
        error = "window_offset_overflow";
        return false;
    }
    const uint32_t startIndex = static_cast<uint32_t>(start64);
    const uint32_t indexCount = static_cast<uint32_t>(indexCount64);

    const level_catalog::VertexBufferMeta* vbMeta = catalog.getVertexBuffer(false, ref.vbId);
    if (!vbMeta) {
        error = "vb_not_in_catalog";
        return false;
    }
    if (in.stride < 12u || in.stride != vbMeta->layout.stride) {
        error = "vb_stride_mismatch";
        return false;
    }
    const uint64_t refEndVertex = static_cast<uint64_t>(ref.vBase) + static_cast<uint64_t>(ref.vCount);
    if (refEndVertex > static_cast<uint64_t>(vbMeta->layout.vertexCount) ||
        static_cast<uint64_t>(vbMeta->layout.vertexCount) * static_cast<uint64_t>(vbMeta->layout.stride) >
            static_cast<uint64_t>(vbMeta->byteSize)) {
        error = "vb_vertex_bounds_exceeded";
        return false;
    }
    if (!level_view::hasPositionFloat3Stream0Offset0(vbMeta->layout)) {
        error = "vb_missing_f3_pos0_stream0_offset0";
        return false;
    }

    const level_catalog::IndexBufferMeta* ibMeta = catalog.getIndexBuffer(false, ref.ibId);
    if (!ibMeta) {
        error = "ib_not_in_catalog";
        return false;
    }
    // N3 review follow-up 1, two guards against a broken catalog: the relative
    // window (offset plus triangle count) must sit inside the index buffer, and
    // the widened absolute end iBase + offset + 3*num_tris (start64 +
    // indexCount64, both overflow-checked above) must sit inside it too. The
    // comparison is inclusive, so a zero-triangle window at the buffer end
    // stays selectable.
    if (static_cast<uint64_t>(window.offset) + indexCount64 > static_cast<uint64_t>(ibMeta->indexCount) ||
        start64 + indexCount64 > static_cast<uint64_t>(ibMeta->indexCount) ||
        static_cast<uint64_t>(ibMeta->indexCount) * sizeof(uint16_t) > static_cast<uint64_t>(ibMeta->byteSize)) {
        error = "ib_index_bounds_exceeded";
        return false;
    }

    // A surface observer hashes the chosen window's num_verts, so a shared
    // span is only reproducible when every window on it agrees. N3 hashing
    // never uses num_verts and keeps its exact prior behavior.
    if (surfaceMode && indexCount != 0) {
        uint32_t spanVerts = 0;
        std::string spanError;
        if (!windowVertsForSpan(wins, winCount, window.offset, indexCount, spanVerts, spanError)) {
            error = spanError;
            return false;
        }
    }

    draw.visual = entry->levelIndex;
    draw.material = entry->shaderId;
    draw.vb = ref.vbId;
    draw.ib = ref.ibId;
    draw.startIndex = startIndex;
    draw.indexCount = indexCount;
    draw.numVerts = window.num_verts;
    return true;
}

} // namespace level_live
