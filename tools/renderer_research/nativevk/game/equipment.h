#pragma once
// First-person equipment (vk_frame::Equipment) into the G-buffer, after the
// world, through the M1 deferred model pipelines. R4's state for the HUD set:
// hands projection, viewport depth 0..0.02 (CRender::rmNear, r4.cpp:507), back
// faces culled with clockwise front (phase_scene_begin, CULL_CCW,
// r4_rendertarget_phase_scene.cpp:50), depth LESS_OR_EQUAL with write
// (Blender_Recorder.cpp:165), object ids 0xf0000000 | ordinal as the DX12 host.
// Known differences from R4: the shared model shader omits rain drops on Hud
// surfaces; no stencil (the targets have none).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <memory>

#include "gpu_pass.h"
#include "vk_frame.h"

namespace gamevk
{
struct EquipmentStyle
{
    VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
    VkCompareOp depth = VK_COMPARE_OP_LESS_OR_EQUAL;
    float maxDepth = 0.02f;
    uint32_t idBase = 0xf0000000u;
    bool hudFlatDefGloss = false; // planted fault, see DeferredModelStyle
};

struct EquipmentInputs
{
    const vk_frame::Equipment* equipment = nullptr;
    uint32_t generation = 0;            // Frame::sceneGeneration
    const float* handsProjection = nullptr;
    const float* view = nullptr;        // deferred view; only its rotation applies on the HUD
    const vk_game::DeferredModelImage* images = nullptr; // Frame::images
    uint32_t imageCount = 0;
};

class EquipmentPass
{
public:
    // sampler: the level sampler (wrap), borrowed.
    EquipmentPass(VkPhysicalDevice physical, VkDevice device, VkSampler sampler, const EquipmentStyle& style = {});
    ~EquipmentPass();
    EquipmentPass(const EquipmentPass&) = delete;
    EquipmentPass& operator=(const EquipmentPass&) = delete;

    // Draws over id (R32_UINT), albedoGloss (R8G8B8A8_UNORM) and position
    // (R16G16B16A16_SFLOAT), all COLOR_ATTACHMENT_OPTIMAL, with depth
    // (D32_SFLOAT, DEPTH_STENCIL_ATTACHMENT_OPTIMAL); all are loaded. The
    // inputs must have passed vk_frame::validate, and the previous recording
    // must have finished. Throws on Vulkan failure.
    // Returns the rows handed to the model pipelines.
    uint32_t record(VkCommandBuffer command, const EquipmentInputs& inputs, const Target& id, const Target& albedo,
        const Target& position, const Target& depth);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
