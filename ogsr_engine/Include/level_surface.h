#pragma once
// Portable, API-independent static level surface bindings (N4 M2). One binding
// per level shader id for the reduced surface material profile: Base (plain
// albedo), Terrain (base + mask + RGBA ground detail channels), Cutout (alpha
// tested) or Diagnostic (solid magenta reference). images[] hold level_texture
// image ids ordered base, mask, detail R, G, B, A; unused slots hold the base
// image id, scale is 1 outside terrain (where it carries the textures
// description scale of the base) and alphaRef is 0 outside cutout (where it
// carries the shaders.ltx alpha_ref over 255, or the documented 0.5 fallback
// when the shader section defines none).
// resolve() validates one draw against the shared catalogs before any adapter
// may surface-render it: material index, complete texture ids, visual identity
// and the portable 32-byte vertex layout (Float3 position at byte 0,
// Color4x8 normal/tangent/binormal at 12/16/20, Short2 TEXCOORD0 at 24 or 28;
// static-tree visuals of type 7/11 resolve only in foliage mode with the
// tree layout Short4 TEXCOORD0 at 24, reported as uvOffset 24). The catalog
// foliage flag marks the N4 M3 foliage mode and is stored by the R4 texture
// loader; it clears with the whole catalog on level unload.
// Self-contained (standard headers + level_catalog.h / level_texture.h /
// level_view.h only). No D3D/DXGI/DirectXTex/engine types appear here; actual
// hardware input layout requirements stay in the renderer adapters. The
// catalog is filled by the R4 texture loader only in surface mode and is fully
// cleared on level unload; bindings are never mutated while ready, so binding
// pointers stay valid for the level lifetime.
// Author: GLM-5.3-flash (T3 Code)

#include "level_surface_anim.h"
#include <cmath>
#include <cstdint>
#include <vector>

#include "level_catalog.h"
#include "level_texture.h"
#include "level_view.h"

namespace level_surface {

enum class Kind : uint32_t { Diagnostic = 0, Base = 1, Terrain = 2, Cutout = 3 };

struct Binding {
    Kind kind = Kind::Diagnostic;
    uint32_t images[6]{}; // [0] base, [1] mask, [2..5] detail channels R, G, B, A
    float scale = 1.0f;
    float alphaRef = 0.0f;
};

// Original fmesh.h static-tree visual types (N4 M3; mirror the constants in
// level_foliage.h). A tree draw resolves only in foliage mode and only with
// the tree layout: position and basis unchanged, Short4 TEXCOORD0 at 24.
constexpr uint32_t kTreeTypeST = 7u;  // MT_TREE_ST
constexpr uint32_t kTreeTypePM = 11u; // MT_TREE_PM

struct Catalog {
    bool ready = false;
    std::vector<Binding> materials;
    bool foliage = false; // N4 M3: tree draws (visual types 7/11) resolve with the foliage rules
    std::vector<level_surface_anim::Material> animated{}; // Vulkan: .seq materials
};

inline Catalog& instance() {
    static Catalog s_catalog;
    return s_catalog;
}

// Validates one selected draw and returns its binding. Writes outputs only on
// success; false on any invalid draw, catalog state or binding (callers fail
// loudly). Shader id 0 is reserved and never resolves. uvOffset receives the
// TEXCOORD0 element offset, always 24 or 28, selecting the adapter input
// layout.
inline bool resolve(const level_view::Draw& draw, const Binding*& out, uint32_t& uvOffset) {
    const Catalog& cat = instance();
    if (!cat.ready || draw.material == 0 || draw.material >= cat.materials.size())
        return false;
    const level_texture::Catalog& textures = level_texture::instance();
    if (!textures.ready)
        return false;
    const Binding& binding = cat.materials[draw.material];
    if (static_cast<uint32_t>(binding.kind) > static_cast<uint32_t>(Kind::Cutout))
        return false;
    if (!std::isfinite(binding.scale) || binding.scale <= 0.f)
        return false;
    if (!std::isfinite(binding.alphaRef) || binding.alphaRef < 0.f || binding.alphaRef > 1.f)
        return false;
    for (const uint32_t id : binding.images) {
        if (id >= textures.names.size())
            return false;
    }

    const level_catalog::Catalog& level = level_catalog::instance();
    if (!level.ready)
        return false;
    const level_catalog::VisualEntry* entry = level.findVisual(draw.visual);
    if (!entry || entry->shaderId != draw.material)
        return false;
    const level_geometry::GeometryRef& ref = entry->normal.ref;
    if (!ref.valid || ref.vbId != draw.vb || ref.ibId != draw.ib)
        return false;
    const level_catalog::VertexBufferMeta* vb = level.getVertexBuffer(false, draw.vb);
    if (!vb)
        return false;
    const level_geometry::VertexLayout& layout = vb->layout;
    if (layout.truncated || layout.elementCount > level_geometry::maxElements || layout.stride != 32u ||
        draw.stride != 32u)
        return false;

    // Tree draws (visual types 7/11) resolve only in foliage mode and demand
    // the fixed tree vertex layout; every other draw keeps the static rules.
    const bool treeDraw = entry->type == kTreeTypeST || entry->type == kTreeTypePM;
    if (treeDraw && !cat.foliage)
        return false;

    bool havePosition = false, haveNormal = false, haveTangent = false, haveBinormal = false,
         haveTexCoord = false;
    uint32_t texCoordOffset = 0;
    for (uint32_t i = 0; i < layout.elementCount; ++i) {
        const level_geometry::Element& e = layout.elements[i];
        if (e.stream != 0 || e.method != 0 || e.usageIndex != 0)
            continue;
        if (e.type == level_geometry::Float3 && e.usage == level_geometry::Position && e.offset == 0)
            havePosition = true;
        else if (e.type == level_geometry::Color4x8 && e.usage == level_geometry::Normal && e.offset == 12)
            haveNormal = true;
        else if (e.type == level_geometry::Color4x8 && e.usage == level_geometry::Tangent && e.offset == 16)
            haveTangent = true;
        else if (e.type == level_geometry::Color4x8 && e.usage == level_geometry::Binormal && e.offset == 20)
            haveBinormal = true;
        else if (e.usage == level_geometry::TexCoord &&
                 ((treeDraw && e.type == level_geometry::Short4 && e.offset == 24u) ||
                  (!treeDraw && e.type == level_geometry::Short2 && (e.offset == 24u || e.offset == 28u)))) {
            if (haveTexCoord)
                return false; // duplicate eligible TEXCOORD0: ambiguous input layout
            haveTexCoord = true;
            texCoordOffset = e.offset;
        }
    }
    if (!havePosition || !haveNormal || !haveTangent || !haveBinormal || !haveTexCoord)
        return false;

    out = &binding;
    uvOffset = texCoordOffset;
    return true;
}

} // namespace level_surface
