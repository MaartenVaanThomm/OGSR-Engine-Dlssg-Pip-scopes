#pragma once
// Depth of shadow casters, for any number of targets: the sun cascades
// (sun_shadow.h) and local lights. A CasterGraph is walked in PassItem order
// with the pinned level_shadow_*.h modules; its transform and the model wvp
// matrices are used as given. State sources are cited in caster_recorder.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <span>

#include "vk_frame.h"

namespace gamevk
{
class LevelGpu;
class Textures;

struct CasterInputs
{
    const vk_frame::Wind* wind = nullptr; // required when a graph has trees
    const vk_frame::Mesh* meshes = nullptr; // Frame::meshes
    uint32_t meshCount = 0;
    const LevelGpu* level = nullptr;
    const Textures* levelTextures = nullptr; // by level texture ID
    const Textures* frameImages = nullptr;   // by Frame::images index; may be null
};

struct CasterTarget
{
    const vk_frame::CasterGraph* graph;
    // Attachment view of a D24_UNORM_S8_UINT image of at least edge x edge,
    // in DEPTH_STENCIL_ATTACHMENT_OPTIMAL.
    VkImageView depth;
    uint32_t edge;
};

class CasterRecorder
{
public:
    CasterRecorder(VkPhysicalDevice physical, VkDevice device);
    ~CasterRecorder();
    CasterRecorder(const CasterRecorder&) = delete;
    CasterRecorder& operator=(const CasterRecorder&) = delete;

    // Clears each target to 1.0 and draws its graph. opaqueCull applies to
    // opaque level casters (NONE or BACK); every other caster culls back faces.
    // Layout transitions and later barriers are the caller's. The graphs must
    // have passed vk_frame::validate. Buffers made here live until the next
    // record: call once per submission with all targets, and let the command
    // buffer finish before the next record and before destruction. Throws on
    // Vulkan failure.
    void record(VkCommandBuffer command, const CasterInputs& inputs, std::span<const CasterTarget> targets,
        VkCullModeFlags opaqueCull);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
