// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "wallmarks.h"

#include "buffers.h"
#include "level_gpu.h"
#include "n7_spv.h"
#include "textures.h"
#include "wallmark_spv.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kColor[1]{VK_FORMAT_R8G8B8A8_UNORM};
constexpr VkFormat kDepth = VK_FORMAT_D32_SFLOAT;
constexpr uint32_t kStride = 32;

// level_wallmark::Constants.
struct Constants
{
    float viewProjection[16], eye[4], direction[4];
};
static_assert(sizeof(Constants) == 96);
}

struct WallmarkPass::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkSampler sampler{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkPipeline pipelines[2][2][2]{}; // [uv at 28][cull none][pinned normal]
    MappedBuffer constants;

    State(VkPhysicalDevice physical, VkDevice device) : physical(physical), device(device), constants(device) {}
    ~State()
    {
        for (const auto& uv : pipelines)
            for (const auto& cull : uv)
                for (const VkPipeline p : cull)
                    if (p) vkDestroyPipeline(device, p, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (sampler) vkDestroySampler(device, sampler, nullptr);
    }

    VkPipeline createPipeline(uint32_t uvOffset, VkCullModeFlags cull, bool pinnedNormal) const
    {
        const VkVertexInputBindingDescription bindings[1]{{0, kStride, VK_VERTEX_INPUT_RATE_VERTEX}};
        const VkVertexInputAttributeDescription attributes[5]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
            {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20}, {4, 0, VK_FORMAT_R16G16_SINT, uvOffset}};
        VkPipelineColorBlendAttachmentState blend[1]{};
        blend[0].blendEnable = VK_TRUE;
        blend[0].srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend[0].srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend[0].colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
        PipelineDesc desc;
        desc.vertex = pinnedNormal ? Shader{n7_spv::wallmark_VSMain, "VSMain"} : Shader{wallmark_spv::VSMain, "VSMain"};
        desc.pixel = {n7_spv::wallmark_PSMain, "PSMain"};
        desc.layout = layout;
        desc.bindings = bindings;
        desc.attributes = attributes;
        desc.colors = kColor;
        desc.depth = kDepth;
        desc.depthWrite = false;
        desc.blend = blend;
        desc.cull = cull;
        return graphicsPipeline(device, desc);
    }

    void create(float mipBias)
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = VK_FILTER_LINEAR;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.mipLodBias = mipBias;
        info.maxLod = VK_LOD_CLAMP_NONE;
        require(vkCreateSampler(device, &info, nullptr, &sampler), "wallmark sampler");
        constexpr VkShaderStageFlags ps = VK_SHADER_STAGE_FRAGMENT_BIT;
        const VkDescriptorSetLayoutBinding bindings[4]{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT},
            {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps}, {17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps},
            {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, ps}};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 4;
        setInfo.pBindings = bindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout), "wallmark set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "wallmark pipeline layout");
        for (int uv = 0; uv < 2; ++uv)
            for (int cull = 0; cull < 2; ++cull)
                for (int pinned = 0; pinned < 2; ++pinned)
                    pipelines[uv][cull][pinned] = createPipeline(
                        uv ? 28 : 24, cull ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT, pinned != 0);
        constants.ensure(memory, sizeof(Constants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    }

    std::vector<VkDescriptorSet> fill(const WallmarkInputs& in)
    {
        const vk_frame::Wallmarks& w = *in.wallmarks;
        Constants c{};
        std::memcpy(c.viewProjection, w.viewProjection, 64);
        std::memcpy(c.eye, w.eye, 12);
        std::memcpy(c.direction, w.direction, 12);
        std::memcpy(constants.mapped, &c, sizeof(c));
        constants.flush();

        if (pool)
            vkDestroyDescriptorPool(device, pool, nullptr);
        pool = VK_NULL_HANDLE;
        const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, w.count},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, w.count * 2}, {VK_DESCRIPTOR_TYPE_SAMPLER, w.count}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = w.count;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = sizes;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "wallmark pool");
        const std::vector<VkDescriptorSetLayout> layouts(w.count, setLayout);
        std::vector<VkDescriptorSet> sets(w.count);
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = w.count;
        allocate.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &allocate, sets.data()), "wallmark sets");

        for (uint32_t i = 0; i < w.count; ++i)
        {
            const VkDescriptorBufferInfo buffer{constants.buffer, 0, sizeof(Constants)};
            const VkDescriptorImageInfo images[3]{
                {VK_NULL_HANDLE, in.levelTextures->view(w.draws[i].image), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {VK_NULL_HANDLE, in.objectId, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}};
            const uint32_t slots[4]{0, 16, 17, 48};
            std::array<VkWriteDescriptorSet, 4> writes{};
            for (uint32_t s = 0; s < 4; ++s)
            {
                writes[s] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                writes[s].dstSet = sets[i];
                writes[s].dstBinding = slots[s];
                writes[s].descriptorCount = 1;
                writes[s].descriptorType = s == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                    : s < 3                       ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                                  : VK_DESCRIPTOR_TYPE_SAMPLER;
                if (s == 0)
                    writes[s].pBufferInfo = &buffer;
                else
                    writes[s].pImageInfo = &images[s - 1];
            }
            vkUpdateDescriptorSets(device, 4, writes.data(), 0, nullptr);
        }
        return sets;
    }

    uint32_t record(VkCommandBuffer command, const WallmarkInputs& in, const Target& albedo, const Target& depth)
    {
        if (albedo.format() != kColor[0] || depth.format() != kDepth)
            throw std::runtime_error("wallmarks: target format");
        if (!in.wallmarks)
            throw std::runtime_error("wallmarks: missing inputs");
        const vk_frame::Wallmarks& w = *in.wallmarks;
        if (!w.count)
            return 0;
        if (!in.level || !in.levelTextures || !in.objectId)
            throw std::runtime_error("wallmarks: missing level, textures or object id");
        const std::vector<VkDescriptorSet> sets = fill(in);

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = albedo.view();
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingAttachmentInfo tested = color;
        tested.imageView = depth.view();
        tested.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = albedo.extent();
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        rendering.pDepthAttachment = &tested;
        vkCmdBeginRendering(command, &rendering);
        setViewport(command, albedo.extent());
        for (uint32_t i = 0; i < w.count; ++i)
        {
            const vk_frame::LevelDraw& d = w.draws[i];
            const vk_level::SetPlan& plan = in.level->layout(d.set);
            const VkBuffer buffer = in.level->buffer(d.set);
            const VkDeviceSize offset = plan.vertices[d.vb].offset;
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
                pipelines[d.uvOffset == 28u][in.cull == VK_CULL_MODE_NONE][in.pinnedNormal]);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &sets[i], 0, nullptr);
            vkCmdBindVertexBuffers(command, 0, 1, &buffer, &offset);
            vkCmdBindIndexBuffer(command, buffer, plan.indices[d.ib].offset, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(command, d.indexCount, 1, d.firstIndex, static_cast<int32_t>(d.baseVertex), 0);
        }
        vkCmdEndRendering(command);
        return w.count;
    }
};

WallmarkPass::WallmarkPass(VkPhysicalDevice physical, VkDevice device, float mipBias)
    : state_(std::make_unique<State>(physical, device))
{
    state_->create(mipBias);
}
WallmarkPass::~WallmarkPass() = default;
uint32_t WallmarkPass::record(
    VkCommandBuffer command, const WallmarkInputs& inputs, const Target& albedo, const Target& depth)
{
    return state_->record(command, inputs, albedo, depth);
}
}
