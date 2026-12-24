#pragma once
// The Sun section of one frame slot: the three cascades (sun_shadow.h) and the
// light accumulation (local_lights.h) that replaces the unshadowed PSAccum of
// deferred_lighting.cpp. One instance per frame in flight.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <memory>

#include "local_lights.h"
#include "sun_shadow.h"

namespace gamevk
{
class SunStage
{
public:
    SunStage(VkPhysicalDevice physical, VkDevice device);
    ~SunStage();
    SunStage(const SunStage&) = delete;
    SunStage& operator=(const SunStage&) = delete;

    // accumulation.sun and cascades are filled here from casters. The returned
    // RGBA16F image holds the accumulated light in TRANSFER_SRC_OPTIMAL. The
    // same command buffer lifetime rules as the two passes. Throws on failure.
    VkImage record(VkCommandBuffer command, const SunCasters& casters, LocalLightInputs accumulation,
        VkExtent2D extent);

private:
    VkPhysicalDevice physical_;
    VkDevice device_;
    SunShadowPass shadows_;
    LocalLightPass lights_;
    std::unique_ptr<Target> accum_;
};
}
