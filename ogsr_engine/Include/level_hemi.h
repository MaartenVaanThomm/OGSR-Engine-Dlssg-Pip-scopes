#pragma once
// Portable, API-independent hemisphere input seam (N7 M1): for one already
// selected static draw, which image feeds the per-pixel hemisphere probe and
// through which source. resolve() classifies the draw exactly like the
// original uber_deffer lmap detection does: a draw is lightmapped only when
// its material's third texture slot exists (textures.size() >= 3) and that
// slot's name begins with the exact case-sensitive prefix 'lmap'
// (Layers/xrRender/uber_deffer.cpp). The vertex layout alone never infers a
// lightmap - real non-lightmapped draws carry the same UV0@24/UV1@28 layout
// (docs/renderer/evidence/2026-12-14-n7-hemi-inputs.json, native.layouts).
// A lightmapped draw must declare exactly one stream-0 method-0 Short2
// TEXCOORD1 at byte 28 with UV0 at byte 24, and must not be a static tree
// (visual types 7/11) or a terrain surface; any other declaration conflicts
// and fails closed. Non-lightmapped draws bind the reduced surface base image
// (images[0]) so the t6 hemi table always has a bound image: real trees
// report Source::Tree, surface Kind::Terrain reports Source::Terrain (base
// alpha), everything else Source::Vertex.
// Fail closed: catalog disagreement, out-of-range texture ids, missing,
// duplicate or conflicting UV1 declarations and every level_surface::resolve
// rejection return false and leave out untouched. No allocations and no
// static mutable state; the shared catalogs are only read here.
// Author: GLM 5.3 Flash (Z.ai, T3 Code)

#include <cstdint>
#include <string>

#include "level_surface.h"

namespace level_hemi {

enum class Source : uint32_t { Vertex = 0, Lightmap = 1, Terrain = 2, Tree = 3 };

struct Binding {
    Source source = Source::Vertex;
    uint32_t image = 0;
};

// Lightmap UV0/UV1 element offsets in the 32-byte static layout.
constexpr uint32_t kLightmapUv0Offset = 24u;
constexpr uint32_t kLightmapUv1Offset = 28u;

// out is written only on success.
inline bool resolve(const level_view::Draw& draw, Binding& out) {
    const level_surface::Binding* surface = nullptr;
    uint32_t uv0Offset = 0;
    if (!level_surface::resolve(draw, surface, uv0Offset))
        return false;

    const level_texture::Catalog& textures = level_texture::instance();
    if (draw.material >= textures.materials.size())
        return false; // surface and texture catalogs disagree: invalid state
    const level_texture::Material& material = textures.materials[draw.material];

    // uber_deffer detect lmap: the third slot decides, by exact prefix. A
    // third-slot id outside the name table can never be classified.
    bool lightmapped = false;
    uint32_t lightmapImage = 0;
    if (material.textures.size() >= 3u) {
        lightmapImage = material.textures[2];
        if (lightmapImage >= textures.names.size())
            return false;
        const std::string& name = textures.names[lightmapImage];
        lightmapped = name.size() >= 4u && name[0] == 'l' && name[1] == 'm' && name[2] == 'a' && name[3] == 'p';
    }

    const level_catalog::Catalog& level = level_catalog::instance();
    const level_catalog::VisualEntry* entry = level.findVisual(draw.visual);
    if (!entry)
        return false;
    const bool treeDraw = entry->type == level_surface::kTreeTypeST ||
        entry->type == level_surface::kTreeTypePM;

    if (lightmapped) {
        // Trees and terrain surfaces never take the lightmap hemi path.
        if (uv0Offset != kLightmapUv0Offset || treeDraw ||
            surface->kind == level_surface::Kind::Terrain)
            return false;
        const level_catalog::VertexBufferMeta* vb = level.getVertexBuffer(false, draw.vb);
        if (!vb)
            return false;
        const level_geometry::VertexLayout& layout = vb->layout;
        // Exactly one Short2 TEXCOORD1 at byte 28: a second, differently
        // shaped or differently placed UV1 declaration is ambiguous.
        bool haveUv1 = false;
        for (uint32_t i = 0; i < layout.elementCount; ++i) {
            const level_geometry::Element& e = layout.elements[i];
            if (e.stream != 0 || e.method != 0 || e.usage != level_geometry::TexCoord ||
                e.usageIndex != 1)
                continue;
            if (haveUv1 || e.type != level_geometry::Short2 || e.offset != kLightmapUv1Offset)
                return false;
            haveUv1 = true;
        }
        if (!haveUv1)
            return false;
        out.source = Source::Lightmap;
        out.image = lightmapImage;
        return true;
    }

    // Non-lightmapped: the base image keeps the hemi table bound.
    if (treeDraw)
        out.source = Source::Tree;
    else if (surface->kind == level_surface::Kind::Terrain)
        out.source = Source::Terrain;
    else
        out.source = Source::Vertex;
    out.image = surface->images[0];
    return true;
}

} // namespace level_hemi
