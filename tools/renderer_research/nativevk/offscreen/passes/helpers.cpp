// Pass "helpers": the shared target, readback and N7 pipeline code. One depth
// triangle through a pinned module, and a cleared colour target.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "n7_spv.h"

#include <cstdio>
#include <cstring>

namespace
{
constexpr uint32_t kEdge = 64;

struct Objects
{
    VkDevice device;
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkPipeline pipeline{};
    ~Objects()
    {
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
    }
};

offscreen::Outcome run(const offscreen::Device& device)
{
    using gamevk::require;
    Objects o{device.device};
    const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = 1;
    setInfo.pBindings = &binding;
    require(vkCreateDescriptorSetLayout(device.device, &setInfo, nullptr, &o.setLayout), "set layout");
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &o.setLayout;
    require(vkCreatePipelineLayout(device.device, &layoutInfo, nullptr, &o.layout), "pipeline layout");

    // Clockwise on screen (front), at depth 0.5, over the middle of the target.
    const float positions[9]{-0.5f, -0.5f, 0.5f, 0.f, 0.5f, 0.5f, 0.5f, -0.5f, 0.5f};
    float constants[17]{};
    constants[0] = constants[5] = constants[10] = constants[15] = 1.f;
    gamevk::MappedBuffer vertices(device.device), uniforms(device.device);
    vertices.ensure(device.memory, sizeof(positions), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    std::memcpy(vertices.mapped, positions, sizeof(positions));
    vertices.flush();
    uniforms.ensure(device.memory, sizeof(constants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    std::memcpy(uniforms.mapped, constants, sizeof(constants));
    uniforms.flush();

    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &size;
    require(vkCreateDescriptorPool(device.device, &poolInfo, nullptr, &o.pool), "pool");
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = o.pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &o.setLayout;
    VkDescriptorSet set{};
    require(vkAllocateDescriptorSets(device.device, &allocate, &set), "set");
    const VkDescriptorBufferInfo range{uniforms.buffer, 0, sizeof(constants)};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    write.pBufferInfo = &range;
    vkUpdateDescriptorSets(device.device, 1, &write, 0, nullptr);

    const VkVertexInputBindingDescription vertexBinding{0, 12, VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attribute{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
    gamevk::PipelineDesc desc;
    desc.vertex = {n7_spv::shadow_opaque_VSMain, "VSMain"};
    desc.layout = o.layout;
    desc.bindings = {&vertexBinding, 1};
    desc.attributes = {&attribute, 1};
    desc.depth = VK_FORMAT_D24_UNORM_S8_UINT;
    desc.cull = VK_CULL_MODE_BACK_BIT;
    o.pipeline = gamevk::graphicsPipeline(device.device, desc);

    const gamevk::Target depth(device.physical, device.device, desc.depth, kEdge, kEdge);
    const gamevk::Target color(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM, kEdge, kEdge);
    device.submit([&](VkCommandBuffer command) {
        depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo depthAttachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        depthAttachment.imageView = depth.view();
        depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depthAttachment.clearValue.depthStencil = {1.f, 0};
        VkRenderingAttachmentInfo colorAttachment = depthAttachment;
        colorAttachment.imageView = color.view();
        colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorAttachment.clearValue.color = {{0.f, 1.f, 0.f, 1.f}};
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = {kEdge, kEdge};
        rendering.layerCount = 1;
        rendering.pDepthAttachment = &depthAttachment;
        vkCmdBeginRendering(command, &rendering);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, o.pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, o.layout, 0, 1, &set, 0, nullptr);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(command, 0, 1, &vertices.buffer, &offset);
        gamevk::setViewport(command, {kEdge, kEdge});
        vkCmdDraw(command, 3, 1, 0, 0);
        vkCmdEndRendering(command);
        rendering.pDepthAttachment = nullptr;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &colorAttachment;
        vkCmdBeginRendering(command, &rendering);
        vkCmdEndRendering(command);
    });

    const auto depthBytes = offscreen::readback(device, depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    const auto colorBytes = offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const auto code = [&](uint32_t x, uint32_t y) {
        uint32_t value;
        std::memcpy(&value, depthBytes.data() + (size_t(y) * kEdge + x) * 4, 4);
        return value & 0xFFFFFFu;
    };
    // The apex is at the top: row 24 is inside near the middle only, row 44 is
    // wide. Depth 0.5 is code 8388607 or 8388608.
    const bool drawn = code(32, 44) >= 8388607u && code(32, 44) <= 8388608u && code(20, 44) != 0xFFFFFFu &&
        code(20, 24) == 0xFFFFFFu && code(1, 1) == 0xFFFFFFu;
    const uint8_t green[4]{0, 255, 0, 255};
    const bool cleared = std::memcmp(colorBytes.data(), green, 4) == 0 &&
        std::memcmp(colorBytes.data() + colorBytes.size() - 4, green, 4) == 0;
    if (!drawn) std::printf("helpers: depth triangle wrong\n");
    if (!cleared) std::printf("helpers: colour clear wrong\n");
    offscreen::Outcome outcome{drawn && cleared, offscreen::hash(depthBytes.data(), depthBytes.size())};
    outcome.digest = offscreen::hash(colorBytes.data(), colorBytes.size(), outcome.digest);
    offscreen::write(device, "depth.raw", depthBytes.data(), depthBytes.size());
    return outcome;
}
}

HOST_PASS(helpers, run);
