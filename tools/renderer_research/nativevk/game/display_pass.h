#pragma once
// One full-screen triangle of a V5 display step: its pipeline, descriptor sets
// and constant buffer. Bindings follow n7_shaders.manifest.json: b0 at 0,
// images from 16, samplers from 48.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <span>

#include "gpu_pass.h"

namespace gamevk
{
class DisplayPass
{
public:
    DisplayPass(VkPhysicalDevice physical, VkDevice device, const Shader& vertex, const Shader& pixel,
        VkFormat output, uint32_t images, uint32_t samplers, uint32_t constantBytes, uint32_t sets = 1);
    ~DisplayPass();
    DisplayPass(const DisplayPass&) = delete;
    DisplayPass& operator=(const DisplayPass&) = delete;

    // Images in SHADER_READ_ONLY_OPTIMAL. Not while a submission uses the set.
    void bind(uint32_t set, std::span<const VkImageView> images, std::span<const VkSampler> samplers);

    // Outside rendering. The output is in COLOR_ATTACHMENT_OPTIMAL; its old
    // contents are not kept. constants: constantBytes, a multiple of 4.
    void record(VkCommandBuffer command, uint32_t set, VkImageView output, VkExtent2D extent,
        const void* constants) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

// Linear, mip-linear, with R4's r__tf_mipbias.
VkSampler displaySampler(VkDevice device, VkSamplerAddressMode mode, float mipBias = 0.f);
}
