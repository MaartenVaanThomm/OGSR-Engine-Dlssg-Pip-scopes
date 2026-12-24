#pragma once
// R4's exposure chain and tone mapping (N7 V5, display section of ABI 14):
// phase_bloom's old bloom build (256x256), phase_luminance (64x64, 8x8, 1x1
// with the two-image history) and combine_tonemap.
//
// Targets (ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.cpp):
//   rt_Bloom_1        R8G8B8A8_UNORM  256x256  :399-404
//   rt_LUM_64         RGBA16F         64x64    :413
//   rt_LUM_8          RGBA16F         8x8      :414
//   rt_LUM_pool[2]    R32F            1x1      :427, cleared to 0x7f7f7f7f :428
//   tone map output   RGBA16F (rt_Generic_scene_scratch :295, then rt_Generic_0 :237)
//
// History, as R4: lum_adapt writes pool[1] and blends from pool[0]; the pools
// swap at the end of the main view (r4_rendertarget_phase_combine.cpp:40-42,
// :501). The bloom build reads pool[1] before this frame writes it, so it sees
// the scale of two frames ago.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>

#include "display_pass.h"

namespace gamevk
{
struct ExposureInputs
{
    float middleGray[4]; // x, y, z and the adaptation factor of this frame
};

// Only the test sets these.
struct ExposureFaults
{
    bool staleBloomScale = false; // bloom build reads last frame's scale
    bool wideBloom = false;       // RGBA16F bloom image
    bool wrongOrder = false;      // 8x8 step before the 64x64 step
};

class Exposure
{
public:
    // slots: frames that may be in flight, each with its own scene image.
    Exposure(VkPhysicalDevice physical, VkDevice device, const ExposureFaults& faults = {}, uint32_t slots = 1);
    ~Exposure();
    Exposure(const Exposure&) = delete;
    Exposure& operator=(const Exposure&) = delete;

    // The lit scene (RGBA16F, SHADER_READ_ONLY_OPTIMAL) for every slot. Not while in use.
    void prepare(VkImageView scene, VkExtent2D extent);
    // The same for one slot, which must be idle.
    void bindScene(uint32_t slot, VkImageView scene, VkExtent2D extent);
    // Outside rendering. Writes this frame's scale. Changes no history state:
    // a recording that never reaches the queue leaves the object as it was.
    void record(VkCommandBuffer command, const ExposureInputs& inputs, uint32_t slot = 0);
    // Only after a recorded frame reaches the queue: commits the first clear
    // and swaps the history side.
    void swap();
    // The next record() clears the history again (resize; a new device makes a new object).
    void reset();

    // Index of this frame's scale image. The images below are left in
    // SHADER_READ_ONLY_OPTIMAL.
    uint32_t current() const { return current_; }
    const Target& scale(uint32_t index) const;
    const Target& bloom() const;
    const Target& luminance64() const;
    const Target& luminance8() const;

private:
    struct State;
    std::unique_ptr<State> state_;
    uint32_t current_ = 1;
};

struct TonemapInputs
{
    float exposure, saturation; // pp_img_corrections.x and .z
    float grading[3];           // pp_img_cg
    uint32_t flags;             // bit 0: USE_ACES
};

class Tonemap
{
public:
    Tonemap(VkPhysicalDevice physical, VkDevice device, uint32_t slots = 1);

    void prepare(VkImageView scene, const Exposure& exposure); // every slot
    void bindScene(uint32_t slot, VkImageView scene, const Exposure& exposure);
    // Outside rendering, after Exposure::record. The output (RGBA16F) is in
    // COLOR_ATTACHMENT_OPTIMAL.
    void record(VkCommandBuffer command, const TonemapInputs& inputs, uint32_t scaleIndex, VkImageView output,
        VkExtent2D extent, uint32_t slot = 0) const;

private:
    uint32_t slots_;
    DisplayPass pass_;
};
}
