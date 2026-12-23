#pragma once
// Device-local geometry of one level: one buffer per LevelBuffers set. Used by
// the module's uploadLevel and by the offscreen test host.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>

#include "vk_level.h"

namespace gamevk
{
class LevelGpu
{
public:
    // Copies both sets and waits for the queue. Throws on a record that
    // vk_level::plan rejects and on any Vulkan failure.
    LevelGpu(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
        const vk_frame::LevelBuffers& source);
    ~LevelGpu();
    LevelGpu(const LevelGpu&) = delete;
    LevelGpu& operator=(const LevelGpu&) = delete;

    uint32_t generation() const { return resident_.view().worldGeneration; }
    const vk_frame::LevelBuffers& resident() const { return resident_.view(); }
    // Vertex, index and transfer-source usage. Null for an empty alternate set.
    VkBuffer buffer(uint32_t set) const { return buffers_[set]; }
    const vk_level::SetPlan& layout(uint32_t set) const { return plan_.sets[set]; }

private:
    void release() noexcept;

    VkDevice device_;
    vk_level::Plan plan_;
    vk_level::Resident resident_;
    VkBuffer buffers_[2]{};
    VkDeviceMemory memory_[2]{};
};
}
