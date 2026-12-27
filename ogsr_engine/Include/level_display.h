#pragma once
// Source values of ABI 14's display section (vk_frame::Display,
// docs/renderer/vulkan/N7_DISPLAY_FORMAT.md). The collector fills every field;
// an unset one makes vk_frame::Storage::pack refuse the frame by name.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

#include "level_model_surface.h"
#include "level_particles.h"

#include <vector>

namespace level_display
{
using Image = std::shared_ptr<const level_model_surface::Image>;

struct Shafts { float intensity, length, radius; }; // intensity includes R4's factor 3.3
struct Flare { std::array<float, 16> corners; std::array<float, 4> color; Image image; }; // null image: unset
struct Final // phase_pp
{
    uint32_t color, gray;
    std::array<float, 3> brightness;
    std::array<float, 4> base0, base1, noise;
};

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
