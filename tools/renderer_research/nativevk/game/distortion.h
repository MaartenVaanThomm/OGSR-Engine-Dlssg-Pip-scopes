#pragma once
// Distortion combine (combine_distort.ps; level_distortion_shader.h is its
// port): one full-screen triangle that offsets the scene by the mask, rejecting
// samples nearer than the pixel. The offscreen host and, later, the module
// record the same commands.
//
// R4 state: CULL_CCW (r4_rendertarget_phase_combine.cpp:214), so back faces are
// culled with front clockwise (dx10StateUtils.cpp:119-120); no depth, no
// blending. R4 renders into a scratch target and copies it back to the scene;
// that copy is the caller's.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>

namespace gamevk
{
class Distortion
{
public:
    // cull: R4's state is the default; other values only serve the test.
    Distortion(VkPhysicalDevice physical, VkDevice device, VkFormat output,
        VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT);
    ~Distortion();
    Distortion(const Distortion&) = delete;
    Distortion& operator=(const Distortion&) = delete;

    // All three views in SHADER_READ_ONLY_OPTIMAL and of the given size.
    void prepare(VkImageView mask, VkImageView position, VkImageView scene, VkExtent2D extent);
    // Inside the caller's dynamic rendering of the output, after setViewport.
    void record(VkCommandBuffer command) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
