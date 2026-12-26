// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "emissive.h"

#include "buffers.h"
#include "n7_spv.h"
#include "runtime_spv.h"
#include "textures.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kDepth = VK_FORMAT_D32_SFLOAT;
// Uniform offsets: both are multiples of the largest alignment Vulkan allows.
constexpr uint32_t kConstantStride = 256, kPaletteBytes = 6144;

// EmissiveDraw::mode 3 and 4 (level_emissive::Mode::TipRed, TipLow) are flat
// colours without a texture; 0 otherwise, else the pipeline row.
uint32_t tip(uint32_t mode)
{
    return mode == 3u || mode == 4u ? mode - 2u : 0u;
}

// level_emissive_shader::Constants, padded to the module's 144 bytes.
struct Constants
{
    float world[16], vp[16];
    uint32_t mode;
    float affects, pad[2];
};
static_assert(sizeof(Constants) == 144);
}

struct EmissivePass::State
{
#ifdef R5VK_PLANTED
    bool plantedAdd = false;
#endif
    VkPhysicalDevice physical;
    VkDevice device;
    VkFormat color;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkPipeline pipelines[3][3][2]{}; // [tip][influences][cull none]
    MappedBuffer constants, palettes, vertices, indices;

    State(VkPhysicalDevice physical, VkDevice device, VkFormat color)
        : physical(physical), device(device), color(color), constants(device), palettes(device), vertices(device), indices(device)
    {
    }
    ~State()
    {
        for (const auto& colour : pipelines)
            for (const auto& row : colour)
                for (const VkPipeline p : row)
                    if (p) vkDestroyPipeline(device, p, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
    }

    // The stride is the mesh's, so it is dynamic.
    VkPipeline createPipeline(uint32_t colour, uint32_t influences, VkCullModeFlags cull) const
    {
        const VkVertexInputBindingDescription bindings[1]{{0, 44, VK_VERTEX_INPUT_RATE_VERTEX}};
        const VkVertexInputAttributeDescription attributes[4]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, 12}, {2, 0, VK_FORMAT_R16G16B16A16_UINT, 20},
            {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 28}};
        PipelineDesc desc;
        desc.vertex = influences == 2u ? Shader{n7_spv::emissive2_VSMain, "VSMain"}
            : influences == 1u          ? Shader{n7_spv::emissive1_VSMain, "VSMain"}
                                        : Shader{n7_spv::emissive0_VSMain, "VSMain"};
        desc.pixel = colour == 0u ? Shader{n7_spv::emissive_PSMain, "PSMain"}
            : colour == 1u        ? Shader{runtime_spv::TipRedPS, "TipRedPS"}
                                  : Shader{runtime_spv::TipLowPS, "TipLowPS"};
        desc.layout = layout;
        desc.bindings = bindings;
        desc.attributes = {attributes, influences == 2u ? 4u : influences == 1u ? 3u : 2u};
        desc.dynamicStride = true;
        desc.colors = {&color, 1};
        desc.depth = kDepth;
        desc.depthWrite = false;
        desc.cull = cull;
        // R4's tip pass writes RGB only and does not blend.
        VkPipelineColorBlendAttachmentState rgb[1]{};
        rgb[0].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
        if (colour)
            desc.blend = rgb;
#ifdef R5VK_PLANTED
        VkPipelineColorBlendAttachmentState add[1]{};
        add[0].blendEnable = VK_TRUE;
        add[0].srcColorBlendFactor = add[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        add[0].srcAlphaBlendFactor = add[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        add[0].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT;
        if (plantedAdd && !colour)
            desc.blend = add;
#endif
        return graphicsPipeline(device, desc);
    }

    void create()
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        constexpr VkShaderStageFlags vs = VK_SHADER_STAGE_VERTEX_BIT, ps = VK_SHADER_STAGE_FRAGMENT_BIT;
        const VkDescriptorSetLayoutBinding bindings[4]{{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, vs | ps},
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, vs}, {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps},
            {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, ps}};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 4;
        setInfo.pBindings = bindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout), "emissive set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "emissive pipeline layout");
        for (uint32_t colour = 0; colour < 3; ++colour)
            for (uint32_t influences = 0; influences < 3; ++influences)
            {
                pipelines[colour][influences][0] = createPipeline(colour, influences, VK_CULL_MODE_BACK_BIT);
                pipelines[colour][influences][1] = createPipeline(colour, influences, VK_CULL_MODE_NONE);
            }
    }

    std::vector<VkDescriptorSet> fill(const EmissiveInputs& in)
    {
        const vk_frame::Emissive& e = *in.emissive;
        size_t vertexBytes = 0, indexBytes = 0;
        for (uint32_t i = 0; i < e.count; ++i)
        {
            const uint32_t mesh = e.draws[i].model.mesh;
            if (mesh >= in.meshCount || in.meshes[mesh].influences > 2u)
                throw std::runtime_error("emissive: mesh");
            vertexBytes += size_t{in.meshes[mesh].vertexCount} * in.meshes[mesh].stride;
            indexBytes += size_t{in.meshes[mesh].indexCount} * 2;
        }
        constants.ensure(memory, size_t{e.count} * kConstantStride, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        palettes.ensure(memory, size_t{e.count} * kPaletteBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        vertices.ensure(memory, vertexBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        indices.ensure(memory, indexBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);

        if (pool)
            vkDestroyDescriptorPool(device, pool, nullptr);
        pool = VK_NULL_HANDLE;
        const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, e.count * 2},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, e.count}, {VK_DESCRIPTOR_TYPE_SAMPLER, e.count}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = e.count;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = sizes;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "emissive pool");
        const std::vector<VkDescriptorSetLayout> layouts(e.count, setLayout);
        std::vector<VkDescriptorSet> sets(e.count);
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = e.count;
        allocate.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &allocate, sets.data()), "emissive sets");

        size_t vertexAt = 0, indexAt = 0;
        for (uint32_t i = 0; i < e.count; ++i)
        {
            const vk_frame::EmissiveDraw& d = e.draws[i];
            const vk_frame::Mesh& mesh = in.meshes[d.model.mesh];
            std::memcpy(vertices.mapped + vertexAt, mesh.vertices, size_t{mesh.vertexCount} * mesh.stride);
            std::memcpy(indices.mapped + indexAt, mesh.indices, size_t{mesh.indexCount} * 2);
            vertexAt += size_t{mesh.vertexCount} * mesh.stride;
            indexAt += size_t{mesh.indexCount} * 2;

            Constants c{};
            std::memcpy(c.world, d.model.world, 64);
            std::memcpy(c.vp, i >= e.count - e.hudCount ? in.hudViewProjection : in.viewProjection, 64);
            c.mode = d.mode;
            c.affects = e.affects;
            std::memcpy(constants.mapped + size_t{i} * kConstantStride, &c, sizeof(c));
            if (mesh.influences)
                std::memcpy(palettes.mapped + size_t{i} * kPaletteBytes, d.model.palette,
                    size_t{d.model.boneCount} * 48);

            const VkDescriptorBufferInfo buffers[2]{
                {constants.buffer, VkDeviceSize{i} * kConstantStride, sizeof(Constants)},
                {palettes.buffer, VkDeviceSize{i} * kPaletteBytes, kPaletteBytes}};
            VkDescriptorImageInfo images[2]{};
            if (!tip(d.mode))
            {
                if (!in.frameImages)
                    throw std::runtime_error("emissive: missing images");
                images[0] = {VK_NULL_HANDLE, in.frameImages->view(d.image), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                images[1] = {(in.sampler ? in.sampler : in.frameImages->sampler()), VK_NULL_HANDLE,
                    VK_IMAGE_LAYOUT_UNDEFINED};
            }
            const uint32_t slots[4]{0, 1, 16, 48};
            std::array<VkWriteDescriptorSet, 4> writes{};
            for (uint32_t s = 0; s < 4; ++s)
            {
                writes[s] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                writes[s].dstSet = sets[i];
                writes[s].dstBinding = slots[s];
                writes[s].descriptorCount = 1;
                writes[s].descriptorType = s < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                    : s == 2                     ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                                 : VK_DESCRIPTOR_TYPE_SAMPLER;
                if (s < 2)
                    writes[s].pBufferInfo = &buffers[s];
                else
                    writes[s].pImageInfo = &images[s - 2];
            }
            // The tip shaders declare no image and no sampler.
            vkUpdateDescriptorSets(device, tip(d.mode) ? 2u : 4u, writes.data(), 0, nullptr);
        }
        constants.flush();
        palettes.flush();
        vertices.flush();
        indices.flush();
        return sets;
    }

    uint32_t record(VkCommandBuffer command, const EmissiveInputs& in, const Target& accum, VkImageView depth)
    {
        if (accum.format() != color)
            throw std::runtime_error("emissive: target format");
        if (!in.emissive || !in.viewProjection)
            throw std::runtime_error("emissive: missing inputs");
        const vk_frame::Emissive& e = *in.emissive;
        if (!e.count)
            return 0;
        if (e.hudCount && !in.hudViewProjection)
            throw std::runtime_error("emissive: HUD draws without their projection");
        if (!in.meshes)
            throw std::runtime_error("emissive: missing meshes");
        const std::vector<VkDescriptorSet> sets = fill(in);

        VkRenderingAttachmentInfo output{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        output.imageView = accum.view();
        output.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        output.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        output.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingAttachmentInfo tested = output;
        tested.imageView = depth;
        tested.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = accum.extent();
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &output;
        rendering.pDepthAttachment = &tested;
        vkCmdBeginRendering(command, &rendering);
        setViewport(command, accum.extent());
        VkDeviceSize vertexAt = 0, indexAt = 0;
        for (uint32_t i = 0; i < e.count; ++i)
        {
            if (e.hudCount && i == e.count - e.hudCount)
            {
                const float h = static_cast<float>(accum.extent().height);
                const VkViewport nearRange{0.f, h, static_cast<float>(accum.extent().width), -h, 0.f, in.hudDepth};
                vkCmdSetViewport(command, 0, 1, &nearRange);
            }
            const vk_frame::ModelDraw& d = e.draws[i].model;
            const vk_frame::Mesh& mesh = in.meshes[d.mesh];
            const VkDeviceSize stride = mesh.stride;
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
                pipelines[tip(e.draws[i].mode)][mesh.influences][in.cull == VK_CULL_MODE_NONE]);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &sets[i], 0, nullptr);
            vkCmdBindVertexBuffers2(command, 0, 1, &vertices.buffer, &vertexAt, nullptr, &stride);
            vkCmdBindIndexBuffer(command, indices.buffer, indexAt, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(command, d.indexCount, 1, d.firstIndex, 0, 0);
            vertexAt += VkDeviceSize{mesh.vertexCount} * mesh.stride;
            indexAt += VkDeviceSize{mesh.indexCount} * 2;
        }
        vkCmdEndRendering(command);
        return e.count;
    }
};

EmissivePass::EmissivePass(VkPhysicalDevice physical, VkDevice device, VkFormat color
#ifdef R5VK_PLANTED
    ,
    bool plantedAdd
#endif
    )
    : state_(std::make_unique<State>(physical, device, color))
{
#ifdef R5VK_PLANTED
    state_->plantedAdd = plantedAdd;
#endif
    state_->create();
}
EmissivePass::~EmissivePass() = default;
uint32_t EmissivePass::record(
    VkCommandBuffer command, const EmissiveInputs& inputs, const Target& accum, const Target& depth)
{
    if (depth.format() != kDepth)
        throw std::runtime_error("emissive: target format");
    return state_->record(command, inputs, accum, depth.view());
}
uint32_t EmissivePass::record(
    VkCommandBuffer command, const EmissiveInputs& inputs, const Target& accum, VkImageView depth)
{
    return state_->record(command, inputs, accum, depth);
}
}
