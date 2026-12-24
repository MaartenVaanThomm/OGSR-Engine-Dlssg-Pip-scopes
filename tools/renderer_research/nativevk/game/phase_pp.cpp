// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
#include "phase_pp.h"

#include "n7_spv.h"

#include <cstring>

namespace gamevk
{
PhasePp::PhasePp(VkPhysicalDevice physical, VkDevice device, float mipBias, VkSamplerAddressMode noiseAddress,
    VkFormat output, uint32_t sets)
    : device_(device), pass_(physical, device, {n7_spv::post_pp_VSMain, "VSMain"},
                           {n7_spv::post_pp_PSMain, "PSMain"}, output, 2, 2, 84, sets)
{
    scene_ = displaySampler(device, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, mipBias);
    try
    {
        noise_ = displaySampler(device, noiseAddress, mipBias);
    }
    catch (...)
    {
        vkDestroySampler(device, scene_, nullptr);
        throw;
    }
}

PhasePp::~PhasePp()
{
    vkDestroySampler(device_, scene_, nullptr);
    vkDestroySampler(device_, noise_, nullptr);
}

void PhasePp::prepare(VkImageView scene, VkImageView noise, uint32_t set)
{
    const VkImageView images[]{scene, noise};
    const VkSampler samplers[]{scene_, noise_};
    pass_.bind(set, images, samplers);
}

void PhasePp::record(VkCommandBuffer command, const PhasePpInputs& inputs, VkImageView output, VkExtent2D extent,
    uint32_t set) const
{
    // PostPpConstants of level_post_pp_shader.h.
    struct
    {
        float rightUv[4], leftUv[4], noiseUv[4];
        float brightness[3], noiseMipBias;
        float inverseExtent[2];
        uint32_t color, gray, apply;
    } c{};
    static_assert(sizeof(c) == 84);
    std::memcpy(c.rightUv, inputs.base0, sizeof(c.rightUv));
    std::memcpy(c.leftUv, inputs.base1, sizeof(c.leftUv));
    std::memcpy(c.noiseUv, inputs.noise, sizeof(c.noiseUv));
    std::memcpy(c.brightness, inputs.brightness, sizeof(c.brightness));
    c.inverseExtent[0] = 1.f / extent.width;
    c.inverseExtent[1] = 1.f / extent.height;
    c.color = inputs.color;
    c.gray = inputs.gray;
    c.apply = 1;
    pass_.record(command, set, output, extent, &c);
}
}
