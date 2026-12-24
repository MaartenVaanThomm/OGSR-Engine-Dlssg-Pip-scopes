// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
#include "display_pass.h"

#include "buffers.h"

#include <stdexcept>
#include <vector>

namespace gamevk
{
VkSampler displaySampler(VkDevice device, VkSamplerAddressMode mode, float mipBias)
{
    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    info.magFilter = info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.addressModeU = info.addressModeV = info.addressModeW = mode;
    info.mipLodBias = mipBias;
    info.maxLod = VK_LOD_CLAMP_NONE;
    VkSampler sampler{};
    require(vkCreateSampler(device, &info, nullptr, &sampler), "display sampler");
    return sampler;
}

struct DisplayPass::State
{
    VkDevice device{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    VkDescriptorPool pool{};
    std::vector<VkDescriptorSet> sets;
    VkBuffer constants{};
    VkDeviceMemory memory{};
    uint32_t images = 0, samplers = 0, bytes = 0;

    ~State()
    {
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (constants) vkDestroyBuffer(device, constants, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
};

DisplayPass::DisplayPass(VkPhysicalDevice physical, VkDevice device, const Shader& vertex, const Shader& pixel,
    VkFormat output, uint32_t images, uint32_t samplers, uint32_t constantBytes, uint32_t sets)
    : state_(std::make_unique<State>())
{
    State& s = *state_;
    s.device = device;
    s.images = images;
    s.samplers = samplers;
    s.bytes = constantBytes;

    std::vector<VkDescriptorSetLayoutBinding> bindings;
    constexpr VkShaderStageFlags fragment = VK_SHADER_STAGE_FRAGMENT_BIT;
    if (constantBytes)
        bindings.push_back({0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, fragment});
    for (uint32_t i = 0; i < images; ++i)
        bindings.push_back({16 + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment});
    for (uint32_t i = 0; i < samplers; ++i)
        bindings.push_back({48 + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, fragment});
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = static_cast<uint32_t>(bindings.size());
    setInfo.pBindings = bindings.data();
    require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &s.setLayout), "display set layout");
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &s.setLayout;
    require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &s.layout), "display pipeline layout");
    PipelineDesc desc;
    desc.vertex = vertex;
    desc.pixel = pixel;
    desc.layout = s.layout;
    desc.colors = {&output, 1};
    s.pipeline = graphicsPipeline(device, desc);

    if (constantBytes)
    {
        VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buffer.size = constantBytes;
        buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        require(vkCreateBuffer(device, &buffer, nullptr, &s.constants), "display constants");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, s.constants, &requirements);
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex =
            memoryType(memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &allocation, nullptr, &s.memory), "display constant memory");
        require(vkBindBufferMemory(device, s.constants, s.memory, 0), "bind display constants");
    }

    std::vector<VkDescriptorPoolSize> sizes;
    if (constantBytes) sizes.push_back({VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sets});
    if (images) sizes.push_back({VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, images * sets});
    if (samplers) sizes.push_back({VK_DESCRIPTOR_TYPE_SAMPLER, samplers * sets});
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = sets;
    pool.poolSizeCount = static_cast<uint32_t>(sizes.size());
    pool.pPoolSizes = sizes.data();
    require(vkCreateDescriptorPool(device, &pool, nullptr, &s.pool), "display descriptor pool");
    s.sets.resize(sets);
    const std::vector<VkDescriptorSetLayout> layouts(sets, s.setLayout);
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = s.pool;
    allocate.descriptorSetCount = sets;
    allocate.pSetLayouts = layouts.data();
    require(vkAllocateDescriptorSets(device, &allocate, s.sets.data()), "display descriptor sets");
}

DisplayPass::~DisplayPass() = default;

void DisplayPass::bind(uint32_t set, std::span<const VkImageView> images, std::span<const VkSampler> samplers)
{
    State& s = *state_;
    if (images.size() != s.images || samplers.size() != s.samplers)
        throw std::runtime_error("display pass: wrong number of images or samplers");
    std::vector<VkDescriptorImageInfo> infos;
    for (const VkImageView view : images)
        infos.push_back({VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
    for (const VkSampler sampler : samplers)
        infos.push_back({sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED});
    const VkDescriptorBufferInfo constants{s.constants, 0, s.bytes};
    std::vector<VkWriteDescriptorSet> writes;
    const auto add = [&](uint32_t binding, VkDescriptorType type, const VkDescriptorImageInfo* image,
                         const VkDescriptorBufferInfo* buffer) {
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = s.sets.at(set);
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = type;
        write.pImageInfo = image;
        write.pBufferInfo = buffer;
        writes.push_back(write);
    };
    if (s.bytes)
        add(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &constants);
    for (uint32_t i = 0; i < s.images; ++i)
        add(16 + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &infos[i], nullptr);
    for (uint32_t i = 0; i < s.samplers; ++i)
        add(48 + i, VK_DESCRIPTOR_TYPE_SAMPLER, &infos[s.images + i], nullptr);
    vkUpdateDescriptorSets(s.device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
}

void DisplayPass::record(VkCommandBuffer command, uint32_t set, VkImageView output, VkExtent2D extent,
    const void* constants) const
{
    const State& s = *state_;
    if (s.bytes)
    {
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(command, &dependency);
        vkCmdUpdateBuffer(command, s.constants, 0, s.bytes, constants);
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_UNIFORM_READ_BIT;
        vkCmdPipelineBarrier2(command, &dependency);
    }
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = output;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(command, &rendering);
    setViewport(command, extent);
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.sets.at(set), 0, nullptr);
    vkCmdDraw(command, 3, 1, 0, 0);
    vkCmdEndRendering(command);
}
}
