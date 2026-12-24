// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "light_stage.h"

#include "gpu_pass.h"
#include "local_shadow_array.h"

namespace gamevk
{
LightStage::LightStage(VkPhysicalDevice physical, VkDevice device)
    : physical_(physical), device_(device), sun_(physical, device), local_(physical, device), lights_(physical, device)
{
}
LightStage::~LightStage() = default;

VkImage LightStage::record(VkCommandBuffer command, const CasterInputs& casters, LocalLightInputs accumulation,
    VkExtent2D extent)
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
    lights_.record(command, accumulation, *accum_);
    accum_->transition(command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    return accum_->image();
}
}
