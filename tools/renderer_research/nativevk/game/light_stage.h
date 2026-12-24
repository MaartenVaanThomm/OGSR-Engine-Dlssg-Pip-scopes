#pragma once
// The Sun and Local sections of one frame slot: the sun cascades
// (sun_shadow.h), the local shadow maps (local_shadows.h) and the light
// accumulation (local_lights.h) that replaces the unshadowed PSAccum of
// deferred_lighting.cpp. One instance per frame in flight.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <memory>

#include "local_lights.h"
#include "local_shadows.h"
#include "sun_shadow.h"

namespace gamevk
{
class LightStage
{
public:
    LightStage(VkPhysicalDevice physical, VkDevice device);
    ~LightStage();
    LightStage(const LightStage&) = delete;
    LightStage& operator=(const LightStage&) = delete;

    // accumulation.sun and .local choose what is drawn; their depth maps are
    // filled here from casters. The returned RGBA16F image holds the
    // accumulated light in TRANSFER_SRC_OPTIMAL. The same command buffer
    // lifetime rules as the three passes. Throws on failure.
    VkImage record(VkCommandBuffer command, const CasterInputs& casters, LocalLightInputs accumulation,
        VkExtent2D extent);

private:
    VkPhysicalDevice physical_;
    VkDevice device_;
    SunShadowPass sun_;
    LocalShadowPass local_;
    LocalLightPass lights_;
    std::unique_ptr<LocalShadowArray> array_;
    std::unique_ptr<Target> accum_;
};
}
