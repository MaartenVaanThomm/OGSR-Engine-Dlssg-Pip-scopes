#pragma once
// Vulkan N4.2 reduced static-surface selection from an owned N1 level.
//
// One entry per eligible non-tree normal (type 0) or progressive (type 2)
// visual, in source order. A progressive entry carries every original slide
// window; cordon_live chooses the runtime window and expands it to an absolute
// index range. Normal entries have no windows. The per-normal-VB UV offsets
// are 24 or 28 for the reduced 32-byte surface layout and 0 for unsupported.
//
// Matching is deliberate: the native path uses level_reader/level_catalog
// ranges, while the R4 path uses its own Fvisual/FProgressive ranges and actual
// D3D declaration. Both call level_surface::resolve and share the exact
// canonicalUvOffset gate, so a valid level produces the same selected visual
// set. No tree visual type is selected in N4.2 (foliage stays false), cutouts
// are included.
//
// Author: Amazon Ergo 1.0 (Bedrock US), model ID us.amazon.ergo-1.0,
// provider amazon-bedrock, December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "level_catalog.h"
#include "level_reader.h"
#include "level_surface.h"
#include "level_texture.h"
#include "level_view.h"
#include "vk_static_draws.h"

namespace vk_surface {

struct Window
{
    uint32_t offset = 0;
    uint32_t vertices = 0;
    uint32_t triangles = 0;
};

struct Entry
{
    level_view::Draw draw{};
    std::vector<Window> windows; // empty for normal, all source windows for progressive
};

struct Selection
{
    std::vector<Entry> entries;
    uint32_t terrain = 0;
    uint32_t buildings = 0;
    uint32_t cutouts = 0;
    uint32_t diagnostic = 0;
    uint32_t structural = 0;
    uint32_t unsupported = 0;
};

namespace detail {

inline bool fail(std::string& error, const std::string& message)
{
    error = message;
    return false;
}

inline bool failVisual(std::string& error, uint32_t id, const char* reason)
{
    error = "visual " + std::to_string(id) + ": " + reason;
    return false;
}

// Progressive references may legally end in an all-zero-triangle window set,
// so do not impose the normal draw's non-empty-triangle-list rule here. The
// window-specific checks below still reject every actual non-empty range.
inline bool validateProgressiveGeometry(const level_reader::Level& level,
                                        const level_reader::Visual& visual,
                                        std::string& error)
{
    const level_reader::GeometryRef& ref = visual.normal.ref;
    if (ref.vbId >= level.normalVbs.size())
        return failVisual(error, visual.id, "normal vertex buffer id out of range");
    if (ref.ibId >= level.normalIbs.size())
        return failVisual(error, visual.id, "normal index buffer id out of range");
    const level_reader::VertexBuffer& vb = level.normalVbs[ref.vbId];
    const level_reader::IndexBuffer& ib = level.normalIbs[ref.ibId];
    if (!vk_static::detail::validateLayout(vb, visual.id, error))
        return false;
    if (ib.indices.size() != static_cast<uint64_t>(ib.indexCount))
        return failVisual(error, visual.id, "index buffer size does not match index count");
    if (ref.vCount == 0)
        return failVisual(error, visual.id, "zero vertex count");
    const uint64_t vertexEnd = static_cast<uint64_t>(ref.vBase) + ref.vCount;
    const uint64_t indexEnd = static_cast<uint64_t>(ref.iBase) + ref.iCount;
    if (vertexEnd > vb.vertexCount)
        return failVisual(error, visual.id, "vertex range out of bounds");
    if (indexEnd > ib.indexCount)
        return failVisual(error, visual.id, "index range out of bounds");
    for (uint64_t k = ref.iBase; k < indexEnd; ++k)
    {
        if (ib.indices[static_cast<size_t>(k)] >= ref.vCount)
            return failVisual(error, visual.id, "local index outside visual vertex range");
    }
    return true;
}

} // namespace detail

// The N4.2 Cordon surface declaration contract, matching the independent
// surface-cordon checker exactly. A canonical VB is the four-element
// position/normal/tangent/binormal prefix followed by one of two ordered
// tails:
//   * Short2 TEXCOORD0 at 24 + Short2 TEXCOORD1 at 28 -> uvOffset 24
//   * Color4x8 COLOR0 at 24 + Short2 TEXCOORD0 at 28  -> uvOffset 28
// Anything else (extra elements, wrong order, tree Short4, wrong stride) is
// unsupported and returns 0. level_surface::resolve remains the material and
// catalog cross-check; this function is the exact geometry gate.
inline uint32_t canonicalUvOffset(const level_geometry::VertexLayout& layout)
{
    if (layout.truncated || layout.elementCount != 6u || layout.stride != 32u)
        return 0;

    struct Expected
    {
        uint8_t stream, type, usage, usageIndex, method;
        uint16_t offset;
    };
    static constexpr Expected prefix[4] = {
        {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0},
        {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12},
        {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16},
        {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20},
    };
    static constexpr Expected tailUv24[2] = {
        {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24},
        {0, level_geometry::Short2, level_geometry::TexCoord, 1, 0, 28},
    };
    static constexpr Expected tailUv28[2] = {
        {0, level_geometry::Color4x8, level_geometry::Color, 0, 0, 24},
        {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28},
    };
    const auto matches = [&layout](const Expected& expected, uint32_t index) {
        const level_geometry::Element& actual = layout.elements[index];
        return actual.stream == expected.stream && actual.type == expected.type &&
               actual.usage == expected.usage && actual.usageIndex == expected.usageIndex &&
               actual.method == expected.method && actual.offset == expected.offset;
    };
    for (uint32_t i = 0; i < 4u; ++i)
        if (!matches(prefix[i], i))
            return 0;

    bool uv24 = true, uv28 = true;
    for (uint32_t i = 0; i < 2u; ++i)
    {
        uv24 = uv24 && matches(tailUv24[i], 4u + i);
        uv28 = uv28 && matches(tailUv28[i], 4u + i);
    }
    if (uv24)
        return 24;
    if (uv28)
        return 28;
    return 0;
}

inline bool normalUvOffsets(const level_reader::Level& level, std::vector<uint32_t>& out, std::string& error)
{
    out.clear();
    error.clear();
    const level_catalog::Catalog& catalog = level_catalog::instance();
    if (!catalog.ready)
        return detail::fail(error, "level catalog is not ready");
    if (catalog.normalVBs.size() != level.normalVbs.size())
        return detail::fail(error, "catalog/normal vertex-buffer count mismatch");
    if (catalog.normalVBs.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
        return detail::fail(error, "too many normal vertex buffers");

    out.reserve(catalog.normalVBs.size());
    for (const level_catalog::VertexBufferMeta& vb : catalog.normalVBs)
        out.push_back(canonicalUvOffset(vb.layout));
    return true;
}

// Selects from an already decoded level. The level_catalog instance must have
// been populated from this same level and level_surface::instance() must be
// ready (both are set by the texture load). On failure the whole output is
// cleared and error is non-empty.
inline bool select(const level_reader::Level& level, Selection& out, std::string& error)
{
    out = Selection{};
    error.clear();

    const level_catalog::Catalog& catalog = level_catalog::instance();
    const level_surface::Catalog& surfaces = level_surface::instance();
    const level_texture::Catalog& textures = level_texture::instance();
    if (!catalog.ready)
        return detail::fail(error, "level catalog is not ready");
    if (!surfaces.ready)
        return detail::fail(error, "surface catalog is not ready");
    if (!textures.ready)
        return detail::fail(error, "texture catalog is not ready");
    if (catalog.visuals.size() != level.visuals.size() || catalog.shaders.size() != level.shaders.size() ||
        catalog.normalVBs.size() != level.normalVbs.size() || catalog.normalIBs.size() != level.normalIbs.size() ||
        surfaces.materials.size() != level.shaders.size())
        return detail::fail(error, "catalog sizes do not match the decoded level");
    if (level.visuals.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
        return detail::fail(error, "too many visuals");

    Selection built;
    for (size_t index = 0; index < level.visuals.size(); ++index)
    {
        const level_reader::Visual& visual = level.visuals[index];
        if (visual.id != index)
            return detail::failVisual(error, static_cast<uint32_t>(index), "visual id does not match source position");
        if (visual.type > level_reader::kTypeMax)
            return detail::failVisual(error, visual.id, "invalid visual type");
        if (visual.shaderId >= level.shaders.size())
            return detail::failVisual(error, visual.id, "shader id out of range");

        if (visual.type == level_reader::kTypeHierarchy || visual.type == level_reader::kTypeLod)
        {
            ++built.structural;
            continue;
        }
        if (visual.type != level_reader::kTypeNormal && visual.type != level_reader::kTypeProgressive)
        {
            ++built.unsupported; // tree types 7/11 stay out of N4.2
            continue;
        }
        if (visual.shaderId == 0) // reserved, never a surface binding
        {
            ++built.unsupported;
            continue;
        }

        const level_reader::GeometryRef& ref = visual.normal.ref;
        if (!ref.valid)
        {
            ++built.unsupported;
            continue;
        }
        const level_catalog::VisualEntry* entry = catalog.findVisual(visual.id);
        if (!entry || entry->type != visual.type || entry->shaderId != visual.shaderId)
            return detail::failVisual(error, visual.id, "catalog visual metadata mismatch");

        if (visual.type == level_reader::kTypeNormal)
        {
            bool hasPosition = false;
            if (!vk_static::detail::validateCandidate(level, visual, hasPosition, error))
                return false;
            if (!hasPosition)
            {
                ++built.unsupported;
                continue;
            }
        }
        else
        {
            if (visual.normal.windows.empty())
            {
                ++built.unsupported; // progressive without a selectable window is not a draw
                continue;
            }
            if (!detail::validateProgressiveGeometry(level, visual, error))
                return false;
        }

        const level_catalog::VertexBufferMeta* vb = catalog.getVertexBuffer(false, ref.vbId);
        if (!vb)
            return detail::failVisual(error, visual.id, "catalog vertex buffer missing");
        const uint32_t layoutUv = canonicalUvOffset(vb->layout);
        if (!layoutUv)
        {
            ++built.unsupported;
            continue;
        }

        level_view::Draw draw{};
        draw.ordinal = static_cast<uint32_t>(built.entries.size());
        draw.visual = visual.id;
        draw.material = visual.shaderId;
        draw.vb = ref.vbId;
        draw.ib = ref.ibId;
        draw.stride = level.normalVbs[ref.vbId].stride;
        draw.baseVertex = ref.vBase;
        draw.vertexCount = ref.vCount;
        draw.firstIndex = ref.iBase;
        draw.indexCount = ref.iCount;

        const level_surface::Binding* binding = nullptr;
        uint32_t resolvedUv = 0;
        if (!level_surface::resolve(draw, binding, resolvedUv) || !binding)
            return detail::failVisual(error, visual.id, "surface binding resolution failed");
        if (resolvedUv != layoutUv)
            return detail::failVisual(error, visual.id, "surface UV offset disagrees with normal VB layout");
        if (entry->normal.windowCount != static_cast<uint32_t>(visual.normal.windows.size()))
            return detail::failVisual(error, visual.id, "catalog window count mismatch");

        Entry selected;
        selected.draw = draw;
        if (visual.type == level_reader::kTypeProgressive)
        {
            uint32_t catalogWindowCount = 0;
            const level_catalog::SlideWindow* catalogWindows =
                catalog.getWindows(entry->normal, catalogWindowCount);
            if (!catalogWindows || catalogWindowCount != static_cast<uint32_t>(visual.normal.windows.size()))
                return detail::failVisual(error, visual.id, "catalog windows missing");
            selected.windows.reserve(visual.normal.windows.size());
            for (size_t w = 0; w < visual.normal.windows.size(); ++w)
            {
                const level_reader::SlideWindow& source = visual.normal.windows[w];
                const level_catalog::SlideWindow& check = catalogWindows[w];
                if (source.offset != check.offset || source.numTris != check.num_tris ||
                    source.numVerts != check.num_verts)
                    return detail::failVisual(error, visual.id, "catalog window mismatch");
                if (source.numVerts > ref.vCount)
                    return detail::failVisual(error, visual.id, "progressive vertex window outside visual range");
                if (source.numTris != 0 && source.numVerts == 0)
                    return detail::failVisual(error, visual.id, "progressive triangle window has no vertices");
                if (source.numTris != 0)
                {
                    for (const Window& existing : selected.windows)
                    {
                        if (existing.offset == source.offset && existing.triangles == source.numTris &&
                            existing.vertices != source.numVerts)
                            return detail::failVisual(error, visual.id, "progressive window span vertex conflict");
                    }
                }

                const uint64_t relativeEnd =
                    static_cast<uint64_t>(source.offset) + static_cast<uint64_t>(source.numTris) * 3u;
                if (relativeEnd > ref.iCount)
                    return detail::failVisual(error, visual.id, "progressive index window outside visual range");

                // The widened absolute end: visual iBase plus the relative
                // window end, checked against the actual normal IB container.
                const uint64_t absoluteEnd = static_cast<uint64_t>(ref.iBase) + relativeEnd;
                const level_catalog::IndexBufferMeta* catalogIb = catalog.getIndexBuffer(false, ref.ibId);
                if (!catalogIb)
                    return detail::failVisual(error, visual.id, "catalog index buffer missing");
                if (absoluteEnd > static_cast<uint64_t>(catalogIb->indexCount) ||
                    absoluteEnd > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
                    return detail::failVisual(error, visual.id, "widened absolute progressive index range");

                selected.windows.push_back({source.offset, source.numVerts, source.numTris});
            }
        }

        switch (binding->kind)
        {
        case level_surface::Kind::Terrain: ++built.terrain; break;
        case level_surface::Kind::Base: ++built.buildings; break;
        case level_surface::Kind::Cutout: ++built.cutouts; break;
        case level_surface::Kind::Diagnostic: ++built.diagnostic; break;
        default: return detail::failVisual(error, visual.id, "unknown surface binding kind");
        }
        built.entries.push_back(std::move(selected));
    }

    out = std::move(built);
    return true;
}

} // namespace vk_surface