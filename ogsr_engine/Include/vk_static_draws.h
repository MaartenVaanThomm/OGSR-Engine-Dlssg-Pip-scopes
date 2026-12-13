#pragma once
// CPU-only static draw selection for Vulkan N3.1 (diagnostic; no traversal yet).
//
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 13 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
//
// The selector consumes an already decoded level_reader::Level and produces the
// backend-neutral level_view::Draw list for the opaque static world. It reads
// only normal-set geometry. It never mutates the level and never touches a
// graphics device, a file, a window, or a private game asset.
//
// Material policy, derived from the DX12 N4 tested pin 459263f0c
// (ogsr_engine/Layers/xrRenderPC_R4/level_texture_loader.h, buildSurfaceBindings,
// the non-foliage surface mapping):
//   * family is the ASCII-lowercased shader name before the first '/'.
//   * terrain: family starts with "levels\l01_escape_" (N4 Kind::Terrain;
//     this prefix is Cordon-specific, exactly as the DX12 N4 loader notes).
//   * buildings proxy: family is "default" or "def_shaders\def_vertex"
//     (N4 Kind::Base). "Buildings" is a reporting proxy for every selected
//     non-terrain opaque base draw, not a claim of semantic classification.
//   * unsupported: every other material, including N4 Cutout
//     ("def_shaders\def_aref_noblend", "flora\leaf_wave"), N4 Diagnostic,
//     the reserved empty shader, and the foliage-only Base families
//     ("flora\trunk_wave", "def_shaders\def_objects_lod"). N3.1 has no
//     foliage mode, so those last two stay unsupported as in DX12 N4 default
//     surface mode.
//
// Accounting: structural means visual types 1 (hierarchy) and 6 (LOD), matching
// Vulkan N1's HIERARCHY_TYPES. Every source visual is counted exactly once as
// terrain, buildings, structural or unsupported. Selected type-0 visuals become
// draws in stable source order with a contiguous ordinal starting at 0.
//
// Fail-closed rule: malformed data that prevents a trustworthy selection (bad
// visual/material/buffer ids, inconsistent layouts or buffer sizes, range or
// local-index violations, overflow) returns false and clears the whole output.
// Valid but unselectable visuals are counted unsupported instead of failing.
//
// Reuse: level_reader.h supplies the owned decoded data; level_view.h supplies
// the Draw type and the position-layout probe. No level parsing is duplicated.

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "level_reader.h"
#include "level_view.h"

namespace vk_static {

struct Selection {
    std::vector<level_view::Draw> draws;
    uint32_t terrain = 0, buildings = 0, structural = 0, unsupported = 0;
};

namespace detail {

inline bool fail(std::string& error, const std::string& message) {
    error = message;
    return false;
}

inline bool failVisual(std::string& error, uint32_t id, const char* reason) {
    error = "visual " + std::to_string(id) + ": " + reason;
    return false;
}

inline std::string lowerAscii(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return out;
}

// The reader stores the split; derive from raw only for synthetic/minimal
// levels that fill just the original shader string.
inline std::string familyOf(const level_reader::Shader& shader) {
    if (!shader.engine.empty()) return lowerAscii(shader.engine);
    if (shader.raw.empty()) return std::string();
    return lowerAscii(shader.raw.substr(0, shader.raw.find('/')));
}

enum class MaterialClass : uint8_t { Unsupported, Terrain, Building };

inline MaterialClass classifyMaterial(const level_reader::Shader& shader) {
    const std::string family = familyOf(shader);
    static const std::string terrainPrefix = "levels\\l01_escape_";
    if (family.compare(0, terrainPrefix.size(), terrainPrefix) == 0) return MaterialClass::Terrain;
    if (family == "default" || family == "def_shaders\\def_vertex") return MaterialClass::Building;
    return MaterialClass::Unsupported;
}

// Raw D3D declaration values as retained by level_reader: type/usage are the
// on-disk D3D9 values, while level_geometry uses its own +1 numbering.
inline bool validateLayout(const level_reader::VertexBuffer& vb, uint32_t visualId,
                           std::string& error) {
    if (vb.elements.empty() || vb.elements.size() > level_geometry::maxElements) {
        return failVisual(error, visualId, "invalid vertex element count");
    }
    uint64_t runningOffset = 0;
    for (const level_reader::Element& e : vb.elements) {
        if (e.stream != 0 || e.method != 0) {
            return failVisual(error, visualId, "unsupported vertex stream or method");
        }
        if (e.type >= 17 || e.usage >= level_reader::detail::kUsageCount) {
            return failVisual(error, visualId, "unknown vertex element type or usage");
        }
        if (static_cast<uint64_t>(e.offset) != runningOffset) {
            return failVisual(error, visualId, "non-contiguous vertex element offset");
        }
        runningOffset += level_reader::detail::type_size(e.type);
    }
    if (runningOffset == 0 || runningOffset != vb.stride) {
        return failVisual(error, visualId, "vertex stride does not match declaration");
    }
    const uint64_t byteSize = static_cast<uint64_t>(vb.vertexCount) * static_cast<uint64_t>(vb.stride);
    if (byteSize != static_cast<uint64_t>(vb.bytes.size())) {
        return failVisual(error, visualId, "vertex buffer size does not match vertex count and stride");
    }
    return true;
}

inline bool hasFloat3Position0(const level_reader::VertexBuffer& vb) {
    level_geometry::VertexLayout layout{};
    layout.stride = vb.stride;
    layout.vertexCount = vb.vertexCount;
    layout.elementCount = static_cast<uint32_t>(vb.elements.size());
    layout.truncated = false;
    for (uint32_t i = 0; i < layout.elementCount; ++i) {
        const level_reader::Element& src = vb.elements[i];
        level_geometry::Element& dst = layout.elements[i];
        dst.stream = static_cast<uint8_t>(src.stream);
        dst.type = static_cast<uint8_t>(src.type + 1u);
        dst.usage = static_cast<uint8_t>(src.usage + 1u);
        dst.usageIndex = src.usageIndex;
        dst.method = src.method;
        dst.offset = src.offset;
    }
    return level_view::hasPositionFloat3Stream0Offset0(layout);
}

// Validates the geometry of a visual whose material is in the N3.1 opaque set.
// Returns false only for malformed data; hasPosition reports the separate
// "valid but not a Float3-position stream 0 offset 0 mesh" filter.
inline bool validateCandidate(const level_reader::Level& level,
                              const level_reader::Visual& visual,
                              bool& hasPosition,
                              std::string& error) {
    const level_reader::GeometryRef& ref = visual.normal.ref;
    if (ref.vbId >= level.normalVbs.size()) {
        return failVisual(error, visual.id, "normal vertex buffer id out of range");
    }
    if (ref.ibId >= level.normalIbs.size()) {
        return failVisual(error, visual.id, "normal index buffer id out of range");
    }
    const level_reader::VertexBuffer& vb = level.normalVbs[ref.vbId];
    const level_reader::IndexBuffer& ib = level.normalIbs[ref.ibId];

    if (!validateLayout(vb, visual.id, error)) return false;
    if (ib.indices.size() != static_cast<uint64_t>(ib.indexCount)) {
        return failVisual(error, visual.id, "index buffer size does not match index count");
    }
    if (ref.vCount == 0) {
        return failVisual(error, visual.id, "zero vertex count");
    }
    if (ref.iCount == 0 || (ref.iCount % 3u) != 0u) {
        return failVisual(error, visual.id, "index count is not a non-empty triangle list");
    }
    const uint64_t vertexEnd = static_cast<uint64_t>(ref.vBase) + static_cast<uint64_t>(ref.vCount);
    const uint64_t indexEnd = static_cast<uint64_t>(ref.iBase) + static_cast<uint64_t>(ref.iCount);
    if (vertexEnd > static_cast<uint64_t>(vb.vertexCount)) {
        return failVisual(error, visual.id, "vertex range out of bounds");
    }
    if (indexEnd > static_cast<uint64_t>(ib.indexCount)) {
        return failVisual(error, visual.id, "index range out of bounds");
    }
    for (uint64_t k = ref.iBase; k < indexEnd; ++k) {
        if (static_cast<uint32_t>(ib.indices[static_cast<size_t>(k)]) >= ref.vCount) {
            return failVisual(error, visual.id, "local index outside visual vertex range");
        }
    }
    hasPosition = hasFloat3Position0(vb);
    return true;
}

inline bool selectImpl(const level_reader::Level& level, Selection& out, std::string& error) {
    if (level.visuals.empty()) return fail(error, "level has no visuals");
    if (level.visuals.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)())) {
        return fail(error, "too many visuals");
    }

    for (size_t index = 0; index < level.visuals.size(); ++index) {
        const level_reader::Visual& visual = level.visuals[index];
        if (visual.id != index) {
            return failVisual(error, static_cast<uint32_t>(index), "visual id does not match source position");
        }
        if (visual.type > level_reader::kTypeMax) {
            return failVisual(error, visual.id, "invalid visual type");
        }
        if (visual.shaderId >= level.shaders.size()) {
            return failVisual(error, visual.id, "shader id out of range");
        }

        if (visual.type == level_reader::kTypeHierarchy || visual.type == level_reader::kTypeLod) {
            ++out.structural;
            continue;
        }
        if (visual.type != level_reader::kTypeNormal) {
            ++out.unsupported;
            continue;
        }
        // N3.1 selects the normal set only; an invalid normal set is a
        // valid-but-unsupported visual, not a reason to invent a draw.
        if (!visual.normal.ref.valid || !visual.normal.windows.empty()) {
            ++out.unsupported;
            continue;
        }
        const MaterialClass material = classifyMaterial(level.shaders[visual.shaderId]);
        if (material == MaterialClass::Unsupported) {
            ++out.unsupported;
            continue;
        }

        bool hasPosition = false;
        if (!validateCandidate(level, visual, hasPosition, error)) return false;
        if (!hasPosition) {
            ++out.unsupported;
            continue;
        }
        if (out.draws.size() >= static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)())) {
            return fail(error, "too many selected draws");
        }
        const level_reader::GeometryRef& ref = visual.normal.ref;
        level_view::Draw draw{};
        draw.ordinal = static_cast<uint32_t>(out.draws.size());
        draw.visual = visual.id;
        draw.material = visual.shaderId;
        draw.vb = ref.vbId;
        draw.ib = ref.ibId;
        draw.stride = level.normalVbs[ref.vbId].stride;
        draw.baseVertex = ref.vBase;
        draw.vertexCount = ref.vCount;
        draw.firstIndex = ref.iBase;
        draw.indexCount = ref.iCount;
        out.draws.push_back(draw);
        if (material == MaterialClass::Terrain) {
            ++out.terrain;
        } else {
            ++out.buildings;
        }
    }
    return true;
}

} // namespace detail

// Writes an empty output and a non-empty error on failure. On success clears
// error and fills draws/counts. The input level is never modified.
inline bool select(const level_reader::Level& level, Selection& out, std::string& error) {
    out = Selection{};
    error.clear();
    Selection built;
    std::string why;
    if (!detail::selectImpl(level, built, why)) {
        out = Selection{};
        error = why.empty() ? std::string("invalid level") : why;
        return false;
    }
    out = std::move(built);
    return true;
}

} // namespace vk_static