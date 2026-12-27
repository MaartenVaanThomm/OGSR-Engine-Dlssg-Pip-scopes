#pragma once
// Priority-one forward draws (vk_frame::Forward) over the scene colour, in draw
// order, with forward.hlsl (written from R4's vert, base_lplanes and
// water_regular shaders). State, as R4: back faces culled with clockwise front,
// depth LESS_OR_EQUAL without write, blend src alpha / inverse src alpha
// (base_lplanes: src alpha / one), all channels. SelfLight (dumb, selflight.s:
// no depth test or write, blend zero / one) changes no pixel and is not drawn.
// Known difference from R4: no temporal jitter.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <memory>

#include "gpu_pass.h"
#include "vk_frame.h"

namespace gamevk
{
class LevelGpu;
class Textures;

struct ForwardInputs
{
    const vk_frame::Forward* forward = nullptr;
    const LevelGpu* level = nullptr;
    const Textures* levelTextures = nullptr; // by level texture ID; its sampler is smp_base
    const Textures* frameImages = nullptr;   // by Frame::images index (water)
    const float* view = nullptr;             // deferred view, row vectors
    const float* projection = nullptr;       // deferred projection
    const level_view::Atmosphere* atmosphere = nullptr; // sky_color, fog, sun colour
    float time = 0.f;     // deferred weatherTime
    float rain = 0.f;     // deferred rain
    float skyBlend = 0.f; // deferred environment[3]
    // All SHADER_READ_ONLY_OPTIMAL.
    VkImageView position = VK_NULL_HANDLE; // view-space G-buffer position
    VkImageView accum = VK_NULL_HANDLE;    // light accumulator
    VkImageView scene = VK_NULL_HANDLE;    // copy of the scene colour
    VkImageView sky[2]{};                  // cube views, weatherSky images
    // Test only: the planted faults are NONE and ALWAYS.
    VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
    VkCompareOp depthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
};

// A borrowed attachment; a Target converts to it.
struct Attachment
{
    Attachment(VkImageView view, VkFormat format, VkExtent2D extent) : view(view), format(format), extent(extent) {}
    Attachment(const Target& target) : view(target.view()), format(target.format()), extent(target.extent()) {}
    VkImageView view;
    VkFormat format;
    VkExtent2D extent;
};

class ForwardPass
{
public:
    ForwardPass(VkPhysicalDevice physical, VkDevice device, float mipBias);
    ~ForwardPass();
    ForwardPass(const ForwardPass&) = delete;
    ForwardPass& operator=(const ForwardPass&) = delete;

    // Draws over color (R16G16B16A16_SFLOAT, COLOR_ATTACHMENT_OPTIMAL) with
    // depth (D32_SFLOAT, DEPTH_STENCIL_ATTACHMENT_OPTIMAL) tested. Both are
    // loaded. The inputs must have passed vk_frame::validate, and the previous
    // recording must have finished. Throws on Vulkan failure.
    void record(VkCommandBuffer command, const ForwardInputs& inputs, const Attachment& color, const Attachment& depth);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
