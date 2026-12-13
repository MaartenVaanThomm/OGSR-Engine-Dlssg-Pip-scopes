#pragma once
// Portable N3 live-view selection, identity and LEVELIVE digest rules.
// Standard library + level_view.h only. No D3D/DXGI/Vulkan/engine types.
// Author: Grok 4.7 (Cursor)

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

// Same visible static family as N2 (type 0, pass 0, normal set, non-LOD,
// default/ shader, triangle list) without a capture record. Ordinal is left
// for the caller so selected draws stay dense in visit order.
inline Outcome classify(
    const level_catalog::Catalog& catalog,
    const Candidate& in,
    Identity& identity,
    level_view::Draw& draw,
    std::string& error) {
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
    if (shaderName->compare(0, kPrefixLen, level_view::kDefaultShaderPrefix) != 0) {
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

} // namespace level_live
