// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "sun_stage.h"

#include "gpu_pass.h"

namespace gamevk
{
SunStage::SunStage(VkPhysicalDevice physical, VkDevice device)
    : physical_(physical), device_(device), shadows_(physical, device), lights_(physical, device)
{
}
SunStage::~SunStage() = default;

VkImage SunStage::record(VkCommandBuffer command, const SunCasters& casters, LocalLightInputs accumulation,
    VkExtent2D extent)
{
    if (!accum_ || accum_->extent().width != extent.width || accum_->extent().height != extent.height)
    {
        accum_.reset();
        accum_ = std::make_unique<Target>(physical_, device_, VK_FORMAT_R16G16B16A16_SFLOAT, extent.width,
            extent.height);
    }
    shadows_.record(command, casters);
    accumulation.sun = casters.sun;
    for (uint32_t c = 0; c < 3; ++c)
        accumulation.cascades[c] = shadows_.cascade(c).sampledView();
    lights_.record(command, accumulation, *accum_);
    accum_->transition(command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    return accum_->image();
}
}
