#pragma once
// Shadow depth of the shadowed local lights: each volume's casters go into the
// top-left edge x edge texels of its layer of a LocalShadowArray, through the
// shared CasterRecorder (caster_recorder.h, which cites the state per draw).
//
// Culling differs from the sun for opaque level casters only. R4 draws local
// shadows with SE_R2_SHADOW_LIGHTS (xrRenderPC_R4/r4.cpp:46), which unculls
// them only under R2FLAG_SMAP_LIGHTS_2SIDE (blender_deffer_flat.cpp:90), off
// by default (xrRender_console.cpp:222, :934); the phase starts from CULL_CCW
// (r4_rendertarget_phase_smap_S.cpp:23), R4's back-face culling with a
// clockwise front.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include "caster_recorder.h"

namespace gamevk
{
class LocalShadowArray;

class LocalShadowPass
{
public:
    LocalShadowPass(VkPhysicalDevice physical, VkDevice device) : casters_(physical, device) {}

    // volumes[i] goes into layer i. Every layer is cleared to 1.0 over its
    // whole extent, as the DX12 host clears the slice
    // (r5_native_shadow_pass.h at d1c6ee9f0, recordLocal), and the array is
    // left in DEPTH_STENCIL_READ_ONLY_OPTIMAL. opaqueCull is BACK unless the
    // run sets r_smap_lights_2side. CasterRecorder's lifetime rules apply.
    // Throws when a volume does not fit the array and on Vulkan failure.
    void record(VkCommandBuffer command, const vk_frame::LocalShadows& local, const CasterInputs& inputs,
        const LocalShadowArray& array, VkCullModeFlags opaqueCull = VK_CULL_MODE_BACK_BIT);

private:
    CasterRecorder casters_;
};
}
