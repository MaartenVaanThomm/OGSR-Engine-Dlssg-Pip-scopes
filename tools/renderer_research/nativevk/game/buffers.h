// GPT-6.2 Sol (Codex), shared with world submissions by GPT-6.3 Astra (Codex).
#pragma once
#include <vulkan/vk_enum_string_helper.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace gamevk
{
inline void require(VkResult result, const char* operation)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + ": " + string_VkResult(result));
}

inline uint32_t memoryType(const VkPhysicalDeviceMemoryProperties& properties, uint32_t valid,
    VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred = 0)
{
    std::optional<uint32_t> fallback;
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
    {
        const VkMemoryPropertyFlags flags = properties.memoryTypes[i].propertyFlags;
        if (!(valid & (1u << i)) || (flags & required) != required)
            continue;
        if ((flags & preferred) == preferred)
            return i;
        if (!fallback) fallback = i;
    }
    if (!fallback)
        throw std::runtime_error("no suitable Vulkan memory type");
    return *fallback;
}

// The type for a buffer the CPU reads back: host-cached when the device has one
// (coherent among those first), otherwise what an upload buffer gets. Reads from
// uncached memory run many times slower.
inline uint32_t mappedMemoryType(const VkPhysicalDeviceMemoryProperties& properties, uint32_t valid, bool cpuReads)
{
    if (cpuReads)
    {
        constexpr VkMemoryPropertyFlags cached =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
            if ((valid & (1u << i)) && (properties.memoryTypes[i].propertyFlags & cached) == cached)
                return memoryType(properties, valid, cached, VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    }
    return memoryType(properties, valid, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
}

struct MappedBuffer
{
    explicit MappedBuffer(VkDevice device) : device(device) {}
    ~MappedBuffer() { clear(); }
    MappedBuffer(const MappedBuffer&) = delete;
    MappedBuffer& operator=(const MappedBuffer&) = delete;

    void clear()
    {
        if (mapped) vkUnmapMemory(device, memory);
        if (buffer) vkDestroyBuffer(device, buffer, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
        mapped = nullptr;
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        capacity = 0;
    }

    // cpuReads: the CPU reads this buffer after the GPU wrote it. Every such read
    // follows a wait for that work, a barrier to the host stage and invalidate().
    void ensure(const VkPhysicalDeviceMemoryProperties& properties, VkDeviceSize bytes, VkBufferUsageFlags usage,
        bool cpuReads = false)
    {
        if (bytes <= capacity) return;
        const VkDeviceSize size = std::max(bytes, std::max<VkDeviceSize>(65536, capacity + capacity / 2));
        clear();

        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage;
        require(vkCreateBuffer(device, &info, nullptr, &buffer), "vkCreateBuffer");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, buffer, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = mappedMemoryType(properties, requirements.memoryTypeBits, cpuReads);
        coherent = (properties.memoryTypes[allocation.memoryTypeIndex].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
        typeIndex = allocation.memoryTypeIndex;
        typeFlags = properties.memoryTypes[typeIndex].propertyFlags;
        require(vkAllocateMemory(device, &allocation, nullptr, &memory), "vkAllocateMemory(buffer)");
        require(vkBindBufferMemory(device, buffer, memory, 0), "vkBindBufferMemory");
        void* data = nullptr;
        require(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &data), "vkMapMemory");
        mapped = static_cast<uint8_t*>(data);
        capacity = size;
    }

    void flush() const
    {
        if (coherent || !memory) return; // ensure(0) allocates nothing
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = memory;
        range.size = VK_WHOLE_SIZE;
        require(vkFlushMappedMemoryRanges(device, 1, &range), "vkFlushMappedMemoryRanges(upload)");
    }

    void invalidate() const
    {
        if (coherent || !memory) return; // ensure(0) allocates nothing
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = memory;
        range.size = VK_WHOLE_SIZE;
        require(vkInvalidateMappedMemoryRanges(device, 1, &range), "vkInvalidateMappedMemoryRanges(readback)");
    }

    VkDevice device;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint8_t* mapped = nullptr;
    VkDeviceSize capacity = 0;
    bool coherent = false;
    uint32_t typeIndex = 0; // of the current allocation
    VkMemoryPropertyFlags typeFlags = 0;
};

}
