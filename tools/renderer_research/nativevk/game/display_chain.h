#pragma once
// The V5 display chain of the main view (N7_V5_WIRING.md): emissive copy,
// exposure, tone map, sun shafts, blur, bloom, final combine, sun sprite and
// phase_pp. Two frame slots. The chain owns its targets and the exposure
// history; the caller owns the scene images, the output, fences and captures.
// Not thread-safe.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>

#include "display_frame.h"
#include "gpu_pass.h"

namespace gamevk
{
struct EmissiveInputs;

struct DisplayChainFrame
{
    uint32_t slot; // below DisplayChain::slots, its previous submission complete
    VkExtent2D extent;
    // All of extent. scene (RGBA16F, the lit scene) and position (the g-buffer
    // position) in SHADER_READ_ONLY_OPTIMAL; depth (D32_SFLOAT) in
    // DEPTH_STENCIL_ATTACHMENT_OPTIMAL, tested only; output (BGRA8_UNORM) in
    // COLOR_ATTACHMENT_OPTIMAL, fully written and left so. Earlier writes to
    // them are already visible.
    VkImageView scene, position, depth, output;
    const vk_display::Display* display;
    const vk_display::View* view;
    std::span<const VkImageView> images; // the frame's images
    VkSampler imageSampler;              // smp_base, for the sun sprite
    const EmissiveInputs* emissive;      // null: the emissive target stays black
    // Exposure history survives a new generation, so the chain reads this nowhere.
    uint32_t sceneGeneration;
    // Capture hook: the combined image before the sun sprite, left in
    // SHADER_READ_ONLY_OPTIMAL. The callee restores the layout.
    std::function<void(VkCommandBuffer, const Target&)> afterCombine;
};

class DisplayChain
{
public:
    static constexpr uint32_t slots = 2;
    static constexpr VkFormat outputFormat = VK_FORMAT_B8G8R8A8_UNORM;

    DisplayChain(VkPhysicalDevice physical, VkDevice device, float mipBias); // r__tf_mipbias
    ~DisplayChain();
    DisplayChain(const DisplayChain&) = delete;
    DisplayChain& operator=(const DisplayChain&) = delete;

    // Both slots must be idle. Creates the view-sized targets and restarts the
    // exposure history. Nothing happens for the current size. At least 64x64.
    void resize(VkExtent2D extent);
    // Outside rendering. Changes no history state until submitted().
    void record(VkCommandBuffer command, const DisplayChainFrame& frame);
    // After the recorded frame reached the queue (also when its present is
    // dropped). Not called for a frame that never did.
    void submitted();

    // A chain image of the last recording, in SHADER_READ_ONLY_OPTIMAL:
    // emissive, bloom256, lum64, lum8, toned, sunshafts_0, sunshafts_1,
    // shafted, blur_h_2, blur_2, ssfx_bloom1, combined. Null for another name.
    const Target* image(std::string_view name) const;
    // The scale the last recording wrote.
    const Target& scale() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
