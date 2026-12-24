#pragma once
// R4's phase_pp (r4_rendertarget_phase_PP.cpp, postprocess.ps;
// level_post_pp_shader.h is its port): tint, grey, noise, double vision and
// brightness. Source rt_Generic_combine (RGBA16F, r4_rendertarget.cpp:296),
// target the base RT (R8G8B8A8_UNORM, :226). Without the colour map, which the
// draft refuses. The engine computes the UVs (FinalPass of ABI 14);
// noiseMipBias is 0 because r__tf_mipbias is in the sampler.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.

#include <vulkan/vulkan.h>

#include <cstdint>

#include "display_pass.h"

namespace gamevk
{
struct PhasePpInputs // FinalPass of the draft, without the image index
{
    uint32_t color, gray; // vertex colours, alpha: noise and grey amount
    float brightness[3];
    float base0[4], base1[4], noise[4]; // u0 v0 u1 v1
};

class PhasePp
{
public:
    // noiseAddress: the test plants a clamped noise sampler; R4 wraps.
    PhasePp(VkPhysicalDevice physical, VkDevice device, float mipBias = 0.f,
        VkSamplerAddressMode noiseAddress = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        VkFormat output = VK_FORMAT_R8G8B8A8_UNORM, uint32_t sets = 1);
    ~PhasePp();
    PhasePp(const PhasePp&) = delete;
    PhasePp& operator=(const PhasePp&) = delete;

    // Both views in SHADER_READ_ONLY_OPTIMAL.
    void prepare(VkImageView scene, VkImageView noise, uint32_t set = 0); // the set must be idle
    // Outside rendering. The output has the constructor's format, in COLOR_ATTACHMENT_OPTIMAL.
    void record(VkCommandBuffer command, const PhasePpInputs& inputs, VkImageView output, VkExtent2D extent,
        uint32_t set = 0) const;

private:
    VkDevice device_;
    DisplayPass pass_;
    VkSampler scene_{}, noise_{};
};
}
