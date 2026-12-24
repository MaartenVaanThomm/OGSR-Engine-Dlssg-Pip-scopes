// Copy the scene, then draw it back through encode.hlsl.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "scene_encode.h"

#include "buffers.h"
#include "encode_spv.h"

namespace gamevk
{
struct SceneEncode::State
{
    State(VkPhysicalDevice physical, VkDevice device, VkFormat format)
        : physical(physical), device(device), format(format)
    {
    }
    ~State()
    {
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
    }

    VkPhysicalDevice physical;
    VkDevice device;
    VkFormat format;
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{};
    VkPipeline pipeline{};
    std::unique_ptr<Target> copy;
};

SceneEncode::SceneEncode(VkPhysicalDevice physical, VkDevice device, VkFormat scene)
    : state_(std::make_unique<State>(physical, device, scene))
{
    State& s = *state_;
    const VkDescriptorSetLayoutBinding binding{16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = 1;
    setInfo.pBindings = &binding;
    require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &s.setLayout), "encode set layout");
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &s.setLayout;
    require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &s.layout), "encode pipeline layout");
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = 1;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    require(vkCreateDescriptorPool(device, &pool, nullptr, &s.pool), "encode descriptor pool");
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = s.pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &s.setLayout;
    require(vkAllocateDescriptorSets(device, &allocate, &s.set), "encode descriptor set");
    PipelineDesc desc;
    desc.vertex = {encode_spv::VSMain, "VSMain"};
    desc.pixel = {encode_spv::PSMain, "PSMain"};
    desc.layout = s.layout;
    desc.colors = {&s.format, 1};
    s.pipeline = graphicsPipeline(device, desc);
}

SceneEncode::~SceneEncode() = default;

void SceneEncode::record(VkCommandBuffer command, VkImage scene, VkImageView view, VkExtent2D extent)
{
    State& s = *state_;
    if (!s.copy || s.copy->extent().width != extent.width || s.copy->extent().height != extent.height)
    {
        s.copy = std::make_unique<Target>(s.physical, s.device, s.format, extent.width, extent.height);
        const VkDescriptorImageInfo image{VK_NULL_HANDLE, s.copy->sampledView(),
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = s.set;
        write.dstBinding = 16;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(s.device, 1, &write, 0, nullptr);
    }
    const auto sceneLayout = [&](VkImageLayout from, VkImageLayout to) {
        VkImageMemoryBarrier2 change{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        change.srcStageMask = change.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        change.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        change.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        change.oldLayout = from;
        change.newLayout = to;
        change.srcQueueFamilyIndex = change.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        change.image = scene;
        change.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &change;
        vkCmdPipelineBarrier2(command, &dependency);
    };
    sceneLayout(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    s.copy->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.extent = {extent.width, extent.height, 1};
    vkCmdCopyImage(command, scene, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.copy->image(),
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    s.copy->transition(command, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    sceneLayout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo target{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    target.imageView = view;
    target.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    target.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &target;
    vkCmdBeginRendering(command, &rendering);
    setViewport(command, extent);
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.set, 0, nullptr);
    vkCmdDraw(command, 3, 1, 0, 0);
    vkCmdEndRendering(command);
}
}
