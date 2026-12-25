#pragma once
// The module display chain's names for ABI 14's display section (vk_frame.h),
// and the camera it needs beside it. Image indices count in the frame's images.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cstddef>
#include <cstdint>
#include <utility>

#include "vk_frame.h"

namespace vk_display
{
using SunShafts = vk_frame::SunShafts;
using FlareQuad = vk_frame::FlareQuad;
using FinalPass = vk_frame::FinalPass;
using Display = vk_frame::Display;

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
