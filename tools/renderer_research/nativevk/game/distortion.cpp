// Distortion combine. Bindings: n7_shaders.manifest.json, distortion_*.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "distortion.h"

#include "buffers.h"
#include "gpu_pass.h"
#include "n7_spv.h"

#include <array>
#include <cstring>
#include <iterator>
#include <stdexcept>

namespace gamevk
{
struct Distortion::State
{
    explicit State(VkDevice device) : device(device), uniform(device) {}
    ~State()
    {
        if (pipeline)
            vkDestroyPipeline(device, pipeline, nullptr);
        if (pool)
            vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout)
            vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout)
            vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (sampler)
            vkDestroySampler(device, sampler, nullptr);
    }

    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    VkSampler sampler{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{};
    MappedBuffer uniform;
    bool ready = false;
};

Distortion::Distortion(VkPhysicalDevice physical, VkDevice device, VkFormat output, VkCullModeFlags cull)
    : state_(std::make_unique<State>(device))
{
    State& s = *state_;
    vkGetPhysicalDeviceMemoryProperties(physical, &s.memory);
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; // nearest
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    require(vkCreateSampler(device, &sampler, nullptr, &s.sampler), "distortion sampler");

    constexpr VkShaderStageFlags fragment = VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding bindings[]{
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, fragment},
        {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {18, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, fragment}};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = static_cast<uint32_t>(std::size(bindings));
    setInfo.pBindings = bindings;
    require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &s.setLayout), "distortion set layout");
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &s.setLayout;
    require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &s.layout), "distortion pipeline layout");

    PipelineDesc desc;
    desc.vertex = {n7_spv::distortion_VSMain, "VSMain"};
    desc.pixel = {n7_spv::distortion_PSCombine, "PSCombine"};
    desc.layout = s.layout;
    desc.colors = {&output, 1};
    desc.cull = cull;
    s.pipeline = graphicsPipeline(device, desc);

    const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 3}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = 1;
    pool.poolSizeCount = 3;
    pool.pPoolSizes = sizes;
    require(vkCreateDescriptorPool(device, &pool, nullptr, &s.pool), "distortion descriptor pool");
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = s.pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &s.setLayout;
    require(vkAllocateDescriptorSets(device, &allocate, &s.set), "distortion descriptor set");
    s.uniform.ensure(s.memory, 16, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
}

Distortion::~Distortion() = default;

void Distortion::prepare(VkImageView mask, VkImageView position, VkImageView scene, VkExtent2D extent)
{
    State& s = *state_;
    const uint32_t constants[4]{extent.width, extent.height, 0, 0};
    std::memcpy(s.uniform.mapped, constants, sizeof(constants));
    s.uniform.flush();
    const VkDescriptorBufferInfo uniform{s.uniform.buffer, 0, sizeof(constants)};
    const VkDescriptorImageInfo infos[4]{{VK_NULL_HANDLE, mask, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {VK_NULL_HANDLE, position, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {VK_NULL_HANDLE, scene, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, {s.sampler}};
    constexpr uint32_t slots[4]{16, 17, 18, 48};
    std::array<VkWriteDescriptorSet, 5> writes{};
    for (uint32_t i = 0; i < 5; ++i)
    {
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[i].dstSet = s.set;
        writes[i].descriptorCount = 1;
    }
    for (uint32_t i = 0; i < 4; ++i)
    {
        writes[i].dstBinding = slots[i];
        writes[i].descriptorType = i < 3 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[i].pImageInfo = &infos[i];
    }
    writes[4].dstBinding = 0;
    writes[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[4].pBufferInfo = &uniform;
    vkUpdateDescriptorSets(s.device, 5, writes.data(), 0, nullptr);
    s.ready = true;
}

void Distortion::record(VkCommandBuffer command) const
{
    const State& s = *state_;
    if (!s.ready)
        throw std::runtime_error("distortion: record before prepare");
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.set, 0, nullptr);
    vkCmdDraw(command, 3, 1, 0, 0);
}
}
