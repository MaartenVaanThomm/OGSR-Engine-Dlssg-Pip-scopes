#pragma once
// Emissive and lamp model draws into the light accumulator with the pinned
// emissive0/1_VSMain and emissive_PSMain modules. The bloom copy R4 makes when
// SSFX bloom is on is not drawn (bloom is out of scope).
// Raster state, as R4: back faces culled (CULL_CCW, r4_R_render.cpp,
// DEFER_SELF_ILLUM), front clockwise (dx10StateUtils.cpp:120); depth
// LESS_OR_EQUAL without write and no blend (the l_special passes, e.g.
// models_selflight.s: zb(true,false)).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>

#include "gpu_pass.h"
#include "vk_frame.h"

namespace gamevk
{
class Textures;

struct EmissiveInputs
{
    const vk_frame::Emissive* emissive = nullptr;
    const float* viewProjection = nullptr;  // 16 floats, row-major, row vectors
    // The same for the last Emissive::hudCount draws
    // (FlatScene::handsProjection); required when there are any.
    const float* hudViewProjection = nullptr;
    const vk_frame::Mesh* meshes = nullptr; // Frame::meshes
    uint32_t meshCount = 0;
    const Textures* frameImages = nullptr; // by Frame::images index; its sampler is s0
    VkSampler sampler = VK_NULL_HANDLE;    // s0 instead of frameImages->sampler()
    // Test only: the planted fault is NONE.
    VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
    // Depth range of the last Emissive::hudCount draws (R4's rmNear, as the
    // hands). The test plants 1.
    float hudDepth = 0.02f;
};

class EmissivePass
{
public:
    // color: the accumulator, or the RGBA8 target of R4's bloom copy.
    EmissivePass(VkPhysicalDevice physical, VkDevice device, VkFormat color = VK_FORMAT_R16G16B16A16_SFLOAT
#ifdef R5VK_PLANTED
        ,
        bool plantedAdd = false // blend ONE/ONE
#endif
    );
    ~EmissivePass();
    EmissivePass(const EmissivePass&) = delete;
    EmissivePass& operator=(const EmissivePass&) = delete;

    // Draws over accum (the constructor's format, COLOR_ATTACHMENT_OPTIMAL) with
    // depth (D32_SFLOAT, DEPTH_STENCIL_ATTACHMENT_OPTIMAL) tested. Both are
    // loaded. The inputs must have passed vk_frame::validate. Buffers made here
    // live until the next record. Throws on Vulkan failure.
    // Both return the draws issued.
    uint32_t record(VkCommandBuffer command, const EmissiveInputs& inputs, const Target& accum, const Target& depth);
    // The same with a D32_SFLOAT depth view of accum's size that the caller owns.
    uint32_t record(VkCommandBuffer command, const EmissiveInputs& inputs, const Target& accum, VkImageView depth);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
