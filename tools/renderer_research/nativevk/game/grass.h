#pragma once
// Grass (R4's detail objects) into the G-buffer: one instanced draw per
// vk_frame::GrassBatch with the pinned meadow_VSGrass / meadow_PSGrass
// modules. LOD quads (Meadow::lods) are not drawn here.
// Raster state: no culling, as R4 sets CULL_NONE around the detail draw
// (DetailManager.cpp:406, restored at :413); front is clockwise
// (dx10StateUtils.cpp:120); depth LESS_OR_EQUAL with write, no bias, no blend.
// Formats and bindings follow the DX12 host (r5_native_meadow_pipeline.h at
// d1c6ee9f0): R32_UINT id, RGBA8 albedo/gloss, RGBA16F position, D32 depth.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>

#include "gpu_pass.h"
#include "vk_frame.h"

namespace gamevk
{
class Textures;

constexpr uint32_t kGrassDrawId = 0x40000000u; // | batch ordinal

struct GrassInputs
{
    const vk_frame::Meadow* meadow = nullptr;
    const vk_frame::Wind* wind = nullptr;
    const float* view = nullptr;           // 16 floats, row-major, row vectors
    const float* projection = nullptr;     // 16 floats
    const float* viewProjection = nullptr; // 16 floats
    const vk_frame::Mesh* meshes = nullptr; // Frame::meshes
    uint32_t meshCount = 0;
    const Textures* levelTextures = nullptr; // flow map, by level texture ID
    const Textures* frameImages = nullptr;   // base images, by Frame::images index; its sampler is s0
    // Test only: the planted fault is BACK.
    VkCullModeFlags cull = VK_CULL_MODE_NONE;
};

struct GrassTargets // one extent; colours in COLOR_ATTACHMENT_OPTIMAL, depth in DEPTH_STENCIL_ATTACHMENT_OPTIMAL
{
    const Target* id = nullptr;
    const Target* albedoGloss = nullptr;
    const Target* position = nullptr;
    const Target* depth = nullptr;
};

class GrassPass
{
public:
    GrassPass(VkPhysicalDevice physical, VkDevice device);
    ~GrassPass();
    GrassPass(const GrassPass&) = delete;
    GrassPass& operator=(const GrassPass&) = delete;

    // load: LOAD to draw over earlier geometry, CLEAR (id 0, colours 0, depth
    // 1) to start a G-buffer. Barriers are the caller's. The inputs must have
    // passed vk_frame::validate. Buffers made here live until the next record.
    // Throws on Vulkan failure.
    void record(VkCommandBuffer command, const GrassInputs& inputs, const GrassTargets& targets,
        VkAttachmentLoadOp load = VK_ATTACHMENT_LOAD_OP_LOAD);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
