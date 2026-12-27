// N6.3 flat UI display pass by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 reticle Bresenham line rasterization option by Gemini 4 Hydrogen (Medium), December 2026.
#include "flat.h"

#include "buffers.h"
#include "game_flat_spv.h"
#include "ui.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kTextureFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkImageSubresourceRange kColorRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
constexpr VkImageSubresourceLayers kColorLayers{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
constexpr uint32_t kTextureSet = 0;
constexpr uint32_t kTextureBinding = 0;
constexpr size_t kMaxRetainedCacheBytes = 128ull * 1024ull * 1024ull;
constexpr size_t kMaxRetainedCacheEntries = 512;
static_assert(Ui::slotCount == 2, "Vulkan Flat UI pass requires Ui::slotCount == 2");

struct PushConstants
{
    float invSize[2];
    uint32_t role;
    uint32_t pad;
};

static_assert(sizeof(level_ui::Vertex) == 20 && std::endian::native == std::endian::little);
static_assert(sizeof(PushConstants) == 16);

bool isSupportedSwapFormat(VkFormat format) noexcept
{
    return format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_R8G8B8A8_UNORM;
}

void imageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
    VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = kColorRange;

    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

void bufferHostReadBarrier(VkCommandBuffer cmd, VkBuffer buffer)
{
    VkBufferMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = buffer;
    barrier.size = VK_WHOLE_SIZE;

    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

void copySwapchainToBuffer(VkCommandBuffer cmd, VkImage image, VkExtent2D extent, VkBuffer dstBuffer,
    VkPipelineStageFlags2 restoreStage, VkAccessFlags2 restoreAccess)
{
    imageBarrier(cmd, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);

    VkBufferImageCopy copy{};
    copy.imageSubresource = kColorLayers;
    copy.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dstBuffer, 1, &copy);

    imageBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
        restoreStage, restoreAccess);

    bufferHostReadBarrier(cmd, dstBuffer);
}

void clearOpaqueBlack(VkCommandBuffer cmd, VkImageView view, VkExtent2D extent)
{
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color.float32[0] = 0.0f;
    color.clearValue.color.float32[1] = 0.0f;
    color.clearValue.color.float32[2] = 0.0f;
    color.clearValue.color.float32[3] = 1.0f;

    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(cmd, &rendering);
    vkCmdEndRendering(cmd);
}

void convertToCanonicalRgba(const uint8_t* src, VkFormat format, VkExtent2D extent, std::vector<uint8_t>& out)
{
    const size_t pixelCount = static_cast<size_t>(extent.width) * extent.height;
    const size_t byteCount = pixelCount * 4;
    out.resize(byteCount);
    if (format == VK_FORMAT_R8G8B8A8_UNORM)
    {
        std::memcpy(out.data(), src, byteCount);
        return;
    }
    for (size_t i = 0; i < pixelCount; ++i)
    {
        const uint8_t* s = src + i * 4;
        uint8_t* d = out.data() + i * 4;
        d[0] = s[2];
        d[1] = s[1];
        d[2] = s[0];
        d[3] = s[3];
    }
}

void feedDrawReceipt(uint64_t& digestState, uint32_t ordinal, const level_ui::Draw& d)
{
    const bool reticle = d.role == level_ui::Role::Reticle;
    const uint64_t nameHash = reticle ? 0ull : level_ui::hashBytes(d.name.data(), d.name.size());
    const level_ui::Image* image = reticle ? nullptr : d.image.get();
    const uint64_t imageHash = image ? image->hash : 0ull;

    level_ui::detail::fnvU32(digestState, ordinal);
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(d.role));
    level_ui::detail::fnvU32(digestState, d.shadow ? 1u : 0u);
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(d.clip[0]));
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(d.clip[1]));
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(d.clip[2]));
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(d.clip[3]));
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(nameHash & 0xFFFFFFFFull));
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(nameHash >> 32));
    level_ui::detail::fnvU32(digestState, image ? image->width : 0u);
    level_ui::detail::fnvU32(digestState, image ? image->height : 0u);
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(imageHash & 0xFFFFFFFFull));
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(imageHash >> 32));
    level_ui::detail::fnvU32(digestState, static_cast<uint32_t>(d.vertices.size()));
    for (const level_ui::Vertex& v : d.vertices)
    {
        level_ui::detail::fnvU32(digestState, level_ui::detail::floatBits(v.x));
        level_ui::detail::fnvU32(digestState, level_ui::detail::floatBits(v.y));
        level_ui::detail::fnvU32(digestState, v.color);
        level_ui::detail::fnvU32(digestState, level_ui::detail::floatBits(v.u));
        level_ui::detail::fnvU32(digestState, level_ui::detail::floatBits(v.v));
    }
}

struct Pipeline
{
    Pipeline(VkDevice device, bool bresenhamLines, bool anisotropy)
        : device(device), bresenhamLines(bresenhamLines), anisotropy(anisotropy) {}
    ~Pipeline()
    {
        for (const auto& entry : pipelines)
            vkDestroyPipeline(device, entry.second, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (descriptorLayout) vkDestroyDescriptorSetLayout(device, descriptorLayout, nullptr);
        if (sampler) vkDestroySampler(device, sampler, nullptr);
    }
    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;

    void create()
    {
        VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.minLod = 0.0f;
        samplerInfo.maxLod = 0.0f;
        // R4 draws the UI with anisotropy 16 (its second sampler set). That set's
        // bias -3 has nothing to select here: these images have one level.
        samplerInfo.anisotropyEnable = level_ui::samplerAnisotropy(anisotropy).enable ? VK_TRUE : VK_FALSE;
        samplerInfo.maxAnisotropy = level_ui::samplerAnisotropy(anisotropy).max;
        require(vkCreateSampler(device, &samplerInfo, nullptr, &sampler), "vkCreateSampler(Flat)");

        VkDescriptorSetLayoutBinding binding{kTextureBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
            VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo descriptorInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        descriptorInfo.bindingCount = 1;
        descriptorInfo.pBindings = &binding;
        require(vkCreateDescriptorSetLayout(device, &descriptorInfo, nullptr, &descriptorLayout),
            "vkCreateDescriptorSetLayout(Flat)");

        VkPushConstantRange pushRange{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PushConstants)};
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &descriptorLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &pushRange;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "vkCreatePipelineLayout(Flat)");
    }

    VkPipeline get(VkFormat format, bool lineList)
    {
        const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(format)) << 1) | (lineList ? 1ull : 0ull);
        auto [entry, added] = pipelines.try_emplace(key, VK_NULL_HANDLE);
        if (!added) return entry->second;

        struct Shader
        {
            VkDevice device;
    bool bresenhamLines = false;
            VkShaderModule module = VK_NULL_HANDLE;
            ~Shader() { if (module) vkDestroyShaderModule(device, module, nullptr); }
            void create(const uint32_t* words, size_t bytes)
            {
                VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
                info.codeSize = bytes;
                info.pCode = words;
                require(vkCreateShaderModule(device, &info, nullptr, &module), "vkCreateShaderModule(Flat)");
            }
        };
        Shader vertex{device}, fragment{device};
        vertex.create(flat_spv::vertex, sizeof(flat_spv::vertex));
        fragment.create(flat_spv::fragment, sizeof(flat_spv::fragment));
        VkPipelineShaderStageCreateInfo stages[] = {
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex.module, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragment.module, "main", nullptr},
        };

        const VkVertexInputBindingDescription stream{0, sizeof(level_ui::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(level_ui::Vertex, x))},
            {1, 0, VK_FORMAT_R8G8B8A8_UNORM, static_cast<uint32_t>(offsetof(level_ui::Vertex, color))},
            {2, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(level_ui::Vertex, u))},
        };
        VkPipelineVertexInputStateCreateInfo inputs{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        inputs.vertexBindingDescriptionCount = 1;
        inputs.pVertexBindingDescriptions = &stream;
        inputs.vertexAttributeDescriptionCount = static_cast<uint32_t>(std::size(attributes));
        inputs.pVertexAttributeDescriptions = attributes;

        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = lineList ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;

        VkPipelineRasterizationLineStateCreateInfoEXT lineState{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO_EXT};
        lineState.lineRasterizationMode = VK_LINE_RASTERIZATION_MODE_BRESENHAM_EXT;
        lineState.stippledLineEnable = VK_FALSE;

        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        if (lineList && bresenhamLines)
            raster.pNext = &lineState;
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

        const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = static_cast<uint32_t>(std::size(dynamicStates));
        dynamic.pDynamicStates = dynamicStates;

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
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &entry->second),
            "vkCreateGraphicsPipelines(Flat)");
        return entry->second;
    }

    VkDevice device;
    bool anisotropy = false;
    bool bresenhamLines = false;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::unordered_map<uint64_t, VkPipeline> pipelines;
};

struct GpuImage
{
    explicit GpuImage(VkDevice device) : device(device) {}
    ~GpuImage()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
    GpuImage(const GpuImage&) = delete;
    GpuImage& operator=(const GpuImage&) = delete;

    void create(const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D dimensions)
    {
        extent = dimensions;
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = kTextureFormat;
        info.extent = {extent.width, extent.height, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        require(vkCreateImage(device, &info, nullptr, &image), "vkCreateImage(Flat texture)");

        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, image, &requirements);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = requirements.size;
        alloc.memoryTypeIndex = memoryType(properties, requirements.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &alloc, nullptr, &memory), "vkAllocateMemory(Flat texture)");
        require(vkBindImageMemory(device, image, memory, 0), "vkBindImageMemory(Flat texture)");

        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = kTextureFormat;
        viewInfo.subresourceRange = kColorRange;
        require(vkCreateImageView(device, &viewInfo, nullptr, &view), "vkCreateImageView(Flat texture)");
    }

    VkDevice device;
    bool bresenhamLines = false;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkExtent2D extent{};
    bool uploaded = false;
};

struct SampleState
{
    uint64_t serial = 0;
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;
};

struct Slot
{
    explicit Slot(VkDevice device) : device(device), upload(device), beforeReadback(device), afterReadback(device) {}
    ~Slot()
    {
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
    }
    Slot(const Slot&) = delete;
    Slot& operator=(const Slot&) = delete;

    void prepareDescriptors(VkDescriptorSetLayout descriptorLayout, VkSampler sampler,
        const std::vector<std::shared_ptr<GpuImage>>& images)
    {
        if (pool) require(vkResetDescriptorPool(device, pool, 0), "vkResetDescriptorPool(Flat slot)");
        sets.clear();
        if (images.empty()) return;

        const uint32_t count = static_cast<uint32_t>(images.size());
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
            require(vkCreateDescriptorPool(device, &info, nullptr, &pool), "vkCreateDescriptorPool(Flat slot)");
            descriptorCapacity = capacity;
        }

        const std::vector<VkDescriptorSetLayout> layouts(count, descriptorLayout);
        sets.resize(count);
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = pool;
        alloc.descriptorSetCount = count;
        alloc.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &alloc, sets.data()), "vkAllocateDescriptorSets(Flat slot)");

        std::vector<VkDescriptorImageInfo> imageInfos(count);
        std::vector<VkWriteDescriptorSet> writes(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            imageInfos[i] = {sampler, images[i]->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, sets[i], kTextureBinding, 0, 1,
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &imageInfos[i], nullptr, nullptr};
        }
        vkUpdateDescriptorSets(device, count, writes.data(), 0, nullptr);
    }

    VkDevice device;
    bool bresenhamLines = false;
    MappedBuffer upload;
    MappedBuffer beforeReadback;
    MappedBuffer afterReadback;
    std::optional<uint64_t> lastSerial;
    std::optional<SampleState> pendingSample;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    uint32_t descriptorCapacity = 0;
    std::vector<std::shared_ptr<GpuImage>> retainedImages;
    std::vector<VkDescriptorSet> sets;
};

struct CacheEntry
{
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t hash = 0;
    std::weak_ptr<const level_ui::Image> weakSource;
    std::vector<uint8_t> cpuBytes;
    std::shared_ptr<GpuImage> gpu;
    uint64_t lastUsedSerial = 0;
};

struct PendingUpload
{
    std::shared_ptr<GpuImage> gpu;
    const uint8_t* pixels = nullptr;
    size_t bytes = 0;
};

struct PreparedDraw
{
    uint32_t firstVertex = 0;
    uint32_t vertexCount = 0;
    uint32_t descriptorIndex = 0;
    bool lineList = false;
};
} // namespace

struct Flat::State
{
    State(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, bool bresenhamLines, bool anisotropy)
        : device(device), log(log), pipeline(device, bresenhamLines, anisotropy),
          slots{{Slot(device), Slot(device)}}
    {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        maxImageSize = properties.limits.maxImageDimension2D;
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);

        VkFormatProperties formatProps{};
        vkGetPhysicalDeviceFormatProperties(physical, kTextureFormat, &formatProps);
        constexpr auto features = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
            VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if ((formatProps.optimalTilingFeatures & features) != features)
            throw std::runtime_error("Vulkan Flat UI RGBA8 textures require sampled, linear-filtered, transfer-destination support");

        pipeline.create();

        whiteDummy = std::make_shared<GpuImage>(device);
        whiteDummy->create(memory, {1, 1});
    }

    std::shared_ptr<GpuImage> acquireTexture(const std::shared_ptr<const level_ui::Image>& src, uint64_t serial)
    {
        const auto [beginIt, endIt] = cacheByHash.equal_range(src->hash);
        for (auto it = beginIt; it != endIt; ++it)
        {
            auto listIt = it->second;
            CacheEntry& entry = *listIt;
            if (entry.width != src->width || entry.height != src->height)
                continue;

            bool match = false;
            if (const auto locked = entry.weakSource.lock(); locked && locked.get() == src.get())
            {
                match = true;
            }
            else if (entry.cpuBytes.size() == src->rgba.size() &&
                std::memcmp(entry.cpuBytes.data(), src->rgba.data(), entry.cpuBytes.size()) == 0)
            {
                match = true;
            }

            if (match)
            {
                entry.weakSource = src;
                entry.lastUsedSerial = serial;
                cacheLru.splice(cacheLru.begin(), cacheLru, listIt);
                return entry.gpu;
            }
        }

        if (src->width > maxImageSize || src->height > maxImageSize)
            throw std::runtime_error("Vulkan Flat UI texture exceeds maxImageDimension2D");

        auto gpu = std::make_shared<GpuImage>(device);
        gpu->create(memory, {src->width, src->height});

        if (src->rgba.size() <= kMaxRetainedCacheBytes)
        {
            CacheEntry entry;
            entry.width = src->width;
            entry.height = src->height;
            entry.hash = src->hash;
            entry.weakSource = src;
            entry.cpuBytes = src->rgba;
            entry.gpu = gpu;
            entry.lastUsedSerial = serial;

            cacheLru.push_front(std::move(entry));
            const auto insertedIt = cacheLru.begin();
            cacheByHash.emplace(src->hash, insertedIt);
            retainedCacheBytes += src->rgba.size();
            evictCache(serial);
        }
        return gpu;
    }

    void evictCache(std::optional<uint64_t> preserveSerial)
    {
        while ((retainedCacheBytes > kMaxRetainedCacheBytes || cacheLru.size() > kMaxRetainedCacheEntries) &&
            !cacheLru.empty())
        {
            auto backIt = std::prev(cacheLru.end());
            if (preserveSerial && backIt->lastUsedSerial == *preserveSerial)
                break;

            const auto [beginIt, endIt] = cacheByHash.equal_range(backIt->hash);
            for (auto it = beginIt; it != endIt; ++it)
            {
                if (it->second == backIt)
                {
                    cacheByHash.erase(it);
                    break;
                }
            }
            retainedCacheBytes -= backIt->cpuBytes.size();
            cacheLru.erase(backIt);
        }
    }

    void record(const vkwsi::Frame& frame, const level_ui::Frame& ui, level_ui::Result& result)
    {
        if (!isSupportedSwapFormat(frame.format))
            throw std::runtime_error("Vulkan Flat UI requires B8G8R8A8_UNORM or R8G8B8A8_UNORM swapchain");
        if (frame.cmd == VK_NULL_HANDLE || frame.image == VK_NULL_HANDLE || frame.view == VK_NULL_HANDLE ||
            frame.extent.width == 0 || frame.extent.height == 0)
            throw std::runtime_error("Vulkan Flat UI received an invalid presenter frame");
        if (frame.extent.width != ui.width || frame.extent.height != ui.height)
            throw std::runtime_error("Vulkan Flat UI frame extent mismatch");
        if (frame.slot >= slots.size())
            throw std::runtime_error("Vulkan Flat UI frame slot out of range");
        if (frame.slot != frame.serial % Ui::slotCount)
            throw std::runtime_error("Vulkan Flat UI frame slot/serial mismatch");
        if (!level_ui::validate(ui))
            throw std::runtime_error("Vulkan Flat UI frame failed validation");

        Slot& slot = slots[frame.slot];
        if (slot.pendingSample)
            throw std::runtime_error("Vulkan Flat UI slot reused before pending sample was drained");
        if (slot.lastSerial && frame.serial <= *slot.lastSerial)
            throw std::runtime_error("Vulkan Flat UI frame slot reused before serial advance");
        if (lastAnySerial && frame.serial <= *lastAnySerial)
            throw std::runtime_error("Vulkan Flat UI frame serial is not strictly monotonic");

        slot.lastSerial = frame.serial;
        lastAnySerial = frame.serial;
        slot.retainedImages.clear();

        result = level_ui::Result{};

        std::vector<std::shared_ptr<GpuImage>> uniqueImages;
        std::unordered_map<const GpuImage*, uint32_t> descriptorMap;
        std::vector<PendingUpload> pendingUploads;
        std::unordered_map<const GpuImage*, bool> queuedUpload;
        std::vector<PreparedDraw> preparedDraws;
        preparedDraws.reserve(ui.draws.size());

        static constexpr uint8_t kWhiteDummyPixel[4] = {255, 255, 255, 255};
        auto registerImage = [&](const std::shared_ptr<GpuImage>& gpu, const uint8_t* pixels, size_t bytes) -> uint32_t
        {
            const auto [it, inserted] = descriptorMap.try_emplace(gpu.get(), static_cast<uint32_t>(uniqueImages.size()));
            if (inserted)
                uniqueImages.push_back(gpu);
            if (!gpu->uploaded && !queuedUpload[gpu.get()])
            {
                queuedUpload[gpu.get()] = true;
                pendingUploads.push_back({gpu, pixels, bytes});
            }
            return it->second;
        };

        uint64_t totalVertices = 0;
        try
        {
            for (const level_ui::Draw& d : ui.draws)
            {
                const bool lineList = d.role == level_ui::Role::Reticle;
                uint32_t descriptorIndex = 0;
                if (lineList)
                {
                    descriptorIndex = registerImage(whiteDummy, kWhiteDummyPixel, sizeof(kWhiteDummyPixel));
                }
                else
                {
                    const auto gpu = acquireTexture(d.image, frame.serial);
                    descriptorIndex = registerImage(gpu, d.image->rgba.data(), d.image->rgba.size());
                }

                const uint32_t firstVertex = static_cast<uint32_t>(totalVertices);
                const uint32_t vertexCount = static_cast<uint32_t>(d.vertices.size());
                totalVertices += vertexCount;
                preparedDraws.push_back({firstVertex, vertexCount, descriptorIndex, lineList});
            }

            slot.prepareDescriptors(pipeline.descriptorLayout, pipeline.sampler, uniqueImages);
        }
        catch (...)
        {
            evictCache(std::nullopt);
            throw;
        }
        slot.retainedImages = std::move(uniqueImages);
        evictCache(std::nullopt);

        VkDeviceSize totalUploadBytes = totalVertices * sizeof(level_ui::Vertex);
        for (const PendingUpload& pending : pendingUploads)
            totalUploadBytes += pending.bytes;

        if (totalUploadBytes > 0)
        {
            slot.upload.ensure(memory, totalUploadBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
            VkDeviceSize offset = 0;
            for (const level_ui::Draw& d : ui.draws)
            {
                const size_t bytes = d.vertices.size() * sizeof(level_ui::Vertex);
                std::memcpy(slot.upload.mapped + offset, d.vertices.data(), bytes);
                offset += bytes;
            }
            for (const PendingUpload& pending : pendingUploads)
            {
                std::memcpy(slot.upload.mapped + offset, pending.pixels, pending.bytes);
                imageBarrier(frame.cmd, pending.gpu->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

                VkBufferImageCopy copy{};
                copy.bufferOffset = offset;
                copy.imageSubresource = kColorLayers;
                copy.imageExtent = {pending.gpu->extent.width, pending.gpu->extent.height, 1};
                vkCmdCopyBufferToImage(frame.cmd, slot.upload.buffer, pending.gpu->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

                imageBarrier(frame.cmd, pending.gpu->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

                pending.gpu->uploaded = true;
                offset += pending.bytes;
            }
            slot.upload.flush();
        }

        if (ui.sample)
        {
            const VkDeviceSize readbackBytes = static_cast<VkDeviceSize>(frame.extent.width) * frame.extent.height * 4;
            slot.beforeReadback.ensure(memory, readbackBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
            slot.afterReadback.ensure(memory, readbackBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);

            if (ui.menu)
            {
                imageBarrier(frame.cmd, frame.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                clearOpaqueBlack(frame.cmd, frame.view, frame.extent);
            }

            copySwapchainToBuffer(frame.cmd, frame.image, frame.extent, slot.beforeReadback.buffer,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        }
        else
        {
            imageBarrier(frame.cmd, frame.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        }

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = frame.view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = (ui.menu && !ui.sample) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color.float32[0] = 0.0f;
        color.clearValue.color.float32[1] = 0.0f;
        color.clearValue.color.float32[2] = 0.0f;
        color.clearValue.color.float32[3] = 1.0f;

        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = frame.extent;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        vkCmdBeginRendering(frame.cmd, &rendering);

        uint64_t digestState = level_ui::detail::kFnvOffsetBasis;
        if (!preparedDraws.empty())
        {
            const float width = static_cast<float>(frame.extent.width);
            const float height = static_cast<float>(frame.extent.height);
            const VkViewport viewport{0.0f, height, width, -height, 0.0f, 1.0f};
            vkCmdSetViewport(frame.cmd, 0, 1, &viewport);

            constexpr VkDeviceSize vbOffset = 0;
            vkCmdBindVertexBuffers(frame.cmd, 0, 1, &slot.upload.buffer, &vbOffset);

            const float invW = 1.0f / width;
            const float invH = 1.0f / height;
            std::optional<bool> boundLineList;

            for (size_t i = 0; i < preparedDraws.size(); ++i)
            {
                const PreparedDraw& p = preparedDraws[i];
                const level_ui::Draw& d = ui.draws[i];

                if (!boundLineList || *boundLineList != p.lineList)
                {
                    vkCmdBindPipeline(frame.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.get(frame.format, p.lineList));
                    boundLineList = p.lineList;
                }

                const VkRect2D scissor{
                    {d.clip[0], d.clip[1]},
                    {static_cast<uint32_t>(d.clip[2] - d.clip[0]), static_cast<uint32_t>(d.clip[3] - d.clip[1])}};
                vkCmdSetScissor(frame.cmd, 0, 1, &scissor);

                const PushConstants pc{{invW, invH}, static_cast<uint32_t>(d.role), 0u};
                vkCmdPushConstants(frame.cmd, pipeline.layout,
                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);

                vkCmdBindDescriptorSets(frame.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout,
                    kTextureSet, 1, &slot.sets[p.descriptorIndex], 0, nullptr);

                vkCmdDraw(frame.cmd, p.vertexCount, 1, p.firstVertex, 0);
                feedDrawReceipt(digestState, result.issued, d);
                ++result.issued;
            }
        }

        vkCmdEndRendering(frame.cmd);
        result.digest = digestState;

        if (ui.sample)
        {
            copySwapchainToBuffer(frame.cmd, frame.image, frame.extent, slot.afterReadback.buffer,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            slot.pendingSample = SampleState{frame.serial, frame.extent, frame.format};
        }
    }

    void finishAfterWait(const vkwsi::Frame& frame, level_ui::Result& result)
    {
        if (frame.slot >= slots.size())
            throw std::runtime_error("Vulkan Flat UI finishAfterWait slot out of range");
        if (frame.slot != frame.serial % Ui::slotCount)
            throw std::runtime_error("Vulkan Flat UI finishAfterWait slot/serial mismatch");

        Slot& slot = slots[frame.slot];
        if (!slot.pendingSample || slot.pendingSample->serial != frame.serial)
            throw std::runtime_error("Vulkan Flat UI finishAfterWait slot/serial mismatch");
        if (slot.pendingSample->extent.width != frame.extent.width ||
            slot.pendingSample->extent.height != frame.extent.height ||
            slot.pendingSample->format != frame.format)
            throw std::runtime_error("Vulkan Flat UI finishAfterWait frame metadata mismatch");

        const SampleState sample = *slot.pendingSample;

        slot.beforeReadback.invalidate();
        slot.afterReadback.invalidate();
        convertToCanonicalRgba(slot.beforeReadback.mapped, sample.format, sample.extent, result.before);
        convertToCanonicalRgba(slot.afterReadback.mapped, sample.format, sample.extent, result.after);
        slot.pendingSample.reset();
    }

    VkDevice device;
    bool bresenhamLines = false;
    vk_game::Log log;
    VkPhysicalDeviceMemoryProperties memory{};
    uint32_t maxImageSize = 0;
    Pipeline pipeline;
    std::array<Slot, Ui::slotCount> slots;
    std::optional<uint64_t> lastAnySerial;
    std::shared_ptr<GpuImage> whiteDummy;
    std::list<CacheEntry> cacheLru;
    std::unordered_multimap<uint64_t, std::list<CacheEntry>::iterator> cacheByHash;
    size_t retainedCacheBytes = 0;
};

Flat::Flat(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, bool bresenhamLines, bool anisotropy)
    : state_(std::make_unique<State>(physical, device, log, bresenhamLines, anisotropy)) {}

Flat::~Flat() = default;

void Flat::record(const vkwsi::Frame& frame, const level_ui::Frame& ui, level_ui::Result& result)
{
    state_->record(frame, ui, result);
}

void Flat::finishAfterWait(const vkwsi::Frame& frame, level_ui::Result& result)
{
    state_->finishAfterWait(frame, result);
}
} // namespace gamevk
