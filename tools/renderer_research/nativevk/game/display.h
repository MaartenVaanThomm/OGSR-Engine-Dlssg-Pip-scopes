#pragma once
// V5 display passes: R4's sun shafts, blur, SSFX bloom, final combine and sun
// gradient sprite. One call records one R4 draw, so the caller picks targets,
// order and R4's aliasing (sunshafts_0/1, bloom tmp2). Every input view is in
// SHADER_READ_ONLY_OPTIMAL; every target is left in that layout.
// Field names follow the provisional ABI 14 draft (N7_DISPLAY_FORMAT.md).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "gpu_pass.h"

#include <memory>

namespace gamevk
{
struct DisplaySettings
{
    float shaftIntensity, shaftLength, shaftRadius; // SunShafts
    float bloom[4];                                 // threshold, exposure, emissive, sky
    float blur[4];                                  // radius, vibrance, lens, dirt
    float exposure, gamma, saturation, flareBlend;
    float grading[3];
    float sunDirection[3], sunColor[3];
    uint32_t flags; // bit 0 USE_ACES, bit 1 add the bloom and flares
    // Deferred packet of the same view: row vectors, D3D clip space.
    float viewProjection[16], eye[3], eyeDirection[3];
};

struct DisplaySprite
{
    float corners[4][4];
    float color[4];
    VkImageView image;
    VkSampler sampler; // smp_base with the engine's anisotropy and mip bias
};

class DisplayPasses
{
public:
    // slots: descriptor pools and constants for frames in flight; pipelines are shared.
    DisplayPasses(VkPhysicalDevice physical, VkDevice device, uint32_t slots = 1);
    ~DisplayPasses();
    DisplayPasses(const DisplayPasses&) = delete;
    DisplayPasses& operator=(const DisplayPasses&) = delete;

    // Selects the slot for the following draws and frees its previous
    // descriptors and constants. The slot must be idle.
    void reset(uint32_t slot = 0);

    void shaftMask(VkCommandBuffer command, const DisplaySettings& s, VkImageView position, VkExtent2D render,
        const Target& out);
    // sampleSize: 1.0, 0.7, 0.3 for the three passes.
    void shaftBlur(VkCommandBuffer command, const DisplaySettings& s, float sampleSize, VkImageView source,
        const Target& out);
    void shaftFinal(VkCommandBuffer command, const DisplaySettings& s, VkImageView shafts, VkImageView scene,
        const Target& out);
    // One SSFX_Blur draw; screen is the display size.
    void blur(VkCommandBuffer command, VkExtent2D screen, VkImageView source, const Target& out);
    void bloomBuild(VkCommandBuffer command, const DisplaySettings& s, VkImageView blur2, VkImageView emissive,
        VkImageView position, const Target& out);
    // scale: the R4 SampleScale of the target (2 to 64).
    void bloomDown(VkCommandBuffer command, const DisplaySettings& s, VkExtent2D screen, uint32_t scale,
        VkImageView source, const Target& out);
    void bloomUp(VkCommandBuffer command, const DisplaySettings& s, VkExtent2D screen, uint32_t scale,
        VkImageView bloom, VkImageView down, const Target& out);
    void bloomCombine(VkCommandBuffer command, const DisplaySettings& s, VkExtent2D screen, VkImageView up2,
        const Target& out);
    void combine(VkCommandBuffer command, const DisplaySettings& s, VkImageView scene, VkImageView bloom,
        VkImageView noise, VkSampler noiseSampler, const Target& out);
    // Blends over target, which must hold the combine's image.
    void sprite(VkCommandBuffer command, const DisplaySettings& s, const DisplaySprite& quad, VkImageView position,
        const Target& target);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
