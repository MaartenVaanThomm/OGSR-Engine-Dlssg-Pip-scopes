// GPT-6.3 Astra (Codex). Native indexed level diagnostic. One graphics queue.
// Test label hook (OGSR_VK_TEST_LABEL) by glm-5.3-flash (Z.ai, T3 Code sub-agent), 13 December 2026.
// N4.2 unlit surface display by Amazon Ergo 1.0 (Bedrock US), December 2026.
#include "world.h"
#include "ui.h"
#include "buffers.h"
#include "game_world_spv.h"
#include "game_surface_spv.h"
#include "textures.h"
#include "level_surface.h"
#include "level_view.h"
#if defined(OGSR_VK_TEST_LABEL)
#include "test_label.h"
#endif
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat idFormat = VK_FORMAT_R32_UINT;
constexpr VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
constexpr uint32_t surfaceStride = 32;
constexpr uint32_t maxSurfaceBindings = 65536;
struct Constants { float vp[16]; uint32_t visual, material; };
struct SurfaceConstants
{
    float vp[16];
    uint32_t visual;
    uint32_t material;
    uint32_t kind;
    float scale;
    float alphaRef;
};
static_assert(sizeof(Constants) == 72 && sizeof(level_view::Draw) == 40);
static_assert(sizeof(SurfaceConstants) == 84, "N4.2 push constants are exactly 84 bytes");
static_assert(offsetof(SurfaceConstants, vp) == 0);
static_assert(offsetof(SurfaceConstants, visual) == 64);
static_assert(offsetof(SurfaceConstants, material) == 68);
static_assert(offsetof(SurfaceConstants, kind) == 72);
static_assert(offsetof(SurfaceConstants, scale) == 76);
static_assert(offsetof(SurfaceConstants, alphaRef) == 80);

bool validUvOffset(uint32_t offset)
{
    return offset == 0 || offset == 24 || offset == 28;
}

bool validSurfaceBinding(const level_surface::Binding& binding, uint32_t textureCount)
{
    const uint32_t kind = static_cast<uint32_t>(binding.kind);
    if (kind > static_cast<uint32_t>(level_surface::Kind::Cutout))
        return false;
    if (!std::isfinite(binding.scale) || binding.scale <= 0.f)
        return false;
    if (!std::isfinite(binding.alphaRef) || binding.alphaRef < 0.f || binding.alphaRef > 1.f)
        return false;
    for (uint32_t id : binding.images)
        if (id >= textureCount) return false;
    return true;
}

void check(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

struct Target
{
    VkDevice device{};
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    VkImageAspectFlags aspect{};
    VkImageLayout layout{};

    ~Target()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }

    void create(VkDevice dev, const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D extent, VkFormat format)
    {
        device = dev;
        const bool depth = format == depthFormat;
        aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        layout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {extent.width, extent.height, 1};
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
            (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        require(vkCreateImage(device, &ci, nullptr, &image), "create world target");
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(device, image, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = memoryType(properties, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &alloc, nullptr, &memory), "allocate world target");
        require(vkBindImageMemory(device, image, memory, 0), "bind world target");
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = format;
        vi.subresourceRange = {aspect, 0, 1, 0, 1};
        require(vkCreateImageView(device, &vi, nullptr, &view), "create world view");
    }

    void transition(VkCommandBuffer cmd, bool readback) const
    {
        const bool depth = aspect == VK_IMAGE_ASPECT_DEPTH_BIT;
        const auto stages = depth ? VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT
                                  : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        const auto write = depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = readback ? stages : VK_PIPELINE_STAGE_2_NONE;
        b.srcAccessMask = readback ? write : VK_ACCESS_2_NONE;
        b.dstStageMask = readback ? VK_PIPELINE_STAGE_2_COPY_BIT : stages;
        b.dstAccessMask = readback ? VK_ACCESS_2_TRANSFER_READ_BIT : write | (depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT : 0);
        b.oldLayout = readback ? layout : VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout = readback ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : layout;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {aspect, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dependency);
    }
};

struct Slot
{
    explicit Slot(VkDevice device) : readback(device) {}
    VkExtent2D extent{};
    Target targets[3];
    MappedBuffer readback;
    std::string issued;
};

struct Shader
{
    VkDevice device;
    VkShaderModule module{};
    ~Shader() { if (module) vkDestroyShaderModule(device, module, nullptr); }
    template<size_t N>
    VkPipelineShaderStageCreateInfo stage(VkShaderStageFlagBits type, const uint32_t (&words)[N])
    {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = sizeof(words);
        ci.pCode = words;
        require(vkCreateShaderModule(device, &ci, nullptr, &module), "create world shader");
        VkPipelineShaderStageCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        info.stage = type;
        info.module = module;
        info.pName = "main";
        return info;
    }
};

// N4.2 immutable material resources. Descriptor sets and their pool live for
// one World. The caller creates this only after the level texture set is
// sealed; no descriptor is allocated or updated while recording a frame.
struct SurfaceState
{
    VkDevice device;
    std::vector<level_surface::Binding> bindings;
    std::vector<uint32_t> uvOffsets;
    uint32_t textureCount;
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool descriptorPool{};
    std::vector<VkDescriptorSet> sets; // index 0 is reserved
    std::map<std::pair<VkFormat, uint32_t>, VkPipeline> pipelines;

    SurfaceState(VkDevice dev, const level_surface::Binding* source, uint32_t bindingCount,
        const uint32_t* offsets, uint32_t vbCount, const Textures& textures,
        uint32_t textureCountValue)
        : device(dev)
        , bindings(source, source + bindingCount)
        , uvOffsets(offsets, offsets + vbCount)
        , textureCount(textureCountValue)
    {
        try
        {
            create(textures);
        }
        catch (...)
        {
            destroy();
            throw;
        }
    }

    ~SurfaceState()
    {
        destroy();
    }

    void destroy()
    {
        for (auto& pair : pipelines)
            if (pair.second) vkDestroyPipeline(device, pair.second, nullptr);
        pipelines.clear();
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (descriptorPool) vkDestroyDescriptorPool(device, descriptorPool, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        layout = VK_NULL_HANDLE;
        descriptorPool = VK_NULL_HANDLE;
        setLayout = VK_NULL_HANDLE;
        sets.clear();
    }

    void create(const Textures& textures)
    {
        const uint32_t bindingCount = static_cast<uint32_t>(bindings.size());
        const uint32_t vbCount = static_cast<uint32_t>(uvOffsets.size());
        check(bindingCount >= 2 && bindingCount <= maxSurfaceBindings, "invalid surface binding count");
        check(vbCount != 0 && vbCount <= maxSurfaceBindings, "invalid surface vertex buffer count");
        check(textureCount != 0, "invalid surface texture count");
        for (uint32_t offset : uvOffsets)
            check(validUvOffset(offset), "invalid surface uv offset");
        // Shader id zero is reserved. Copy it, but never bind it as a material.
        for (uint32_t material = 1; material < bindingCount; ++material)
            check(validSurfaceBinding(bindings[material], textureCount), "invalid surface material binding");
        const VkSampler sampler = textures.sampler();
        check(sampler != VK_NULL_HANDLE, "invalid surface texture sampler");
        for (uint32_t material = 1; material < bindingCount; ++material)
            for (uint32_t slot = 0; slot < 6; ++slot)
                check(textures.view(bindings[material].images[slot]) != VK_NULL_HANDLE,
                    "invalid surface texture id");

        VkDescriptorSetLayoutBinding descriptorBindings[6]{};
        for (uint32_t slot = 0; slot < 6; ++slot)
        {
            descriptorBindings[slot].binding = slot;
            descriptorBindings[slot].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            descriptorBindings[slot].descriptorCount = 1;
            descriptorBindings[slot].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo setLayoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setLayoutInfo.bindingCount = 6;
        setLayoutInfo.pBindings = descriptorBindings;
        require(vkCreateDescriptorSetLayout(device, &setLayoutInfo, nullptr, &setLayout),
            "create surface descriptor set layout");

        VkPushConstantRange push{};
        push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        push.offset = 0;
        push.size = sizeof(SurfaceConstants);
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &push;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout),
            "create surface pipeline layout");

        const uint32_t materialCount = bindingCount - 1;
        VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, materialCount * 6u};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = materialCount;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &descriptorPool),
            "create surface descriptor pool");

        std::vector<VkDescriptorSetLayout> layouts(materialCount, setLayout);
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = descriptorPool;
        allocate.descriptorSetCount = materialCount;
        allocate.pSetLayouts = layouts.data();
        sets.assign(bindingCount, VK_NULL_HANDLE);
        require(vkAllocateDescriptorSets(device, &allocate, sets.data() + 1),
            "allocate surface descriptor sets");

        for (uint32_t material = 1; material < bindingCount; ++material)
        {
            VkDescriptorImageInfo images[6]{};
            VkWriteDescriptorSet writes[6]{};
            for (uint32_t slot = 0; slot < 6; ++slot)
            {
                images[slot].sampler = sampler;
                images[slot].imageView = textures.view(bindings[material].images[slot]);
                images[slot].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                writes[slot].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[slot].dstSet = sets[material];
                writes[slot].dstBinding = slot;
                writes[slot].descriptorCount = 1;
                writes[slot].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[slot].pImageInfo = &images[slot];
            }
            vkUpdateDescriptorSets(device, 6, writes, 0, nullptr);
        }
    }

    VkPipeline pipeline(VkFormat display, uint32_t uvOffset)
    {
        check(display != VK_FORMAT_UNDEFINED, "invalid surface display format");
        check(uvOffset == 24 || uvOffset == 28, "unsupported surface vertex layout");
        auto& handle = pipelines[{display, uvOffset}];
        if (handle) return handle;

        Shader vertex{device}, fragment{device};
        VkPipelineShaderStageCreateInfo stages[] = {
            vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, surface_spv::vertex),
            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, surface_spv::fragment)};
        const VkVertexInputBindingDescription binding{0, surfaceStride, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12},
            {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
            {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20},
            {4, 0, VK_FORMAT_R16G16_SINT, uvOffset}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = static_cast<uint32_t>(std::size(attributes));
        vi.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState blends[3]{};
        for (auto& blend : blends) blend.colorWriteMask = 15;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 3;
        cb.pAttachments = blends;
        const VkDynamicState states[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = states;
        const VkFormat formats[]{idFormat, colorFormat, display};
        VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        ri.colorAttachmentCount = 3;
        ri.pColorAttachmentFormats = formats;
        ri.depthAttachmentFormat = depthFormat;
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri};
        ci.stageCount = 2;
        ci.pStages = stages;
        ci.pVertexInputState = &vi;
        ci.pInputAssemblyState = &ia;
        ci.pViewportState = &viewport;
        ci.pRasterizationState = &rs;
        ci.pMultisampleState = &ms;
        ci.pDepthStencilState = &ds;
        ci.pColorBlendState = &cb;
        ci.pDynamicState = &dyn;
        ci.layout = layout;
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &handle),
            "create surface pipeline");
        return handle;
    }
};

void writeNew(const std::filesystem::path& path, const void* data, size_t bytes)
{
    FILE* file = nullptr;
    check(_wfopen_s(&file, path.c_str(), L"wbx") == 0 && file, "cannot create new world capture");
    const auto written = std::fwrite(data, 1, bytes, file);
    check(std::fclose(file) == 0 && written == bytes, "incomplete world capture");
}
}

struct World::State
{
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    vk_game::Log log;
    uint32_t generation;
    VkPipelineLayout layout{};
    std::unique_ptr<SurfaceState> surface;
    std::map<std::pair<VkFormat, uint32_t>, VkPipeline> pipelines;
    std::array<std::unique_ptr<Slot>, Ui::slotCount> slots;
    struct Range { VkDeviceSize offset; uint32_t count, stride; };
    std::vector<Range> vertices, indices;
    MappedBuffer upload;
    VkBuffer geometry{};
    VkDeviceMemory allocation{};
    bool transferPending = true;
    uint32_t transferSlot = UINT32_MAX;
    std::filesystem::path captureRoot, capture;

    State(VkDevice dev, vk_game::Log callback, uint32_t id)
        : device(dev), log(callback), generation(id), upload(dev) {}

    ~State()
    {
        surface.reset();
        for (auto& pair : pipelines)
            if (pair.second) vkDestroyPipeline(device, pair.second, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (geometry) vkDestroyBuffer(device, geometry, nullptr);
        if (allocation) vkFreeMemory(device, allocation, nullptr);
    }

    void create(VkPhysicalDevice physical, const vk_game::WorldBuffers& src)
    {
        check(generation && src.vertices && src.indices && src.vbCount && src.ibCount, "invalid world sources");
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        wchar_t path[32768];
        const DWORD length = GetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", path, static_cast<DWORD>(std::size(path)));
        check(length < std::size(path), "world capture path too long");
        if (length)
        {
            captureRoot = path;
            const auto& captureDir = captureRoot;
            check(captureDir.is_absolute() && std::filesystem::is_directory(captureDir) && std::filesystem::is_empty(captureDir),
                "world capture requires an empty absolute directory");
        }
        VkDeviceSize bytes = 0;
        auto append = [&](auto& ranges, const void* data, uint32_t count, uint32_t stride) {
            const uint64_t size = uint64_t(count) * stride;
            check(data && size && size <= UINT32_MAX && bytes + size <= UINT32_MAX - 3, "invalid world buffer size");
            ranges.push_back({bytes, count, stride});
            bytes = (bytes + size + 3) & ~VkDeviceSize(3);
        };
        for (uint32_t i = 0; i < src.vbCount; ++i)
            append(vertices, src.vertices[i].data, src.vertices[i].count, src.vertices[i].stride);
        for (uint32_t i = 0; i < src.ibCount; ++i)
            append(indices, src.indices[i].data, src.indices[i].count, 2);
        upload.ensure(memory, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        for (size_t i = 0; i < vertices.size(); ++i)
            std::memcpy(upload.mapped + vertices[i].offset, src.vertices[i].data, size_t(vertices[i].count) * vertices[i].stride);
        for (size_t i = 0; i < indices.size(); ++i)
            std::memcpy(upload.mapped + indices[i].offset, src.indices[i].data, size_t(indices[i].count) * 2);
        upload.flush();
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = bytes;
        info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        require(vkCreateBuffer(device, &info, nullptr, &geometry), "create geometry");
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device, geometry, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = memoryType(memory, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &alloc, nullptr, &allocation), "allocate geometry");
        require(vkBindBufferMemory(device, geometry, allocation, 0), "bind geometry");
        VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Constants)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.pushConstantRangeCount = 1;
        li.pPushConstantRanges = &pc;
        require(vkCreatePipelineLayout(device, &li, nullptr, &layout), "create world layout");
        if (log) log("R5VK world staged generation=%u vbs=%u ibs=%u bytes=%llu", generation, src.vbCount, src.ibCount, bytes);
    }

    void validateSurfaceDraw(const level_view::Draw& d, uint32_t index) const
    {
        check(surface != nullptr, "surface pipeline is not enabled");
        check(d.ordinal == index && d.visual != UINT32_MAX, "invalid world draw");
        check(d.material != 0 && d.material < surface->bindings.size(), "invalid surface material");
        check(d.material < surface->sets.size() && surface->sets[d.material] != VK_NULL_HANDLE,
            "invalid surface material descriptor");
        check(validSurfaceBinding(surface->bindings[d.material], surface->textureCount),
            "invalid surface material binding");
        check(d.vb < vertices.size() && d.ib < indices.size(), "invalid surface geometry range");
        check(d.vb < surface->uvOffsets.size(), "invalid surface vertex buffer");
        const auto& vb = vertices[d.vb];
        const auto& ib = indices[d.ib];
        const uint32_t uvOffset = surface->uvOffsets[d.vb];
        check(d.stride == surfaceStride && vb.stride == surfaceStride,
            "unsupported surface vertex layout");
        check(uvOffset == 24 || uvOffset == 28, "unsupported surface vertex layout");
        check(d.baseVertex <= INT32_MAX && d.vertexCount && d.indexCount && d.indexCount % 3 == 0 &&
            uint64_t(d.baseVertex) + d.vertexCount <= vb.count &&
            uint64_t(d.firstIndex) + d.indexCount <= ib.count,
            "invalid surface draw range");
    }

    VkPipeline pipeline(VkFormat display, uint32_t stride)
    {
        auto& handle = pipelines[{display, stride}];
        if (handle) return handle;
        Shader vertex{device}, fragment{device};
        VkPipelineShaderStageCreateInfo stages[] = {
            vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, world_spv::vertex),
            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, world_spv::fragment)};
        const VkVertexInputBindingDescription binding{0, stride, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attr{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = vi.vertexAttributeDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.pVertexAttributeDescriptions = &attr;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState blends[3]{};
        for (auto& blend : blends) blend.colorWriteMask = 15;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 3;
        cb.pAttachments = blends;
        const VkDynamicState states[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = states;
        const VkFormat formats[]{idFormat, colorFormat, display};
        VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        ri.colorAttachmentCount = 3;
        ri.pColorAttachmentFormats = formats;
        ri.depthAttachmentFormat = depthFormat;
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri};
        ci.stageCount = 2;
        ci.pStages = stages;
        ci.pVertexInputState = &vi;
        ci.pInputAssemblyState = &ia;
        ci.pViewportState = &viewport;
        ci.pRasterizationState = &rs;
        ci.pMultisampleState = &ms;
        ci.pDepthStencilState = &ds;
        ci.pColorBlendState = &cb;
        ci.pDynamicState = &dyn;
        ci.layout = layout;
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &handle), "create world pipeline");
        return handle;
    }

    void transfer(const vkwsi::Frame& frame)
    {
        if (!transferPending)
        {
            if (frame.slot == transferSlot) upload.clear(); // presenter waited for the upload slot fence
            return;
        }
        const auto& last = indices.back();
        VkBufferCopy copy{0, 0, (last.offset + VkDeviceSize(last.count) * 2 + 3) & ~VkDeviceSize(3)};
        vkCmdCopyBuffer(frame.cmd, upload.buffer, geometry, 1, &copy);
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
        b.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(frame.cmd, &dep);
        transferPending = false;
        transferSlot = frame.slot;
    }

    Slot& prepare(const vkwsi::Frame& frame)
    {
        auto& slot = slots.at(frame.slot);
        if (!slot || slot->extent.width != frame.extent.width || slot->extent.height != frame.extent.height)
        {
            slot = std::make_unique<Slot>(device);
            slot->extent = frame.extent;
            slot->targets[0].create(device, memory, frame.extent, idFormat);
            slot->targets[1].create(device, memory, frame.extent, colorFormat);
            slot->targets[2].create(device, memory, frame.extent, depthFormat);
        }
        slot->issued.clear();
        if (!capture.empty())
            slot->readback.ensure(memory, VkDeviceSize(frame.extent.width) * frame.extent.height * 12,
                VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        for (auto& t : slot->targets) t.transition(frame.cmd, false);
        return *slot;
    }

    static void copyPlanes(const vkwsi::Frame& frame, Slot& slot)
    {
        const VkDeviceSize size = VkDeviceSize(frame.extent.width) * frame.extent.height * 4;
        for (uint32_t i = 0; i < 3; ++i)
        {
            auto& target = slot.targets[i];
            target.transition(frame.cmd, true);
            VkBufferImageCopy copy{};
            copy.bufferOffset = size * i;
            copy.imageSubresource = {target.aspect, 0, 0, 1};
            copy.imageExtent = {frame.extent.width, frame.extent.height, 1};
            vkCmdCopyImageToBuffer(frame.cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, slot.readback.buffer, 1, &copy);
        }
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(frame.cmd, &dep);
    }
};

World::World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const vk_game::WorldBuffers& sources)
    : state_(std::make_unique<State>(device, log, sources.generation))
{
    state_->create(physical, sources);
}
World::~World() = default;
uint32_t World::generation() const { return state_->generation; }
uint32_t World::vertexBufferCount() const { return static_cast<uint32_t>(state_->vertices.size()); }

void World::enableSurface(const level_surface::Binding* bindings, uint32_t bindingCount,
    const uint32_t* uvOffsets, uint32_t vbCount, const Textures& textures,
    uint32_t textureCount)
{
    auto& s = *state_;
    check(!s.surface, "surface pipeline already enabled");
    check(bindings != nullptr, "invalid surface bindings");
    check(bindingCount >= 2 && bindingCount <= maxSurfaceBindings, "invalid surface binding count");
    check(uvOffsets != nullptr, "invalid surface uv table");
    check(vbCount != 0 && vbCount <= maxSurfaceBindings && vbCount == vertexBufferCount(),
        "invalid surface vertex buffer count");
    check(textureCount != 0, "invalid surface texture count");
    for (uint32_t vb = 0; vb < vbCount; ++vb)
        check(uvOffsets[vb] == 0 || s.vertices[vb].stride == surfaceStride,
            "unsupported surface vertex layout");
    auto candidate = std::make_unique<SurfaceState>(s.device, bindings, bindingCount,
        uvOffsets, vbCount, textures, textureCount);
    s.surface = std::move(candidate);
    if (s.log)
        s.log("R5VK surface ready generation=%u bindings=%u vbs=%u textures=%u",
            s.generation, bindingCount, vbCount, textureCount);
}

void World::record(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay)
{
    auto& s = *state_;
    check(vp && (draws || !count), "invalid world view");
    if (s.surface)
        for (uint32_t i = 0; i < count; ++i)
            s.validateSurfaceDraw(draws[i], i);
    // -2 is the fixed camera, -1 disables readback, otherwise use the replay play index.
    if (!s.captureRoot.empty() && capturePlay != -1)
    {
        s.capture = s.captureRoot;
        if (capturePlay >= 0)
        {
            s.capture /= L"f" + std::to_wstring(capturePlay);
            check(std::filesystem::create_directory(s.capture), "duplicate world sample");
        }
    }
    Constants pc{};
    SurfaceConstants surfacePc{};
    std::memcpy(pc.vp, vp, sizeof(pc.vp));
    for (float v : pc.vp) check(std::isfinite(v), "invalid camera");
    if (s.surface)
        std::memcpy(surfacePc.vp, pc.vp, sizeof(surfacePc.vp));
    s.transfer(frame);
    auto& slot = s.prepare(frame);
    const auto cmd = frame.cmd;
    auto attachment = [](VkImageView view, VkImageLayout layout) {
        VkRenderingAttachmentInfo info{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        info.imageView = view;
        info.imageLayout = layout;
        info.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        info.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        return info;
    };
    VkRenderingAttachmentInfo colors[]{attachment(slot.targets[0].view, slot.targets[0].layout),
        attachment(slot.targets[1].view, slot.targets[1].layout), attachment(frame.view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)};
    colors[2].clearValue.color = {{0.04f, 0.06f, 0.09f, 1.0f}};
    auto depth = attachment(slot.targets[2].view, slot.targets[2].layout);
    depth.clearValue.depthStencil = {1.f, 0};
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = frame.extent;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 3;
    ri.pColorAttachments = colors;
    ri.pDepthAttachment = &depth;
    vkCmdBeginRendering(cmd, &ri);
    const float h = static_cast<float>(frame.extent.height);
    const VkViewport vpRect{0.f, h, static_cast<float>(frame.extent.width), -h, 0.f, 1.f};
    vkCmdSetViewport(cmd, 0, 1, &vpRect);
    vkCmdSetScissor(cmd, 0, 1, &ri.renderArea);
    uint64_t triangles = 0;
    uint32_t stride = 0;
    uint32_t surfaceMaterial = UINT32_MAX;
    VkPipeline boundSurfacePipeline = VK_NULL_HANDLE;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto& d = draws[i];
        if (s.surface)
        {
            const auto& vb = s.vertices[d.vb];
            const auto& ib = s.indices[d.ib];
            const auto& binding = s.surface->bindings[d.material];
            const uint32_t uvOffset = s.surface->uvOffsets[d.vb];
            const VkPipeline pipeline = s.surface->pipeline(frame.format, uvOffset);
            if (pipeline != boundSurfacePipeline)
            {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                boundSurfacePipeline = pipeline;
                surfaceMaterial = UINT32_MAX;
            }
            if (surfaceMaterial != d.material)
            {
                const VkDescriptorSet set = s.surface->sets[d.material];
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    s.surface->layout, 0, 1, &set, 0, nullptr);
                surfaceMaterial = d.material;
            }
            vkCmdBindVertexBuffers(cmd, 0, 1, &s.geometry, &vb.offset);
            vkCmdBindIndexBuffer(cmd, s.geometry, ib.offset, VK_INDEX_TYPE_UINT16);
            surfacePc.visual = d.visual;
            surfacePc.material = d.material;
            surfacePc.kind = static_cast<uint32_t>(binding.kind);
            surfacePc.scale = binding.scale;
            surfacePc.alphaRef = binding.alphaRef;
            vkCmdPushConstants(cmd, s.surface->layout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(surfacePc), &surfacePc);
        }
        else
        {
            const auto& vb = s.vertices.at(d.vb);
            const auto& ib = s.indices.at(d.ib);
            check(d.ordinal == i && d.visual != UINT32_MAX && d.material < 0x1000000 && d.stride == vb.stride && d.stride >= 12 &&
                d.baseVertex <= INT32_MAX && d.vertexCount && d.indexCount && d.indexCount % 3 == 0 &&
                uint64_t(d.baseVertex) + d.vertexCount <= vb.count && uint64_t(d.firstIndex) + d.indexCount <= ib.count,
                "invalid world draw");
            if (stride != d.stride)
            {
                stride = d.stride;
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline(frame.format, stride));
            }
            vkCmdBindVertexBuffers(cmd, 0, 1, &s.geometry, &vb.offset);
            vkCmdBindIndexBuffer(cmd, s.geometry, ib.offset, VK_INDEX_TYPE_UINT16);
            pc.visual = d.visual;
            pc.material = d.material;
            vkCmdPushConstants(cmd, s.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
        }
        vkCmdDrawIndexed(cmd, d.indexCount, 1, d.firstIndex, static_cast<int32_t>(d.baseVertex), 0);
        triangles += d.indexCount / 3;
        if (!s.capture.empty())
        {
            char line[160];
            const int len = std::snprintf(line, sizeof(line), "%u %u %u %u %u %u %u %u %u %u\n",
                d.ordinal, d.visual, d.material, d.vb, d.ib, d.stride, d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount);
            check(len > 0 && size_t(len) < sizeof(line), "invalid world receipt");
            slot.issued.append(line, len);
        }
    }
    vkCmdEndRendering(cmd);
    if (!s.capture.empty()) State::copyPlanes(frame, slot);
#if defined(OGSR_VK_TEST_LABEL)
    testlabel::record(cmd, frame.image, frame.view, frame.extent);
#endif
    if (s.log) s.log("R5VK world recorded generation=%u extent=%ux%u draws=%u triangles=%llu slot=%u serial=%llu",
        s.generation, frame.extent.width, frame.extent.height, count, triangles, frame.slot, frame.serial);
}

void World::submitted(const vkwsi::Frame& frame)
{
    auto& s = *state_;
    if (s.capture.empty()) return;
    // Explicit diagnostic readback only. Gameplay never waits here.
    require(vkDeviceWaitIdle(s.device), "complete world readback");
    auto& slot = *s.slots.at(frame.slot);
    slot.readback.invalidate();
    const size_t size = size_t(frame.extent.width) * frame.extent.height * 4;
    writeNew(s.capture / "main.id.raw", slot.readback.mapped, size);
    writeNew(s.capture / "main.color.raw", slot.readback.mapped + size, size);
    writeNew(s.capture / "main.depth.raw", slot.readback.mapped + size * 2, size);
    writeNew(s.capture / "main.issued", slot.issued.data(), slot.issued.size());
    s.capture.clear();
}
}
