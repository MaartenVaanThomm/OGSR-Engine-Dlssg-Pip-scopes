#pragma once
// The two sky cubes of forward_fixture.h as Vulkan cube images.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "forward_fixture.h"
#include "gpu_pass.h"

#include <cstring>

// gamevk::Textures has no cube support.
struct Cube
{
    Cube(const offscreen::Device& device, uint32_t which) : device(device.device)
    {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {forward_fixture::kCubeEdge, forward_fixture::kCubeEdge, 1};
        info.mipLevels = 1;
        info.arrayLayers = 6;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        gamevk::require(vkCreateImage(device.device, &info, nullptr, &image), "cube image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device.device, image, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = gamevk::memoryType(device.memory, requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        gamevk::require(vkAllocateMemory(device.device, &allocation, nullptr, &memory), "cube memory");
        gamevk::require(vkBindImageMemory(device.device, image, memory, 0), "cube bind");

        constexpr uint32_t face = forward_fixture::kCubeEdge * forward_fixture::kCubeEdge;
        gamevk::MappedBuffer staging(device.device);
        staging.ensure(device.memory, 6 * face * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        for (uint32_t i = 0; i < 6 * face; ++i)
            std::memcpy(staging.mapped + i * 4, forward_fixture::cubeColour(which, i / face).data(), 4);
        staging.flush();
        device.submit([&](VkCommandBuffer command) {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6};
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                nullptr, 0, nullptr, 1, &barrier);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 6};
            copy.imageExtent = info.extent;
            vkCmdCopyBufferToImage(command, staging.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                nullptr, 0, nullptr, 1, &barrier);
        });
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
        viewInfo.format = info.format;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6};
        gamevk::require(vkCreateImageView(device.device, &viewInfo, nullptr, &view), "cube view");
    }
    ~Cube()
    {
        vkDestroyImageView(device, view, nullptr);
        vkDestroyImage(device, image, nullptr);
        vkFreeMemory(device, memory, nullptr);
    }
    Cube(const Cube&) = delete;
    Cube& operator=(const Cube&) = delete;

    VkDevice device;
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};
