// See tracers.h.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "tracers.h"

#include "buffers.h"
#include "gpu_pass.h"
#include "runtime_spv.h"
#include "textures.h"

#include <cstring>
#include <stdexcept>

namespace gamevk
{
namespace
{
constexpr VkFormat kOutput[1]{VK_FORMAT_B8G8R8A8_UNORM};
struct Push
{
    float viewProjection[16], depth[4];
};
}

struct TracerPass::State
{
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{};
    VkPipeline pipeline{};
    MappedBuffer vertices;

    explicit State(VkDevice device) : device(device), vertices(device) {}
    ~State()
    {
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
    }
};

TracerPass::TracerPass(VkPhysicalDevice physical, VkDevice device) : state_(std::make_unique<State>(device))
{
    State& s = *state_;
    vkGetPhysicalDeviceMemoryProperties(physical, &s.memory);
    constexpr VkShaderStageFlags ps = VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding bindings[3]{{16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps},
        {17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps}, {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, ps}};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = 3;
    setInfo.pBindings = bindings;
    require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &s.setLayout), "tracer set layout");
    const VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT | ps, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &s.setLayout;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &range;
    require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &s.layout), "tracer pipeline layout");
    const VkDescriptorPoolSize sizes[2]{{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = 1;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    require(vkCreateDescriptorPool(device, &pool, nullptr, &s.pool), "tracer descriptor pool");
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = s.pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &s.setLayout;
    require(vkAllocateDescriptorSets(device, &allocate, &s.set), "tracer descriptor set");

    const VkVertexInputBindingDescription binding{0, sizeof(level_particles::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[3]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
        {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12}, {2, 0, VK_FORMAT_R32G32_SFLOAT, 16}};
    const VkPipelineColorBlendAttachmentState blend{VK_TRUE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
        VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD,
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
    PipelineDesc desc;
    desc.vertex = {runtime_spv::VSMain, "VSMain"};
    desc.pixel = {runtime_spv::TracerPS, "TracerPS"};
    desc.layout = s.layout;
    desc.bindings = {&binding, 1};
    desc.attributes = attributes;
    desc.colors = kOutput;
    desc.blend = {&blend, 1};
    s.pipeline = graphicsPipeline(device, desc);
}

TracerPass::~TracerPass() = default;

void TracerPass::record(VkCommandBuffer command, const TracerInputs& in)
{
    State& s = *state_;
    if (!in.batch || !in.batch->vertexCount)
        return;
    if (!in.frameImages || !in.position || !in.viewProjection || !in.view || !in.output)
        throw std::runtime_error("tracers: missing inputs");
    const VkDeviceSize bytes = VkDeviceSize(in.batch->vertexCount) * sizeof(level_particles::Vertex);
    s.vertices.ensure(s.memory, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    std::memcpy(s.vertices.mapped, in.batch->vertices, size_t(bytes));
    s.vertices.flush();

    const VkDescriptorImageInfo images[3]{
        {VK_NULL_HANDLE, in.frameImages->view(in.batch->image), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {VK_NULL_HANDLE, in.position, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {in.frameImages->sampler(), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}};
    const uint32_t slots[3]{16, 17, 48};
    VkWriteDescriptorSet writes[3]{};
    for (uint32_t i = 0; i < 3; ++i)
    {
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[i].dstSet = s.set;
        writes[i].dstBinding = slots[i];
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(s.device, 3, writes, 0, nullptr);

    Push push{};
    std::memcpy(push.viewProjection, in.viewProjection, 64);
    for (uint32_t row = 0; row < 4; ++row)
        push.depth[row] = in.view[row * 4 + 2];

    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = in.output;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = in.extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(command, &rendering);
    setViewport(command, in.extent);
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.set, 0, nullptr);
    vkCmdPushConstants(command, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
        sizeof(push), &push);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(command, 0, 1, &s.vertices.buffer, &offset);
    vkCmdDraw(command, in.batch->vertexCount, 1, 0, 0);
    vkCmdEndRendering(command);
}
}
