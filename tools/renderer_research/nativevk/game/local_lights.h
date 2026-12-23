#pragma once
// Light accumulation for the live lights of one view, with the shadow volumes
// and projected cookies of the local lights: one fullscreen triangle of the
// pinned N7 module deferred_PSAccum into an RGBA16F target. State follows the
// DX12 host at d1c6ee9f0 (E:/Programming Projects/OGSR-dx12-native-level,
// ogsr_engine/Layers/xrRenderDX10); citations are in local_lights.cpp.
// The sun is off (sunActive 0, receiver inactive): the sun receiver of V4 binds
// b1 and t8..t11, which hold placeholders here.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>

#include "vk_frame.h"

namespace gamevk
{
class Target;
class Textures;

struct LocalLightInputs
{
    const float* view = nullptr;       // 16 floats, row-major, row vectors
    const float* projection = nullptr; // 16 floats
    const float* response = nullptr;   // 4 floats, level_lighting::Direct::response
    const level_lighting::Light* lights = nullptr; // DeferredPacket::lights
    uint32_t lightCount = 0;
    uint32_t pointRaw = 0;
    // Test only: winds the fullscreen triangle counter-clockwise (positive
    // viewport height). Back culling must then draw nothing.
    bool reversedWinding = false;
    // Null when no light casts shadows. volumes[i] belongs to lights[i].
    const vk_frame::LocalShadows* local = nullptr;
    VkImageView shadows = VK_NULL_HANDLE;    // LocalShadowArray::arrayView, DEPTH_STENCIL_READ_ONLY_OPTIMAL
    const Textures* frameImages = nullptr;   // cookies, by Frame::images index
    // G-buffer, all SHADER_READ_ONLY_OPTIMAL.
    VkImageView objectId = VK_NULL_HANDLE;   // R32_UINT
    VkImageView albedoGloss = VK_NULL_HANDLE;
    VkImageView position = VK_NULL_HANDLE;   // RGBA16F: oct normal, view depth, surface word
};

class LocalLightPass
{
public:
    LocalLightPass(VkPhysicalDevice physical, VkDevice device);
    ~LocalLightPass();
    LocalLightPass(const LocalLightPass&) = delete;
    LocalLightPass& operator=(const LocalLightPass&) = delete;

    // out is RGBA16F; its old content is discarded and it is left in
    // COLOR_ATTACHMENT_OPTIMAL. The command buffer must have finished executing
    // before the next record and before destruction. Throws on a record the
    // shader cannot express (more than 64 volumes or 2 spot cookies) and on
    // Vulkan failure.
    void record(VkCommandBuffer command, const LocalLightInputs& inputs, const Target& out);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
