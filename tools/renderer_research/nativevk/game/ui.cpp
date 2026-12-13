// GPT-6.2 Sol (Codex), December 2026.
#include "ui.h"

#include "game_ui_spv.h"

#include <vulkan/vk_enum_string_helper.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat textureFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkImageSubresourceRange colorRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
constexpr VkImageSubresourceLayers colorLayers{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
constexpr uint32_t textureBinding = 0;
constexpr uint32_t textureSet = 0;
static_assert(sizeof(vk_game::Vertex) == 20 && std::endian::native == std::endian::little);

// Shared by consecutive sessions so an old engine handle cannot name a new texture.
uint64_t nextGeneration = 1;

void require(VkResult result, const char* operation)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + ": " + string_VkResult(result));
}

uint32_t memoryType(const VkPhysicalDeviceMemoryProperties& properties, uint32_t valid,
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
        throw std::runtime_error("no suitable Vulkan UI memory type");
    return *fallback;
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

    void ensure(const VkPhysicalDeviceMemoryProperties& properties, VkDeviceSize bytes, VkBufferUsageFlags usage)
    {
        if (bytes <= capacity) return;
        const VkDeviceSize size = std::max(bytes, std::max<VkDeviceSize>(65536, capacity + capacity / 2));
        clear();

        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage;
        require(vkCreateBuffer(device, &info, nullptr, &buffer), "vkCreateBuffer(UI)");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, buffer, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = memoryType(properties, requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        coherent = (properties.memoryTypes[allocation.memoryTypeIndex].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
        require(vkAllocateMemory(device, &allocation, nullptr, &memory), "vkAllocateMemory(UI buffer)");
        require(vkBindBufferMemory(device, buffer, memory, 0), "vkBindBufferMemory(UI)");
        void* data = nullptr;
        require(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &data), "vkMapMemory(UI)");
        mapped = static_cast<uint8_t*>(data);
        capacity = size;
    }

    void flush() const
    {
        if (coherent) return;
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = memory;
        range.size = VK_WHOLE_SIZE;
        require(vkFlushMappedMemoryRanges(device, 1, &range), "vkFlushMappedMemoryRanges(UI upload)");
    }

    void invalidate() const
    {
        if (coherent) return;
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = memory;
        range.size = VK_WHOLE_SIZE;
        require(vkInvalidateMappedMemoryRanges(device, 1, &range), "vkInvalidateMappedMemoryRanges(UI readback)");
    }

    VkDevice device;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint8_t* mapped = nullptr;
    VkDeviceSize capacity = 0;
    bool coherent = false;
};

struct Pipeline
{
    explicit Pipeline(VkDevice device) : device(device) {}
    ~Pipeline()
    {
        for (const auto& entry : formats)
            vkDestroyPipeline(device, entry.second, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (descriptorLayout) vkDestroyDescriptorSetLayout(device, descriptorLayout, nullptr);
        if (sampler) vkDestroySampler(device, sampler, nullptr);
    }

    void create()
    {
        VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        require(vkCreateSampler(device, &samplerInfo, nullptr, &sampler), "vkCreateSampler(UI)");

        VkDescriptorSetLayoutBinding binding{textureBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
            VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo descriptorInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        descriptorInfo.bindingCount = 1;
        descriptorInfo.pBindings = &binding;
        require(vkCreateDescriptorSetLayout(device, &descriptorInfo, nullptr, &descriptorLayout), "vkCreateDescriptorSetLayout(UI)");

        VkPushConstantRange scale{VK_SHADER_STAGE_VERTEX_BIT, 0, 2 * sizeof(float)};
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.setLayoutCount = 1;
        info.pSetLayouts = &descriptorLayout;
        info.pushConstantRangeCount = 1;
        info.pPushConstantRanges = &scale;
        require(vkCreatePipelineLayout(device, &info, nullptr, &layout), "vkCreatePipelineLayout(UI)");
    }

    VkPipeline get(VkFormat format)
    {
        auto [entry, added] = formats.try_emplace(format, VK_NULL_HANDLE);
        if (!added) return entry->second;

        struct Shader
        {
            VkDevice device;
            VkShaderModule module = VK_NULL_HANDLE;
            ~Shader() { if (module) vkDestroyShaderModule(device, module, nullptr); }
            void create(const uint32_t* words, size_t bytes)
            {
                VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
                info.codeSize = bytes;
                info.pCode = words;
                require(vkCreateShaderModule(device, &info, nullptr, &module), "vkCreateShaderModule(UI)");
            }
        };
        Shader vertex{device}, fragment{device};
        vertex.create(spv::vertex, sizeof(spv::vertex));
        fragment.create(spv::fragment, sizeof(spv::fragment));
        VkPipelineShaderStageCreateInfo stages[] = {
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex.module, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragment.module, "main", nullptr},
        };

        const VkVertexInputBindingDescription stream{0, sizeof(vk_game::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(vk_game::Vertex, x)},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(vk_game::Vertex, u)},
            {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(vk_game::Vertex, rgba)},
        };
        VkPipelineVertexInputStateCreateInfo inputs{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        inputs.vertexBindingDescriptionCount = 1;
        inputs.pVertexBindingDescriptions = &stream;
        inputs.vertexAttributeDescriptionCount = static_cast<uint32_t>(std::size(attributes));
        inputs.pVertexAttributeDescriptions = attributes;

        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.colorBlendOp = VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.alphaBlendOp = VK_BLEND_OP_ADD;
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blendInfo{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blendInfo.attachmentCount = 1;
        blendInfo.pAttachments = &blend;

        const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = static_cast<uint32_t>(std::size(states));
        dynamic.pDynamicStates = states;

        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &format;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.pNext = &rendering;
        info.stageCount = static_cast<uint32_t>(std::size(stages));
        info.pStages = stages;
        info.pVertexInputState = &inputs;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &blendInfo;
        info.pDynamicState = &dynamic;
        info.layout = layout;
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &entry->second), "vkCreateGraphicsPipelines(UI)");
        return entry->second;
    }

    VkDevice device;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::unordered_map<VkFormat, VkPipeline> formats;
};

struct TextureStats
{
    uint64_t created = 0;
    uint64_t destroyed = 0;
    uint64_t released = 0;
    uint64_t liveBytes = 0;
    uint64_t peakBytes = 0;
};

struct Image
{
    explicit Image(VkDevice device) : device(device) {}
    ~Image()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
        if (stats)
        {
            ++stats->destroyed;
            stats->liveBytes -= allocationBytes;
        }
    }

    void create(const VkPhysicalDeviceMemoryProperties& properties, std::vector<uint8_t> pixels, VkExtent2D dimensions)
    {
        pending = std::move(pixels);
        extent = dimensions;
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = textureFormat;
        info.extent = {extent.width, extent.height, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        require(vkCreateImage(device, &info, nullptr, &image), "vkCreateImage(UI texture)");

        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, image, &requirements);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = requirements.size;
        alloc.memoryTypeIndex = memoryType(properties, requirements.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &alloc, nullptr, &memory), "vkAllocateMemory(UI texture)");
        allocationBytes = requirements.size;
        require(vkBindImageMemory(device, image, memory, 0), "vkBindImageMemory(UI texture)");

        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = textureFormat;
        viewInfo.subresourceRange = colorRange;
        require(vkCreateImageView(device, &viewInfo, nullptr, &view), "vkCreateImageView(UI texture)");
    }

    VkDevice device;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkExtent2D extent{};
    VkDeviceSize allocationBytes = 0;
    TextureStats* stats = nullptr;
    std::vector<uint8_t> pending;
};

void imageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
    VkPipelineStageFlags2 src, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dst, VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = src;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dst;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = colorRange;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

VkRect2D clipRect(const vk_game::Rect* clip, VkExtent2D extent)
{
    if (!clip) return {{0, 0}, extent};
    const int32_t left = std::clamp(clip->left, 0, static_cast<int32_t>(extent.width));
    const int32_t top = std::clamp(clip->top, 0, static_cast<int32_t>(extent.height));
    const int32_t right = std::clamp(clip->right, left, static_cast<int32_t>(extent.width));
    const int32_t bottom = std::clamp(clip->bottom, top, static_cast<int32_t>(extent.height));
    return {{left, top}, {static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)}};
}

struct CaptureRequest
{
    std::filesystem::path path;
    uint64_t target = 1;
};

CaptureRequest captureRequest()
{
    CaptureRequest capture;
    constexpr auto pathKey = L"OGSR_VK_GAME_CAPTURE";
    const DWORD needed = GetEnvironmentVariableW(pathKey, nullptr, 0);
    if (!needed) return capture;

    std::wstring path(needed, L'\0');
    const DWORD count = GetEnvironmentVariableW(pathKey, path.data(), needed);
    if (!count || count >= needed)
        throw std::runtime_error("invalid OGSR_VK_GAME_CAPTURE");
    path.resize(count);
    capture.path = std::move(path);
    if (!capture.path.is_absolute() || capture.path.extension() != L".ppm" || std::filesystem::exists(capture.path))
        throw std::runtime_error("OGSR_VK_GAME_CAPTURE requires a fresh absolute .ppm path");

    char frame[32]{};
    const DWORD length = GetEnvironmentVariableA("OGSR_VK_GAME_CAPTURE_FRAME", frame, static_cast<DWORD>(std::size(frame)));
    if (length)
    {
        if (length >= std::size(frame)) throw std::runtime_error("invalid OGSR_VK_GAME_CAPTURE_FRAME");
        const auto result = std::from_chars(frame, frame + length, capture.target);
        if (result.ec != std::errc{} || result.ptr != frame + length || capture.target == 0)
            throw std::runtime_error("OGSR_VK_GAME_CAPTURE_FRAME requires a positive UI frame index");
    }
    return capture;
}

struct Readback
{
    VkExtent2D extent{};
    bool bgra = false;
    bool presented = false;
    uint64_t uiIndex = 0;
};

struct Slot
{
    explicit Slot(VkDevice device) : device(device), upload(device), readback(device) {}
    ~Slot() { if (pool) vkDestroyDescriptorPool(device, pool, nullptr); }

    bool claim(uint64_t nextSerial)
    {
        // Presenter chooses the slot and has waited its fence before returning this serial.
        if (serial && (nextSerial <= *serial || nextSerial - *serial != Ui::slotCount))
            return false;
        serial = nextSerial;
        return true;
    }

    void prepareDescriptors(VkDescriptorSetLayout descriptorLayout, VkSampler sampler)
    {
        if (textures.empty()) return;
        const uint32_t count = static_cast<uint32_t>(textures.size());
        if (count > descriptorCapacity)
        {
            if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
            pool = VK_NULL_HANDLE;
            descriptorCapacity = 0;
            const uint32_t capacity = std::max(count, 64u);
            VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, capacity};
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = capacity;
            info.poolSizeCount = 1;
            info.pPoolSizes = &size;
            require(vkCreateDescriptorPool(device, &info, nullptr, &pool), "vkCreateDescriptorPool(UI slot)");
            descriptorCapacity = capacity;
        }

        const std::vector<VkDescriptorSetLayout> layouts(count, descriptorLayout);
        sets.resize(count);
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = pool;
        alloc.descriptorSetCount = count;
        alloc.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &alloc, sets.data()), "vkAllocateDescriptorSets(UI slot)");

        std::vector<VkDescriptorImageInfo> images(count);
        std::vector<VkWriteDescriptorSet> writes(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            images[i] = {sampler, textures[i]->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, sets[i], textureBinding, 0, 1,
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &images[i], nullptr, nullptr};
        }
        vkUpdateDescriptorSets(device, count, writes.data(), 0, nullptr);
    }

    VkDevice device;
    MappedBuffer upload;
    MappedBuffer readback;
    std::optional<Readback> capture;
    std::optional<uint64_t> serial;
    bool submitted = false;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    uint32_t descriptorCapacity = 0;
    std::vector<std::shared_ptr<Image>> textures;
    std::vector<VkDescriptorSet> sets;
};

struct Batch
{
    VkRect2D scissor{};
    uint32_t first = 0;
    uint32_t count = 0;
    uint32_t descriptor = 0;
};

struct TextureEntry
{
    std::shared_ptr<Image> image;
    uint32_t generation = 0;
};

uint32_t handleIndex(vk_game::Texture handle)
{
    return static_cast<uint32_t>(handle) - 1;
}

uint32_t handleGeneration(vk_game::Texture handle)
{
    return static_cast<uint32_t>(handle >> 32);
}

vk_game::Texture makeHandle(uint32_t index, uint32_t generation)
{
    return (static_cast<uint64_t>(generation) << 32) | (index + 1);
}
}

struct Ui::State
{
    State(VkPhysicalDevice physical, VkDevice device, vk_game::Log log)
        : device(device), log(log), pipeline(device), slots{{Slot(device), Slot(device)}}, captureConfig(captureRequest())
    {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        maxImageSize = properties.limits.maxImageDimension2D;
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);

        VkFormatProperties format{};
        vkGetPhysicalDeviceFormatProperties(physical, textureFormat, &format);
        constexpr auto features = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
            VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if ((format.optimalTilingFeatures & features) != features)
            throw std::runtime_error("Vulkan UI RGBA8 textures require sampled, linear-filtered, transfer-destination support");

        pipeline.create();
        if (log)
            log("R5VK game UI bindings reflected vertex=xy,uv,rgba fragment=set0/binding0 combinedSampler dynamicScissor=1");
    }

    std::shared_ptr<Image> lookup(vk_game::Texture handle) const
    {
        const uint32_t index = handleIndex(handle);
        if (index >= entries.size() || entries[index].generation != handleGeneration(handle))
            return {};
        return entries[index].image;
    }

    vk_game::Texture texture(const uint8_t* pixels, uint32_t width, uint32_t height)
    {
        if (!pixels || !width || !height || width > maxImageSize || height > maxImageSize)
        {
            if (log) log("! R5VK game invalid RGBA8 texture dimensions %ux%u", width, height);
            return {};
        }
        if (nextGeneration > std::numeric_limits<uint32_t>::max() || entries.size() >= std::numeric_limits<uint32_t>::max())
            throw std::runtime_error("Vulkan UI texture handle space exhausted");

        const size_t bytes = static_cast<size_t>(width) * height * 4;
        auto image = std::make_shared<Image>(device);
        image->create(memory, std::vector<uint8_t>(pixels, pixels + bytes), {width, height});
        uint32_t index;
        if (freeEntries.empty())
        {
            index = static_cast<uint32_t>(entries.size());
            entries.emplace_back();
        }
        else
        {
            index = freeEntries.back();
            freeEntries.pop_back();
        }
        const auto generation = static_cast<uint32_t>(nextGeneration++);
        image->stats = &textureStats;
        ++textureStats.created;
        textureStats.liveBytes += image->allocationBytes;
        textureStats.peakBytes = std::max(textureStats.peakBytes, textureStats.liveBytes);
        entries[index] = {std::move(image), generation};
        return makeHandle(index, generation);
    }

    bool rejectHandle(vk_game::Texture handle)
    {
        ++staleRejected;
        if (log && staleRejected <= 8)
            log("! R5VK game rejected invalid or stale texture handle %llu", handle);
        return false;
    }

    void release(vk_game::Texture handle)
    {
        if (!handle) return;
        const uint32_t index = handleIndex(handle);
        if (!lookup(handle))
        {
            rejectHandle(handle);
            return;
        }
        freeEntries.push_back(index);
        entries[index].image.reset();
        ++textureStats.released;
    }

    bool draw(vk_game::Texture handle, const vk_game::Vertex* stream, uint32_t count,
        const vk_game::Rect* clip, bool userDraw)
    {
        if (!active || count % 3 || (count && !stream))
        {
            if (log) log("! R5VK game invalid UI draw submission count=%u frameOpen=%u", count, active ? 1u : 0u);
            return false;
        }
        const auto image = lookup(handle);
        if (!image) return rejectHandle(handle);
        if (!count) return true;
        const VkRect2D scissor = clipRect(clip, extent);
        if (!scissor.extent.width || !scissor.extent.height)
        {
            ++clippedBatches;
            return true;
        }
        const auto first = static_cast<uint32_t>(vertices.size());
        if (count > std::numeric_limits<uint32_t>::max() - first)
            throw std::runtime_error("Vulkan UI vertex count overflow");

        const auto [descriptor, inserted] = descriptors.try_emplace(image.get(), static_cast<uint32_t>(active->textures.size()));
        if (inserted) active->textures.push_back(image);
        vertices.insert(vertices.end(), stream, stream + count);
        batches.push_back({scissor, first, count, descriptor->second});
        if (userDraw) hasUserDraw = true;
        return true;
    }

    void begin(const vkwsi::Frame& frame)
    {
        Slot& slot = slots.at(frame.slot);
        if (active || frame.slot != frame.serial % slots.size() || !slot.claim(frame.serial))
            throw std::runtime_error("Vulkan UI frame slot reused before its presenter fence");
        if (slot.submitted)
        {
            ++slotReuses;
            slot.submitted = false;
        }
        finishReadback(slot, frame.slot);
        if (slot.pool) require(vkResetDescriptorPool(device, slot.pool, 0), "vkResetDescriptorPool(UI slot)");
        slot.sets.clear();
        slot.textures.clear();
        descriptors.clear();
        vertices.clear();
        batches.clear();
        extent = frame.extent;
        active = &slot;
        hasUserDraw = false;
        if (controlsArmed)
        {
            if (slot.claim(frame.serial))
                throw std::runtime_error("Vulkan UI premature slot reuse control accepted the active slot");
            ++earlyReuseRejected;
            controlsArmed = false;
            const auto handle = texture(probePixels, 1, 1);
            constexpr vk_game::Vertex triangle[] = {{0, 0, 0, 0, 0}, {2, 0, 0, 0, 0}, {0, 2, 0, 0, 0}};
            if (!draw(handle, triangle, static_cast<uint32_t>(std::size(triangle)), nullptr, false))
                throw std::runtime_error("Vulkan UI retired-texture control could not enqueue a draw");
            probeRetiredImage = lookup(handle);
            release(handle);
            const auto replacement = texture(probePixels, 1, 1);
            if (replacement == handle || handleIndex(replacement) != handleIndex(handle) ||
                probeRetiredImage.expired() || draw(handle, triangle, static_cast<uint32_t>(std::size(triangle)), nullptr, false))
                throw std::runtime_error("Vulkan UI retired-texture control lost the queued resource or accepted a stale draw");
            release(replacement);
            if (log) log("R5VK game controls duplicateSlotRejected=1 staleDrawRejected=1 queuedTextureRetained=1 slot=%u serial=%llu",
                frame.slot, frame.serial);
        }
    }

    bool controls()
    {
        if (active || controlsArmed || earlyReuseRejected) return false;
        const auto stale = texture(probePixels, 1, 1);
        release(stale);
        const auto current = texture(probePixels, 1, 1);
        const bool passed = current != stale && handleIndex(current) == handleIndex(stale) && !lookup(stale) && lookup(current);
        if (passed)
        {
            release(stale);
            if (!lookup(current))
                throw std::runtime_error("Vulkan UI stale release control changed the live texture");
            controlsArmed = true;
        }
        release(current);
        if (log) log("R5VK game controls generationReuseRejected=%u queuedOverlapControl=%u", passed ? 1u : 0u, passed ? 1u : 0u);
        return passed;
    }

    void recordUpload(const vkwsi::Frame& frame, Slot& slot)
    {
        VkDeviceSize total = vertices.size() * sizeof(vk_game::Vertex);
        for (const auto& texture : slot.textures)
            total += texture->pending.size();
        if (!total) return;

        slot.upload.ensure(memory, total, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        peakUploadBytes = std::max(peakUploadBytes, total);
        const VkDeviceSize vertexBytes = vertices.size() * sizeof(vk_game::Vertex);
        std::memcpy(slot.upload.mapped, vertices.data(), vertexBytes);
        VkDeviceSize offset = vertexBytes;
        for (const auto& texture : slot.textures)
        {
            if (texture->pending.empty()) continue;
            const VkDeviceSize bytes = texture->pending.size();
            std::memcpy(slot.upload.mapped + offset, texture->pending.data(), bytes);

            imageBarrier(frame.cmd, texture->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkBufferImageCopy copy{};
            copy.bufferOffset = offset;
            copy.imageSubresource = colorLayers;
            copy.imageExtent = {texture->extent.width, texture->extent.height, 1};
            vkCmdCopyBufferToImage(frame.cmd, slot.upload.buffer, texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            imageBarrier(frame.cmd, texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

            std::vector<uint8_t>().swap(texture->pending);
            offset += bytes;
            textureUploadBytes += bytes;
            ++textureUploads;
        }
        // Submission performs the host to device domain operation for the flushed writes.
        slot.upload.flush();
        vertexUploadBytes += vertexBytes;
    }

    void recordReadback(const vkwsi::Frame& frame, Slot& slot)
    {
        if (!hasUserDraw || captureConfig.path.empty() || captureQueued || uiFrames < captureConfig.target) return;
        const bool bgra = frame.format == VK_FORMAT_B8G8R8A8_UNORM || frame.format == VK_FORMAT_B8G8R8A8_SRGB;
        const bool rgba = frame.format == VK_FORMAT_R8G8B8A8_UNORM || frame.format == VK_FORMAT_R8G8B8A8_SRGB;
        if (!bgra && !rgba) throw std::runtime_error("Vulkan UI readback requires an RGBA8 or BGRA8 swapchain");

        const VkDeviceSize bytes = static_cast<VkDeviceSize>(frame.extent.width) * frame.extent.height * 4;
        slot.readback.ensure(memory, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);

        imageBarrier(frame.cmd, frame.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = colorLayers;
        copy.imageExtent = {frame.extent.width, frame.extent.height, 1};
        vkCmdCopyImageToBuffer(frame.cmd, frame.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, slot.readback.buffer, 1, &copy);
        imageBarrier(frame.cmd, frame.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

        VkBufferMemoryBarrier2 host{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
        host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        host.buffer = slot.readback.buffer;
        host.size = VK_WHOLE_SIZE;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.bufferMemoryBarrierCount = 1;
        dependency.pBufferMemoryBarriers = &host;
        vkCmdPipelineBarrier2(frame.cmd, &dependency);
        slot.capture = Readback{frame.extent, bgra, false, uiFrames};
    }

    void finishReadback(Slot& slot, uint32_t slotIndex)
    {
        if (!slot.capture) return;
        const auto capture = *slot.capture;
        slot.capture.reset();
        if (!capture.presented) return;
        slot.readback.invalidate();

        const size_t count = static_cast<size_t>(capture.extent.width) * capture.extent.height;
        std::vector<uint8_t> rgb(count * 3);
        uint64_t nonuniform = 0;
        uint64_t digest = 14695981039346656037ull;
        for (size_t i = 0; i < count; ++i)
        {
            const uint8_t* pixel = slot.readback.mapped + 4 * i;
            uint8_t* destination = rgb.data() + 3 * i;
            destination[0] = pixel[capture.bgra ? 2 : 0];
            destination[1] = pixel[1];
            destination[2] = pixel[capture.bgra ? 0 : 2];
            if (std::memcmp(destination, rgb.data(), 3) != 0) ++nonuniform;
            for (size_t channel = 0; channel < 3; ++channel)
            {
                digest ^= destination[channel];
                digest *= 1099511628211ull;
            }
        }

        // "x" mode guarantees an existing file cannot be replaced even after the initial check.
        FILE* raw = nullptr;
        if (_wfopen_s(&raw, captureConfig.path.c_str(), L"wbx"))
            throw std::runtime_error("could not create the exclusive Vulkan UI readback file");
        const int header = std::fprintf(raw, "P6\n%u %u\n255\n", capture.extent.width, capture.extent.height);
        const size_t written = std::fwrite(rgb.data(), 1, rgb.size(), raw);
        const int closed = std::fclose(raw);
        if (header < 0 || written != rgb.size() || closed != 0)
            throw std::runtime_error("could not write the Vulkan UI readback file");

        captureWritten = true;
        if (log) log("R5VK game UI capture frame=%llu slot=%u extent=%ux%u rgbFnv1a64=%016llx nonuniformPixels=%llu",
            capture.uiIndex, slotIndex, capture.extent.width, capture.extent.height, digest, nonuniform);
    }

    void record(const vkwsi::Frame& frame)
    {
        Slot& slot = *active;
        const VkPipeline drawPipeline = batches.empty() ? VK_NULL_HANDLE : pipeline.get(frame.format);
        slot.prepareDescriptors(pipeline.descriptorLayout, pipeline.sampler);
        descriptorWrites += slot.textures.size();
        recordUpload(frame, slot);

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = frame.view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color.float32[3] = 1.0f;

        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = frame.extent;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        vkCmdBeginRendering(frame.cmd, &rendering);
        if (drawPipeline)
        {
            const auto width = static_cast<float>(frame.extent.width);
            const auto height = static_cast<float>(frame.extent.height);
            const VkViewport viewport{0.0f, 0.0f, width, height, 0.0f, 1.0f};
            const float scale[] = {2.0f / width, 2.0f / height};
            constexpr VkDeviceSize offset = 0;
            vkCmdBindPipeline(frame.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, drawPipeline);
            vkCmdSetViewport(frame.cmd, 0, 1, &viewport);
            vkCmdPushConstants(frame.cmd, pipeline.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(scale), scale);
            vkCmdBindVertexBuffers(frame.cmd, 0, 1, &slot.upload.buffer, &offset);
            for (const Batch& batch : batches)
            {
                vkCmdSetScissor(frame.cmd, 0, 1, &batch.scissor);
                vkCmdBindDescriptorSets(frame.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout, textureSet, 1,
                    &slot.sets[batch.descriptor], 0, nullptr);
                vkCmdDraw(frame.cmd, batch.count, 1, batch.first, 0);
            }
        }
        vkCmdEndRendering(frame.cmd);

        drawBatches += batches.size();
        drawnVertices += vertices.size();
        if (hasUserDraw) ++uiFrames;
        recordReadback(frame, slot);
        active = nullptr;
    }

    void onSubmitted(VkResult result, const vkwsi::Frame& frame)
    {
        Slot& slot = slots[frame.slot];
        slot.submitted = true;
        const auto outstanding = static_cast<uint32_t>(std::count_if(slots.begin(), slots.end(),
            [](const Slot& candidate) { return candidate.submitted; }));
        peakSlots = std::max(peakSlots, outstanding);

        if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
        {
            if (slot.capture)
            {
                slot.capture->presented = true;
                captureQueued = true;
            }
            if (hasUserDraw && !uiPresented++)
            {
                if (log) log("R5VK game first UI present batches=%zu vertices=%zu descriptors=%zu slot=%u",
                    batches.size(), vertices.size(), slot.textures.size(), frame.slot);
            }
        }
    }

    bool shutdown()
    {
        uint64_t slotBytes = 0;
        for (uint32_t i = 0; i < slots.size(); ++i)
        {
            Slot& slot = slots[i];
            finishReadback(slot, i);
            slotBytes += slot.upload.capacity;
            if (slot.pool)
            {
                vkDestroyDescriptorPool(device, slot.pool, nullptr);
                slot.pool = VK_NULL_HANDLE;
            }
            slot.textures.clear();
        }
        const auto liveHandles = std::count_if(entries.begin(), entries.end(), [](const TextureEntry& entry) { return !!entry.image; });
        entries.clear();
        const bool retired = probeRetiredImage.expired();
        if (log)
            log("R5VK game UI teardown uiFrames=%llu uiPresented=%llu batches=%llu vertices=%llu clipped=%llu descriptors=%llu "
                "textureUploads=%llu textureUploadBytes=%llu vertexUploadBytes=%llu peakFrameUploadBytes=%llu slotUploadCapacity=%llu "
                "texturesCreated=%llu texturesDestroyed=%llu handlesReleased=%llu handlesAtShutdown=%zu liveTextureBytes=%llu "
                "peakTextureBytes=%llu slotsOutstandingHighWater=%u fenceProtectedReuses=%llu staleRejected=%llu earlyReuseRejected=%llu "
                "controlTextureRetired=%u captureWritten=%u",
                uiFrames, uiPresented, drawBatches, drawnVertices, clippedBatches, descriptorWrites, textureUploads,
                textureUploadBytes, vertexUploadBytes, peakUploadBytes, slotBytes, textureStats.created, textureStats.destroyed,
                textureStats.released, static_cast<size_t>(liveHandles), textureStats.liveBytes, textureStats.peakBytes, peakSlots,
                slotReuses, staleRejected, earlyReuseRejected, retired ? 1u : 0u, captureWritten ? 1u : 0u);
        const bool controlsDone = !controlsArmed && retired;
        const bool readbackDone = captureConfig.path.empty() || captureWritten;
        if (!controlsDone && log) log("! R5VK game lifetime controls did not finish");
        if (!readbackDone && log) log("! R5VK game UI readback target was not presented");
        return controlsDone && readbackDone && textureStats.created == textureStats.destroyed && textureStats.liveBytes == 0;
    }

    VkDevice device;
    vk_game::Log log;
    VkPhysicalDeviceMemoryProperties memory{};
    uint32_t maxImageSize = 0;
    TextureStats textureStats;
    Pipeline pipeline;
    std::array<Slot, Ui::slotCount> slots;
    CaptureRequest captureConfig;
    std::vector<TextureEntry> entries;
    std::vector<uint32_t> freeEntries;
    std::vector<vk_game::Vertex> vertices;
    std::vector<Batch> batches;
    std::unordered_map<const Image*, uint32_t> descriptors;
    Slot* active = nullptr;
    VkExtent2D extent{};
    bool hasUserDraw = false;
    bool captureQueued = false;
    bool captureWritten = false;
    bool controlsArmed = false;
    static constexpr uint8_t probePixels[] = {255, 0, 0, 255};
    std::weak_ptr<Image> probeRetiredImage;
    uint64_t uiFrames = 0, uiPresented = 0, drawBatches = 0, drawnVertices = 0, clippedBatches = 0;
    uint64_t descriptorWrites = 0, textureUploads = 0, textureUploadBytes = 0, vertexUploadBytes = 0, peakUploadBytes = 0;
    uint64_t slotReuses = 0, staleRejected = 0, earlyReuseRejected = 0;
    uint32_t peakSlots = 0;
};

Ui::Ui(VkPhysicalDevice physical, VkDevice device, vk_game::Log log) : state_(std::make_unique<State>(physical, device, log)) {}
Ui::~Ui() = default;
bool Ui::readbackRequested() const { return !state_->captureConfig.path.empty(); }
void Ui::begin(const vkwsi::Frame& frame) { state_->begin(frame); }
void Ui::record(const vkwsi::Frame& frame) { state_->record(frame); }
void Ui::submitted(VkResult presentResult, const vkwsi::Frame& frame) { state_->onSubmitted(presentResult, frame); }
vk_game::Texture Ui::texture(const uint8_t* pixels, uint32_t width, uint32_t height) { return state_->texture(pixels, width, height); }
void Ui::release(vk_game::Texture handle) { state_->release(handle); }
bool Ui::draw(vk_game::Texture handle, const vk_game::Vertex* vertices, uint32_t count, const vk_game::Rect* clip)
{
    return state_->draw(handle, vertices, count, clip, true);
}
bool Ui::controls() { return state_->controls(); }
bool Ui::shutdown() { return state_->shutdown(); }
}
