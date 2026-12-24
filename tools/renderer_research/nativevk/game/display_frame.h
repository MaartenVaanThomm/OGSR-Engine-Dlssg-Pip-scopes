#pragma once
// Draft of ABI 14's display section (docs/renderer/vulkan/N7_DISPLAY_FORMAT.md)
// for the module's display chain. It is not the ABI: vk_frame.h stays frozen.
// Image indices count in the frame's images. Standard library only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cstddef>
#include <cstdint>
#include <utility>

namespace vk_display
{
struct SunShafts
{
    float intensity, length, radius; // intensity includes R4's factor 3.3
};
struct FlareQuad
{
    float corners[4][4]; // world xyz, w = 1; strip with UVs (0,0) (0,1) (1,0) (1,1)
    float color[4];
    uint32_t image, reserved;
};
struct FinalPass // phase_pp
{
    uint32_t color, gray; // vertex colours, alpha: noise and grey amount
    float brightness[3];
    float base0[4], base1[4], noise[4]; // u0 v0 u1 v1
    uint32_t noiseImage;
};
struct Display
{
    const SunShafts* shafts; // null: R4 draws none this frame
    const FlareQuad* flare;  // null: R4 draws none this frame
    FinalPass final;
    float middleGray[4];
    float bloom[4];
    float blur[4];
    float exposure, gamma, saturation, flareBlend;
    float grading[3];
    float sunDirection[3];
    float sunColor[3];
    uint32_t reserved;
    uint32_t blueNoise;
    uint32_t flags; // bit 0: USE_ACES. Bit 1: the final combine adds the bloom and flares
};
static_assert(sizeof(SunShafts) == 12 && sizeof(FlareQuad) == 88 && sizeof(FinalPass) == 72 && sizeof(Display) == 200);

// From the deferred packet of the same view. Row vectors, D3D clip space.
struct View
{
    float viewProjection[16];
    float eye[3];
    float eyeDirection[3];
};

// Captures are RGBA; the chain's output is BGRA8.
inline void swapRedBlue(uint8_t* texels, size_t bytes)
{
    for (size_t i = 0; i + 3 < bytes; i += 4)
        std::swap(texels[i], texels[i + 2]);
}
}
