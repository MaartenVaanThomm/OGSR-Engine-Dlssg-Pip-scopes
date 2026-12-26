#pragma once
// N7 M4 portable lamp and emissive deferred stream (level_emissive). Standalone
// standard C++20 header (C++ standard library + level_shadow_model.h only): no
// D3D/DXGI/Vulkan/engine types appear here. Every Draw reuses the complete
// level_shadow_model::Draw geometry packet (world, any supplied transform
// including perspective, window, palette, mesh hash and cutout rules are all
// checked by level_shadow_model::validateDraw) plus the base surface image.
//
// The two Tip modes are the cigarette tip (models_light_red and _low, l_special,
// by Claude Sonnet 5.6): VS shadow_direct_model_<influences>, a flat colour, no
// image (base is null). Red is (2,0,0), Low is (2,2,2); affects is not used.
//
// classify() maps the exact deferred VS and PS names to a Mode. The supported
// set is the 2x2 cross product: the VS is selected by the mesh influence
// count (deffer_model_flat_0 for 0 rigid influences, deffer_model_flat_1 for
// 1 bone), and either PS (accum_lamp -> Lamp, accum_emissivel -> Emissive)
// pairs with either VS. Names are matched exactly and case sensitively, with
// no prefix fallback. Only a successful classification writes out.
//
// validate() fail-closes a whole stream. An inactive stream is valid exactly
// when generation is 0, affects is 0 and draws is empty; the transform is not
// read. The last hudCount draws are checked against hudProjection instead of
// viewProjection. An active stream needs a nonzero generation, a finite affects value
// (the live m_affects.x), a non-null finite row-major 16-float viewProjection
// even when draws is empty, and at most kMaxDraws draws (zero draws is legal).
// Every draw needs dense 0-based geometry ordinals, a known mode, a geometry
// with no cutout alpha image and alphaRef exactly 0, a mesh with 0 or 1
// influences, a type 5 (ST) window that covers the whole mesh (first 0, count
// equal to the IB size, vertices equal to the VB size) or a type 4 (PM)
// window that passes validateDraw, validateDraw(geometry, viewProjection,
// inspect), and a base image that passes level_model_surface::validateImage
// with the same inspect flag. inspect=false keeps the per-draw path O(1) for
// the metadata that validateDraw itself already limits. Sharing meshes and
// images between draws is legal. No allocation, no I/O, no exceptions.
//
// Author: Claude Haiku 5.5 (Anthropic, T3 Code)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "level_model_surface.h"
#include "level_shadow_model.h"

namespace level_emissive {

// The numeric values are the deferred emissive/lamp mode words, so they must
// never change.
enum class Mode : std::uint32_t {
    Lamp = 1,
    Emissive = 2,
    TipRed = 3, // flat (2,0,0)
    TipLow = 4, // flat (2,2,2)
};

inline constexpr bool flat(Mode mode) noexcept { return mode == Mode::TipRed || mode == Mode::TipLow; }

struct Draw {
    Mode mode{};
    level_shadow_model::Draw geometry{};
    std::shared_ptr<const level_model_surface::Image> base{};
};

struct Stream {
    bool active = false;
    std::uint32_t generation = 0;
    float affects = 0.f;
    std::vector<Draw> draws{};
    // The last hudCount draws are HUD draws (R4 order), under the HUD transform.
    std::uint32_t hudCount = 0;
};

inline constexpr std::uint32_t kMaxDraws = 4096u;

// Exact-name classification of one deferred VS/PS pairing for a mesh with
// the given influence count. Writes out only on success.
// vkHud: set by the Vulkan route only; it also takes two influences.
inline bool classify(std::string_view vs, std::string_view ps, std::uint32_t influences, Mode& out, bool vkHud = false) {
    if (influences > (vkHud ? 2u : 1u))
        return false;
    Mode mode{};
    if (ps == "accum_lamp")
        mode = Mode::Lamp;
    else if (ps == "accum_emissivel")
        mode = Mode::Emissive;
    else if (ps == "models_light_red")
        mode = Mode::TipRed;
    else if (ps == "models_light_low")
        mode = Mode::TipLow;
    else
        return false;
    const std::string_view prefix = flat(mode) ? "shadow_direct_model_" : "deffer_model_flat_";
    if (vs.size() != prefix.size() + 1u || !vs.starts_with(prefix) || vs.back() != static_cast<char>('0' + influences))
        return false;
    out = mode;
    return true;
}

inline bool validate(const Stream& stream, const float viewProjection[16], bool inspect = true,
    const float* hudProjection = nullptr, bool vkHud = false) {
    if (!stream.active)
        return stream.generation == 0u && stream.affects == 0.f && stream.draws.empty() && stream.hudCount == 0u;
    if (stream.generation == 0u || !std::isfinite(stream.affects))
        return false;
    if (viewProjection == nullptr)
        return false;
    for (std::uint32_t i = 0; i < 16u; ++i) {
        if (!std::isfinite(viewProjection[i]))
            return false;
    }
    if (stream.draws.size() > kMaxDraws)
        return false;
    if (stream.hudCount > stream.draws.size() || (stream.hudCount != 0u && hudProjection == nullptr))
        return false;
    const std::size_t worldCount = stream.draws.size() - stream.hudCount;
    for (std::size_t i = 0; i < stream.draws.size(); ++i) {
        const Draw& d = stream.draws[i];
        const level_shadow_model::Draw& g = d.geometry;
        if (g.ordinal != static_cast<std::uint32_t>(i))
            return false;
        if (d.mode != Mode::Lamp && d.mode != Mode::Emissive && !flat(d.mode))
            return false;
        if (g.alpha || g.alphaRef != 0.f)
            return false;
        if (!g.mesh || g.mesh->influences > (vkHud ? 2u : 1u))
            return false;
        if (g.type == 5u) {
            // ST draws cover the whole mesh: no partial window is legal.
            if (g.first != 0u ||
                static_cast<std::uint64_t>(g.count) != static_cast<std::uint64_t>(g.mesh->ib.size()) ||
                static_cast<std::uint64_t>(g.vertices) != static_cast<std::uint64_t>(g.mesh->vb.size()))
                return false;
        } else if (g.type != 4u) {
            return false;
        }
        if (!level_shadow_model::validateDraw(g, i < worldCount ? viewProjection : hudProjection, inspect))
            return false;
        if (flat(d.mode) ? d.base != nullptr : !d.base || !level_model_surface::validateImage(*d.base, inspect))
            return false;
    }
    return true;
}

} // namespace level_emissive
