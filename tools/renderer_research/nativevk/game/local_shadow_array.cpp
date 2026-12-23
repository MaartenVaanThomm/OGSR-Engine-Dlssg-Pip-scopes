// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "local_shadow_array.h"

#include "buffers.h"

#include <stdexcept>

namespace gamevk
{
namespace
{
constexpr VkFormat kDepth = VK_FORMAT_D24_UNORM_S8_UINT;
constexpr VkImageAspectFlags kAspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
}

LocalShadowArray::LocalShadowArray(VkPhysicalDevice physical, VkDevice device, uint32_t edge, uint32_t layers)
    : device_(device), edge_(edge), layers_(layers)
{
    try
    {
        if (!edge || !layers)
            throw std::runtime_error("local shadow array: empty");
        VkFormatProperties format{};
        vkGetPhysicalDeviceFormatProperties(physical, kDepth, &format);
        constexpr VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((format.optimalTilingFeatures & needed) != needed)
            throw std::runtime_error("local shadow array: D24_UNORM_S8_UINT unsupported");
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = kDepth;
        info.extent = {edge, edge, 1};
        info.mipLevels = 1;
        info.arrayLayers = layers;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        require(vkCreateImage(device, &info, nullptr, &image_), "create local shadow array");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, image_, &requirements);
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex =
            memoryType(memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &allocation, nullptr, &memory_), "allocate local shadow array");
        require(vkBindImageMemory(device, image_, memory_, 0), "bind local shadow array");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image_;
        view.format = kDepth;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers};
        require(vkCreateImageView(device, &view, nullptr, &array_), "create local shadow array view");
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        for (uint32_t layer = 0; layer < layers; ++layer)
        {
            view.subresourceRange = {kAspect, 0, 1, layer, 1};
            require(vkCreateImageView(device, &view, nullptr, &layers_[layer]), "create local shadow layer view");
        }
    }
    catch (...)
    {
        release();
        throw;
    }
}

LocalShadowArray::~LocalShadowArray() { release(); }

void LocalShadowArray::release() noexcept
{
    for (VkImageView view : layers_)
        if (view) vkDestroyImageView(device_, view, nullptr);
    if (array_) vkDestroyImageView(device_, array_, nullptr);
    if (image_) vkDestroyImage(device_, image_, nullptr);
    if (memory_) vkFreeMemory(device_, memory_, nullptr);
}

void LocalShadowArray::transition(VkCommandBuffer command, VkImageLayout from, VkImageLayout to) const
{
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image_;
    barrier.subresourceRange = {kAspect, 0, 1, 0, layers()};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(command, &dependency);
}
}
