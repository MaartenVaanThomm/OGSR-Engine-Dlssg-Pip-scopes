// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "forward.h"
#include "bias_log.h"

#include "buffers.h"
#include "forward_plan.h"
#include "forward_spv.h"
#include "level_gpu.h"
#include "textures.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kColor[1]{VK_FORMAT_R16G16B16A16_SFLOAT};
constexpr VkFormat kDepth = VK_FORMAT_D32_SFLOAT;
constexpr uint32_t kTextures = 10, kSamplers = 3, kWrites = 1 + kTextures + kSamplers;
}

struct ForwardPass::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkSampler point{}, linear{};
    // [vert, lplanes, water][cull none][depth always]
    VkPipeline pipelines[3][2][2]{};
    MappedBuffer uniform;

    float mipBias = 0.f; // r__tf_mipbias, for smp_linear
    State(VkPhysicalDevice physical, VkDevice device) : physical(physical), device(device), uniform(device) {}
    ~State()
    {
        for (const auto& kind : pipelines)
            for (const auto& row : kind)
                for (const VkPipeline p : row)
                    if (p) vkDestroyPipeline(device, p, nullptr);
        if (point) vkDestroySampler(device, point, nullptr);
        if (linear) vkDestroySampler(device, linear, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
    }

    VkPipeline createPipeline(uint32_t kind, VkCullModeFlags cull, VkCompareOp compare) const
    {
        const VkVertexInputBindingDescription bindings[1]{{0, 32, VK_VERTEX_INPUT_RATE_VERTEX}};
        // The last one is the colour, which base_lplanes does not read.
        const VkVertexInputAttributeDescription attributes[6]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
            {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20}, {5, 0, VK_FORMAT_R16G16_SINT, 28},
            {4, 0, VK_FORMAT_R8G8B8A8_UNORM, 24}};
        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor = blend.dstAlphaBlendFactor =
            kind == 1 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.colorBlendOp = blend.alphaBlendOp = VK_BLEND_OP_ADD;
        blend.colorWriteMask = 0xf;
        PipelineDesc desc;
        desc.vertex = kind == 0 ? Shader{forward_spv::VSVertex, "VSVertex"}
            : kind == 1         ? Shader{forward_spv::VSPlane, "VSPlane"}
                                : Shader{forward_spv::VSWater, "VSWater"};
        desc.pixel = kind == 0 ? Shader{forward_spv::PSVertex, "PSVertex"}
            : kind == 1        ? Shader{forward_spv::PSPlane, "PSPlane"}
                               : Shader{forward_spv::PSWater, "PSWater"};
        desc.layout = layout;
        desc.bindings = bindings;
        desc.attributes = {attributes, kind == 1 ? 5u : 6u};
        desc.colors = kColor;
        desc.depth = kDepth;
        desc.depthWrite = false;
        desc.depthCompare = compare;
        desc.blend = {&blend, 1};
        desc.cull = cull;
        return graphicsPipeline(device, desc);
    }

    void create()
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        constexpr VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        std::array<VkDescriptorSetLayoutBinding, kWrites> bindings{};
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both};
        for (uint32_t i = 0; i < kTextures; ++i)
            bindings[1 + i] = {16 + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
        for (uint32_t i = 0; i < kSamplers; ++i)
            bindings[1 + kTextures + i] = {48 + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = kWrites;
        setInfo.pBindings = bindings.data();
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout), "forward set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "forward pipeline layout");

        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        require(vkCreateSampler(device, &sampler, nullptr, &point), "forward point sampler");
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampler.maxLod = VK_LOD_CLAMP_NONE;
        sampler.mipLodBias = mipBias; // r__tf_mipbias, as R4's smp_linear
        logBias("forward", mipBias);
        require(vkCreateSampler(device, &sampler, nullptr, &linear), "forward linear sampler");

        for (uint32_t kind = 0; kind < 3; ++kind)
            for (int cull = 0; cull < 2; ++cull)
                for (int always = 0; always < 2; ++always)
                    pipelines[kind][cull][always] =
                        createPipeline(kind, cull ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT,
                            always ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_LESS_OR_EQUAL);
    }

    std::vector<VkDescriptorSet> fill(const ForwardInputs& in, VkExtent2D extent)
    {
        const vk_frame::Forward& f = *in.forward;
        const forward_plan::Constants c = forward_plan::constants(f, *in.atmosphere, in.view, in.projection,
            in.time, in.rain, in.skyBlend, extent.width, extent.height);
        uniform.ensure(memory, sizeof(c), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        std::memcpy(uniform.mapped, &c, sizeof(c));
        uniform.flush();

        if (pool)
            vkDestroyDescriptorPool(device, pool, nullptr);
        pool = VK_NULL_HANDLE;
        const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, f.count},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, f.count * kTextures},
            {VK_DESCRIPTOR_TYPE_SAMPLER, f.count * kSamplers}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = f.count;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = sizes;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "forward pool");
        const std::vector<VkDescriptorSetLayout> layouts(f.count, setLayout);
        std::vector<VkDescriptorSet> sets(f.count);
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = f.count;
        allocate.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &allocate, sets.data()), "forward sets");

        for (uint32_t i = 0; i < f.count; ++i)
        {
            const vk_frame::ForwardDraw& d = f.draws[i];
            const auto kind = static_cast<level_forward::Kind>(d.level.mode);
            if (kind == level_forward::Kind::SelfLight)
                continue;
            const VkImageView base = in.levelTextures->view(d.level.image);
            // Kinds that do not read a slot still get a valid descriptor.
            VkImageView water[4]{base, base, base, base};
            if (kind == level_forward::Kind::Water)
                for (int k = 0; k < 4; ++k)
                    water[k] = in.frameImages->view(d.water[k]);
            const VkImageView views[kTextures]{base, in.position, in.accum, in.scene, in.sky[0], in.sky[1], water[0],
                water[1], water[2], water[3]};
            const VkSampler samplers[kSamplers]{point, linear, in.levelTextures->sampler()};

            const VkDescriptorBufferInfo buffer{uniform.buffer, 0, sizeof(c)};
            std::array<VkDescriptorImageInfo, kWrites> images{};
            std::array<VkWriteDescriptorSet, kWrites> writes{};
            for (uint32_t s = 0; s < kWrites; ++s)
            {
                writes[s] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                writes[s].dstSet = sets[i];
                writes[s].descriptorCount = 1;
                if (s == 0)
                {
                    writes[s].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                    writes[s].pBufferInfo = &buffer;
                    continue;
                }
                const bool texture = s <= kTextures;
                writes[s].dstBinding = texture ? 16 + s - 1 : 48 + s - 1 - kTextures;
                writes[s].descriptorType = texture ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
                images[s] = texture
                    ? VkDescriptorImageInfo{VK_NULL_HANDLE, views[s - 1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
                    : VkDescriptorImageInfo{samplers[s - 1 - kTextures], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
                writes[s].pImageInfo = &images[s];
            }
            vkUpdateDescriptorSets(device, kWrites, writes.data(), 0, nullptr);
        }
        return sets;
    }

    void record(VkCommandBuffer command, const ForwardInputs& in, const Attachment& color, const Attachment& depth)
    {
        if (color.format != kColor[0] || depth.format != kDepth)
            throw std::runtime_error("forward: target format");
        if (!in.forward)
            throw std::runtime_error("forward: missing inputs");
        const vk_frame::Forward& f = *in.forward;
        if (!f.count)
            return;
        if (!in.level || !in.levelTextures || !in.view || !in.projection || !in.atmosphere || !in.position ||
            !in.accum || !in.scene || !in.sky[0] || !in.sky[1])
            throw std::runtime_error("forward: missing inputs");
        for (uint32_t i = 0; i < f.count; ++i)
            if (f.draws[i].level.mode == static_cast<uint32_t>(level_forward::Kind::Water) && !in.frameImages)
                throw std::runtime_error("forward: missing water images");
        const std::vector<VkDescriptorSet> sets = fill(in, color.extent);

        VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        attachment.imageView = color.view;
        attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingAttachmentInfo tested = attachment;
        tested.imageView = depth.view;
        tested.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = color.extent;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &attachment;
        rendering.pDepthAttachment = &tested;
        vkCmdBeginRendering(command, &rendering);
        setViewport(command, color.extent);
        for (uint32_t i = 0; i < f.count; ++i)
        {
            const vk_frame::LevelDraw& d = f.draws[i].level;
            const auto kind = static_cast<level_forward::Kind>(d.mode);
            if (kind == level_forward::Kind::SelfLight)
                continue;
            const uint32_t pipeline = kind == level_forward::Kind::Vertex ? 0
                : kind == level_forward::Kind::LightPlane                 ? 1
                                                                          : 2;
            const vk_level::SetPlan& plan = in.level->layout(d.set);
            const VkBuffer buffer = in.level->buffer(d.set);
            const VkDeviceSize offset = plan.vertices[d.vb].offset;
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
                pipelines[pipeline][in.cull == VK_CULL_MODE_NONE][in.depthCompare == VK_COMPARE_OP_ALWAYS]);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &sets[i], 0, nullptr);
            vkCmdBindVertexBuffers(command, 0, 1, &buffer, &offset);
            vkCmdBindIndexBuffer(command, buffer, plan.indices[d.ib].offset, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(command, d.indexCount, 1, d.firstIndex, static_cast<int32_t>(d.baseVertex), 0);
        }
        vkCmdEndRendering(command);
    }
};

ForwardPass::ForwardPass(VkPhysicalDevice physical, VkDevice device, float mipBias)
    : state_(std::make_unique<State>(physical, device))
{
    state_->mipBias = mipBias;
    state_->create();
}
ForwardPass::~ForwardPass() = default;
void ForwardPass::record(
    VkCommandBuffer command, const ForwardInputs& inputs, const Attachment& color, const Attachment& depth)
{
    state_->record(command, inputs, color, depth);
}
}
