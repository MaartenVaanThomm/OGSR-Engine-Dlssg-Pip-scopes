#pragma once
// Grass (R4's detail objects) into the G-buffer: one instanced draw per
// vk_frame::GrassBatch with the pinned meadow_VSGrass / meadow_PSGrass
// modules. Before them, as R4 orders them (r4_R_render.cpp, part 1), the
// distant LOD quads of Meadow::lods (R4's FLOD impostors, lod.vs / lod.ps) with
// meadow_VSLod / meadow_PSLod: back faces culled, depth LESS_OR_EQUAL with
// write, QuadIB order 0,1,2, 3,2,1. No stencil (the targets have none).
// Both sample their base image through the frame images' sampler, so
// mipmapping, anisotropy and mip bias (R4's smp_base) are that sampler's.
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
constexpr uint32_t kLodDrawId = 0x50000000u;   // | LOD group ordinal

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
    VkSampler sampler = VK_NULL_HANDLE;      // s0 instead of frameImages->sampler()
    // Test only: the planted fault is BACK.
    VkCullModeFlags cull = VK_CULL_MODE_NONE;
    // Test only: the planted fault is NONE.
    VkCullModeFlags lodCull = VK_CULL_MODE_BACK_BIT;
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
    // mipBias: r__tf_mipbias, for smp_linear (the LOD normal/hemi image); R4
    // applies it to every sampler (dx10SamplerStateCache.cpp:33).
    GrassPass(VkPhysicalDevice physical, VkDevice device, float mipBias = 0.f);
    ~GrassPass();
    GrassPass(const GrassPass&) = delete;
    GrassPass& operator=(const GrassPass&) = delete;

    // load: LOAD to draw over earlier geometry, CLEAR (id 0, colours 0, depth
    // 1) to start a G-buffer. Barriers are the caller's. The inputs must have
    // passed vk_frame::validate. Buffers made here live until the next record.
    // Throws on Vulkan failure.
    // Returns the grass draws issued; lodDraws (may be null) gets the LOD draws.
    uint32_t record(VkCommandBuffer command, const GrassInputs& inputs, const GrassTargets& targets,
        VkAttachmentLoadOp load = VK_ATTACHMENT_LOAD_OP_LOAD, uint32_t* lodDraws = nullptr);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
