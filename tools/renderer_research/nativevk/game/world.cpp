// GPT-6.3 Astra (Codex). Native indexed level diagnostic. One graphics queue.
// Test label hook (OGSR_VK_TEST_LABEL) by glm-5.3-flash (Z.ai, T3 Code sub-agent), 13 December 2026.
// N4.2 unlit surface display by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.3 instanced static-tree display by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.4 lit static/tree display and atmosphere sky by Amazon Ergo 1.0 (Bedrock US).
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// N4.4 author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// Sky set-1 pipeline layout fix by mistral-large-4-0 (Mistral Vibe, T3 Code sub-agent).
// N6.1 rigid-body diagnostic pass by Gemini 4 Hydrogen (Medium), December 2026.
// N6.2 skinned diagnostic pass by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 first-person hands diagnostic pass by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 flat UI host hook by Gemini 4 Hydrogen (Medium), December 2026.
// N7 M1 deferred main-view host (enableDeferred/validateDeferred/recordDeferred)
// by mistral-large-4-0 (Mistral Vibe, T3 Code sub-agent), 15 December 2026.
// N71World2 deferred host repairs (Albedo/Position sampled transitions,
// armed boot/re-arm ID sampled usage, N6 dynamic sentinel/packet-count/
// capturePlay/draw-limit validation parity) by Gemini 4 Hydrogen (Medium),
// 15 December 2026.
#include "world.h"
#include "flat.h"
#include "level_gpu.h"
#include "ui.h"
#include "buffers.h"
#include "light_targets.h"
#include "deferred_surface.h"
#include "deferred_model_assets.h"
#include "deferred_models.h"
#include "deferred_weather.h"
#include "deferred_lighting.h"
#include "game_world_spv.h"
#include "game_surface_spv.h"
#include "game_lighting_spv.h"
#include "game_rigid_spv.h"
#include "game_skin_spv.h"
#include "game_deferred_spv.h"
#include "textures.h"
#include "light_stage.h"
#include "section_passes.h"
#include "display_stage.h"
#include "submit_check.h"
#ifdef R5VK_PLANTED
#include "planted.h"
#endif
#include "vk_deferred_packet.h"
#include "level_atmosphere.h"
#include "level_hands.h"
#include "level_rigid.h"
#include "level_skin.h"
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
#include <unordered_map>
#include <vector>
// Last on purpose: it includes windows.h, whose macros must not reach the headers above.
#include "../../../../ogsr_engine/Include/vk_frame_log.h"

namespace gamevk
{
namespace
{
constexpr VkFormat idFormat = VK_FORMAT_R32_UINT;
constexpr VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
constexpr uint32_t surfaceStride = 32;
constexpr uint32_t treeInstanceStride = 64;
constexpr uint32_t treeInstanceFloats = 16;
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
struct RigidConstants
{
    float vp[16];
    float world[16];
    float previous[16];
    uint32_t id;
    uint32_t pad[3];
};
static_assert(sizeof(Constants) == 72 && sizeof(level_view::Draw) == 40);
static_assert(sizeof(SurfaceConstants) == 84, "N4.2 push constants are exactly 84 bytes");
static_assert(sizeof(RigidConstants) == 208, "N6.1 rigid constants are exactly 208 bytes");
static_assert(offsetof(RigidConstants, vp) == 0);
static_assert(offsetof(RigidConstants, world) == 64);
static_assert(offsetof(RigidConstants, previous) == 128);
static_assert(offsetof(RigidConstants, id) == 192);
struct SkinConstants
{
    float vp[16];
    float world[16];
    float previous[16];
    uint32_t id;
    uint32_t pad[3];
};
static_assert(sizeof(SkinConstants) == 208, "N6.2 skin constants are exactly 208 bytes");
static_assert(offsetof(SkinConstants, vp) == 0);
static_assert(offsetof(SkinConstants, world) == 64);
static_assert(offsetof(SkinConstants, previous) == 128);
static_assert(offsetof(SkinConstants, id) == 192);
struct SkinPalettes
{
    level_skin::Bone current[128]{};
    level_skin::Bone previous[128]{};
};
static_assert(sizeof(SkinPalettes) == 12288, "N6.2 skin palettes are exactly 12288 bytes");
static_assert(offsetof(SkinPalettes, current) == 0);
static_assert(offsetof(SkinPalettes, previous) == 6144);
static_assert(sizeof(level_view::Atmosphere) == 80, "N4.4 atmosphere UBO is exactly 80 bytes");
static_assert(sizeof(level_view::TreeInstance) == treeInstanceStride,
    "tree instances are four packed float4 rows");
static_assert(offsetof(SurfaceConstants, vp) == 0);
static_assert(offsetof(SurfaceConstants, visual) == 64);
static_assert(offsetof(SurfaceConstants, material) == 68);
static_assert(offsetof(SurfaceConstants, kind) == 72);
static_assert(offsetof(SurfaceConstants, scale) == 76);
static_assert(offsetof(SurfaceConstants, alphaRef) == 80);

bool validUvOffset(uint32_t offset)
{
    return offset == 0 || offset == 24 || offset == 28 || offset == vk_game::treeLayout;
}

bool validStaticUvOffset(uint32_t offset)
{
    return offset == 24 || offset == 28;
}

void appendLe32(std::string& bytes, uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<char>((value >> shift) & 0xFFu));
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

    void create(VkDevice dev, const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D extent, VkFormat format,
        VkImageUsageFlags extraUsage = 0)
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
        ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | extraUsage |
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

    void transition(VkCommandBuffer cmd, bool readback)
    {
        const bool depth = aspect == VK_IMAGE_ASPECT_DEPTH_BIT;
        const auto stages = depth ? VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT
                                  : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        const auto write = depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        const VkImageLayout attachmentLayout = depth
            ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
            : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        // N7 M1: the deferred ID plane may enter readback from the sampled
        // layout; honor the tracked layout's actual source stage.
        const bool fromSampled = layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = readback ? (fromSampled ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : stages) : VK_PIPELINE_STAGE_2_NONE;
        b.srcAccessMask = readback ? (fromSampled ? VK_ACCESS_2_SHADER_READ_BIT : write) : VK_ACCESS_2_NONE;
        b.dstStageMask = readback ? VK_PIPELINE_STAGE_2_COPY_BIT : stages;
        b.dstAccessMask = readback ? VK_ACCESS_2_TRANSFER_READ_BIT : write | (depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT : 0);
        b.oldLayout = readback ? layout : VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout = readback ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : attachmentLayout;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {aspect, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dependency);
        layout = attachmentLayout;
    }

    // N7 M1 deferred: explicit colour-attachment-write -> shader-read
    // transition of a sampled-usage colour plane (the R32_UINT ID target).
    void toSampled(VkCommandBuffer cmd)
    {
        const bool depth = aspect == VK_IMAGE_ASPECT_DEPTH_BIT;
        check(layout == (depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                               : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL), "target is not in the attachment layout");
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = depth ? VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT
                               : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        b.srcAccessMask = depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        b.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
        b.oldLayout = layout;
        b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {aspect, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dependency);
        layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
};

struct Slot
{
    explicit Slot(VkDevice device)
        : readback(device), instances(device), atmosphere(device)
        , rigidVb(device), rigidIb(device), rigidUniforms(device)
        , skinVb(device), skinIb(device), skinUniforms(device), skinPalettes(device)
        , handsVb(device), handsIb(device), handsUniforms(device), handsPalettes(device) {}
    VkExtent2D extent{};
    Target targets[3];
    MappedBuffer readback;
    MappedBuffer instances; // N4.3 per-slot packed tree instances
    // N4.4 per-slot 80-byte level_view::Atmosphere uniform. Its descriptor
    // binding is refreshed after the presenter has waited this slot's fence.
    MappedBuffer atmosphere;
    // N6.1 per-slot growable mapped buffers for rigid draws.
    MappedBuffer rigidVb;
    MappedBuffer rigidIb;
    MappedBuffer rigidUniforms;
    // N6.2 per-slot growable mapped buffers for skinned draws.
    MappedBuffer skinVb;
    MappedBuffer skinIb;
    MappedBuffer skinUniforms;
    MappedBuffer skinPalettes;
    // N6.3 per-slot growable mapped buffers for first-person hands draws.
    MappedBuffer handsVb;
    MappedBuffer handsIb;
    MappedBuffer handsUniforms;
    MappedBuffer handsPalettes;
    std::string issued;
    std::string trees; // N4.3 .trees receipt, valid after a tree capture
    std::string rigid; // N6.1 .rigid receipt, valid after an active rigid capture
    std::string skin; // N6.2 .skin receipt, valid after an active skin capture
    std::string hands; // N6.3 .hands receipt, valid after an active hands capture
    bool treeFrame = false;
    bool rigidActive = false;
    bool skinActive = false;
    bool handsActive = false;
    bool deferredActive = false; // N7 M1 deferred main-view frame
    bool idSampled = false; // N7 M1 ID target created with VK_IMAGE_USAGE_SAMPLED_BIT
    DisplayStage* display = nullptr; // this recording's, for its captures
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
    VkDescriptorSetLayout atmosphereSetLayout{};
    VkPipelineLayout layout{};
    VkPipelineLayout litLayout{};
    VkDescriptorPool descriptorPool{};
    std::vector<VkDescriptorSet> sets; // index 0 is reserved
    std::array<VkDescriptorSet, Ui::slotCount> atmosphereSets{};
    std::map<std::pair<VkFormat, uint32_t>, VkPipeline> pipelines;
    std::map<std::pair<VkFormat, uint32_t>, VkPipeline> litPipelines;
    std::map<VkFormat, VkPipeline> skyPipelines;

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
        for (auto& pair : litPipelines)
            if (pair.second) vkDestroyPipeline(device, pair.second, nullptr);
        litPipelines.clear();
        for (auto& pair : skyPipelines)
            if (pair.second) vkDestroyPipeline(device, pair.second, nullptr);
        skyPipelines.clear();
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (litLayout) vkDestroyPipelineLayout(device, litLayout, nullptr);
        if (descriptorPool) vkDestroyDescriptorPool(device, descriptorPool, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (atmosphereSetLayout) vkDestroyDescriptorSetLayout(device, atmosphereSetLayout, nullptr);
        layout = VK_NULL_HANDLE;
        litLayout = VK_NULL_HANDLE;
        descriptorPool = VK_NULL_HANDLE;
        setLayout = VK_NULL_HANDLE;
        atmosphereSetLayout = VK_NULL_HANDLE;
        atmosphereSets.fill(VK_NULL_HANDLE);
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

        // N4.4 set 1: one fragment-stage 80-byte Atmosphere UBO. It is shared
        // by lit static/tree fragments and the sky fragment; set 0 remains the
        // immutable material sampler set.
        VkDescriptorSetLayoutBinding atmosphereBinding{};
        atmosphereBinding.binding = 0;
        atmosphereBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        atmosphereBinding.descriptorCount = 1;
        atmosphereBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo atmosphereLayoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        atmosphereLayoutInfo.bindingCount = 1;
        atmosphereLayoutInfo.pBindings = &atmosphereBinding;
        require(vkCreateDescriptorSetLayout(device, &atmosphereLayoutInfo, nullptr, &atmosphereSetLayout),
            "create atmosphere descriptor set layout");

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
        const VkDescriptorSetLayout litSets[]{setLayout, atmosphereSetLayout};
        layoutInfo.setLayoutCount = 2;
        layoutInfo.pSetLayouts = litSets;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &litLayout),
            "create lit surface pipeline layout");
        // N4.4 the sky pipeline reuses litLayout: sky.frag reads the atmosphere
        // UBO at set 1 binding 0 and does not statically use set 0, so no
        // separate sky pipeline layout is created.

        const uint32_t materialCount = bindingCount - 1;
        const VkDescriptorPoolSize poolSizes[]{
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, materialCount * 6u},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, Ui::slotCount}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = materialCount + Ui::slotCount;
        poolInfo.poolSizeCount = 2;
        poolInfo.pPoolSizes = poolSizes;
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
        std::array<VkDescriptorSetLayout, Ui::slotCount> atmosphereLayouts{};
        atmosphereLayouts.fill(atmosphereSetLayout);
        allocate.descriptorSetCount = Ui::slotCount;
        allocate.pSetLayouts = atmosphereLayouts.data();
        require(vkAllocateDescriptorSets(device, &allocate, atmosphereSets.data()),
            "allocate atmosphere descriptor sets");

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

    VkPipeline pipeline(VkFormat display, uint32_t layoutKey, bool lit = false)
    {
        check(display != VK_FORMAT_UNDEFINED, "invalid surface display format");
        const bool tree = layoutKey == vk_game::treeLayout;
        check(tree || validStaticUvOffset(layoutKey), "unsupported surface vertex layout");
        auto& cache = lit ? litPipelines : pipelines;
        auto& handle = cache[{display, layoutKey}];
        if (handle) return handle;

        Shader vertex{device}, fragment{device};
        VkPipelineShaderStageCreateInfo stages[2]{};
        if (tree)
            stages[0] = vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, surface_spv::treeVertex);
        else
            stages[0] = vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, surface_spv::vertex);
        stages[1] = lit
            ? fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, lighting_spv::litFragment)
            : fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, surface_spv::fragment);
        VkVertexInputBindingDescription vertexBindings[2]{};
        VkVertexInputAttributeDescription attributes[7]{};
        uint32_t bindingCount = 1;
        uint32_t attributeCount = 5;
        if (tree)
        {
            vertexBindings[0] = {0, surfaceStride, VK_VERTEX_INPUT_RATE_VERTEX};
            vertexBindings[1] = {1, treeInstanceStride, VK_VERTEX_INPUT_RATE_INSTANCE};
            const VkVertexInputAttributeDescription treeAttributes[] = {
                {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
                {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12},
                {2, 0, VK_FORMAT_R16G16B16A16_SINT, 24},
                {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
                {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
                {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32},
                {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 48}};
            std::memcpy(attributes, treeAttributes, sizeof(treeAttributes));
            bindingCount = 2;
            attributeCount = 7;
        }
        else
        {
            vertexBindings[0] = {0, surfaceStride, VK_VERTEX_INPUT_RATE_VERTEX};
            const VkVertexInputAttributeDescription staticAttributes[] = {
                {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
                {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12},
                {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
                {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20},
                {4, 0, VK_FORMAT_R16G16_SINT, layoutKey}};
            std::memcpy(attributes, staticAttributes, sizeof(staticAttributes));
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = bindingCount;
        vi.pVertexBindingDescriptions = vertexBindings;
        vi.vertexAttributeDescriptionCount = attributeCount;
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
        ci.layout = lit ? litLayout : layout;
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &handle),
            "create surface pipeline");
        return handle;
    }

    VkPipeline sky(VkFormat display)
    {
        check(display != VK_FORMAT_UNDEFINED, "invalid sky display format");
        auto& handle = skyPipelines[display];
        if (handle) return handle;

        Shader vertex{device}, fragment{device};
        const VkPipelineShaderStageCreateInfo stages[]{
            vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, lighting_spv::skyVertex),
            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, lighting_spv::skyFragment)};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_FALSE;
        ds.depthWriteEnable = VK_FALSE;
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
        ci.layout = litLayout;
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &handle),
            "create sky pipeline");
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

// N4.3 per-tree submission values validated before acquire. byteOffset is the
// instance-buffer binding offset used by vkCmdBindVertexBuffers/vkCmdDrawIndexed;
// the receipt is built from the packed buffer words at these same offsets.
struct TreeDrawPlan
{
    uint32_t ordinal;
    int32_t lod;
    uint32_t instances;
    uint64_t byteOffset;
};
struct TreePlan
{
    std::vector<TreeDrawPlan> draws;
    uint64_t bytes = 0;
    uint64_t receiptBytes = 0;
};

// N6.1 rigid-body pipeline and per-slot dynamic uniform descriptor resources.
struct RigidState
{
    VkDevice device;
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool descriptorPool{};
    std::array<VkDescriptorSet, Ui::slotCount> sets{};
    std::map<VkFormat, VkPipeline> pipelines;

    explicit RigidState(VkDevice dev) : device(dev)
    {
        try
        {
            create();
        }
        catch (...)
        {
            destroy();
            throw;
        }
    }

    ~RigidState() { destroy(); }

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
        sets.fill(VK_NULL_HANDLE);
    }

    void create()
    {
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 1;
        setInfo.pBindings = &binding;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout),
            "create rigid descriptor set layout");

        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout),
            "create rigid pipeline layout");

        const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, Ui::slotCount};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = Ui::slotCount;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &descriptorPool),
            "create rigid descriptor pool");

        std::array<VkDescriptorSetLayout, Ui::slotCount> layouts{};
        layouts.fill(setLayout);
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = descriptorPool;
        alloc.descriptorSetCount = Ui::slotCount;
        alloc.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &alloc, sets.data()),
            "allocate rigid descriptor sets");
    }

    VkPipeline pipeline(VkFormat display)
    {
        check(display != VK_FORMAT_UNDEFINED, "invalid rigid display format");
        auto& handle = pipelines[display];
        if (handle) return handle;

        Shader vertex{device}, fragment{device};
        const VkPipelineShaderStageCreateInfo stages[]{
            vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, rigid_spv::vertex),
            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, rigid_spv::fragment)};
        const VkVertexInputBindingDescription binding{0, sizeof(level_rigid::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[]{
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = 2;
        vi.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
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
            "create rigid pipeline");
        return handle;
    }
};

struct RigidPlan
{
    bool active = false;
    level_rigid::Stream stream;
    std::vector<VkDeviceSize> vbOffsets;
    std::vector<VkDeviceSize> ibOffsets;
    std::vector<VkDeviceSize> uboOffsets;
    VkDeviceSize vbBytes = 0;
    VkDeviceSize ibBytes = 0;
    VkDeviceSize uboBytes = 0;
};

// N6.2 skinned pipeline and per-slot dynamic uniform descriptor resources.
struct SkinState
{
    VkDevice device;
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool descriptorPool{};
    std::array<VkDescriptorSet, Ui::slotCount> sets{};
    std::array<VkDescriptorSet, Ui::slotCount> handsSets{};
    std::map<VkFormat, VkPipeline> pipelines;

    explicit SkinState(VkDevice dev) : device(dev)
    {
        try
        {
            create();
        }
        catch (...)
        {
            destroy();
            throw;
        }
    }

    ~SkinState() { destroy(); }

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
        sets.fill(VK_NULL_HANDLE);
        handsSets.fill(VK_NULL_HANDLE);
    }

    void create()
    {
        VkDescriptorSetLayoutBinding bindings[2]{};
        bindings[0].binding = 0;
        bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        bindings[0].descriptorCount = 1;
        bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        bindings[1].binding = 1;
        bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        bindings[1].descriptorCount = 1;
        bindings[1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 2;
        setInfo.pBindings = bindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout),
            "create skin descriptor set layout");

        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout),
            "create skin pipeline layout");

        const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, Ui::slotCount * 4};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = Ui::slotCount * 2;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &descriptorPool),
            "create skin descriptor pool");

        std::array<VkDescriptorSetLayout, Ui::slotCount * 2> layouts{};
        layouts.fill(setLayout);
        std::array<VkDescriptorSet, Ui::slotCount * 2> allocated{};
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = descriptorPool;
        alloc.descriptorSetCount = Ui::slotCount * 2;
        alloc.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &alloc, allocated.data()),
            "allocate skin descriptor sets");
        for (uint32_t i = 0; i < Ui::slotCount; ++i)
        {
            sets[i] = allocated[i];
            handsSets[i] = allocated[Ui::slotCount + i];
        }
    }

    VkPipeline pipeline(VkFormat display)
    {
        check(display != VK_FORMAT_UNDEFINED, "invalid skin display format");
        auto& handle = pipelines[display];
        if (handle) return handle;

        Shader vertex{device}, fragment{device};
        const VkPipelineShaderStageCreateInfo stages[]{
            vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, skin_spv::vertex),
            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, skin_spv::fragment)};
        const VkVertexInputBindingDescription binding{0, sizeof(level_skin::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[]{
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(level_skin::Vertex, position)},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(level_skin::Vertex, normal)},
            {2, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(level_skin::Vertex, joints)},
            {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(level_skin::Vertex, weights)}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = 4;
        vi.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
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
            "create skin pipeline");
        return handle;
    }
};

struct SkinMeshUpload
{
    const level_skin::Mesh* mesh = nullptr;
    VkDeviceSize vbOffset = 0;
    VkDeviceSize ibOffset = 0;
};

struct SkinPlan
{
    bool active = false;
    level_skin::Stream stream;
    std::vector<SkinMeshUpload> uploads;
    std::vector<VkDeviceSize> vbOffsets;
    std::vector<VkDeviceSize> ibOffsets;
    std::vector<VkDeviceSize> constOffsets;
    std::vector<VkDeviceSize> paletteOffsets;
    VkDeviceSize vbBytes = 0;
    VkDeviceSize ibBytes = 0;
    VkDeviceSize constBytes = 0;
    VkDeviceSize paletteBytes = 0;
};
}

struct World::State
{
    VkDevice device;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memory{};
    vk_game::Log log;
    uint32_t generation;
    VkPipelineLayout layout{};
    std::unique_ptr<SurfaceState> surface;
    std::unique_ptr<RigidState> rigidState;
    std::unique_ptr<SkinState> skinState;
    // N7 M1 deferred main view: the sealed texture set, layouts and count are
    // retained through enableSurface; the deferred modules are created only
    // by enableDeferred and die with this State after queue idle, before the
    // borrowed Textures. One LightTargets per slot, the rest once per World.
    const Textures* textures = nullptr;
    const LevelGpu* levelGpu = nullptr; // uploadLevel route only
    std::array<std::unique_ptr<LightStage>, Ui::slotCount> lightStages;
    std::array<std::unique_ptr<SectionPasses>, Ui::slotCount> sectionPasses; // buffers live per slot
    bool deferredArmed = false;
    std::unique_ptr<DeferredSurface> deferredSurface;
    std::unique_ptr<DeferredModelAssets> deferredAssets;
    std::unique_ptr<DeferredModels> deferredModels;
    std::unique_ptr<DeferredWeather> deferredWeather;
    std::unique_ptr<DeferredLighting> deferredLighting;
    std::array<std::unique_ptr<LightTargets>, Ui::slotCount> lightTargets;
    VkDeviceSize minUniformOffsetAlignment = 256;
    std::map<std::pair<VkFormat, uint32_t>, VkPipeline> pipelines;
    std::array<std::unique_ptr<Slot>, Ui::slotCount> slots;
    struct Range { VkDeviceSize offset; uint32_t count, stride; };
    std::vector<Range> vertices, indices;
    MappedBuffer upload;
    VkBuffer geometry{};
    VkDeviceMemory allocation{};
    bool transferPending = true;
    // True when geometry belongs to a LevelGpu. The level then lives longer
    // than a scene, so frames bring their own scene generation.
    bool borrowed = false;
    uint32_t transferSlot = UINT32_MAX;
    std::filesystem::path captureRoot, capture;

    State(VkDevice dev, vk_game::Log callback, uint32_t id)
        : device(dev), log(callback), generation(id), upload(dev) {}

    ~State()
    {
        // N7 M1: deferred modules die first (the caller waited the queue idle
        // before World destruction), then the N6 states, all before the
        // borrowed Textures are released by the caller.
        for (auto& lt : lightTargets) lt.reset();
        deferredLighting.reset();
        deferredWeather.reset();
        deferredModels.reset();
        deferredAssets.reset();
        deferredSurface.reset();
        skinState.reset();
        rigidState.reset();
        surface.reset();
        for (auto& pair : pipelines)
            if (pair.second) vkDestroyPipeline(device, pair.second, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (geometry && !borrowed) vkDestroyBuffer(device, geometry, nullptr);
        if (allocation) vkFreeMemory(device, allocation, nullptr);
    }

    void prepare(VkPhysicalDevice physical)
    {
        this->physicalDevice = physical;
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(physical, &props);
        minUniformOffsetAlignment = std::max<VkDeviceSize>(16, props.limits.minUniformBufferOffsetAlignment);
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
    }

    void createLayout()
    {
        VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Constants)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.pushConstantRangeCount = 1;
        li.pPushConstantRanges = &pc;
        require(vkCreatePipelineLayout(device, &li, nullptr, &layout), "create world layout");
    }

    // The level's primary set is already uploaded and visible to vertex and
    // index reads; World only records its ranges.
    void create(VkPhysicalDevice physical, const LevelGpu& level)
    {
        borrowed = true;
        levelGpu = &level;
        transferPending = false;
        geometry = level.buffer(0);
        check(generation && geometry, "invalid level geometry");
        for (const auto& range : level.layout(0).vertices)
            vertices.push_back({range.offset, range.count, range.stride});
        for (const auto& range : level.layout(0).indices)
            indices.push_back({range.offset, range.count, range.stride});
        prepare(physical);
        createLayout();
    }

    void create(VkPhysicalDevice physical, const vk_game::WorldBuffers& src)
    {
        check(generation && src.vertices && src.indices && src.vbCount && src.ibCount, "invalid world sources");
        prepare(physical);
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
        createLayout();
        if (log) log("R5VK world staged generation=%u vbs=%u ibs=%u bytes=%llu", generation, src.vbCount, src.ibCount, bytes);
    }

    uint32_t drawLayout(const level_view::Draw& d) const
    {
        check(surface != nullptr, "surface pipeline is not enabled");
        check(d.vb < surface->uvOffsets.size(), "invalid surface vertex buffer");
        return surface->uvOffsets[d.vb];
    }

    void validateSurfaceDraw(const level_view::Draw& d, uint32_t index, bool tree) const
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
        if (tree)
            check(uvOffset == vk_game::treeLayout, "tree draw requires the tree vertex layout");
        else
            check(validStaticUvOffset(uvOffset), "unsupported surface vertex layout");
        check(d.baseVertex <= INT32_MAX && d.vertexCount && d.indexCount && d.indexCount % 3 == 0 &&
            uint64_t(d.baseVertex) + d.vertexCount <= vb.count &&
            uint64_t(d.firstIndex) + d.indexCount <= ib.count,
            "invalid surface draw range");
    }

    // N4.3 fail-closed tree-frame validation. The batch list must be a sorted
    // bijection onto the draws whose surface layout is vk_game::treeLayout.
    TreePlan validateTrees(const level_view::Draw* draws, uint32_t count,
        const vk_game::TreeBatch* batches, uint32_t batchCount) const
    {
        check(surface != nullptr, "tree frame requires a surface");
        check(draws || !count, "invalid tree draws");
        check(batches || !batchCount, "invalid tree batches");
        uint32_t treeDraws = 0;
        for (uint64_t i = 0; i < count; ++i)
            if (drawLayout(draws[i]) == vk_game::treeLayout)
                ++treeDraws;
        check(batchCount == treeDraws, "tree batch count does not match tree draws");

        for (uint64_t i = 0; i < count; ++i)
            validateSurfaceDraw(draws[i], static_cast<uint32_t>(i),
                drawLayout(draws[i]) == vk_game::treeLayout);

        TreePlan plan;
        plan.draws.reserve(batchCount);
        uint64_t totalInstances = 0;
        uint64_t bytes = 0;
        uint64_t receiptWords = 0;
        uint32_t batchIndex = 0;
        for (uint64_t i = 0; i < count; ++i)
        {
            if (drawLayout(draws[i]) != vk_game::treeLayout)
                continue;
            const vk_game::TreeBatch& batch = batches[batchIndex];
            check(uint64_t(batch.ordinal) == i, "tree batch ordinal is not the draw ordinal");
            if (batchIndex)
                check(batches[batchIndex - 1].ordinal < batch.ordinal,
                    "tree batches are not strictly sorted");
            check(batch.lod >= -1, "invalid tree lod");
            check(batch.count != 0, "empty tree batch");
            check(batch.instances != nullptr, "invalid tree instances");
            check(uint64_t(batch.count) * treeInstanceStride <= UINT32_MAX,
                "tree instance buffer size overflow");
            for (uint32_t n = 0; n < batch.count; ++n)
                for (uint32_t f = 0; f < treeInstanceFloats; ++f)
                    check(std::isfinite(batch.instances[n].data[f]),
                        "non-finite tree instance");
            totalInstances += batch.count;
            check(totalInstances <= UINT32_MAX, "tree instance count overflow");
            const uint64_t batchBytes = uint64_t(batch.count) * treeInstanceStride;
            check(bytes + batchBytes >= bytes && bytes + batchBytes <= UINT32_MAX,
                "tree instance buffer size overflow");
            receiptWords += 3ull + uint64_t(treeInstanceFloats) * batch.count;
            plan.draws.push_back({batch.ordinal, batch.lod, batch.count, bytes});
            bytes += batchBytes;
            ++batchIndex;
        }
        check(batchIndex == batchCount, "unconsumed tree batches");
        check(receiptWords <= uint64_t(SIZE_MAX) / 4u, "tree receipt size overflow");
        plan.bytes = bytes;
        plan.receiptBytes = receiptWords * 4u;
        return plan;
    }

    // N6.1 fail-closed rigid-stream validation before presenter acquisition.
    RigidPlan validateRigid(uint32_t expectedGeneration, const vk_game::RigidDraw* rigid,
        uint32_t rigidCount) const
    {
        RigidPlan plan;
        if (!rigid)
        {
            check(rigidCount == 0, "invalid rigid draw pointer");
            return plan;
        }
        plan.active = true;
        check((borrowed || expectedGeneration == generation) && expectedGeneration != 0, "invalid rigid generation");
        check(rigidCount <= level_rigid::detail::kMaxDraws, "rigid draw count exceeds limit");
        plan.stream.active = true;
        plan.stream.generation = expectedGeneration;
        plan.stream.draws.reserve(rigidCount);
        for (uint32_t i = 0; i < rigidCount; ++i)
        {
            const vk_game::RigidDraw& src = rigid[i];
            check(src.words[0] == i, "rigid receipt ordinal mismatch");
            check(src.words[12] == 0u || src.words[12] == 1u, "rigid receipt history flag invalid");
            check(src.words[13] == expectedGeneration, "rigid receipt generation mismatch");
            check(src.vertices != nullptr && src.vertexCount > 0 &&
                src.vertexCount <= level_rigid::detail::kMaxVertices,
                "invalid rigid vertex buffer");
            check(src.indices != nullptr && src.indexCount > 0 &&
                src.indexCount <= UINT32_MAX / sizeof(uint16_t),
                "invalid rigid index buffer");
            level_rigid::Draw d;
            d.object = src.words[1];
            d.lifetime = src.words[2];
            d.model = uint64_t(src.words[3]) | (uint64_t(src.words[4]) << 32);
            d.child = src.words[5];
            d.bone = src.words[6];
            d.mesh = uint64_t(src.words[7]) | (uint64_t(src.words[8]) << 32);
            d.first = src.words[9];
            d.count = src.words[10];
            d.vertices = src.words[11];
            d.history = src.words[12] != 0u;
            std::memcpy(d.world, &src.words[14], sizeof(d.world));
            std::memcpy(d.previous, &src.words[30], sizeof(d.previous));
            d.vb.resize(src.vertexCount);
            std::memcpy(d.vb.data(), src.vertices,
                size_t(src.vertexCount) * sizeof(level_rigid::Vertex));
            d.ib.assign(src.indices, src.indices + src.indexCount);
            plan.stream.draws.push_back(std::move(d));
        }
        check(level_rigid::validate(plan.stream), "rigid stream validation failed");

        const VkDeviceSize uboStride =
            (sizeof(RigidConstants) + minUniformOffsetAlignment - 1) & ~(minUniformOffsetAlignment - 1);
        plan.vbOffsets.reserve(plan.stream.draws.size());
        plan.ibOffsets.reserve(plan.stream.draws.size());
        plan.uboOffsets.reserve(plan.stream.draws.size());
        for (const auto& d : plan.stream.draws)
        {
            const VkDeviceSize drawVbBytes = VkDeviceSize(d.vb.size()) * sizeof(level_rigid::Vertex);
            const VkDeviceSize drawIbBytes = VkDeviceSize(d.ib.size()) * sizeof(uint16_t);
            plan.vbOffsets.push_back(plan.vbBytes);
            plan.vbBytes = (plan.vbBytes + drawVbBytes + 15) & ~VkDeviceSize(15);
            plan.ibOffsets.push_back(plan.ibBytes);
            plan.ibBytes = (plan.ibBytes + drawIbBytes + 3) & ~VkDeviceSize(3);
            plan.uboOffsets.push_back(plan.uboBytes);
            plan.uboBytes += uboStride;
        }
        check(plan.uboBytes <= UINT32_MAX, "rigid uniform buffer size overflow");
        return plan;
    }

    // Shared N6.2/N6.3 fail-closed skin-stream validation and upload planning.
    SkinPlan buildSkinPlan(uint32_t expectedGeneration, const vk_game::SkinDraw* skin,
        uint32_t skinCount) const
    {
        SkinPlan plan;
        check(skin != nullptr, "invalid skin draw pointer");
        plan.active = true;
        check((borrowed || expectedGeneration == generation) && expectedGeneration != 0, "invalid skin generation");
        check(skinCount <= level_skin::detail::kMaxDraws, "skin draw count exceeds limit");
        plan.stream.active = true;
        plan.stream.generation = expectedGeneration;
        plan.stream.draws.reserve(skinCount);

        struct MeshKey
        {
            const level_skin::Vertex* vertices = nullptr;
            uint32_t vertexCount = 0;
            const uint16_t* indices = nullptr;
            uint32_t indexCount = 0;
            uint32_t influences = 0;
            bool operator==(const MeshKey&) const = default;
        };
        struct MeshKeyHash
        {
            size_t operator()(const MeshKey& k) const noexcept
            {
                size_t h = std::hash<const void*>{}(k.vertices);
                h ^= std::hash<uint32_t>{}(k.vertexCount) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= std::hash<const void*>{}(k.indices) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= std::hash<uint32_t>{}(k.indexCount) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= std::hash<uint32_t>{}(k.influences) + 0x9e3779b9u + (h << 6) + (h >> 2);
                return h;
            }
        };
        std::unordered_map<MeshKey, std::shared_ptr<const level_skin::Mesh>, MeshKeyHash> meshCache;

        for (uint32_t i = 0; i < skinCount; ++i)
        {
            const vk_game::SkinDraw& src = skin[i];
            check(src.words[0] == i, "skin receipt ordinal mismatch");
            const uint32_t influences = src.words[11];
            const uint32_t boneCount = src.words[12];
            check(influences >= 1u && influences <= 4u, "invalid skin influences");
            check(boneCount >= 1u && boneCount <= level_skin::detail::kMaxBones, "invalid skin bone count");
            check(src.words[13] == 0u || src.words[13] == 1u, "skin receipt history flag invalid");
            check(src.words[14] == expectedGeneration, "skin receipt generation mismatch");
            check(src.palette != nullptr && src.previousPalette != nullptr, "invalid skin palette");
            check(src.vertices != nullptr && src.vertexCount > 0 &&
                src.vertexCount <= level_skin::detail::kMaxVertices,
                "invalid skin vertex buffer");
            check(src.indices != nullptr && src.indexCount > 0 &&
                src.indexCount <= UINT32_MAX / sizeof(uint16_t),
                "invalid skin index buffer");

            const MeshKey key{src.vertices, src.vertexCount, src.indices, src.indexCount, influences};
            auto it = meshCache.find(key);
            if (it == meshCache.end())
            {
                auto mesh = std::make_shared<level_skin::Mesh>();
                mesh->influences = influences;
                mesh->vb.resize(src.vertexCount);
                std::memcpy(mesh->vb.data(), src.vertices,
                    size_t(src.vertexCount) * sizeof(level_skin::Vertex));
                mesh->ib.assign(src.indices, src.indices + src.indexCount);
                it = meshCache.emplace(key, std::move(mesh)).first;
            }

            level_skin::Draw d;
            d.object = src.words[1];
            d.lifetime = src.words[2];
            d.model = uint64_t(src.words[3]) | (uint64_t(src.words[4]) << 32);
            d.child = src.words[5];
            d.mesh = uint64_t(src.words[6]) | (uint64_t(src.words[7]) << 32);
            d.first = src.words[8];
            d.count = src.words[9];
            d.vertices = src.words[10];
            d.history = src.words[13] != 0u;
            std::memcpy(d.world, &src.words[15], sizeof(d.world));
            std::memcpy(d.previous, &src.words[31], sizeof(d.previous));
            d.geometry = it->second;
            d.palette.resize(boneCount);
            std::memcpy(d.palette.data(), src.palette,
                size_t(boneCount) * sizeof(level_skin::Bone));
            d.previousPalette.resize(boneCount);
            std::memcpy(d.previousPalette.data(), src.previousPalette,
                size_t(boneCount) * sizeof(level_skin::Bone));
            plan.stream.draws.push_back(std::move(d));
        }
        check(level_skin::validate(plan.stream), "skin stream validation failed");

        const VkDeviceSize constStride =
            (sizeof(SkinConstants) + minUniformOffsetAlignment - 1) & ~(minUniformOffsetAlignment - 1);
        const VkDeviceSize paletteStride =
            (sizeof(SkinPalettes) + minUniformOffsetAlignment - 1) & ~(minUniformOffsetAlignment - 1);
        std::unordered_map<const level_skin::Mesh*, std::pair<VkDeviceSize, VkDeviceSize>> meshOffsets;
        plan.vbOffsets.reserve(plan.stream.draws.size());
        plan.ibOffsets.reserve(plan.stream.draws.size());
        plan.constOffsets.reserve(plan.stream.draws.size());
        plan.paletteOffsets.reserve(plan.stream.draws.size());
        for (const auto& d : plan.stream.draws)
        {
            const level_skin::Mesh* mesh = d.geometry.get();
            auto offsetIt = meshOffsets.find(mesh);
            if (offsetIt == meshOffsets.end())
            {
                const VkDeviceSize drawVbBytes = VkDeviceSize(mesh->vb.size()) * sizeof(level_skin::Vertex);
                const VkDeviceSize drawIbBytes = VkDeviceSize(mesh->ib.size()) * sizeof(uint16_t);
                const VkDeviceSize vbOff = plan.vbBytes;
                const VkDeviceSize ibOff = plan.ibBytes;
                plan.vbBytes = (plan.vbBytes + drawVbBytes + 15) & ~VkDeviceSize(15);
                plan.ibBytes = (plan.ibBytes + drawIbBytes + 3) & ~VkDeviceSize(3);
                plan.uploads.push_back({mesh, vbOff, ibOff});
                offsetIt = meshOffsets.emplace(mesh, std::make_pair(vbOff, ibOff)).first;
            }
            plan.vbOffsets.push_back(offsetIt->second.first);
            plan.ibOffsets.push_back(offsetIt->second.second);
            plan.constOffsets.push_back(plan.constBytes);
            plan.constBytes += constStride;
            plan.paletteOffsets.push_back(plan.paletteBytes);
            plan.paletteBytes += paletteStride;
        }
        check(plan.constBytes <= UINT32_MAX, "skin constant buffer size overflow");
        check(plan.paletteBytes <= UINT32_MAX, "skin palette buffer size overflow");
        return plan;
    }

    // N6.2 fail-closed skin-stream validation before presenter acquisition.
    SkinPlan validateSkin(uint32_t expectedGeneration, const vk_game::SkinDraw* skin,
        uint32_t skinCount) const
    {
        return buildSkinPlan(expectedGeneration, skin, skinCount);
    }

    // N6.3 fail-closed hands-stream validation before presenter acquisition.
    SkinPlan validateHands(uint32_t expectedGeneration, const float* vp,
        const vk_game::SkinDraw* hands, uint32_t handCount,
        const float* handsProjection) const
    {
        check(vp != nullptr, "invalid world projection for hands");
        check(handsProjection != nullptr, "invalid hands projection");
        SkinPlan plan = buildSkinPlan(expectedGeneration, hands, handCount);
        level_view::View view{};
        view.pip = false;
        std::memcpy(view.viewProjection, vp, sizeof(view.viewProjection));
        view.skin.active = true;
        view.skin.generation = expectedGeneration;
        view.hands = plan.stream;
        std::memcpy(view.handsProjection, handsProjection, sizeof(view.handsProjection));
        std::string handsError;
        if (!level_hands::validate(view, handsError))
            throw std::runtime_error("hands stream validation failed: " + handsError);
        return plan;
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

    Slot& prepare(const vkwsi::Frame& frame, bool treeFrame, bool rigidActive, bool skinActive, bool handsActive,
        bool deferredActive = false)
    {
        auto& slot = slots.at(frame.slot);
        // N7 M1: every slot on an armed device (including the legacy handsFrame
        // boot and any slot created before enableDeferred) needs SAMPLED usage
        // on the R32_UINT object ID target; unarmed routes keep legacy usage.
        const bool wantSampledId = deferredArmed || deferredActive;
        if (!slot || slot->extent.width != frame.extent.width || slot->extent.height != frame.extent.height ||
            (wantSampledId && !slot->idSampled))
        {
            slot = std::make_unique<Slot>(device);
            slot->extent = frame.extent;
            slot->idSampled = wantSampledId;
            slot->targets[0].create(device, memory, frame.extent, idFormat,
                wantSampledId ? VK_IMAGE_USAGE_SAMPLED_BIT : VkImageUsageFlags(0));
            slot->targets[1].create(device, memory, frame.extent, colorFormat);
            slot->targets[2].create(device, memory, frame.extent, depthFormat, VK_IMAGE_USAGE_SAMPLED_BIT);
        }
        slot->issued.clear();
        slot->trees.clear();
        slot->rigid.clear();
        slot->skin.clear();
        slot->hands.clear();
        slot->treeFrame = treeFrame;
        slot->rigidActive = rigidActive;
        slot->skinActive = skinActive;
        slot->handsActive = handsActive;
        slot->deferredActive = deferredActive;
        if (!capture.empty())
            slot->readback.ensure(memory, VkDeviceSize(frame.extent.width) * frame.extent.height * 12,
                VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
        for (auto& t : slot->targets) t.transition(frame.cmd, false);
        return *slot;
    }

    // N4.4 per-slot Atmosphere UBO. This is called only after
    // presenter.beginFrame has waited frame.slot's fence, so replacing or
    // rewriting the mapping cannot race a previous submission. The descriptor
    // points at exactly the 80-byte level_view::Atmosphere range.
    void prepareAtmosphere(const vkwsi::Frame& frame, Slot& slot,
        const level_view::Atmosphere& atmosphere)
    {
        check(surface != nullptr, "lit frame requires a surface");
        check(frame.slot < Ui::slotCount, "invalid atmosphere frame slot");
        slot.atmosphere.ensure(memory, sizeof(level_view::Atmosphere),
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        check(slot.atmosphere.mapped != nullptr, "invalid atmosphere mapping");
        std::memcpy(slot.atmosphere.mapped, &atmosphere, sizeof(level_view::Atmosphere));
        slot.atmosphere.flush();

        const VkDescriptorSet set = surface->atmosphereSets[frame.slot];
        check(set != VK_NULL_HANDLE, "invalid atmosphere descriptor set");
        const VkDescriptorBufferInfo buffer{slot.atmosphere.buffer, 0,
            sizeof(level_view::Atmosphere)};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &buffer;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }

    // N6.1 per-slot growable mapped VB/IB and dynamic UBO for rigid draws.
    // Called only after presenter.beginFrame has waited frame.slot's fence.
    void prepareRigid(const vkwsi::Frame& frame, Slot& slot, const float* vp,
        const RigidPlan& plan)
    {
        if (!plan.active || plan.stream.draws.empty())
            return;
        if (!rigidState)
            rigidState = std::make_unique<RigidState>(device);
        check(frame.slot < Ui::slotCount, "invalid rigid frame slot");
        slot.rigidVb.ensure(memory, plan.vbBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        slot.rigidIb.ensure(memory, plan.ibBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        slot.rigidUniforms.ensure(memory, plan.uboBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        check(slot.rigidVb.mapped && slot.rigidIb.mapped && slot.rigidUniforms.mapped,
            "invalid rigid buffer mapping");
        for (size_t i = 0; i < plan.stream.draws.size(); ++i)
        {
            const auto& d = plan.stream.draws[i];
            std::memcpy(slot.rigidVb.mapped + plan.vbOffsets[i], d.vb.data(),
                d.vb.size() * sizeof(level_rigid::Vertex));
            std::memcpy(slot.rigidIb.mapped + plan.ibOffsets[i], d.ib.data(),
                d.ib.size() * sizeof(uint16_t));
            RigidConstants rc{};
            std::memcpy(rc.vp, vp, sizeof(rc.vp));
            std::memcpy(rc.world, d.world, sizeof(rc.world));
            std::memcpy(rc.previous, d.previous, sizeof(rc.previous));
            rc.id = 0x80000000u | static_cast<uint32_t>(i);
            std::memcpy(slot.rigidUniforms.mapped + plan.uboOffsets[i], &rc, sizeof(rc));
        }
        slot.rigidVb.flush();
        slot.rigidIb.flush();
        slot.rigidUniforms.flush();

        const VkDescriptorSet set = rigidState->sets[frame.slot];
        check(set != VK_NULL_HANDLE, "invalid rigid descriptor set");
        const VkDescriptorBufferInfo bufferInfo{slot.rigidUniforms.buffer, 0, sizeof(RigidConstants)};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        write.pBufferInfo = &bufferInfo;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }

    // Shared N6.2/N6.3 per-slot growable mapped VB/IB and dynamic UBO buffers.
    // Called only after presenter.beginFrame has waited frame.slot's fence.
    void prepareSkinPlan(const vkwsi::Frame& frame, MappedBuffer& vb, MappedBuffer& ib,
        MappedBuffer& uniforms, MappedBuffer& palettes, VkDescriptorSet set,
        const float* vp, uint32_t idBase, const SkinPlan& plan)
    {
        if (!plan.active || plan.stream.draws.empty())
            return;
        if (!skinState)
            skinState = std::make_unique<SkinState>(device);
        check(frame.slot < Ui::slotCount, "invalid skin frame slot");
        vb.ensure(memory, plan.vbBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        ib.ensure(memory, plan.ibBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        uniforms.ensure(memory, plan.constBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        palettes.ensure(memory, plan.paletteBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        check(vb.mapped && ib.mapped && uniforms.mapped && palettes.mapped,
            "invalid skin buffer mapping");
        for (const auto& u : plan.uploads)
        {
            std::memcpy(vb.mapped + u.vbOffset, u.mesh->vb.data(),
                u.mesh->vb.size() * sizeof(level_skin::Vertex));
            std::memcpy(ib.mapped + u.ibOffset, u.mesh->ib.data(),
                u.mesh->ib.size() * sizeof(uint16_t));
        }
        for (size_t i = 0; i < plan.stream.draws.size(); ++i)
        {
            const auto& d = plan.stream.draws[i];
            SkinConstants sc{};
            std::memcpy(sc.vp, vp, sizeof(sc.vp));
            std::memcpy(sc.world, d.world, sizeof(sc.world));
            std::memcpy(sc.previous, d.previous, sizeof(sc.previous));
            sc.id = idBase | static_cast<uint32_t>(i);
            std::memcpy(uniforms.mapped + plan.constOffsets[i], &sc, sizeof(sc));

            uint8_t* palDst = palettes.mapped + plan.paletteOffsets[i];
            std::memset(palDst, 0, sizeof(SkinPalettes));
            std::memcpy(palDst + offsetof(SkinPalettes, current), d.palette.data(),
                d.palette.size() * sizeof(level_skin::Bone));
            std::memcpy(palDst + offsetof(SkinPalettes, previous), d.previousPalette.data(),
                d.previousPalette.size() * sizeof(level_skin::Bone));
        }
        vb.flush();
        ib.flush();
        uniforms.flush();
        palettes.flush();

        check(set != VK_NULL_HANDLE, "invalid skin descriptor set");
        const VkDescriptorBufferInfo constInfo{uniforms.buffer, 0, sizeof(SkinConstants)};
        const VkDescriptorBufferInfo paletteInfo{palettes.buffer, 0, sizeof(SkinPalettes)};
        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = set;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[0].pBufferInfo = &constInfo;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = set;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[1].pBufferInfo = &paletteInfo;
        vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
    }

    void prepareSkin(const vkwsi::Frame& frame, Slot& slot, const float* vp,
        const SkinPlan& plan)
    {
        if (!plan.active || plan.stream.draws.empty())
            return;
        if (!skinState)
            skinState = std::make_unique<SkinState>(device);
        prepareSkinPlan(frame, slot.skinVb, slot.skinIb, slot.skinUniforms,
            slot.skinPalettes, skinState->sets[frame.slot], vp, 0xc0000000u, plan);
    }

    void prepareHands(const vkwsi::Frame& frame, Slot& slot, const float* handsProjection,
        const SkinPlan& plan)
    {
        if (!plan.active || plan.stream.draws.empty())
            return;
        if (!skinState)
            skinState = std::make_unique<SkinState>(device);
        prepareSkinPlan(frame, slot.handsVb, slot.handsIb, slot.handsUniforms,
            slot.handsPalettes, skinState->handsSets[frame.slot], handsProjection,
            0xe0000000u, plan);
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

    static constexpr uint32_t maxDeferredDraws = 16384u;
    struct DeferredPlans
    {
        TreePlan tree;
        RigidPlan rigid;
        SkinPlan skin;
        SkinPlan hands;
    };

    DeferredPlans validateDeferredFrame(const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet) const
    {
        check(deferredArmed, "deferred path is not armed");
        check(scene.generation != 0 && (borrowed || scene.generation == generation), "invalid deferred generation");
        check(packet.generation == scene.generation, "deferred packet generation mismatch");
        check(scene.capturePlay >= -1, "invalid deferred capture play");
        check(scene.vp != nullptr, "invalid deferred view");
        for (uint32_t i = 0; i < 16; ++i)
        {
            check(std::isfinite(scene.vp[i]), "invalid deferred camera");
            check(std::isfinite(packet.view[i]) && std::isfinite(packet.projection[i]),
                "invalid deferred packet matrices");
        }
        check(scene.atmosphere != nullptr && level_atmosphere::validate(*scene.atmosphere),
            "invalid deferred atmosphere");
        // N6 active stream sentinels: rigid, skin, hands and handsProjection
        // must all be non-null even when counts are zero so main.rigid/skin/hands
        // are always active.
        check(scene.rigid != nullptr && scene.skin != nullptr, "invalid skin frame");
        check(scene.hands != nullptr && scene.handsProjection != nullptr, "invalid hands frame");
        // Proper identity matching on all four streams: the packet rows mirror
        // the scene draw and N6 stream counts exactly.
        check(packet.staticMaterialCount == scene.count && packet.staticGlossCount == scene.count &&
            packet.staticHemiCount == scene.count, "deferred static stream count mismatch");
        check(packet.rigidCount == scene.rigidCount && packet.skinCount == scene.skinCount &&
            packet.handCount == scene.handCount, "deferred model stream count mismatch");
        // Surface draw limits and array pointers before indexing scene.draws/batches.
        check(scene.count <= maxDeferredDraws, "deferred draw count exceeds limit");
        check(scene.batchCount <= scene.count, "deferred tree batch count exceeds draw count");
        check(scene.draws != nullptr || scene.count == 0, "invalid tree draws");
        check(scene.batches != nullptr || scene.batchCount == 0, "invalid tree batches");

        DeferredPlans plans;
        plans.tree = validateTrees(scene.draws, scene.count, scene.batches, scene.batchCount);
        plans.rigid = validateRigid(scene.generation, scene.rigid, scene.rigidCount);
        plans.skin = validateSkin(scene.generation, scene.skin, scene.skinCount);
        plans.hands = validateHands(scene.generation, scene.vp, scene.hands, scene.handCount,
            scene.handsProjection);
        // Pre-acquire packet validators and module validation, all before the
        // presenter is opened.
        DeferredWeather::validate(packet);
        DeferredLighting::validate(packet, *scene.atmosphere);
        deferredSurface->validate(scene, packet);
        deferredAssets->validate(scene, packet);
        return plans;
    }
};

World::World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const vk_game::WorldBuffers& sources)
    : state_(std::make_unique<State>(device, log, sources.generation))
{
    state_->create(physical, sources);
}

World::World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const LevelGpu& level)
    : state_(std::make_unique<State>(device, log, level.generation()))
{
    state_->create(physical, level);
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
    // N7 M1: retain the borrowed sealed texture set, layouts and count so the
    // deferred modules can be armed later in this generation.
    s.textures = &textures;
    if (s.log)
        s.log("R5VK surface ready generation=%u bindings=%u vbs=%u textures=%u",
            s.generation, bindingCount, vbCount, textureCount);
}

void World::enableDeferred()
{
    auto& s = *state_;
    check(s.surface != nullptr, "deferred requires an enabled surface");
    check(s.textures != nullptr, "deferred requires sealed textures");
    check(!s.deferredArmed, "deferred already armed");
    check(s.physicalDevice != VK_NULL_HANDLE, "invalid deferred physical device");
    // N7 M1 armed path: G-buffer and FP16 sampled/attachment/blending/
    // transfer feature bits, plus sampled usage on the R32_UINT ID plane.
    const auto requireFormat = [&](VkFormat format, VkFormatFeatureFlags required) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(s.physicalDevice, format, &props);
        check((props.optimalTilingFeatures & required) == required,
            "unsupported deferred format features");
    };
    requireFormat(idFormat, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT);
    requireFormat(colorFormat, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT);
    constexpr VkFormat fp16Format = VK_FORMAT_R16G16B16A16_SFLOAT;
    requireFormat(fp16Format, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT);
    requireFormat(depthFormat, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT);
    try
    {
        s.deferredSurface = std::make_unique<DeferredSurface>(s.physicalDevice, s.device, s.log,
            *s.textures, s.surface->textureCount, s.surface->bindings, s.surface->uvOffsets);
        s.deferredAssets = std::make_unique<DeferredModelAssets>(s.physicalDevice, s.device, s.log);
        s.deferredModels = std::make_unique<DeferredModels>(s.physicalDevice, s.device, s.log,
            s.textures->sampler());
        s.deferredWeather = std::make_unique<DeferredWeather>(
            s.physicalDevice, s.device, s.textures->samplerInfo(), s.log);
        s.deferredLighting = std::make_unique<DeferredLighting>(s.physicalDevice, s.device, s.log);
        for (uint32_t i = 0; i < Ui::slotCount; ++i)
            s.lightTargets[i] = std::make_unique<LightTargets>(s.physicalDevice, s.device, s.log);
    }
    catch (...)
    {
        for (auto& lt : s.lightTargets) lt.reset();
        s.deferredLighting.reset();
        s.deferredWeather.reset();
        s.deferredModels.reset();
        s.deferredAssets.reset();
        s.deferredSurface.reset();
        throw;
    }
    s.deferredArmed = true;
    if (s.log)
        s.log("R5VK deferred armed generation=%u", s.generation);
}

void World::validateDeferred(const vk_game::FlatScene& scene, const vk_game::DeferredPacket& packet) const
{
    (void)state_->validateDeferredFrame(scene, packet);
}

void World::record(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay)
{
    recordFrame(frame, vp, draws, count, capturePlay, false, nullptr, 0, false, nullptr);
}

void World::recordTrees(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches, uint32_t batchCount)
{
    recordFrame(frame, vp, draws, count, capturePlay, true, batches, batchCount, false, nullptr);
}

void World::recordLit(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches, uint32_t batchCount,
    const level_view::Atmosphere* atmosphere)
{
    recordFrame(frame, vp, draws, count, capturePlay, true, batches, batchCount, true, atmosphere);
}

void World::recordRigid(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches, uint32_t batchCount,
    const level_view::Atmosphere* atmosphere, const vk_game::RigidDraw* rigid, uint32_t rigidCount)
{
    recordFrame(frame, vp, draws, count, capturePlay, true, batches, batchCount, true, atmosphere,
        true, rigid, rigidCount);
}

void World::recordSkin(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches, uint32_t batchCount,
    const level_view::Atmosphere* atmosphere, const vk_game::RigidDraw* rigid, uint32_t rigidCount,
    const vk_game::SkinDraw* skin, uint32_t skinCount)
{
    recordFrame(frame, vp, draws, count, capturePlay, true, batches, batchCount, true, atmosphere,
        true, rigid, rigidCount, true, skin, skinCount);
}

void World::recordHands(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches, uint32_t batchCount,
    const level_view::Atmosphere* atmosphere, const vk_game::RigidDraw* rigid, uint32_t rigidCount,
    const vk_game::SkinDraw* skin, uint32_t skinCount,
    const vk_game::SkinDraw* hands, uint32_t handCount,
    const float* handsProjection,
    Flat* flat, const level_ui::Frame* flatUi, level_ui::Result* flatResult)
{
    recordFrame(frame, vp, draws, count, capturePlay, true, batches, batchCount, true, atmosphere,
        true, rigid, rigidCount, true, skin, skinCount, true, hands, handCount, handsProjection,
        flat, flatUi, flatResult);
}

void World::validateTreeFrame(const level_view::Draw* draws, uint32_t count,
    const vk_game::TreeBatch* batches, uint32_t batchCount) const
{
    state_->validateTrees(draws, count, batches, batchCount);
}

void World::validateRigidFrame(uint32_t generation, const vk_game::RigidDraw* rigid,
    uint32_t rigidCount) const
{
    state_->validateRigid(generation, rigid, rigidCount);
}

void World::validateSkinFrame(uint32_t generation, const vk_game::SkinDraw* skin,
    uint32_t skinCount) const
{
    state_->validateSkin(generation, skin, skinCount);
}

void World::validateHandsFrame(uint32_t generation, const float* vp,
    const vk_game::SkinDraw* hands, uint32_t handCount,
    const float* handsProjection) const
{
    state_->validateHands(generation, vp, hands, handCount, handsProjection);
}

void World::recordFrame(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, bool treeFrame, const vk_game::TreeBatch* batches,
    uint32_t batchCount, bool litFrame, const level_view::Atmosphere* atmosphere,
    bool rigidFrame, const vk_game::RigidDraw* rigid, uint32_t rigidCount,
    bool skinFrame, const vk_game::SkinDraw* skin, uint32_t skinCount,
    bool handsFrame, const vk_game::SkinDraw* hands, uint32_t handCount,
    const float* handsProjection,
    Flat* flat, const level_ui::Frame* flatUi, level_ui::Result* flatResult)
{
    auto& s = *state_;
    check(vp && (draws || !count), "invalid world view");
    check(!litFrame || (treeFrame && atmosphere), "invalid lit frame");
    check(!rigidFrame || litFrame, "invalid rigid frame");
    check(!skinFrame || (rigidFrame && rigid != nullptr && skin != nullptr), "invalid skin frame");
    check(!handsFrame || (skinFrame && hands != nullptr && handsProjection != nullptr), "invalid hands frame");
    TreePlan treePlan;
    if (treeFrame)
        treePlan = s.validateTrees(draws, count, batches, batchCount);
    else if (s.surface)
        for (uint32_t i = 0; i < count; ++i)
            s.validateSurfaceDraw(draws[i], i, false);
    RigidPlan rigidPlan;
    if (rigidFrame)
        rigidPlan = s.validateRigid(s.generation, rigid, rigidCount);
    SkinPlan skinPlan;
    if (skinFrame)
        skinPlan = s.validateSkin(s.generation, skin, skinCount);
    SkinPlan handsPlan;
    if (handsFrame)
        handsPlan = s.validateHands(s.generation, vp, hands, handCount, handsProjection);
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
    auto& slot = s.prepare(frame, treeFrame, rigidPlan.active, skinPlan.active, handsPlan.active);
    if (litFrame)
        s.prepareAtmosphere(frame, slot, *atmosphere);
    if (rigidPlan.active && !rigidPlan.stream.draws.empty())
        s.prepareRigid(frame, slot, pc.vp, rigidPlan);
    if (skinPlan.active && !skinPlan.stream.draws.empty())
        s.prepareSkin(frame, slot, pc.vp, skinPlan);
    if (handsPlan.active && !handsPlan.stream.draws.empty())
        s.prepareHands(frame, slot, handsProjection, handsPlan);
    // N4.3: presenter.beginFrame has already waited this slot's fence, so the
    // per-slot instance buffer can be grown/reused and written now. The copy is
    // the only use of borrowed tree instance pointers; nothing is retained.
    if (treeFrame && treePlan.bytes)
    {
        slot.instances.ensure(s.memory, treePlan.bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        for (size_t b = 0; b < treePlan.draws.size(); ++b)
        {
            const auto& plan = treePlan.draws[b];
            const auto& batch = batches[b];
            std::memcpy(slot.instances.mapped + plan.byteOffset, batch.instances,
                uint64_t(plan.instances) * treeInstanceStride);
        }
        slot.instances.flush();
    }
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
    if (litFrame)
    {
        // N4.4 atmosphere sky, first in the same three-target rendering scope.
        // The sky writes id=0 and both colors, never depth; the geometry below
        // then overwrites its own pixels with lit surfaces. The already-set
        // negative-height viewport matches the DX12 path.
        check(s.surface != nullptr, "sky requires a surface");
        check(slot.atmosphere.buffer != VK_NULL_HANDLE &&
            slot.atmosphere.capacity >= sizeof(level_view::Atmosphere),
            "invalid sky atmosphere buffer");
        const VkDescriptorSet atmosphereSet = s.surface->atmosphereSets[frame.slot];
        check(atmosphereSet != VK_NULL_HANDLE, "invalid sky atmosphere descriptor");
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.surface->sky(frame.format));
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
            s.surface->litLayout, 1, 1, &atmosphereSet, 0, nullptr);
        vkCmdPushConstants(cmd, s.surface->litLayout,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
            0, sizeof(surfacePc), &surfacePc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    uint64_t triangles = 0;
    uint32_t stride = 0;
    uint32_t surfaceMaterial = UINT32_MAX;
    VkPipeline boundSurfacePipeline = VK_NULL_HANDLE;
    uint32_t treeCursor = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto& d = draws[i];
        const TreeDrawPlan* treeDraw = nullptr;
        if (s.surface)
        {
            const auto& vb = s.vertices[d.vb];
            const auto& ib = s.indices[d.ib];
            const auto& binding = s.surface->bindings[d.material];
            const uint32_t uvOffset = s.surface->uvOffsets[d.vb];
            const bool treeLayout = treeFrame && uvOffset == vk_game::treeLayout;
            if (treeLayout)
            {
                check(treeCursor < treePlan.draws.size(), "missing tree draw plan");
                treeDraw = &treePlan.draws[treeCursor];
            }
            const VkPipeline pipeline = s.surface->pipeline(frame.format, uvOffset, litFrame);
            if (pipeline != boundSurfacePipeline)
            {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                boundSurfacePipeline = pipeline;
                surfaceMaterial = UINT32_MAX;
            }
            if (surfaceMaterial != d.material)
            {
                if (litFrame)
                {
                    const VkDescriptorSet descriptorSets[]{
                        s.surface->sets[d.material],
                        s.surface->atmosphereSets[frame.slot]};
                    check(descriptorSets[0] != VK_NULL_HANDLE &&
                        descriptorSets[1] != VK_NULL_HANDLE,
                        "invalid lit material or atmosphere descriptor");
                    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                        s.surface->litLayout, 0, 2, descriptorSets, 0, nullptr);
                }
                else
                {
                    const VkDescriptorSet set = s.surface->sets[d.material];
                    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                        s.surface->layout, 0, 1, &set, 0, nullptr);
                }
                surfaceMaterial = d.material;
            }
            if (treeDraw)
            {
                const VkBuffer vertexBuffers[]{s.geometry, slot.instances.buffer};
                const VkDeviceSize offsets[]{vb.offset, treeDraw->byteOffset};
                vkCmdBindVertexBuffers(cmd, 0, 2, vertexBuffers, offsets);
            }
            else
            {
                vkCmdBindVertexBuffers(cmd, 0, 1, &s.geometry, &vb.offset);
            }
            vkCmdBindIndexBuffer(cmd, s.geometry, ib.offset, VK_INDEX_TYPE_UINT16);
            surfacePc.visual = d.visual;
            surfacePc.material = d.material;
            surfacePc.kind = static_cast<uint32_t>(binding.kind);
            surfacePc.scale = binding.scale;
            surfacePc.alphaRef = binding.alphaRef;
            vkCmdPushConstants(cmd, litFrame ? s.surface->litLayout : s.surface->layout,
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
        const uint32_t instanceCount = treeDraw ? treeDraw->instances : 1u;
        vkCmdDrawIndexed(cmd, d.indexCount, instanceCount, d.firstIndex,
            static_cast<int32_t>(d.baseVertex), 0);
        triangles += uint64_t(d.indexCount / 3) * instanceCount;
        if (!s.capture.empty())
        {
            char line[160];
            const int len = std::snprintf(line, sizeof(line), "%u %u %u %u %u %u %u %u %u %u\n",
                d.ordinal, d.visual, d.material, d.vb, d.ib, d.stride, d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount);
            check(len > 0 && size_t(len) < sizeof(line), "invalid world receipt");
            slot.issued.append(line, len);
            if (treeDraw)
            {
                // Receipt from the actual packed instance-buffer words and
                // the same ordinal/lod/count used by the indexed draw.
                appendLe32(slot.trees, d.ordinal);
                appendLe32(slot.trees, static_cast<uint32_t>(treeDraw->lod));
                appendLe32(slot.trees, treeDraw->instances);
                const uint8_t* words = slot.instances.mapped + treeDraw->byteOffset;
                const uint64_t wordCount = uint64_t(treeDraw->instances) * treeInstanceFloats;
                for (uint64_t w = 0; w < wordCount; ++w)
                {
                    uint32_t bits;
                    std::memcpy(&bits, words + w * sizeof(bits), sizeof(bits));
                    appendLe32(slot.trees, bits);
                }
            }
        }
        if (treeDraw) ++treeCursor;
    }
    check(!treeFrame || treeCursor == treePlan.draws.size(), "unconsumed tree draws");
    if (treeFrame && !s.capture.empty())
        check(slot.trees.size() == treePlan.receiptBytes, "invalid tree receipt size");
    if (rigidPlan.active)
    {
        if (!rigidPlan.stream.draws.empty())
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.rigidState->pipeline(frame.format));
            const VkDescriptorSet rigidSet = s.rigidState->sets[frame.slot];
            for (uint32_t i = 0; i < static_cast<uint32_t>(rigidPlan.stream.draws.size()); ++i)
            {
                const auto& d = rigidPlan.stream.draws[i];
                const VkDeviceSize vbOffset = rigidPlan.vbOffsets[i];
                const uint32_t uboOffset = static_cast<uint32_t>(rigidPlan.uboOffsets[i]);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    s.rigidState->layout, 0, 1, &rigidSet, 1, &uboOffset);
                vkCmdBindVertexBuffers(cmd, 0, 1, &slot.rigidVb.buffer, &vbOffset);
                vkCmdBindIndexBuffer(cmd, slot.rigidIb.buffer, rigidPlan.ibOffsets[i], VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(cmd, d.count, 1, d.first, 0, 0);
                triangles += uint64_t(d.count / 3);
            }
        }
        if (!s.capture.empty())
        {
            const std::vector<uint32_t> words = level_rigid::receipt(rigidPlan.stream);
            slot.rigid.reserve(words.size() * 4u);
            for (uint32_t w : words)
                appendLe32(slot.rigid, w);
        }
    }
    if (skinPlan.active)
    {
        if (!skinPlan.stream.draws.empty())
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.skinState->pipeline(frame.format));
            const VkDescriptorSet skinSet = s.skinState->sets[frame.slot];
            for (uint32_t i = 0; i < static_cast<uint32_t>(skinPlan.stream.draws.size()); ++i)
            {
                const auto& d = skinPlan.stream.draws[i];
                const VkDeviceSize vbOffset = skinPlan.vbOffsets[i];
                const uint32_t dynamicOffsets[2]{
                    static_cast<uint32_t>(skinPlan.constOffsets[i]),
                    static_cast<uint32_t>(skinPlan.paletteOffsets[i])};
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    s.skinState->layout, 0, 1, &skinSet, 2, dynamicOffsets);
                vkCmdBindVertexBuffers(cmd, 0, 1, &slot.skinVb.buffer, &vbOffset);
                vkCmdBindIndexBuffer(cmd, slot.skinIb.buffer, skinPlan.ibOffsets[i], VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(cmd, d.count, 1, d.first, 0, 0);
                triangles += uint64_t(d.count / 3);
            }
        }
        if (!s.capture.empty())
        {
            const std::vector<uint32_t> words = level_skin::receipt(skinPlan.stream);
            slot.skin.reserve(words.size() * 4u);
            for (uint32_t w : words)
                appendLe32(slot.skin, w);
        }
    }
    if (handsPlan.active)
    {
        if (!handsPlan.stream.draws.empty())
        {
            const VkViewport handsVp{0.f, h, static_cast<float>(frame.extent.width), -h, 0.f, 0.02f};
            vkCmdSetViewport(cmd, 0, 1, &handsVp);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.skinState->pipeline(frame.format));
            const VkDescriptorSet handsSet = s.skinState->handsSets[frame.slot];
            for (uint32_t i = 0; i < static_cast<uint32_t>(handsPlan.stream.draws.size()); ++i)
            {
                const auto& d = handsPlan.stream.draws[i];
                const VkDeviceSize vbOffset = handsPlan.vbOffsets[i];
                const uint32_t dynamicOffsets[2]{
                    static_cast<uint32_t>(handsPlan.constOffsets[i]),
                    static_cast<uint32_t>(handsPlan.paletteOffsets[i])};
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    s.skinState->layout, 0, 1, &handsSet, 2, dynamicOffsets);
                vkCmdBindVertexBuffers(cmd, 0, 1, &slot.handsVb.buffer, &vbOffset);
                vkCmdBindIndexBuffer(cmd, slot.handsIb.buffer, handsPlan.ibOffsets[i], VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(cmd, d.count, 1, d.first, 0, 0);
                triangles += uint64_t(d.count / 3);
            }
            vkCmdSetViewport(cmd, 0, 1, &vpRect);
        }
        if (!s.capture.empty())
        {
            const std::vector<uint32_t> words = level_skin::receipt(handsPlan.stream);
            slot.hands.reserve(words.size() * 4u);
            for (uint32_t w : words)
                appendLe32(slot.hands, w);
        }
    }
    vkCmdEndRendering(cmd);
    if (!s.capture.empty()) State::copyPlanes(frame, slot);
    // Extension point: subsequent flat gameplay UI pass renders onto frame.image/frame.view
    // after scene copyPlanes and before testlabel::record.
    if (flat && flatUi && flatResult)
        flat->record(frame, *flatUi, *flatResult);
#if defined(OGSR_VK_TEST_LABEL)
    testlabel::record(cmd, frame.image, frame.view, frame.extent);
#endif
    if (s.log && vk_frame_log::on())
        s.log("R5VK world recorded generation=%u extent=%ux%u draws=%u triangles=%llu slot=%u serial=%llu",
            s.generation, frame.extent.width, frame.extent.height, count, triangles, frame.slot, frame.serial);
}

void World::recordDeferred(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
    const vk_game::DeferredPacket& packet, const vk_frame::StaticExtra* extra,
    Flat* flat, const level_ui::Frame* flatUi, level_ui::Result* flatResult, const FrameSections* sections)
{
    auto& s = *state_;
    check(frame.cmd != VK_NULL_HANDLE && frame.slot < Ui::slotCount &&
        frame.extent.width != 0 && frame.extent.height != 0 &&
        frame.view != VK_NULL_HANDLE, "invalid deferred frame");

    // Re-validate the actual packet and rebuild the N6 plans before any slot
    // recording; the same plans feed the dynamic geometry and the receipts.
    auto plans = s.validateDeferredFrame(scene, packet);
    TreePlan& treePlan = plans.tree;
    RigidPlan& rigidPlan = plans.rigid;
    SkinPlan& skinPlan = plans.skin;
    SkinPlan& handsPlan = plans.hands;

    // N6 capture semantics: sample only when a unique capture directory was
    // requested, not solely when capturePlay >= 0.
    if (!s.captureRoot.empty() && scene.capturePlay != -1)
    {
        s.capture = s.captureRoot;
        if (scene.capturePlay >= 0)
        {
            s.capture /= L"f" + std::to_wstring(scene.capturePlay);
            check(std::filesystem::create_directory(s.capture), "duplicate deferred sample");
        }
    }
    const bool sampled = !s.capture.empty();

    s.transfer(frame);
    auto& slot = s.prepare(frame, true, rigidPlan.active, skinPlan.active, handsPlan.active, true);
    if (rigidPlan.active && !rigidPlan.stream.draws.empty())
        s.prepareRigid(frame, slot, scene.vp, rigidPlan);
    if (skinPlan.active && !skinPlan.stream.draws.empty())
        s.prepareSkin(frame, slot, scene.vp, skinPlan);
    if (handsPlan.active && !handsPlan.stream.draws.empty())
        s.prepareHands(frame, slot, scene.handsProjection, handsPlan);
    // Same packed tree-instance upload as the N6 path; nothing is retained.
    if (treePlan.bytes)
    {
        slot.instances.ensure(s.memory, treePlan.bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        for (size_t b = 0; b < treePlan.draws.size(); ++b)
        {
            const auto& plan = treePlan.draws[b];
            const auto& batch = scene.batches[b];
            std::memcpy(slot.instances.mapped + plan.byteOffset, batch.instances,
                uint64_t(plan.instances) * treeInstanceStride);
        }
        slot.instances.flush();
    }

    // Deferred modules prepare after slot retirement, outside rendering:
    // assets before models, both before any rendering.
    auto& targets = *s.lightTargets[frame.slot];
    targets.prepare(frame, frame.extent.width, frame.extent.height, sampled);
    targets.beginFrame(frame.cmd);
    s.deferredAssets->prepare(frame, scene, packet);
    s.deferredSurface->prepare(frame, scene, packet, extra, sections ? sections->wind : nullptr);

    // Byte-offset conversion of the existing N6 plans into the deferred
    // stream rows (dynamic replicas and palettes keep their plan offsets).
    std::vector<DeferredModels::Mesh> rigidRows, skinRows, handsRows;
    rigidRows.reserve(rigidPlan.stream.draws.size());
    for (size_t i = 0; i < rigidPlan.stream.draws.size(); ++i)
        rigidRows.push_back({rigidPlan.vbOffsets[i], rigidPlan.ibOffsets[i], 0});
    skinRows.reserve(skinPlan.stream.draws.size());
    for (size_t i = 0; i < skinPlan.stream.draws.size(); ++i)
        skinRows.push_back({skinPlan.vbOffsets[i], skinPlan.ibOffsets[i], skinPlan.paletteOffsets[i]});
    handsRows.reserve(handsPlan.stream.draws.size());
    for (size_t i = 0; i < handsPlan.stream.draws.size(); ++i)
        handsRows.push_back({handsPlan.vbOffsets[i], handsPlan.ibOffsets[i], handsPlan.paletteOffsets[i]});
    DeferredModels::Stream streams[3]{};
    streams[0] = {slot.rigidVb.buffer, slot.rigidIb.buffer, VK_NULL_HANDLE,
        rigidRows.data(), static_cast<uint32_t>(rigidRows.size())};
    streams[1] = {slot.skinVb.buffer, slot.skinIb.buffer, slot.skinPalettes.buffer,
        skinRows.data(), static_cast<uint32_t>(skinRows.size())};
    streams[2] = {slot.handsVb.buffer, slot.handsIb.buffer, slot.handsPalettes.buffer,
        handsRows.data(), static_cast<uint32_t>(handsRows.size())};
    s.deferredModels->prepare(frame, scene, packet, *s.deferredAssets, streams);

    // Static/tree rows: existing geometry byte offsets plus the packed tree
    // instance offsets from the N6 tree plan.
    std::vector<DeferredSurface::DrawBuffers> rows(scene.count);
    uint32_t treeCursor = 0;
    for (uint32_t i = 0; i < scene.count; ++i)
    {
        const auto& d = scene.draws[i];
        if (s.drawLayout(d) == vk_game::treeLayout)
        {
            check(treeCursor < treePlan.draws.size(), "missing tree draw plan");
            rows[i] = {s.vertices[d.vb].offset, s.indices[d.ib].offset,
                treePlan.draws[treeCursor].byteOffset, treePlan.draws[treeCursor].instances};
            ++treeCursor;
        }
        else
            rows[i] = {s.vertices[d.vb].offset, s.indices[d.ib].offset, 0, 1};
    }
    check(treeCursor == treePlan.draws.size(), "unconsumed tree draws");

    // G-buffer geometry scope: ID R32_UINT, albedoGloss RGBA8_UNORM,
    // positionData RGBA16F in that order plus D32F depth.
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
        attachment(targets.view(LightTargets::Plane::Albedo), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL),
        attachment(targets.view(LightTargets::Plane::Position), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)};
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
    // The submitFrame route draws with R4's culling and depth test; the M1
    // route keeps its own, so its output does not change.
    const bool r4State = sections != nullptr;
    s.deferredSurface->record(frame, s.geometry, slot.instances.buffer, rows.data(), scene.count, r4State);
    s.deferredModels->record(frame, 0, r4State);
    s.deferredModels->record(frame, 1, r4State);
    // The section passes open their own rendering, so the hands move to a
    // second scope after them: R4 draws the HUD last (r4_R_render.cpp:621).
    const auto reopen = [&] {
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dependency);
    };
    const vk_frame::Meadow* meadow = sections ? sections->meadow : nullptr;
#ifdef R5VK_PLANTED
    planted::capturedPlay = scene.capturePlay; // the display stage below reads it too
    planted::switched = 0;
    if (planted::v5Name() && s.log)
        s.log("R5VK test switch OGSR_VK_V5_FAULT=%s", planted::v5Name());
    if (planted::v5Name() && s.log && scene.capturePlay >= 0)
        s.log("R5VK collect fault play=%d state=%s", scene.capturePlay, planted::v5Active() ? "on" : "off");
    if (planted::v5("no_grass") && meadow)
    {
        planted::switched += meadow->grassCount + meadow->lodCount;
        meadow = nullptr;
    }
#endif
    const auto sectionPasses = [&]() -> SectionPasses& {
        auto& passes = s.sectionPasses[frame.slot];
        if (!passes)
            passes = std::make_unique<SectionPasses>(s.physicalDevice, s.device);
        return *passes;
    };
    const SectionViews views{slot.targets[0].view, targets.view(LightTargets::Plane::Albedo),
        targets.view(LightTargets::Plane::Position), slot.targets[2].view, frame.extent};
    // Draws the section passes recorded, for the "sections recorded" line.
    uint32_t wallmarkDraws = 0, emissiveDraws = 0, equipmentDraws = 0, grassDraws = 0, lodDraws = 0;
    bool marked = false;
#ifdef R5VK_PLANTED
    if (planted::fault() != planted::Fault::None && s.log)
        s.log("R5VK planted fault %s", planted::name(planted::fault()));
    if (planted::fault() == planted::Fault::WallmarksBeforeGrass && sections && sections->wallmarks &&
        (sections->wallmarks->count || sections->wallmarks->runtimeCount))
    {
        check(s.levelGpu != nullptr, "wallmark section without uploaded level");
        vkCmdEndRendering(cmd);
        reopen();
        slot.targets[0].toSampled(cmd);
        wallmarkDraws = sectionPasses().wallmarks(cmd, *sections, *s.levelGpu, *s.textures, views);
        // Back to an attachment for the draws that follow.
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.oldLayout = slot.targets[0].layout;
        barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = slot.targets[0].image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dependency);
        slot.targets[0].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        reopen();
        for (VkRenderingAttachmentInfo& color : colors)
            color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        vkCmdBeginRendering(cmd, &ri);
        vkCmdSetViewport(cmd, 0, 1, &vpRect);
        vkCmdSetScissor(cmd, 0, 1, &ri.renderArea);
        marked = true;
    }
#endif
    if (meadow)
    {
        vkCmdEndRendering(cmd);
        reopen();
        // After the static and dynamic geometry, before the HUD (R4 lods
        // r4_R_render.cpp:608, Details :610).
        grassDraws = sectionPasses().meadow(cmd, *sections, packet.view, packet.projection, scene.vp, *s.textures,
            views, &lodDraws);
        reopen();
        for (VkRenderingAttachmentInfo& color : colors)
            color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        vkCmdBeginRendering(cmd, &ri);
        vkCmdSetScissor(cmd, 0, 1, &ri.renderArea);
    }
    VkViewport handsVp{0.f, h, static_cast<float>(frame.extent.width), -h, 0.f, 0.02f};
#ifdef R5VK_PLANTED
    if (planted::v5("weapon_full_depth"))
        handsVp.maxDepth = 1.f;
#endif
    vkCmdSetViewport(cmd, 0, 1, &handsVp);
    s.deferredModels->record(frame, 2, r4State);
    vkCmdSetViewport(cmd, 0, 1, &vpRect);
    vkCmdEndRendering(cmd);
    // HUD set with the hands; both only depth-test against each other.
    if (sections && sections->equipment)
    {
        reopen();
        equipmentDraws =
            sectionPasses().equipment(cmd, *sections, packet.view, scene.handsProjection, *s.textures, views);
        reopen();
    }

    // Opaque receipts, byte-identical to the N6 forms.
    uint64_t triangles = 0;
    {
        uint32_t cursor = 0;
        for (uint32_t i = 0; i < scene.count; ++i)
        {
            const auto& d = scene.draws[i];
            const bool tree = s.drawLayout(d) == vk_game::treeLayout;
            uint32_t instances = 1;
            if (tree)
            {
                check(cursor < treePlan.draws.size(), "missing tree draw plan");
                instances = treePlan.draws[cursor].instances;
                ++cursor;
            }
            triangles += uint64_t(d.indexCount / 3) * instances;
            if (!s.capture.empty())
            {
                char line[160];
                const int len = std::snprintf(line, sizeof(line), "%u %u %u %u %u %u %u %u %u %u\n",
                    d.ordinal, d.visual, d.material, d.vb, d.ib, d.stride, d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount);
                check(len > 0 && size_t(len) < sizeof(line), "invalid world receipt");
                slot.issued.append(line, len);
                if (tree)
                {
                    const auto& plan = treePlan.draws[cursor - 1];
                    appendLe32(slot.trees, d.ordinal);
                    appendLe32(slot.trees, static_cast<uint32_t>(plan.lod));
                    appendLe32(slot.trees, plan.instances);
                    const uint8_t* words = slot.instances.mapped + plan.byteOffset;
                    const uint64_t wordCount = uint64_t(plan.instances) * treeInstanceFloats;
                    for (uint64_t w = 0; w < wordCount; ++w)
                    {
                        uint32_t bits;
                        std::memcpy(&bits, words + w * sizeof(bits), sizeof(bits));
                        appendLe32(slot.trees, bits);
                    }
                }
            }
        }
        if (!s.capture.empty())
        {
            if (rigidPlan.active)
            {
                const std::vector<uint32_t> words = level_rigid::receipt(rigidPlan.stream);
                slot.rigid.reserve(words.size() * 4u);
                for (uint32_t w : words)
                    appendLe32(slot.rigid, w);
            }
            if (skinPlan.active)
            {
                const std::vector<uint32_t> words = level_skin::receipt(skinPlan.stream);
                slot.skin.reserve(words.size() * 4u);
                for (uint32_t w : words)
                    appendLe32(slot.skin, w);
            }
            if (handsPlan.active)
            {
                const std::vector<uint32_t> words = level_skin::receipt(handsPlan.stream);
                slot.hands.reserve(words.size() * 4u);
                for (uint32_t w : words)
                    appendLe32(slot.hands, w);
            }
        }
        for (const auto& d : rigidPlan.stream.draws)
            triangles += uint64_t(d.count / 3);
        for (const auto& d : skinPlan.stream.draws)
            triangles += uint64_t(d.count / 3);
        for (const auto& d : handsPlan.stream.draws)
            triangles += uint64_t(d.count / 3);
        if (!s.capture.empty())
            check(slot.trees.size() == treePlan.receiptBytes, "invalid tree receipt size");
    }

    // ID, Albedo and Position to sampled (explicit colour-write -> shader-read),
    // then the weather graph and the deferred lighting passes; no waits anywhere.
    slot.targets[0].toSampled(cmd);
    // Wallmarks go over the albedo after the HUD, tested against its depth
    // and masked by the object id (R4 r4_R_render.cpp:671).
    if (!marked && sections && sections->wallmarks && (sections->wallmarks->count || sections->wallmarks->runtimeCount))
    {
        check(s.levelGpu != nullptr, "wallmark section without uploaded level");
        reopen();
        wallmarkDraws = sectionPasses().wallmarks(cmd, *sections, *s.levelGpu, *s.textures, views);
        reopen();
    }
    targets.toSampled(cmd, LightTargets::Plane::Albedo);
    targets.toSampled(cmd, LightTargets::Plane::Position);
    // A new-route frame without the Sun section has no direct sun.
    vk_game::DeferredPacket lit = packet;
    if (sections && !sections->sun)
        lit.sunActive = 0;
    VkImage accumulation = VK_NULL_HANDLE;
    // Chosen by the section alone, never by what it holds.
    const bool emissive = sections && sections->emissive;
    // Every submit-route frame accumulates here: the deferred pass is frozen M1
    // HLSL (game/m1_hlsl), which has no pointRaw.
    if (sections)
    {
        check(s.levelGpu != nullptr, "light sections without uploaded level");
        // The lights read the camera depth with and without the sun.
        slot.targets[2].toSampled(cmd);
        auto& stage = s.lightStages[frame.slot];
        if (!stage)
            stage = std::make_unique<LightStage>(s.physicalDevice, s.device);
        const CasterInputs casters{sections->wind, sections->meshes, sections->meshCount, s.levelGpu, s.textures,
            sections->frameImages};
        LocalLightInputs light;
        light.view = packet.view;
        light.projection = packet.projection;
        light.response = packet.directResponse;
        // R4's accum_omni_unshadowed.ps multiplies by the raw light colour (it
        // does not include check_screenspace.h); every other light linearises.
        light.pointRaw = 1;
        light.lights = packet.lights;
        light.lightCount = packet.lightCount;
        light.sun = sections->sun;
        light.sunActive = lit.sunActive;
        light.sunColor = packet.sunColor;
        light.sunDirection = packet.sunDirection;
        light.unscaledSun = packet.directSun;
        light.local = sections->local;
        light.frameImages = sections->frameImages;
        light.cameraDepth = slot.targets[2].view;
        light.objectId = slot.targets[0].view;
        light.albedoGloss = targets.view(LightTargets::Plane::Albedo);
        light.position = targets.view(LightTargets::Plane::Position);
        std::function<void(VkCommandBuffer, const gamevk::Target&)> glow;
        if (emissive)
            glow = [&](VkCommandBuffer command, const gamevk::Target& accum) {
                // The lights left the depth sampled; emissive tests it.
                const auto depthLayout = [&](VkImageLayout from, VkImageLayout to) {
                    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                    barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
                    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
                    barrier.oldLayout = from;
                    barrier.newLayout = to;
                    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    barrier.image = slot.targets[2].image;
                    barrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
                    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                    dependency.imageMemoryBarrierCount = 1;
                    dependency.pImageMemoryBarriers = &barrier;
                    vkCmdPipelineBarrier2(command, &dependency);
                };
                const VkImageLayout kept = slot.targets[2].layout;
                if (kept != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
                    depthLayout(kept, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
                emissiveDraws = sectionPasses().emissive(
                    command, *sections, scene.vp, *s.textures, accum, slot.targets[2].view);
                if (kept != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
                    depthLayout(VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, kept);
            };
        accumulation = stage->record(cmd, casters, light, frame.extent, glow);
    }
    if (sections && s.log && vk_frame_log::on())
        s.log("R5VK sections recorded wallmarks=%u emissive=%u equipment=%u grass=%u lods=%u", wallmarkDraws,
            emissiveDraws, equipmentDraws, grassDraws, lodDraws);
    gamevk::SunDisc disc{};
    const vk_frame::Display* shown = sections && sections->display && sections->frame
        ? sections->frame->views[0].display : nullptr;
    const bool discDrawn = shown && shown->sunDisc && sections->frameImages;
    if (discDrawn)
    {
        std::memcpy(disc.viewProjection, scene.vp, sizeof(disc.viewProjection));
        std::memcpy(disc.corners, shown->sunDisc->corners, sizeof(disc.corners));
        std::memcpy(disc.color, shown->sunDisc->color, sizeof(disc.color));
        disc.image = sections->frameImages->view(shown->sunDisc->image);
        disc.blend = shown->sunDisc->blend;
        disc.sampler = sections->frameImages->sampler();
    }
    const auto environment = s.deferredWeather->record(frame, targets, lit, discDrawn ? &disc : nullptr);
    s.deferredLighting->record(frame, targets, lit, *scene.atmosphere,
        slot.targets[0].view, environment[0], environment[1], slot.targets[1].view, accumulation,
        r4State);

    if (sampled)
    {
        targets.stageCopies(frame, cmd);
        State::copyPlanes(frame, slot);
    }
    // ABI 14: encoding, forward, blended and the display chain replace the
    // swapchain image. main.* above stay the lit, linear planes.
    slot.display = sections ? sections->display : nullptr;
    if (slot.display)
    {
        check(sections->chain && sections->frame && s.levelGpu, "incomplete display sections");
        // The capture copies leave the depth as a transfer source, the sun sampled.
        VkImageMemoryBarrier2 depthBack{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        depthBack.srcStageMask = depthBack.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        depthBack.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        depthBack.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        depthBack.oldLayout = sampled ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : slot.targets[2].layout;
        depthBack.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthBack.srcQueueFamilyIndex = depthBack.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        depthBack.image = slot.targets[2].image;
        depthBack.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &depthBack;
        vkCmdPipelineBarrier2(cmd, &dependency);
        slot.targets[2].layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        for (const auto plane : {LightTargets::Plane::Position, LightTargets::Plane::Accum})
        {
            targets.toAttachment(cmd, plane);
            targets.toSampled(cmd, plane);
        }
        targets.toAttachment(cmd, LightTargets::Plane::Scene);

        DisplayStageInputs in;
        in.slot = frame.slot;
        in.extent = frame.extent;
        in.frame = sections->frame;
        in.level = s.levelGpu;
        in.levelTextures = s.textures;
        in.frameImages = sections->frameImages;
        in.cubes = {sections->cubes, sections->cubeCount};
        in.environment = environment[0];
        const auto sky = s.deferredWeather->skyViews(frame.slot);
        in.sky[0] = sky[0];
        in.sky[1] = sky[1];
        in.scene = targets.image(LightTargets::Plane::Scene);
        in.sceneView = targets.view(LightTargets::Plane::Scene);
        in.position = targets.view(LightTargets::Plane::Position);
        in.accum = targets.view(LightTargets::Plane::Accum);
        in.depth = slot.targets[2].view;
        in.output = frame.image;
        in.outputView = frame.view;
        in.chain = sections->chain;
        in.capture = sampled;
        slot.display->record(cmd, in);
    }
    // The UI goes over the lit display image, after the world planes are copied.
    if (flat && flatUi && flatResult)
        flat->record(frame, *flatUi, *flatResult);
#if defined(OGSR_VK_TEST_LABEL)
    testlabel::record(cmd, frame.image, frame.view, frame.extent);
#endif
    if (slot.display)
    {
        slot.display->capturePresented(cmd, frame.image);
        if (s.log && scene.capturePlay >= 0 && vk_frame_log::on())
        {
            const submit::DrawCounts c = submit::blendedCounts(sections->frame->views[0]);
            s.log("R5VK drawcounts play=%d forward=%u wallmarks=%u emissive=%u particles=%u transparent=%u glass=%u "
                  "distortion=%u water=%u hud=%u",
                scene.capturePlay, c.forward, wallmarkDraws, emissiveDraws, c.particles, c.transparent, c.glass,
                c.distortion, c.water, static_cast<uint32_t>(handsPlan.stream.draws.size()) + equipmentDraws);
        }
    }
#ifdef R5VK_PLANTED
    if (planted::v5Name() && s.log && scene.capturePlay >= 0)
    {
        if (planted::v5("weapon_full_depth"))
            planted::switched += static_cast<uint32_t>(handsPlan.stream.draws.size());
        s.log("R5VK collect fault pass play=%d name=%s switched=%u", scene.capturePlay, planted::v5Name(),
            planted::switched);
    }
#endif
    if (s.log && vk_frame_log::on())
        s.log("R5VK world recorded generation=%u extent=%ux%u draws=%u triangles=%llu slot=%u serial=%llu",
            s.generation, frame.extent.width, frame.extent.height, scene.count, triangles, frame.slot, frame.serial);
}

bool World::submitted(const vkwsi::Frame& frame)
{
    auto& s = *state_;
    if (s.capture.empty()) return false;
    // Explicit diagnostic readback only. Gameplay never waits here.
    require(vkDeviceWaitIdle(s.device), "complete world readback");
    auto& slot = *s.slots.at(frame.slot);
    slot.readback.invalidate();
    const size_t size = size_t(frame.extent.width) * frame.extent.height * 4;
    writeNew(s.capture / "main.id.raw", slot.readback.mapped, size);
    writeNew(s.capture / "main.color.raw", slot.readback.mapped + size, size);
    writeNew(s.capture / "main.depth.raw", slot.readback.mapped + size * 2, size);
    writeNew(s.capture / "main.issued", slot.issued.data(), slot.issued.size());
    if (slot.treeFrame)
        writeNew(s.capture / "main.trees", slot.trees.data(), slot.trees.size());
    if (slot.rigidActive)
        writeNew(s.capture / "main.rigid", slot.rigid.data(), slot.rigid.size());
    if (slot.skinActive)
        writeNew(s.capture / "main.skin", slot.skin.data(), slot.skin.size());
    if (slot.handsActive)
        writeNew(s.capture / "main.hands", slot.hands.data(), slot.hands.size());
    // N7 M1 deferred: drain the six LightTargets planes (matching serial,
    // slot and extent) after the same post-submit wait, in DEFERRED.md raw
    // order. No input overlay is ever serialized.
    if (slot.deferredActive)
    {
        auto& targets = s.lightTargets[frame.slot];
        check(targets != nullptr, "missing deferred light targets");
        std::array<std::vector<uint8_t>, LightTargets::rawCount> raws;
        targets->drain(frame, raws);
        const auto raw = [&](LightTargets::Raw which) {
            const auto& bytes = raws[static_cast<uint32_t>(which)];
            return std::make_pair(bytes.data(), bytes.size());
        };
        const char* names[LightTargets::rawCount] = {
            "main.position.raw", "main.albedo.raw", "main.accum.raw",
            "main.scene.raw", "main.sky.raw", "main.weather.raw" };
        for (uint32_t i = 0; i < LightTargets::rawCount; ++i)
        {
            const auto plane = raw(static_cast<LightTargets::Raw>(i));
            writeNew(s.capture / names[i], plane.first, plane.second);
        }
    }
    if (slot.deferredActive && slot.display)
        slot.display->write(s.capture);
    s.capture.clear();
    return true;
}
}
