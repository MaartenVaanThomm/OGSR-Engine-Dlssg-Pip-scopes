#pragma once
// Source values of ABI 14's display section (vk_frame::Display,
// docs/renderer/vulkan/N7_DISPLAY_FORMAT.md). The collector fills every field;
// an unset one makes vk_frame::Storage::pack refuse the frame by name.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "level_model_surface.h"
#include "level_particles.h"

#include <vector>

namespace level_display
{
using Image = std::shared_ptr<const level_model_surface::Image>;

struct Shafts { float intensity, length, radius; }; // intensity includes R4's factor 3.3
// How the sun disc's source shader blends over the sky, chosen by R4's shader name:
// effects\sun adds with source alpha (effects_sun.s), effects\moon replaces the sky
// (effects_moon.s: blend off). Any other name is not drawn; nothing is guessed.
enum class SourceBlend : uint32_t { Add = 0, Replace = 1 };
inline bool sourceBlend(std::string_view shader, SourceBlend& blend)
{
    if (shader == "effects\\sun")
        blend = SourceBlend::Add;
    else if (shader == "effects\\moon")
        blend = SourceBlend::Replace;
    else
        return false;
    return true;
}
// blend: the sun disc only; the gradient keeps Add.
struct Flare { std::array<float, 16> corners; std::array<float, 4> color; Image image; SourceBlend blend = SourceBlend::Add; }; // null image: unset
struct Final // phase_pp
{
    uint32_t color, gray;
    std::array<float, 3> brightness;
    std::array<float, 4> base0, base1, noise;
};

// The sun disc or gradient once its texture is resolved. resolve(name) is
// level_model_images::resolve: the texture, else R4's placeholder, else null. With
// neither, R4's quad is left out and said so by the caller (a NOT DRAWN line, which
// the scorer refuses); the frame goes on rather than stop a play session.
template <class Resolve>
bool placeQuad(std::optional<bool>& draw, std::optional<Flare>& slot, Flare quad, const char* name, Resolve&& resolve)
{
    quad.image = resolve(name);
    const bool placed = quad.image != nullptr;
    draw = placed;
    if (placed)
        slot = std::move(quad);
    return placed;
}

struct Source
{
    // false: R4 draws none this frame. Unset: refused. The values are read only when true.
    std::optional<bool> drawShafts, drawFlare;
    std::optional<Shafts> shafts;
    std::optional<Flare> flare;
    // R4's sun disc (bSun): world quad, drawn in the sky.
    std::optional<bool> drawSunDisc;
    std::optional<Flare> sunDisc;
    std::optional<Final> final;
    std::optional<std::array<float, 4>> middleGray, bloom, blur;
    std::optional<float> exposure, gamma, saturation, flareBlend;
    std::optional<std::array<float, 3>> grading, sunDirection, sunColor;
    std::optional<bool> useAces, combineBloom; // Display::flags bits 0 and 1
    Image noiseImage, blueNoise;               // null: unset
    // Bullet tracers: a triangle list, empty when R4 draws none.
    std::vector<level_particles::Vertex> tracers;
    Image tracerImage;
    bool tracerShaderUnknown = false; // not effects_bullet_tracer: refused
};
} // namespace level_display
