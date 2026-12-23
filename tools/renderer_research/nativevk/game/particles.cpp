// Particle pass. Raster state and blending: Blender_Particle.cpp:93-97 and
// r5_native_particles.h (createPso, createDistortionPso) at d1c6ee9f0.
// Bindings: n7_shaders.manifest.json, particle_*.
// The pipelines are built here because gpu_pass.h has no blending and always
// writes depth.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "particles.h"

#include "buffers.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
enum Pipeline : uint32_t { Add, AlphaAdd, Alpha, Distort, PipelineCount };
constexpr uint32_t kBindingConstants = 0, kBindingSprite = 16, kBindingPosition = 17, kBindingSpriteSampler = 48,
                   kBindingDistortSampler = 49;

VkPipeline pipeline(VkDevice device, VkPipelineLayout layout, const Shader& vertex, const Shader& pixel,
    VkFormat color, VkFormat depthFormat, VkBlendFactor source, VkBlendFactor destination,
    VkColorComponentFlags writes, const Particles::Raster& state)
{
    std::array<VkShaderModule, 2> modules{};
    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    VkResult result = VK_SUCCESS;
    const Shader* shaders[2]{&vertex, &pixel};
    for (uint32_t i = 0; i < 2 && result == VK_SUCCESS; ++i)
    {
        VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        module.codeSize = shaders[i]->code.size_bytes();
        module.pCode = shaders[i]->code.data();
        result = vkCreateShaderModule(device, &module, nullptr, &modules[i]);
        stages[i] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = modules[i];
        stages[i].pName = shaders[i]->entry;
    }
    const VkVertexInputBindingDescription binding{0, sizeof(level_particles::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    // R8G8B8A8 on a D3DCOLOR word; the vertex shader swizzles it back.
    const VkVertexInputAttributeDescription attributes[3]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
        {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12}, {2, 0, VK_FORMAT_R32G32_SFLOAT, 16}};
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &binding;
    input.vertexAttributeDescriptionCount = 3;
    input.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.cullMode = state.cull;
    raster.frontFace = state.front;
    raster.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState attachment{};
    attachment.blendEnable = VK_TRUE;
    attachment.srcColorBlendFactor = attachment.srcAlphaBlendFactor = source;
    attachment.dstColorBlendFactor = attachment.dstAlphaBlendFactor = destination;
    attachment.colorWriteMask = writes;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    const VkDynamicState states[2]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &color;
    rendering.depthAttachmentFormat = depthFormat;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages.data();
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = layout;
    VkPipeline out{};
    if (result == VK_SUCCESS)
        result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &out);
    for (const VkShaderModule module : modules)
        if (module)
            vkDestroyShaderModule(device, module, nullptr);
    require(result, "create particle pipeline");
    return out;
}
}

struct Particles::State
{
    State(VkDevice device) : device(device), constants(device), vertices(device), indices(device) {}
    ~State()
    {
        for (const VkPipeline p : pipelines)
            if (p) vkDestroyPipeline(device, p, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (distortSampler) vkDestroySampler(device, distortSampler, nullptr);
    }

    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkSampler distortSampler{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    std::array<VkPipeline, PipelineCount> pipelines{};
    std::vector<VkDescriptorSet> sets; // one per image
    MappedBuffer constants, vertices, indices;
    const vk_frame::Blended* blended = nullptr;
    std::vector<int32_t> firstVertex; // by particle index
};

Particles::Particles(VkPhysicalDevice physical, VkDevice device, const Shaders& shaders, VkFormat scene,
    VkFormat mask, VkFormat depth, const Raster& raster)
    : state_(std::make_unique<State>(device))
{
    State& s = *state_;
    vkGetPhysicalDeviceMemoryProperties(physical, &s.memory);
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    require(vkCreateSampler(device, &sampler, nullptr, &s.distortSampler), "particle sampler");
    constexpr VkShaderStageFlags fragment = VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding bindings[5]{
        {kBindingConstants, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT},
        {kBindingSprite, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {kBindingPosition, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {kBindingSpriteSampler, VK_DESCRIPTOR_TYPE_SAMPLER, 1, fragment},
        {kBindingDistortSampler, VK_DESCRIPTOR_TYPE_SAMPLER, 1, fragment}};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = 5;
    setInfo.pBindings = bindings;
    require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &s.setLayout), "particle set layout");
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &s.setLayout;
    require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &s.layout), "particle pipeline layout");

    constexpr VkColorComponentFlags rgb =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    const auto scenePipeline = [&](VkBlendFactor source, VkBlendFactor destination) {
        return pipeline(device, s.layout, shaders.vertex, shaders.pixel, scene, depth, source, destination, rgb,
            raster);
    };
    s.pipelines[Add] = scenePipeline(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
    s.pipelines[AlphaAdd] = scenePipeline(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE);
    s.pipelines[Alpha] = scenePipeline(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    s.pipelines[Distort] = pipeline(device, s.layout, shaders.vertex, shaders.distort, mask, depth,
        VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, rgb | VK_COLOR_COMPONENT_A_BIT,
        raster);
}

Particles::~Particles() = default;

void Particles::prepare(const vk_frame::Blended& blended, const Textures& images, uint32_t imageCount,
    VkImageView position, const float viewProjection[16])
{
    State& s = *state_;
    s.blended = &blended;

    float constants[20];
    std::memcpy(constants, viewProjection, 16 * sizeof(float));
    std::memcpy(constants + 16, blended.fogPlane, 4 * sizeof(float));
    s.constants.ensure(s.memory, sizeof(constants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    std::memcpy(s.constants.mapped, constants, sizeof(constants));
    s.constants.flush();

    uint64_t total = 0;
    uint32_t maxQuads = 0;
    s.firstVertex.clear();
    for (uint32_t i = 0; i < blended.particleCount; ++i)
    {
        const vk_frame::ParticleDraw& d = blended.particles[i];
        if (d.image >= imageCount || !d.vertexCount || d.vertexCount % 4 || d.vertexCount > 65536)
            throw std::runtime_error("particle draw out of range");
        s.firstVertex.push_back(static_cast<int32_t>(total));
        total += d.vertexCount;
        maxQuads = std::max(maxQuads, d.vertexCount / 4);
    }
    if (!total)
        return;
    s.vertices.ensure(s.memory, total * sizeof(level_particles::Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    for (uint32_t i = 0; i < blended.particleCount; ++i)
        std::memcpy(s.vertices.mapped + size_t(s.firstVertex[i]) * sizeof(level_particles::Vertex),
            blended.particles[i].vertices, blended.particles[i].vertexCount * sizeof(level_particles::Vertex));
    s.vertices.flush();
    s.indices.ensure(s.memory, size_t(maxQuads) * 6 * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    auto* index = reinterpret_cast<uint16_t*>(s.indices.mapped);
    for (uint32_t q = 0; q < maxQuads; ++q)
        for (const uint32_t corner : {0u, 1u, 2u, 3u, 2u, 1u}) // R_Backend.cpp:26-40
            *index++ = static_cast<uint16_t>(q * 4 + corner);
    s.indices.flush();

    if (s.pool)
        vkDestroyDescriptorPool(s.device, s.pool, nullptr);
    s.pool = VK_NULL_HANDLE;
    const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, imageCount},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, imageCount * 2}, {VK_DESCRIPTOR_TYPE_SAMPLER, imageCount * 2}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = imageCount;
    pool.poolSizeCount = 3;
    pool.pPoolSizes = sizes;
    require(vkCreateDescriptorPool(s.device, &pool, nullptr, &s.pool), "particle descriptor pool");
    const std::vector<VkDescriptorSetLayout> layouts(imageCount, s.setLayout);
    s.sets.resize(imageCount);
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = s.pool;
    allocate.descriptorSetCount = imageCount;
    allocate.pSetLayouts = layouts.data();
    require(vkAllocateDescriptorSets(s.device, &allocate, s.sets.data()), "particle descriptor sets");

    const VkDescriptorBufferInfo uniform{s.constants.buffer, 0, sizeof(constants)};
    for (uint32_t id = 0; id < imageCount; ++id)
    {
        const VkDescriptorImageInfo infos[4]{
            {VK_NULL_HANDLE, images.view(id), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {VK_NULL_HANDLE, position, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, {images.sampler()},
            {s.distortSampler}};
        const uint32_t slots[4]{kBindingSprite, kBindingPosition, kBindingSpriteSampler, kBindingDistortSampler};
        std::array<VkWriteDescriptorSet, 5> writes{};
        for (uint32_t i = 0; i < 5; ++i)
        {
            writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            writes[i].dstSet = s.sets[id];
            writes[i].descriptorCount = 1;
        }
        for (uint32_t i = 0; i < 4; ++i)
        {
            writes[i].dstBinding = slots[i];
            writes[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
            writes[i].pImageInfo = &infos[i];
        }
        writes[4].dstBinding = kBindingConstants;
        writes[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[4].pBufferInfo = &uniform;
        vkUpdateDescriptorSets(s.device, 5, writes.data(), 0, nullptr);
    }
}

void Particles::record(VkCommandBuffer command, Stage stage,
    const std::function<void(const vk_frame::PassItem&)>& other) const
{
    const State& s = *state_;
    if (!s.blended)
        throw std::runtime_error("particles: record before prepare");
    const vk_frame::PassList lists[2]{stage == Stage::Scene ? s.blended->additive : s.blended->distort,
        stage == Stage::Scene ? s.blended->sorted : vk_frame::PassList{}};
    bool bound = false;
    for (const vk_frame::PassList& list : lists)
        for (uint32_t i = 0; i < list.count; ++i)
        {
            const vk_frame::PassItem& item = list.items[i];
            if (item.kind != static_cast<uint32_t>(vk_frame::ItemKind::Particle))
            {
                if (!other)
                    throw std::runtime_error("particles: unhandled transparent item");
                other(item);
                bound = false;
                continue;
            }
            if (item.index >= s.blended->particleCount)
                throw std::runtime_error("particles: item index out of range");
            const vk_frame::ParticleDraw& d = s.blended->particles[item.index];
            if (!bound)
            {
                const VkDeviceSize offset = 0;
                vkCmdBindVertexBuffers(command, 0, 1, &s.vertices.buffer, &offset);
                vkCmdBindIndexBuffer(command, s.indices.buffer, 0, VK_INDEX_TYPE_UINT16);
                bound = true;
            }
            const Pipeline kind = stage == Stage::Mask ? Distort
                : d.blend == static_cast<uint32_t>(level_particles::Blend::Add)      ? Add
                : d.blend == static_cast<uint32_t>(level_particles::Blend::AlphaAdd) ? AlphaAdd
                                                                                    : Alpha;
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipelines[kind]);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.sets[d.image], 0,
                nullptr);
            vkCmdDrawIndexed(command, d.vertexCount / 4 * 6, 1, 0, s.firstVertex[item.index], 0);
        }
}
}
