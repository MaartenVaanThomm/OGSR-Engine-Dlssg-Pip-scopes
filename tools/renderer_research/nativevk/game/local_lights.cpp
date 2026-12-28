// State sources. DX12 = d1c6ee9f0:ogsr_engine/Layers/xrRenderDX10.
//  target     RGBA16F, no blend, no depth: DX12 r5_native_deferred.h:1621-1638,
//             1702.
//  culling    back, clockwise front: R4's default, xrRenderDX10/
//             dx10StateUtils.cpp:119-120. The fullscreen triangle of VSMain is
//             clockwise on screen. (The DX12 host leaves this draw unculled.)
//  samplers   s0 linear clamp mip 0; s1, s2 comparison LESS_EQUAL, linear,
//             clamp: DX12 r5_native_deferred.h:1544-1577. s1 and s2 differ only
//             in border colour, which clamping never reads: one sampler.
//  sun        b1 rows bit copied, taps from level_receiver::sunSamples:
//             DX12 r5_native_deferred.h:2194-2204.
//  lights     64-byte rows bit copied, 1024 rows: DX12 r5_native_deferred.h
//             upload (t5) and level_deferred_shader.h:249.
//  t14 words  [active, count, arrayEdge, 0], then 144-byte rows
//             [edge, hasGeometry, useCookie2, 0], shadow and lmap uploaded
//             transposed: DX12 r5_native_deferred.h:2220-2305.
//  b0         level_deferred_shader.h:212-232 (288 bytes), b1 :237-243 (400).
// Bindings are those of the manifest entry deferred_PSAccum (t + 16, s + 48).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "local_lights.h"

#include "buffers.h"
#include "gpu_pass.h"
#if __has_include("../../../../ogsr_engine/Include/level_receiver.h")
#include "../../../../ogsr_engine/Include/level_receiver.h"
#else
#include "level_receiver.h"
#endif
#include "n7_spv.h"
#include "textures.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kColor = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr uint32_t kMaxLights = 1024;
constexpr VkDeviceSize kLightBytes = kMaxLights * sizeof(level_lighting::Light);
constexpr VkDeviceSize kWordBytes = 16 + level_local::kMaxVolumes * 144;

struct Constants
{
    float view[16], projection[16], ambient[4], environment[4], sunColor[4], sunDirection[4], fog[4];
    float rain, wetness, fogDensity;
    uint32_t sunActive, width, height, count, pointRaw;
    float fogNear, fogFar;
    uint32_t heightFog;
    float pad, response[4], unscaledSun[4];
};
static_assert(sizeof(Constants) == 288);
struct Receiver
{
    float volume[3][16], shadow[3][16];
    uint32_t active, samples, pad[2];
};
static_assert(sizeof(Receiver) == 400);
constexpr VkDeviceSize kReceiverBytes = sizeof(Receiver);

void transpose(uint8_t* out, const float (&in)[16])
{
    float columns[16];
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            columns[column * 4 + row] = in[row * 4 + column];
    std::memcpy(out, columns, sizeof(columns));
}
}

struct LocalLightPass::State
{
    bool additive = false;
    VkPhysicalDevice physical;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkSampler linear{}, compare{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{};
    VkPipeline pipeline{};
    MappedBuffer constants, receiver, lights, words;
    // Placeholders for the slots this view does not use. One zero texel each;
    // the depth ones are D24 because the shader compares against them.
    VkImage dummyImages[3]{}; // D24S8 2D, D24S8 2D array, RGBA8 2D
    VkDeviceMemory dummyMemory[3]{};
    VkImageView dummyViews[3]{};
    bool dummiesReady = false;

    State(VkPhysicalDevice physicalDevice, VkDevice dev)
        : physical(physicalDevice), device(dev), constants(dev), receiver(dev), lights(dev), words(dev) {}

    ~State()
    {
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (linear) vkDestroySampler(device, linear, nullptr);
        if (compare) vkDestroySampler(device, compare, nullptr);
        for (int i = 0; i < 3; ++i)
        {
            if (dummyViews[i]) vkDestroyImageView(device, dummyViews[i], nullptr);
            if (dummyImages[i]) vkDestroyImage(device, dummyImages[i], nullptr);
            if (dummyMemory[i]) vkFreeMemory(device, dummyMemory[i], nullptr);
        }
    }

    void createDummy(int index, VkFormat format, VkImageViewType type, VkImageAspectFlags aspect)
    {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {1, 1, 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        require(vkCreateImage(device, &info, nullptr, &dummyImages[index]), "create placeholder");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, dummyImages[index], &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex =
            memoryType(memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &allocation, nullptr, &dummyMemory[index]), "allocate placeholder");
        require(vkBindImageMemory(device, dummyImages[index], dummyMemory[index], 0), "bind placeholder");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = dummyImages[index];
        view.viewType = type;
        view.format = format;
        view.subresourceRange = {aspect, 0, 1, 0, 1};
        require(vkCreateImageView(device, &view, nullptr, &dummyViews[index]), "create placeholder view");
    }

    void create()
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = VK_FILTER_LINEAR;
        info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        require(vkCreateSampler(device, &info, nullptr, &linear), "light sampler");
        info.compareEnable = VK_TRUE;
        info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        require(vkCreateSampler(device, &info, nullptr, &compare), "light comparison sampler");

        const std::array<std::pair<uint32_t, VkDescriptorType>, 17> slots{{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER}, {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER},
            {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE}, {17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE},
            {18, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE}, {21, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER},
            {24, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE}, {25, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE},
            {26, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE}, {27, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE},
            {28, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE}, {29, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE},
            {30, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER}, {31, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE},
            {48, VK_DESCRIPTOR_TYPE_SAMPLER}, {49, VK_DESCRIPTOR_TYPE_SAMPLER}, {50, VK_DESCRIPTOR_TYPE_SAMPLER}}};
        std::array<VkDescriptorSetLayoutBinding, slots.size()> bindings{};
        for (size_t i = 0; i < slots.size(); ++i)
            bindings[i] = {slots[i].first, slots[i].second, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = static_cast<uint32_t>(bindings.size());
        setInfo.pBindings = bindings.data();
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout), "light set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "light pipeline layout");

        const VkDescriptorPoolSize sizes[4]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 10},
            {VK_DESCRIPTOR_TYPE_SAMPLER, 3}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 4;
        poolInfo.pPoolSizes = sizes;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "light pool");
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &setLayout;
        require(vkAllocateDescriptorSets(device, &allocate, &set), "light set");

        const VkFormat color[1]{kColor};
        PipelineDesc desc;
        desc.vertex = {n7_spv::deferred_VSMain, "VSMain"};
        desc.pixel = {n7_spv::deferred_PSAccum, "PSAccum"};
        desc.layout = layout;
        desc.colors = color;
        desc.cull = VK_CULL_MODE_BACK_BIT;
        VkPipelineColorBlendAttachmentState add[1]{};
        add[0].blendEnable = VK_TRUE;
        add[0].srcColorBlendFactor = add[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        add[0].srcAlphaBlendFactor = add[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        add[0].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT;
        if (additive)
            desc.blend = add;
        pipeline = graphicsPipeline(device, desc);

        constants.ensure(memory, sizeof(Constants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        receiver.ensure(memory, kReceiverBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        lights.ensure(memory, kLightBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        words.ensure(memory, kWordBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        createDummy(0, VK_FORMAT_D24_UNORM_S8_UINT, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_DEPTH_BIT);
        createDummy(1, VK_FORMAT_D24_UNORM_S8_UINT, VK_IMAGE_VIEW_TYPE_2D_ARRAY, VK_IMAGE_ASPECT_DEPTH_BIT);
        createDummy(2, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT);
    }

    void clearDummies(VkCommandBuffer command)
    {
        for (int i = 0; i < 3; ++i)
        {
            const bool depth = i < 2;
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = dummyImages[i];
            barrier.subresourceRange = {VkImageAspectFlags(depth
                    ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1};
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(command, &dependency);
            if (depth)
            {
                const VkClearDepthStencilValue zero{};
                vkCmdClearDepthStencilImage(command, dummyImages[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1,
                    &barrier.subresourceRange);
            }
            else
            {
                const VkClearColorValue zero{};
                vkCmdClearColorImage(command, dummyImages[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1,
                    &barrier.subresourceRange);
            }
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier2(command, &dependency);
        }
        dummiesReady = true;
    }

    // Fills the buffers and returns the cookie views (t13, t15).
    std::array<VkImageView, 2> fill(const LocalLightInputs& in, VkExtent2D extent)
    {
        if (!in.view || !in.projection || !in.response || (in.lightCount && !in.lights))
            throw std::runtime_error("local lights: missing inputs");
        if (in.lightCount > kMaxLights)
            throw std::runtime_error("local lights: more than 1024 lights");
        Constants c{};
        std::memcpy(c.view, in.view, sizeof(c.view));
        std::memcpy(c.projection, in.projection, sizeof(c.projection));
        std::memcpy(c.response, in.response, sizeof(c.response));
        c.width = extent.width;
        c.height = extent.height;
        c.count = in.lightCount;
        c.pointRaw = in.pointRaw;
        if (!in.unscaledSun)
            throw std::runtime_error("local lights: unscaledSun missing");
        std::memcpy(c.unscaledSun, in.unscaledSun, sizeof(c.unscaledSun));
        Receiver b1{};
        if (in.sunActive)
        {
            if (!in.sunColor || !in.sunDirection)
                throw std::runtime_error("local lights: sun without colour or direction");
            c.sunActive = in.sunActive;
            std::memcpy(c.sunColor, in.sunColor, sizeof(c.sunColor));
            std::memcpy(c.sunDirection, in.sunDirection, sizeof(c.sunDirection));
            if (in.sun)
            {
                if (!in.cascades[0] || !in.cascades[1] || !in.cascades[2] || !in.cameraDepth)
                    throw std::runtime_error("local lights: sun receiver without its depth maps");
                std::memcpy(b1.volume, in.sun->volume, sizeof(b1.volume));
                std::memcpy(b1.shadow, in.sun->shadow, sizeof(b1.shadow));
                b1.active = 1;
                b1.samples = level_receiver::sunSamples(in.sun->quality);
                if (!b1.samples)
                    throw std::runtime_error("local lights: sun quality");
            }
        }
        // The shader reads t11 for held-weapon pixels only when the camera depth is bound.
        b1.pad[0] = in.cameraDepth ? 1u : 0u;
        std::memcpy(constants.mapped, &c, sizeof(c));
        std::memcpy(receiver.mapped, &b1, sizeof(b1));
        std::memset(lights.mapped, 0, kLightBytes);
        if (in.lightCount)
            std::memcpy(lights.mapped, in.lights, size_t{in.lightCount} * sizeof(level_lighting::Light));

        std::memset(words.mapped, 0, kWordBytes);
        std::array<VkImageView, 2> cookies{dummyViews[2], dummyViews[2]};
        if (const vk_frame::LocalShadows* local = in.local; local && local->count)
        {
            if (local->count > level_local::kMaxVolumes || !in.shadows)
                throw std::runtime_error("local lights: volume count or missing shadow array");
            const uint32_t header[4]{1, local->count, local->arrayEdge, 0};
            std::memcpy(words.mapped, header, sizeof(header));
            uint32_t cookie[2]{vk_frame::unused, vk_frame::unused};
            for (uint32_t i = 0; i < local->count; ++i)
            {
                const vk_frame::LocalVolume& v = local->volumes[i];
                uint32_t slot = 0;
                if (v.cookie != vk_frame::unused)
                {
                    if (cookie[0] == vk_frame::unused)
                        cookie[0] = v.cookie;
                    if (v.cookie != cookie[0])
                    {
                        if (cookie[1] != vk_frame::unused && v.cookie != cookie[1])
                            throw std::runtime_error("local lights: more than two spot cookies");
                        cookie[1] = v.cookie;
                        slot = 1;
                    }
                }
                uint8_t* row = words.mapped + 16 + size_t{i} * 144;
                const uint32_t head[4]{v.edge, v.graph.order.count ? 1u : 0u, slot, 0};
                std::memcpy(row, head, sizeof(head));
                transpose(row + 16, v.shadow);
                transpose(row + 80, v.lmap);
            }
            for (int i = 0; i < 2; ++i)
                if (cookie[i] != vk_frame::unused)
                {
                    if (!in.frameImages)
                        throw std::runtime_error("local lights: cookie without frame images");
                    cookies[i] = in.frameImages->view(cookie[i]);
                }
        }
        constants.flush();
        receiver.flush();
        lights.flush();
        words.flush();
        return cookies;
    }

    void record(VkCommandBuffer command, const LocalLightInputs& in, const Target& out)
    {
        if (out.format() != kColor || !in.objectId || !in.albedoGloss || !in.position)
            throw std::runtime_error("local lights: target format or G-buffer");
        const std::array<VkImageView, 2> cookies = fill(in, out.extent());
        if (!dummiesReady)
            clearDummies(command);

        const bool shadowed = in.local && in.local->count;
        const VkDescriptorBufferInfo buffers[4]{{constants.buffer, 0, sizeof(Constants)},
            {receiver.buffer, 0, kReceiverBytes}, {lights.buffer, 0, kLightBytes}, {words.buffer, 0, kWordBytes}};
        const auto sampled = [](VkImageView view) {
            return VkDescriptorImageInfo{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        };
        VkDescriptorImageInfo depth = sampled(dummyViews[1]);
        if (shadowed)
            depth = {VK_NULL_HANDLE, in.shadows, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        std::array<VkDescriptorImageInfo, 4> receiverImages;
        receiverImages.fill(sampled(dummyViews[0]));
        if (in.sunActive && in.sun)
        {
            for (int c = 0; c < 3; ++c)
                receiverImages[c] = {VK_NULL_HANDLE, in.cascades[c], VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        }
        if (in.cameraDepth)
            receiverImages[3] = {VK_NULL_HANDLE, in.cameraDepth, in.cameraDepthLayout};
        const std::array<std::pair<uint32_t, VkDescriptorImageInfo>, 10> images{{{16, sampled(in.objectId)},
            {17, sampled(in.albedoGloss)}, {18, sampled(in.position)}, {24, receiverImages[0]},
            {25, receiverImages[1]}, {26, receiverImages[2]}, {27, receiverImages[3]}, {28, depth},
            {29, sampled(cookies[0])}, {31, sampled(cookies[1])}}};
        const VkDescriptorImageInfo samplers[3]{{linear, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED},
            {compare, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}, {compare, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}};

        std::vector<VkWriteDescriptorSet> writes;
        const auto write = [&](uint32_t binding, VkDescriptorType type, const VkDescriptorBufferInfo* buffer,
            const VkDescriptorImageInfo* image) {
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = binding;
            w.descriptorCount = 1;
            w.descriptorType = type;
            w.pBufferInfo = buffer;
            w.pImageInfo = image;
            writes.push_back(w);
        };
        write(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &buffers[0], nullptr);
        write(1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &buffers[1], nullptr);
        write(21, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &buffers[2], nullptr);
        write(30, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &buffers[3], nullptr);
        for (const auto& [binding, info] : images)
            write(binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &info);
        for (uint32_t i = 0; i < 3; ++i)
            write(48 + i, VK_DESCRIPTOR_TYPE_SAMPLER, nullptr, &samplers[i]);
        vkUpdateDescriptorSets(device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);

        out.transition(command, additive ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = out.view();
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = additive ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = out.extent();
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        vkCmdBeginRendering(command, &rendering);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        setViewport(command, out.extent());
        if (in.reversedWinding)
        {
            const VkViewport upright{0.f, 0.f, static_cast<float>(out.extent().width),
                static_cast<float>(out.extent().height), 0.f, 1.f};
            vkCmdSetViewport(command, 0, 1, &upright);
        }
        vkCmdDraw(command, 3, 1, 0, 0);
        vkCmdEndRendering(command);
    }
};

LocalLightPass::LocalLightPass(VkPhysicalDevice physical, VkDevice device, bool additive)
    : state_(std::make_unique<State>(physical, device))
{
    state_->additive = additive;
    state_->create();
}
LocalLightPass::~LocalLightPass() = default;
void LocalLightPass::record(VkCommandBuffer command, const LocalLightInputs& inputs, const Target& out)
{
    state_->record(command, inputs, out);
}
}
