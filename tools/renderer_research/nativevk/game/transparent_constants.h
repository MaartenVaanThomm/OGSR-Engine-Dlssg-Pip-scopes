#pragma once
// What the transparent pass reads from a view, without Vulkan, so CPU tests
// cover it. Constants as r5_native_forward.h at d1c6ee9f0 fills them.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cstring>

#include "../../../../ogsr_engine/Include/level_transparent_shader.h"
#include "../../../../ogsr_engine/Include/vk_frame.h"

namespace gamevk::transparent
{
// Null, or the name of the first section the draws need and the view lacks.
// vk_frame::validate does not require forward for them.
inline const char* missingSection(const vk_frame::View& v)
{
    if (!v.scene || !v.scene->vp || !v.scene->atmosphere)
        return "scene";
    if (!v.deferred)
        return "deferred";
    if (!v.forward)
        return "forward";
    return nullptr;
}

// The camera position of a row-vector view matrix with an orthonormal rotation.
// The wallmarks section also has it, but a frame may have glass and no
// wallmarks.
inline void eyeFromView(const float view[16], float eye[3])
{
    for (int i = 0; i < 3; ++i)
        eye[i] = -(view[12] * view[i * 4] + view[13] * view[i * 4 + 1] + view[14] * view[i * 4 + 2]);
}

// v passed missingSection and has a blended section.
inline level_transparent_shader::Constants constants(const vk_frame::View& v, const vk_frame::TransparentDraw& d,
    bool lightmap)
{
    level_transparent_shader::Constants c{};
    const bool hud = !lightmap && (d.state & vk_frame::kHudState) && v.scene->handsProjection;
    std::memcpy(c.forward.viewProjection, hud ? v.scene->handsProjection : v.scene->vp,
        sizeof(c.forward.viewProjection));
    std::memcpy(c.forward.ambient, v.forward->ambient, 12);
    std::memcpy(c.forward.hemi, v.forward->hemi, 12);
    std::memcpy(c.forward.sunDirection, v.forward->sunDirection, 12);
    std::memcpy(c.forward.sunColor, v.deferred->directSun, 16);
    std::memcpy(c.forward.fogPlane, v.blended->fogPlane, 16);
    std::memcpy(c.forward.fogColor, v.scene->atmosphere->fog, 12);
    c.forward.flags[0] = v.forward->heightFog ? 1.f : 0.f;
    if (lightmap)
        c.world[0] = c.world[5] = c.world[10] = c.world[15] = 1.f;
    else
        std::memcpy(c.world, d.model.world, sizeof(c.world));
    std::memcpy(c.view, v.deferred->view, sizeof(c.view));
    eyeFromView(v.deferred->view, c.eyeTime);
    c.eyeTime[3] = v.deferred->weatherTime;
    c.material[0] = d.hemi;
    c.material[1] = d.sun;
    c.material[2] = static_cast<float>(v.blended->affects);
    return c;
}
}
