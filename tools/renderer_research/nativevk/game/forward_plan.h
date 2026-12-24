#pragma once
// The CPU side of the forward pass: forward.hlsl's constants, as R4's binders
// compute them. Standard library and vk_frame.h only, so it is unit tested.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cmath>
#include <cstdint>

#include "../../../../ogsr_engine/Include/vk_frame.h"

namespace forward_plan
{
struct Constants // forward.hlsl's cbuffer
{
    float viewProjection[16], view[16], projection[16];
    float ambient[4], hemi[4], sunDirection[4], sunColor[4];
    float fogPlane[4], fogColor[4], fogParams[4], eyeTime[4], skyColor[4], screen[4];
};
static_assert(sizeof(Constants) == 352);

// view and projection are row-major for row vectors; view is rigid.
inline Constants constants(const vk_frame::Forward& f, const level_view::Atmosphere& a, const float* view,
    const float* projection, float time, float rain, float skyBlend, uint32_t width, uint32_t height)
{
    Constants c{};
    float* m = c.viewProjection;
    for (int i = 0; i < 16; ++i)
    {
        c.view[i] = view[i];
        c.projection[i] = projection[i];
    }
    for (int r = 0; r < 4; ++r)
        for (int col = 0; col < 4; ++col)
            for (int k = 0; k < 4; ++k)
                m[r * 4 + col] += view[r * 4 + k] * projection[k * 4 + col];
    for (int i = 0; i < 3; ++i)
    {
        c.ambient[i] = f.ambient[i];
        c.hemi[i] = f.hemi[i];
        c.sunDirection[i] = f.sunDirection[i];
        c.sunColor[i] = a.sun[i];
        c.fogColor[i] = a.fog[i];
        c.skyColor[i] = a.sky[i];
        c.eyeTime[i] = -(view[12] * view[i * 4] + view[13] * view[i * 4 + 1] + view[14] * view[i * 4 + 2]);
    }
    c.ambient[3] = skyBlend;
    c.hemi[3] = f.underground ? 1.f : 0.f;
    c.sunDirection[3] = f.heightFog ? 1.f : 0.f;
    c.sunColor[3] = rain;
    c.eyeTime[3] = time;
    c.skyColor[3] = f.skyRotation;
    // cl_fog_plane and cl_fog_params (Blender_Recorder_StandartBinding.cpp).
    float plane[4]{-(m[3] + m[2]), -(m[7] + m[6]), -(m[11] + m[10]), -(m[15] + m[14])};
    const float inverse = -1.f / std::sqrt(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
    for (float& value : plane)
        value *= inverse;
    const float range = 1.f / (a.fogFar - a.fogNear);
    c.fogPlane[0] = -plane[0] * range;
    c.fogPlane[1] = -plane[1] * range;
    c.fogPlane[2] = -plane[2] * range;
    c.fogPlane[3] = 1.f - (plane[3] - a.fogNear) * range;
    c.fogParams[0] = -a.fogNear * range;
    c.fogParams[1] = a.fogNear;
    c.fogParams[2] = a.fogFar;
    c.fogParams[3] = range;
    c.screen[0] = static_cast<float>(width);
    c.screen[1] = static_cast<float>(height);
    c.screen[2] = 1.f / c.screen[0];
    c.screen[3] = 1.f / c.screen[1];
    return c;
}
}
