// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "light_stage.h"

#include "gpu_pass.h"
#include "local_shadow_array.h"
#ifdef R5VK_PLANTED
#include "planted.h"
#endif

namespace gamevk
{
LightStage::LightStage(VkPhysicalDevice physical, VkDevice device)
    : physical_(physical), device_(device), sun_(physical, device), local_(physical, device), lights_(physical, device)
{
}
LightStage::~LightStage() = default;

VkImage LightStage::record(VkCommandBuffer command, const CasterInputs& casters, LocalLightInputs accumulation,
    VkExtent2D extent, const std::function<void(VkCommandBuffer, const Target&)>& emissive)
{
    if (!accum_ || accum_->extent().width != extent.width || accum_->extent().height != extent.height)
    {
        accum_.reset();
        accum_ = std::make_unique<Target>(physical_, device_, VK_FORMAT_R16G16B16A16_SFLOAT, extent.width,
            extent.height);
    }
    if (accumulation.sun)
    {
        sun_.record(command, {accumulation.sun, casters.wind, casters.meshes, casters.meshCount, casters.level,
            casters.levelTextures, casters.frameImages});
        for (uint32_t c = 0; c < 3; ++c)
            accumulation.cascades[c] = sun_.cascade(c).sampledView();
    }
    if (const vk_frame::LocalShadows* local = accumulation.local; local && local->count)
    {
        if (!array_ || array_->edge() != local->arrayEdge || array_->layers() < local->count)
        {
            array_.reset();
            array_ = std::make_unique<LocalShadowArray>(physical_, device_, local->arrayEdge, local->count);
        }
        local_.record(command, *local, casters, *array_);
        accumulation.shadows = array_->arrayView();
    }
    const auto barrier = [&] {
        accum_->transition(command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    const auto added = [&](const LocalLightInputs& inputs) {
        if (!added_)
            added_ = std::make_unique<LocalLightPass>(physical_, device_, true);
        added_->record(command, inputs, *accum_);
    };
#ifdef R5VK_PLANTED
    const planted::Fault fault = planted::fault();
    if (emissive && fault == planted::Fault::EmissiveAfterLocals)
    {
        lights_.record(command, accumulation, *accum_);
        barrier();
        emissive(command, *accum_);
    }
    else if (emissive && fault == planted::Fault::EmissiveBeforeSun)
    {
        LocalLightInputs nothing = accumulation;
        nothing.sunActive = 0;
        nothing.sun = nullptr;
        nothing.lightCount = 0;
        nothing.local = nullptr;
        lights_.record(command, nothing, *accum_);
        barrier();
        emissive(command, *accum_);
        added(accumulation);
    }
    else
#endif
    if (emissive)
    {
        // Two draws of the one shader: it sums the sun and the lights.
        LocalLightInputs sunOnly = accumulation;
        sunOnly.lightCount = 0;
        sunOnly.local = nullptr;
        lights_.record(command, sunOnly, *accum_);
        barrier();
        emissive(command, *accum_);
        LocalLightInputs localOnly = accumulation;
        localOnly.sunActive = 0;
        localOnly.sun = nullptr;
        added(localOnly);
    }
    else
        lights_.record(command, accumulation, *accum_);
    accum_->transition(command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    return accum_->image();
}
}
