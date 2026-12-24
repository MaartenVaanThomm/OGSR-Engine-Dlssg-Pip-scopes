#pragma once
// The second-order geometry over the resolved scene, in R4's order: forward
// draws, then additive particles, then the sorted list, then the distortion mask
// and the distortion combine. One instance per frame slot.
//
// R4 (ogsr_engine/Layers):
//   r4_rendertarget_phase_combine.cpp:150 copies the resolved scene;
//   :197 render_forward, :211-224 distortion (mask cleared to 127,127,0,127).
//   r4_R_render.cpp:850 graph priority 1 (forward level draws and additive
//   particles), :853 the sorted list. r__dsgraph_render.cpp:332-333 draws static
//   geometry before dynamic, so level draws precede additive particles.
// Not drawn: rain and bolts, puddles, faded portals, HUD-projected sorted
// draws, HUD UI, volumetrics, rt_heat.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <memory>
#include <span>

#include "vk_frame.h"

namespace gamevk
{
class LevelGpu;
class Textures;

struct SecondOrderInputs
{
    const vk_frame::Frame* frame = nullptr; // must have passed vk_frame::validate
    uint32_t view = 0;
    const LevelGpu* level = nullptr;
    const Textures* levelTextures = nullptr; // by level texture ID
    const Textures* frameImages = nullptr;   // by Frame::images index
    std::span<const VkImageView> cubes;      // by Frame::cubes index
    VkImageView environment = VK_NULL_HANDLE; // weather cube of the lightmap family
    VkImageView sky[2]{};                    // weatherSky cube views (forward water)
    // ABI 14 ParticleDraw::state by particle index, or empty (particles.h).
    std::span<const uint32_t> particleStates;
    // ABI 14 Blended::hudViewProjection: null without HUD particles.
    const float* hudViewProjection = nullptr;
    // The resolved scene: R16G16B16A16_SFLOAT with transfer source and
    // destination usage, COLOR_ATTACHMENT_OPTIMAL before and after.
    VkImage scene = VK_NULL_HANDLE;
    VkImageView sceneView = VK_NULL_HANDLE;
    // SHADER_READ_ONLY_OPTIMAL before and after.
    VkImageView position = VK_NULL_HANDLE, accum = VK_NULL_HANDLE;
    // D32_SFLOAT camera depth, DEPTH_STENCIL_ATTACHMENT_OPTIMAL before and
    // after. Tested, never written.
    VkImageView depth = VK_NULL_HANDLE;
    VkExtent2D extent{};
    bool blendedFirst = false; // test only: the planted wrong order
};

class SecondOrder
{
public:
    SecondOrder(VkPhysicalDevice physical, VkDevice device);
    ~SecondOrder();
    SecondOrder(const SecondOrder&) = delete;
    SecondOrder& operator=(const SecondOrder&) = delete;

    // Records nothing when the view has neither section, or both are empty. The
    // slot's previous recording must have finished. Throws on failure.
    void record(VkCommandBuffer command, const SecondOrderInputs& inputs);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
