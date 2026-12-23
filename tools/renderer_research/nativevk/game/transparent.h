#pragma once
// Transparent model and level pass (ABI 13 Blended::transparent, families
// 1..6, glass included): the offscreen host and, later, the module record the
// same commands.
//
// Blending follows R4 on a gamma-encoded scene (models_collimsight.s,
// models_lightplanes.s: SRCALPHA/ONE; models_transparent.s,
// "Blender_Lm(EbB).cpp":73 and family 3 as d1c6ee9f0: SRCALPHA/INVSRCALPHA).
// DX12's step that blends in linear light is NOT here: open until DX12 N8 M2 is
// accepted.
//
// Raster state: back faces culled, front clockwise on screen: R4 sets CULL_CCW
// for the sorted and the distortion draws
// (r4_rendertarget_phase_combine.cpp:191,214; dx10StateUtils.cpp:119-120).
// Depth is tested LESS_EQUAL and not written (zb(true,false)).
//
// Not in the frame format: a blend mode (forward_collimator.s blends family 1's
// shaders with INVSRCALPHA; every family 1 draw is additive here) and per-draw
// depth write (models_xanomaly.s distortion writes depth in R4).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>

#include "level_gpu.h"
#include "textures.h"
#include "vk_frame.h"

namespace gamevk
{
class Transparent
{
public:
    enum class Stage
    {
        Scene, // Blended::sorted, families 1..5
        Mask   // Blended::distort, family 6
    };
    // cull: R4's state is the default; other values only serve the test.
    Transparent(VkPhysicalDevice physical, VkDevice device, VkFormat scene, VkFormat mask, VkFormat depth,
        VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT);
    ~Transparent();
    Transparent(const Transparent&) = delete;
    Transparent& operator=(const Transparent&) = delete;

    // Copies meshes and constants and binds this frame's resources. images
    // holds Frame::images by index, levelTextures the level texture IDs, cubes
    // Frame::cubes; environment is the weather cube of the lightmap family. All
    // views are in SHADER_READ_ONLY_OPTIMAL. frame and level stay borrowed
    // until the last draw. One instance per frame in flight.
    void prepare(const vk_frame::Frame& frame, uint32_t view, const LevelGpu& level, const Textures& images,
        const Textures& levelTextures, std::span<const VkImageView> cubes, VkImageView environment);

    // One transparent item, inside the caller's dynamic rendering (colour of
    // the item's stage and the camera depth) after setViewport. Use it as
    // Particles::record's callback to keep the sorted order across both kinds.
    void draw(VkCommandBuffer command, const vk_frame::PassItem& item) const;
    // Walks the stage's list. A particle item goes to other; without it such
    // an item throws.
    void record(VkCommandBuffer command, Stage stage,
        const std::function<void(const vk_frame::PassItem&)>& other = {}) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
