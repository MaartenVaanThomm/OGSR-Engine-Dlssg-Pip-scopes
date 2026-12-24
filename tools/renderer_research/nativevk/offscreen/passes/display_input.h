#pragma once
// Plain input of the V5 display passes, with the field names of the provisional
// ABI 14 draft (docs/renderer/vulkan/N7_DISPLAY_FORMAT.md). It is not the ABI:
// vk_frame.h stays frozen. Image pointers stand in for the Frame::images indices.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cstdint>

namespace display
{
struct Image; // display_expect.h

struct SunShafts
{
    float intensity, length, radius; // intensity includes R4's factor 3.3
    const Image* jitter0;
    const Image* jitter1;
    const Image* jitterHq; // null: R4 reads 0
};

struct FlareQuad
{
    float corners[4][4]; // world xyz, w = 1; strip with UVs (0,0) (0,1) (1,0) (1,1)
    float color[4];
    const Image* image;
};

struct Display
{
    const SunShafts* shafts; // null: R4 draws none this frame
    const FlareQuad* flare;  // null: R4 draws none this frame
    float bloom[4];          // threshold, exposure, emissive, sky
    float blur[4];           // radius, vibrance, lens, dirt
    float exposure, gamma, saturation, flareBlend; // flareBlend 0: no screen-space sun flare
    float grading[3];
    float sunDirection[3];   // world space, the way the light travels
    float sunColor[3];
    float timeSeconds;       // timers.x; only the dust in the shafts reads it
    const Image* blueNoise;
    const Image* lensDirt;
    uint32_t aces;
};

// From the deferred packet of the same view. Row vectors, D3D clip space.
struct View
{
    float viewProjection[16];
    float eye[3];
    float eyeDirection[3];
};
}
