#pragma once
// Level wallmarks over the G-buffer albedo with the pinned wallmark_VSMain /
// wallmark_PSMain modules, in draw order.
// Raster state, as R4: back faces culled, front clockwise (phase_wallmarks,
// r4_rendertarget_phase_combine.cpp:667; dx10StateUtils.cpp:119-120); depth
// LESS_OR_EQUAL without write; blend src alpha / inverse src alpha and colour
// mask RGB (effects_wallmarkblend.s); smp_rtlinear (clamp, linear, no mip
// blend). R4's stencil >= 1 test is the module's object id != 0 discard.
// vk_frame carries no blend variant, so effects_wallmarkmult.s and
// effects_wallmarkset.s cannot be told apart and are drawn as blend, as the DX12
// host does (r5_native_wallmark.h).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <memory>

#include "gpu_pass.h"
#include "vk_frame.h"

namespace gamevk
{
class LevelGpu;
class Textures;

struct WallmarkInputs
{
    const vk_frame::Wallmarks* wallmarks = nullptr;
    const LevelGpu* level = nullptr;
    const Textures* levelTextures = nullptr; // by level texture ID
    VkImageView objectId = VK_NULL_HANDLE;   // R32_UINT, SHADER_READ_ONLY_OPTIMAL
    // Test only: the planted fault is NONE.
    VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
};

class WallmarkPass
{
public:
    WallmarkPass(VkPhysicalDevice physical, VkDevice device, float mipBias = 0.f);
    ~WallmarkPass();
    WallmarkPass(const WallmarkPass&) = delete;
    WallmarkPass& operator=(const WallmarkPass&) = delete;

    // Draws over albedo (R8G8B8A8_UNORM, COLOR_ATTACHMENT_OPTIMAL) with depth
    // (D32_SFLOAT, DEPTH_STENCIL_ATTACHMENT_OPTIMAL) tested. Both are loaded.
    // The inputs must have passed vk_frame::validate. Buffers made here live
    // until the next record. Throws on Vulkan failure.
    void record(VkCommandBuffer command, const WallmarkInputs& inputs, const Target& albedo, const Target& depth);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
