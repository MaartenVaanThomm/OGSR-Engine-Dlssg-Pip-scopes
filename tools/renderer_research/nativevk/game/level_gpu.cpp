// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "level_gpu.h"

#include "buffers.h"

#include <cstring>

namespace gamevk
{
namespace
{
vk_level::Plan planned(const vk_frame::LevelBuffers& source)
{
    vk_level::Plan plan;
    if (const char* token = vk_level::plan(&source, plan))
        throw std::runtime_error(token);
    return plan;
}
}

LevelGpu::LevelGpu(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
    const vk_frame::LevelBuffers& source)
    : device_(device), plan_(planned(source)), resident_(source.worldGeneration, plan_)
{
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    MappedBuffer staging[2]{MappedBuffer(device), MappedBuffer(device)};
    VkCommandPool pool{};
    try
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = family;
        require(vkCreateCommandPool(device, &poolInfo, nullptr, &pool), "create level pool");
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        VkCommandBuffer command{};
        require(vkAllocateCommandBuffers(device, &allocate, &command), "allocate level commands");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        require(vkBeginCommandBuffer(command, &begin), "begin level upload");

        for (uint32_t s = 0; s < 2; ++s)
        {
            const vk_level::SetPlan& set = plan_.sets[s];
            if (!set.bytes)
                continue;
            staging[s].ensure(memory, set.bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
            std::memset(staging[s].mapped, 0, set.bytes);
            for (size_t i = 0; i < set.vertices.size(); ++i)
                std::memcpy(staging[s].mapped + set.vertices[i].offset, source.sets[s].vertices[i].data,
                    size_t(set.vertices[i].count) * set.vertices[i].stride);
            for (size_t i = 0; i < set.indices.size(); ++i)
                std::memcpy(staging[s].mapped + set.indices[i].offset, source.sets[s].indices[i].data,
                    size_t(set.indices[i].count) * 2);
            staging[s].flush();

            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = set.bytes;
            info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            require(vkCreateBuffer(device, &info, nullptr, &buffers_[s]), "create level geometry");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, buffers_[s], &requirements);
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex =
                memoryType(memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            require(vkAllocateMemory(device, &allocation, nullptr, &memory_[s]), "allocate level geometry");
            require(vkBindBufferMemory(device, buffers_[s], memory_[s], 0), "bind level geometry");
            const VkBufferCopy copy{0, 0, set.bytes};
            vkCmdCopyBuffer(command, staging[s].buffer, buffers_[s], 1, &copy);
        }

        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT |
            VK_ACCESS_2_TRANSFER_READ_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(command, &dependency);
        require(vkEndCommandBuffer(command), "end level upload");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &command;
        require(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE), "submit level upload");
        require(vkQueueWaitIdle(queue), "wait level upload");
        vkDestroyCommandPool(device, pool, nullptr);
    }
    catch (...)
    {
        if (pool)
        {
            vkDeviceWaitIdle(device);
            vkDestroyCommandPool(device, pool, nullptr);
        }
        release();
        throw;
    }
}

LevelGpu::~LevelGpu() { release(); }

void LevelGpu::release() noexcept
{
    for (uint32_t s = 0; s < 2; ++s)
    {
        if (buffers_[s]) vkDestroyBuffer(device_, buffers_[s], nullptr);
        if (memory_[s]) vkFreeMemory(device_, memory_[s], nullptr);
        buffers_[s] = VK_NULL_HANDLE;
        memory_[s] = VK_NULL_HANDLE;
    }
}
}
