#pragma once
// N7 M4 portable priority-one normal static forward pass input (-level_fx).
// Standalone standard C++20 header (C++ standard library + level_catalog.h /
// level_texture.h / level_wallmark.h only): no D3D/DXGI/Vulkan/engine types
// appear here and level_view.h is not included by this header. level_view.h
// includes this header and appends one level_forward::Stream forward{} at the
// very end of level_view::View, so producer, validators and observation share
// the same words. Additive only: every earlier mode keeps its exact bytes.
//
// One Draw wraps one exact wallmark geometry selection (normal geometry only)
// with the forward kind selected by the live pass pair, Vertex for vert/vert
// or Water for water_regular/water_regular. OGSR also uses static LightPlane
// and destination-preserving SelfLight draws (GPT-6.3 Astra, Codex).
// Vertex and Water support type 0 full-range
// and type 2 progressive visuals. geometry.distance2 is
// always 0: forward static pass order is not a wallmark near-to-far order.
//
// select() reuses level_wallmark::select with distance2 0 and the caller's
// renderLod, requires the stricter forward stride-32 declaration (exactly six
// stream-0 method-0 elements: Float3 POSITION0 at 0, Color4x8 NORMAL0 at 12,
// TANGENT0 at 16, BINORMAL0 at 20, COLOR0 at 24 and Short2 TEXCOORD0 at 28),
// enforces the kind/type rule above, the real material slot-0 image and then
// rederives the complete normal range from the stored lod. Failure leaves the
// output untouched. There are no eye or view-projection constraints here.
//
// validate() fail-closes a whole stream: disabled streams are valid exactly
// when active is false, generation is 0, ambient/hemi/sunDirection are zero,
// heightFog is false and draws is empty, without consulting the catalogs.
// Active streams need generation > 0, ready native level catalog and ready
// texture catalog, finite ambient and hemi, a finite unit sunDirection within
// 0.001, at most kMaxDraws draws (zero draws is legal), dense ordinals
// 0..draws.size()-1, a valid kind compatible with the visual type, the exact
// forward declaration, distance2 == 0 and every geometry field rederived
// exactly from the stored lod (visual, material, vb, ib, stride, ranges,
// image, uvOffset and lod). No allocation and no exceptions in validation.
//
// Water material inputs (N7 M4): validateMaterials() adds the Water draw
// image slots t6..t9 (normal, noise, rain, caustics) and the live underground
// flag on top of validate(). Vertex draws carry no images; Water draws carry
// all four real images, validated with level_model_surface::validateImage.
// select() and validate() stay geometry-only.
//
// Sky rotation (N7 M4): validateMaterials() requires skyRotation to be exactly
// 0 on a disabled stream and finite (any sign) on an active one. validate()
// does not look at it.
//
// Forward stream by DeepSeek V4.1 Flash (OpenCode Go)
// Water material inputs by Claude Haiku 5.5
// Progressive vertex-lit geometry by GPT-6.3 Astra (Codex).

#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <cstdint>
#include <memory>
#include <vector>

#include "level_catalog.h"
#include "level_model_assets.h"
#include "level_texture.h"
#include "level_wallmark.h"

namespace level_forward {

enum class Kind : uint32_t { Vertex = 1, Water = 2, LightPlane = 3, SelfLight = 4 };

inline bool passKind(const char* vs, const char* ps, Kind& out)
{
    if (vs == nullptr || ps == nullptr)
        return false;
    // OGSR priority-one static shaders (GPT-6.3 Astra, Codex).
    if (std::strcmp(vs, "base_lplanes") == 0 && std::strcmp(ps, "base_lplanes") == 0)
    {
        out = Kind::LightPlane;
        return true;
    }
    if (std::strcmp(vs, "dumb") == 0 && std::strcmp(ps, "dumb") == 0)
    {
        out = Kind::SelfLight;
        return true;
    }
    if (std::strcmp(vs, "vert") == 0 && std::strcmp(ps, "vert") == 0)
    {
        out = Kind::Vertex;
        return true;
    }
    // water_studen and water_ryaska compile the water_regular code: their extra
    // NEED_FOAM / NEED_TRANSPARENT defines are read by no shader; only the base
    // texture differs.
    for (const char* water : {"water_regular", "water_studen", "water_ryaska"})
    {
        if (std::strcmp(vs, water) == 0 && std::strcmp(ps, water) == 0)
        {
            out = Kind::Water;
            return true;
        }
    }
    return false;
}

// A water shader's script binds its own s_base (water\\water_ryaska1) whatever
// base the level's shader list names (water\\water_ryska). R4 draws the
// script's one, so the catalog takes that name from the pass.
inline bool baseFromPass(const char* vs, const char* ps)
{
    Kind kind{};
    return passKind(vs, ps, kind) && kind == Kind::Water;
}

struct Draw {
    level_wallmark::Draw geometry{};
    Kind kind{};
    // Water only: t6..t9 in slot order normal, noise, rain, caustics. Vertex
    // draws keep every entry null. Shared pointers may repeat across draws.
    std::array<std::shared_ptr<const level_model_surface::Image>, 4> waterImages{};
};

struct Stream {
    bool active = false;
    uint32_t generation = 0;
    float ambient[3]{};
    float hemi[3]{};
    float sunDirection[3]{};
    bool heightFog = false;
    std::vector<Draw> draws;
    // Live ps_ssfx_is_underground for this view; only validateMaterials
    // constrains it (false for disabled streams).
    bool underground = false;
    // Raw CurrentEnv sky_rotation (radians, any sign) for this view, the same
    // word binder_sky_color publishes. Only validateMaterials constrains it:
    // exactly 0 when disabled, finite when active.
    float skyRotation = 0.f;
};

inline constexpr uint32_t kMaxDraws = 4096u;
constexpr uint32_t kTypeVertex = 0u;
constexpr uint32_t kTypeProgressive = 2u;
constexpr uint32_t kStride = 32u;
constexpr uint16_t kPositionOffset = 0u;
constexpr uint16_t kNormalOffset = 12u;
constexpr uint16_t kTangentOffset = 16u;
constexpr uint16_t kBinormalOffset = 20u;
constexpr uint16_t kColorOffset = 24u;
constexpr uint16_t kUvOffset = 28u;
constexpr float kDirectionTolerance = 0.001f;

struct ExpectedElement {
    uint8_t stream;
    uint8_t type;
    uint8_t usage;
    uint8_t usageIndex;
    uint8_t method;
    uint16_t offset;
};

inline constexpr ExpectedElement kElements[6] = {
    {0, level_geometry::Float3, level_geometry::Position, 0, 0, kPositionOffset},
    {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, kNormalOffset},
    {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, kTangentOffset},
    {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, kBinormalOffset},
    {0, level_geometry::Color4x8, level_geometry::Color, 0, 0, kColorOffset},
    {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, kUvOffset},
};

// Exact forward declaration: six stream-0 method-0 elements in catalog order
// over a nonempty stride-32 buffer. Any extra element, missing element,
// duplicate semantic or different type/offset fails.
inline bool isForwardLayout(const level_geometry::VertexLayout& layout) noexcept {
    if (layout.truncated || layout.elementCount != 6u || layout.stride != kStride || layout.vertexCount == 0)
        return false;
    for (uint32_t i = 0; i < 6u; ++i) {
        const level_geometry::Element& e = layout.elements[i];
        const ExpectedElement& want = kElements[i];
        if (e.stream != want.stream || e.type != want.type || e.usage != want.usage ||
            e.usageIndex != want.usageIndex || e.method != want.method || e.offset != want.offset)
            return false;
    }
    return true;
}

// The shader controls material bindings. FProgressive::Render selects the
// same normal-geometry slide window for any priority-one shader.
inline bool kindAllowsType(Kind kind, uint32_t type) noexcept {
    return (kind == Kind::Vertex || kind == Kind::Water || kind == Kind::LightPlane || kind == Kind::SelfLight) &&
           (type == kTypeVertex || type == kTypeProgressive);
}

namespace detail {

inline bool layoutForVisual(const level_catalog::Catalog& cat,
                            const level_catalog::VisualEntry& entry) noexcept {
    const level_geometry::GeometryRef& ref = entry.normal.ref;
    if (!ref.valid)
        return false;
    const level_catalog::VertexBufferMeta* vb = cat.getVertexBuffer(false, ref.vbId);
    if (!vb || !isForwardLayout(vb->layout))
        return false;
    if (static_cast<uint64_t>(vb->layout.vertexCount) * static_cast<uint64_t>(vb->layout.stride) >
        static_cast<uint64_t>(vb->byteSize))
        return false;
    return true;
}

} // namespace detail

// One forward draw. Reuses level_wallmark::select with distance2 0 and the
// caller's renderLod, requires the stricter forward declaration and kind/type
// pairing, then rederives the normal range from the stored lod. On failure
// returns false with out untouched.
namespace detail {

// The image level_wallmark's range checks are run with: the material's slot 0.
// A water draw binds its pass base image, which may be another one.
inline bool materialImage(const level_catalog::Catalog& cat, const level_texture::Catalog& textures,
                          uint32_t visual, Kind kind, uint32_t image, uint32_t& out) noexcept
{
    out = image;
    if (kind != Kind::Water)
        return true;
    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (!entry || entry->shaderId >= textures.materials.size() ||
        textures.materials[entry->shaderId].textures.empty() || image >= textures.names.size())
        return false;
    out = textures.materials[entry->shaderId].textures[0];
    return true;
}

} // namespace detail

inline bool select(const level_catalog::Catalog& cat, const level_texture::Catalog& textures, uint32_t ordinal,
                   uint32_t visual, uint32_t image, float renderLod, Kind kind, Draw& out) noexcept {
    if (!cat.ready || !cat.nativeMode || !textures.ready)
        return false;
    const level_catalog::VisualEntry* entry = cat.findVisual(visual);
    if (!entry || entry->levelIndex != visual)
        return false;
    if (!kindAllowsType(kind, entry->type))
        return false;
    if (!detail::layoutForVisual(cat, *entry))
        return false;

    uint32_t slot0 = 0;
    if (!detail::materialImage(cat, textures, visual, kind, image, slot0))
        return false;
    level_wallmark::Draw geometry{};
    if (!level_wallmark::select(cat, textures, ordinal, visual, slot0, 0.f, renderLod, geometry))
        return false;
    if (geometry.distance2 != 0.f || geometry.uvOffset != kUvOffset)
        return false;
    level_wallmark::Draw rederived{};
    if (!level_wallmark::detail::resolve(cat, textures, ordinal, visual, geometry.lod, slot0, 0.f, rederived))
        return false;
    if (!level_wallmark::detail::sameDraw(geometry, rederived))
        return false;

    geometry.image = image;
    Draw result{};
    result.geometry = geometry;
    result.kind = kind;
    out = result;
    return true;
}

// Whole stream: on failure returns false; the stream is never modified.
inline bool validate(const Stream& s, const level_catalog::Catalog& cat,
                     const level_texture::Catalog& textures) noexcept {
    if (!s.active) {
        if (s.generation != 0 || s.heightFog || !s.draws.empty())
            return false;
        for (float v : s.ambient) {
            if (v != 0.f)
                return false;
        }
        for (float v : s.hemi) {
            if (v != 0.f)
                return false;
        }
        for (float v : s.sunDirection) {
            if (v != 0.f)
                return false;
        }
        return true;
    }

    if (s.generation == 0)
        return false;
    if (!cat.ready || !cat.nativeMode || !textures.ready)
        return false;
    for (float v : s.ambient) {
        if (!std::isfinite(v))
            return false;
    }
    for (float v : s.hemi) {
        if (!std::isfinite(v))
            return false;
    }
    double length2 = 0.0;
    for (float v : s.sunDirection) {
        if (!std::isfinite(v))
            return false;
        length2 += static_cast<double>(v) * static_cast<double>(v);
    }
    const double length = std::sqrt(length2);
    if (!std::isfinite(length) || std::fabs(length - 1.0) > static_cast<double>(kDirectionTolerance))
        return false;

    if (s.draws.size() > kMaxDraws)
        return false;

    for (size_t i = 0; i < s.draws.size(); ++i) {
        const Draw& d = s.draws[i];
        if (d.geometry.ordinal != static_cast<uint32_t>(i))
            return false;
        const level_catalog::VisualEntry* entry = cat.findVisual(d.geometry.visual);
        if (!entry || entry->levelIndex != d.geometry.visual)
            return false;
        if (!kindAllowsType(d.kind, entry->type))
            return false;
        if (!detail::layoutForVisual(cat, *entry))
            return false;
        if (d.geometry.distance2 != 0.f || d.geometry.uvOffset != kUvOffset)
            return false;
        uint32_t slot0 = 0;
        if (!detail::materialImage(cat, textures, d.geometry.visual, d.kind, d.geometry.image, slot0))
            return false;
        level_wallmark::Draw rederived{};
        if (!level_wallmark::detail::resolve(cat, textures, d.geometry.ordinal, d.geometry.visual,
                                             d.geometry.lod, slot0, 0.f, rederived))
            return false;
        rederived.image = d.geometry.image;
        if (!level_wallmark::detail::sameDraw(d.geometry, rederived))
            return false;
    }
    return true;
}

// Material check on top of validate(). Requires validate() to pass first.
// Disabled streams need underground false and skyRotation exactly 0. Active
// streams need a finite skyRotation. Vertex draws carry no images. Every
// Water draw carries four non-null images that pass
// level_model_surface::validateImage(*image, rehash); the same Image may be
// shared between draws and slots. Catalogs and images are read only, never
// mutated. Not noexcept: rehash hashes the image bytes.
inline bool validateMaterials(const Stream& s, const level_catalog::Catalog& cat,
                              const level_texture::Catalog& textures, bool rehash = false) {
    if (!validate(s, cat, textures))
        return false;
    if (!s.active)
        return !s.underground && s.skyRotation == 0.f;
    if (!std::isfinite(s.skyRotation))
        return false;
    for (const Draw& d : s.draws) {
        if (d.kind != Kind::Water) {
            for (const auto& image : d.waterImages) {
                if (image)
                    return false;
            }
        } else {
            for (const auto& image : d.waterImages) {
                if (!image || !level_model_surface::validateImage(*image, rehash))
                    return false;
            }
        }
    }
    return true;
}

} // namespace level_forward
